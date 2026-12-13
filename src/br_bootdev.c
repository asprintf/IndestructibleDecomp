/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_bootdev.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Boot from a device.  The devices in the list (ROM 0xFFF0BE24: serial
 *   NOR, SPI-NAND, SD) are tried in turn: a device allowed by the mask and
 *   the boot level is initialised and its header block read into the
 *   hand-over block (br_bl_param.h).  The boot layout then gives up to
 *   eight partitions; each used one gets an image record, is looked up,
 *   range-checked and loaded by the device driver.  A driver can ask to
 *   start over (status 0x1006), e.g. after switching to another device
 *   with brom_bdevSelect.
 *
 * Source:
 * -------
 *   ROM 0xFFF09CA8 .. 0xFFF09D03, 0xFFF09D4C .. 0xFFF0A167, 0xFFF0A728 ..
 *       0xFFF0A789, 0xFFF0A81C .. 0xFFF0A937
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_mpu.h"
#include "br_hwcfg.h"
#include "br_range.h"
#include "br_imgrange.h"
#include "br_secflow.h"
#include "br_dacmd.h"
#include "br_clib.h"
#include "br_bl_param.h"
#include "br_bootdev.h"

/**********************************************************
Description : Raise max_level to the highest min_level in the descriptor
              table.
Input       : None
Output      : None
Assumptions : was sub_FFF09CA8 (0xFFF09CA8).
***********************************************************/
void brom_bdevMaxLevel(void)
{
   kal_uint32 i;

   for (i = 0; BROM_BDEV_END != BROM_BDEV_TABLE[i].type; i++)
   {
      if (BROM_BDEV_TABLE[i].min_level > g_brom_bootlevel.max_level)
      {
         g_brom_bootlevel.max_level = BROM_BDEV_TABLE[i].min_level;
      }
   }
}

/**********************************************************
Description : Set up the boot device logic: no device or callbacks yet,
              state and records reset, device mask and list, max_level.
Input       : None
Output      : None
Assumptions : was sub_FFF09CCA (0xFFF09CCA).  Called by the boot prelude.
***********************************************************/
void brom_bdevInit(void)
{
   g_brom_bdev_state.keep.dev     = 0;
   g_brom_bdev_state.keep.cb_type = BROM_BDEV_END;
   g_brom_bdev_state.keep.hdr_cb  = 0;
   g_brom_bdev_state.keep.load_cb = 0;

   brom_bdevResetState();
   brom_bdevSetupMask();
   brom_nullsub_A86E();
   brom_nullsub_A788();
   brom_bdevMaxLevel();
}

/**********************************************************
Description : Count a partition unless it is of kind 9 or 10.
Input       : kind, count -- may be NULL
Output      : None
Assumptions : was sub_FFF09CF0 (0xFFF09CF0).
***********************************************************/
void brom_bdevCountKind(kal_uint32 kind, kal_uint32 *count)
{
   if ((0 != count) && (BROM_PART_KIND9 != kind) && (BROM_PART_RC != kind))
   {
      (*count)++;
   }
}

/**********************************************************
Description : Look up and load the image of one record: the driver
              fills in the load address and length, which must lie in
              range groups 0x1F and 0x20 and not overlap an image loaded
              before; RC data (kind 10) goes to 0x70003640 and needs the
              RC area unlocked.
Input       : idx -- record number; rec; dev; cb -- load callback
Output      : the driver's load status, or the first failure
Assumptions : was sub_FFF09D4C (0xFFF09D4C).  The record ends in state 3
              (load tried) or 2 (failed before the load), with the status
              and, if not set yet, the detail word.  Time stamp
              0x15 + 2 * idx, with the address and length read before the
              load.
***********************************************************/
kal_uint32 brom_bdevLoadRec(kal_uint32 idx, brom_bdev_rec_t *rec,
                            const brom_bdev_desc_t *dev, brom_bdev_cb_t cb)
{
   kal_uint32 ts = BROM_TS_BDEV_LOAD(idx);
   kal_uint32 r;
   kal_uint32 addr;
   kal_uint32 len;

   bl_timeStampMark(ts, 0);

   r = dev->find_image(idx, rec);

   if (r >= 0xFF)
   {
      goto fail;
   }

   if (BROM_PART_RC == rec->part->kind)
   {
      if (0 != brom_rcLocked())
      {
         r = BROM_BDEV_RC_LOCKED;
         goto fail;
      }

      rec->load_addr = BROM_E5_BUF;
      r = brom_rcLenCheck(rec->load_len);

      if (r >= 0xFF)
      {
         goto fail;
      }
   }

   addr = rec->load_addr;
   len  = rec->load_len;
   r    = brom_rangeCheckAll(addr, len, 0x1F);

   if (r >= 0xFF)
   {
      goto fail;
   }

   if (1 != r)
   {
      r = BROM_BDEV_RANGE1;
      goto fail;
   }

   r = brom_rangeCheckAll(addr, len, 0x20);

   if (r >= 0xFF)
   {
      goto fail;
   }

   if (3 != r)
   {
      r = BROM_BDEV_RANGE2;
      goto fail;
   }

   r = brom_imgCheckRange(addr, len);

   if (r >= 0xFF)
   {
      goto fail;
   }

   brom_imgAddRange((const kal_uint32 *)rec);
   r = dev->load(idx, rec, cb);
   bl_timeStampSetInfo(ts, idx, len, addr);
   rec->state = BROM_REC_LOADED;
   goto done;

fail:
   rec->state = BROM_REC_FAILED;

done:
   rec->status = (kal_uint16)r;

   if (0 == rec->detail)
   {
      rec->detail = (kal_uint16)g_brom_bdev_detail;
   }

   bl_timeStampMark(ts, 1);

   return r;
}

/**********************************************************
Description : Go through the eight layout entries: each used one ("BBBB",
              flag bit 0) marks its record as listed and is counted;
              the partitions of kind 1, 9 and 10 are remembered, one of
              each only.
Input       : None
Output      : 0; 0x1013 when nothing was counted; 0x1008 / 0x101F /
              0x1022 for a second partition of kind 1 / 9 / 10 (also
              stored in that record's status)
Assumptions : was sub_FFF09E2A (0xFFF09E2A).
***********************************************************/
kal_uint32 brom_bdevScanLayout(void)
{
   kal_uint32 count = 0;
   kal_uint32 i;
   kal_uint32 r;
   const brom_brlyt_entry_t *part;
   brom_bdev_rec_t *rec;

   for (i = 0; i < BROM_BL_PARAM_RECORDS; i++)
   {
      part = &g_brom_bl_param.hdr.brlyt.entry[i];
      rec  = &g_brom_bl_param.rec[i];

      if ((BROM_BRLYT_ENTRY_MAGIC == part->magic) && (0 != (part->flags & 1)))
      {
         rec->state = BROM_REC_LISTED;
         brom_bdevCountKind(part->kind, &count);

         if (BROM_PART_BOOT == part->kind)
         {
            if (0 != g_brom_bdev_state.rec_boot)
            {
               r = BROM_BDEV_DUP_BOOT;
               goto dup;
            }

            g_brom_bdev_state.rec_boot = rec;
         }
         else if (BROM_PART_KIND9 == part->kind)
         {
            if (0 != g_brom_bdev_state.rec_kind9)
            {
               r = BROM_BDEV_DUP_KIND9;
               goto dup;
            }

            g_brom_bdev_state.rec_kind9 = rec;
         }
         else if (BROM_PART_RC == part->kind)
         {
            if (0 != g_brom_bdev_state.rec_rc)
            {
               r = BROM_BDEV_DUP_RC;
               goto dup;
            }

            g_brom_bdev_state.rec_rc = rec;
         }
      }
   }

   if (0 == count)
   {
      return BROM_BDEV_EMPTY;
   }

   return 0;

dup:
   rec->status = (kal_uint16)r;
   return r;
}

/**********************************************************
Description : Descriptor of a boot device type.
Input       : type
Output      : the descriptor, or NULL
Assumptions : was sub_FFF09EC6 (0xFFF09EC6).
***********************************************************/
const brom_bdev_desc_t *brom_bdevFind(kal_uint32 type)
{
   kal_uint32 i;

   for (i = 0; BROM_BDEV_END != BROM_BDEV_TABLE[i].type; i++)
   {
      if (BROM_BDEV_TABLE[i].type == type)
      {
         return &BROM_BDEV_TABLE[i];
      }
   }

   return 0;
}

/**********************************************************
Description : Find a device with a valid header.  Each device of the list
              (or, once one has worked, only that one) is tried: it must
              be in the mask and its min_level not below the boot level;
              init, map switch 0, header read into the hand-over block.
              A failed header read is undone (map 1, deinit).  Status
              0x1006 from a device repeats the attempt from the start.
Input       : dev, load_cb -- receive the device and its load callback
Output      : 0 when a header was read; the last status otherwise, or
              0x1005 when the list ran out
Assumptions : was sub_FFF09EE4 (0xFFF09EE4).  Time stamp 10.  Every
              result of init (when it fails), the header read and deinit
              (when it fails) is logged with brom_logF.  The callbacks
              kept in g_brom_bdev_state apply only to their device type.
***********************************************************/
kal_uint32 brom_bdevOpen(const brom_bdev_desc_t **dev, brom_bdev_cb_t *load_cb)
{
   kal_bool   kept = KAL_FALSE;
   kal_uint32 i;
   kal_uint32 r;
   kal_uint32 r2;
   const brom_bdev_desc_t *d;
   brom_bdev_cb_t hcb;
   brom_bdev_cb_t lcb;

   *dev     = 0;
   *load_cb = 0;
   bl_timeStampMark(BROM_TS_BDEV_OPEN, 0);

   for (i = 0; BROM_BDEV_END != g_brom_bdevsel.list[i].type; i++)
   {
      do
      {
         brom_clearStatus(2);
         brom_bdevResetRecords();
         d = g_brom_bdev_state.keep.dev;

         if (0 != d)
         {
            kept = KAL_TRUE;
         }
         else
         {
            d = brom_bdevFind(g_brom_bdevsel.list[i].type);

            if (0 == d)
            {
               r = BROM_BDEV_NO_DESC;
               continue;
            }
         }

         if ((BROM_BDEV_END != g_brom_bdev_state.keep.cb_type)
             && (g_brom_bdev_state.keep.cb_type == d->type))
         {
            hcb = g_brom_bdev_state.keep.hdr_cb;
            lcb = g_brom_bdev_state.keep.load_cb;
         }
         else
         {
            hcb = 0;
            lcb = 0;
         }

         if (KAL_FALSE == brom_bdevAllowed(d->type))
         {
            r = BROM_BDEV_MASKED;
            brom_logF(r, (kal_uint16)g_brom_bdev_detail, d->type);
            continue;
         }

         if ((0 == brom_hwCfgBit8()) && (d->min_level < g_brom_bootlevel.level))
         {
            r = BROM_BDEV_LEVEL;
            continue;
         }

         r = d->init();

         if (r >= 0xFF)
         {
            brom_logF((kal_uint16)r, (kal_uint16)g_brom_bdev_detail, d->type);
            continue;
         }

         if (0 != d->map)
         {
            brom_mpuModeBAIfOn();
            brom_mpuModeBIfOn_1E2();
            d->map(0);
         }

         r = d->read_header(&g_brom_bl_param.hdr.first_page, hcb);
         brom_logF((kal_uint16)r, (kal_uint16)g_brom_bdev_detail, d->type);

         if (0 == r)
         {
            if (0 == g_brom_bdev_state.keep.dev)
            {
               g_brom_bdev_state.keep.dev = d;
            }

            *dev     = d;
            *load_cb = lcb;
            goto done;
         }

         if (0 != d->map)
         {
            brom_mpuModeBAIfOn();
            brom_mpuModeBIfOn_1E2();
            d->map(1);
         }

         r2 = d->deinit();

         if (r2 >= 0xFF)
         {
            brom_logF((kal_uint16)r2, (kal_uint16)g_brom_bdev_detail, d->type);
         }
      } while (BROM_BDEV_RETRY == r);

      if (KAL_FALSE != kept)
      {
         goto done;
      }
   }

   r = BROM_BDEV_NONE;

done:
   bl_timeStampMark(BROM_TS_BDEV_OPEN, 1);

   return r;
}

/**********************************************************
Description : Load the images: open a device, scan its layout and load
              every listed record; then undo the map switch and deinit
              the device.  Starts over on status 0x1006.
Input       : None
Output      : 0; the status of brom_bdevOpen / brom_bdevScanLayout;
              0x1012 when a record failed (other than 0x1023, RC locked);
              0x1018 when nothing was counted
Assumptions : was sub_FFF0A078 (0xFFF0A078).  A failed record is logged
              (tag 'L').
***********************************************************/
kal_uint32 brom_bdevLoadAll(void)
{
   kal_uint32 count = 0;
   const brom_bdev_desc_t *dev;
   brom_bdev_cb_t load_cb;
   const brom_brlyt_entry_t *part;
   brom_bdev_rec_t *rec;
   kal_uint32 r;
   kal_uint32 r2;
   kal_uint32 i;

   do
   {
      dev     = 0;
      load_cb = 0;
      brom_bdevResetState();
      brom_clearStatus(2);
      r = brom_bdevOpen(&dev, &load_cb);

      if (r < 0xFF)
      {
         r = brom_bdevScanLayout();

         if (r < 0xFF)
         {
            count = 0;

            for (i = 0; i < BROM_BL_PARAM_RECORDS; i++)
            {
               brom_clearStatus(2);
               rec  = &g_brom_bl_param.rec[i];
               part = rec->part;

               if (BROM_REC_FREE != rec->state)
               {
                  r2 = brom_bdevLoadRec(i, rec, dev, load_cb);
                  brom_bdevCountKind(part->kind, &count);

                  if (r2 >= 0xFF)
                  {
                     brom_logTagged3(rec->status, rec->detail, (kal_uint8)i, part->kind, 'L');

                     if (BROM_BDEV_RETRY == r2)
                     {
                        r = r2;
                        break;
                     }

                     if (BROM_BDEV_RC_LOCKED != r2)
                     {
                        r = BROM_BDEV_NO_IMAGE;
                     }
                  }
               }
            }

            if (0 == (count | r))
            {
               r = BROM_BDEV_NOTHING;
            }
         }

         if (0 != dev->map)
         {
            brom_mpuModeBAIfOn();
            brom_mpuModeBIfOn_1E2();
            dev->map(1);
         }

         r2 = dev->deinit();

         if (r2 >= 0xFF)
         {
            brom_logF((kal_uint16)r2, (kal_uint16)g_brom_bdev_detail, dev->type);
         }
      }
   } while (BROM_BDEV_RETRY == r);

   brom_clearStatus(2);

   return r;
}

/**********************************************************
Description : Clear the hand-over block and set up the eight records:
              record i points to layout entry i, status 0xFF.
Input       : None
Output      : None
Assumptions : was sub_FFF0A728 (0xFFF0A728).
***********************************************************/
void brom_bdevResetRecords(void)
{
   kal_uint32 i;
   brom_bdev_rec_t *rec;

   __rt_memclr_w(&g_brom_bl_param, sizeof(brom_bl_param_t));
   g_brom_bl_param.version = BROM_BL_PARAM_VERSION;

   for (i = 0; i < BROM_BL_PARAM_RECORDS; i++)
   {
      rec = &g_brom_bl_param.rec[i];
      rec->part   = &g_brom_bl_param.hdr.brlyt.entry[i];
      rec->index  = (kal_uint8)i;
      rec->state  = BROM_REC_FREE;
      rec->status = 0xFF;
      rec->detail = 0;
   }
}

/**********************************************************
Description : Clear the boot device state except the kept device and
              callbacks, then reset the records.
Input       : None
Output      : None
Assumptions : was sub_FFF0A762 (0xFFF0A762).
***********************************************************/
void brom_bdevResetState(void)
{
   brom_bdev_keep_t keep = g_brom_bdev_state.keep;

   __rt_memclr_w(&g_brom_bdev_state, sizeof(brom_bdev_state_t));
   g_brom_bdev_state.keep = keep;
   brom_bdevResetRecords();
}

/**********************************************************
Description : Empty.
Input       : None
Output      : None
Assumptions : was nullsub_14 (0xFFF0A788).  Called by brom_bdevInit.
***********************************************************/
void brom_nullsub_A788(void)
{
}

/**********************************************************
Description : Set the device mask and the device list.
Input       : None
Output      : None
Assumptions : was sub_FFF0A81C (0xFFF0A81C).
***********************************************************/
void brom_bdevSetupMask(void)
{
   g_brom_bdevsel.mask = (kal_uint16)brom_bdevMask();
   g_brom_bdevsel.list = brom_bdevList();
}

/**********************************************************
Description : Whether a device type is in the mask.
Input       : type
Output      : KAL_TRUE / KAL_FALSE
Assumptions : was sub_FFF0A82E (0xFFF0A82E).
***********************************************************/
kal_bool brom_bdevAllowed(kal_uint32 type)
{
   kal_bool ok = KAL_TRUE;

   if (0 == ((1 << type) & g_brom_bdevsel.mask))
   {
      ok = KAL_FALSE;
   }

   return ok;
}

/**********************************************************
Description : A driver reports the device type it found: remember it and
              reduce the mask to that type's list entry.
Input       : type
Output      : None
Assumptions : was sub_FFF0A842 (0xFFF0A842).  Called by the header reads
              of the three drivers.
***********************************************************/
void brom_bdevSelect(kal_uint32 type)
{
   kal_uint32 i;
   const brom_bdev_sel_t *list;

   g_brom_bdev_type = (kal_uint8)type;
   list = g_brom_bdevsel.list;

   for (i = 0; BROM_BDEV_END != list[i].type; i++)
   {
      if (list[i].type == type)
      {
         g_brom_bdevsel.mask &= list[i].mask;
         return;
      }
   }
}

/**********************************************************
Description : Empty.
Input       : None
Output      : None
Assumptions : was nullsub_15 (0xFFF0A86E).  Called by brom_bdevInit.
***********************************************************/
void brom_nullsub_A86E(void)
{
}

/**********************************************************
Description : Device mask from the configuration bits: serial NOR,
              SPI-NAND and SD (types 1, 8, 9), minus those disabled.
Input       : None
Output      : the mask
Assumptions : was sub_FFF0A904 (0xFFF0A904).  brom_hwCfgBit5 drops the
              NOR, brom_hwCfg20Bit8 the SD, brom_hwCfg20Bit6 the
              SPI-NAND.
***********************************************************/
kal_uint32 brom_bdevMask(void)
{
   kal_uint32 mask = BROM_BDEV_MASK_DEFAULT;

   if (0 != brom_hwCfgBit5())
   {
      mask -= 1 << 1;
   }

   if (0 != brom_hwCfg20Bit8())
   {
      mask &= ~(1 << 9);
   }

   if (0 != brom_hwCfg20Bit6())
   {
      mask &= ~(1 << 8);
   }

   return mask;
}

/**********************************************************
Description : The device list.
Input       : None
Output      : ROM table 0xFFF0BE24
Assumptions : was sub_FFF0A932 (0xFFF0A932).
***********************************************************/
const brom_bdev_sel_t *brom_bdevList(void)
{
   return BROM_BDEV_LIST;
}
