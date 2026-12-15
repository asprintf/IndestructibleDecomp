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
 *   ROM 0xFFF09C84 .. 0xFFF0A637, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_boot.h"
#include "br_bootimg.h"
#include "br_range.h"
#include "br_GFH.h"
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_mpu.h"
#include "br_hwcfg.h"
#include "br_imgrange.h"
#include "br_secflow.h"
#include "br_dacmd.h"
#include "br_bl_param.h"
#include "br_bootdev.h"
#include "br_ftab.h"
#include "br_sec.h"
#include "br_seccfg.h"
#include "br_secsvc.h"
#include "br_io.h"
#include "bl_UART_SW.h"
#include "usbdl_usb_drv.h"
#include "usbdl_usb.h"
#include "br_regs.h"
#include "br_timer.h"

/* gcc: the value the ROM's stack slot holds where the ROM reads a variable
 * it may not have set (ADS 1.2 builds the same code as the ROM and needs
 * nothing): 0 on a fresh stack. */
#ifdef __GNUC__
#define IMGV_AS_ROM(v, x)        ((v) = (x))
#else
#define IMGV_AS_ROM(v, x)
#endif

/* Status codes.  [dump] values, names [guess] */
#define BROM_IMGV_SIG_TYPE       (0x100C)   /* FILE_INFO +0x1B does not fit           */

#define BROM_IMGV_NO_ENTRY       (0x101A)   /* boot image with FILE_INFO +0x30 = 0    */

#define BROM_IMGV_NOT_LOADED     (0x1017)

#define BROM_IMGV_NOTHING        (0x1019)

#define BROM_IMGV_FAILED         (0x7027)   /* signature check failed (detail: why)   */

#define BROM_IMGV_NO_SEC3        (0x8102)

#define BROM_IMGV_NO_SEC7        (0x810D)

#define BROM_IMGV_NO_SEC8        (0x810E)

#define BROM_IMGV_KEY_MODE_ROM   (2)        /* g_brom_bootcfg: the ROM key, flag 8    */

/**********************************************************
Description : Does p hold the string "EPP_PARAM"?
Input       : p (may be NULL)
Output      : 1 or 0
Assumptions : was sub_FFF09C84 (0xFFF09C84).
***********************************************************/
kal_uint32 brom_isEppParam(const kal_uint8 *p)
{
   if ((0 != p) && (0 == strcmp((const kal_char *)p, "EPP_PARAM")))
   {
      return 1;
   }

   return 0;
}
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
Description : Append a loaded image to the list of image ranges.
Input       : rec -- the loaded image record
Output      : None
Assumptions : was sub_FFF09D04 (0xFFF09D04).  No bounds check (the
              caller adds at most 8).  The partition's start and end go
              to the second table.
***********************************************************/
void brom_imgAddRange(const brom_bdev_rec_t *rec)
{
   kal_uint32 h0, h1, start, len, i;
   const brom_brlyt_entry_t *part;

   i = g_brom_bdev_state.img.count;
   part = rec->part;
   h0 = part->start;
   h1 = part->end;
   start = rec->load_addr;
   len = rec->load_len;

   g_brom_bdev_state.img.hash[i][0]     = h0;
   g_brom_bdev_state.img.hash[i][1]     = h1;
   g_brom_bdev_state.img.range[i].start = start;
   g_brom_bdev_state.img.range[i].end   = start + len;
   g_brom_bdev_state.img.count = g_brom_bdev_state.img.count + 1;
}
/**********************************************************
Description : Is [addr, addr + len) inside one of the image ranges?
Input       : addr, len
Output      : 0 when inside, 0x100B when not, or an error >= 0xFF from
              brom_rangeCheck
Assumptions : was sub_FFF09D2E (0xFFF09D2E).  Used by the memory
              commands (src/br_cmd.c).
***********************************************************/
kal_uint32 brom_imgCheckRange(kal_uint32 addr, kal_uint32 len)
{
   kal_uint32 r = brom_rangeCheck(addr, len, g_brom_bdev_state.img.range, g_brom_bdev_state.img.count);

   if (r >= 0xFF)
   {
      return r;
   }

   if (1 != r)
   {
      return BROM_IMG_ERR_RANGE;
   }

   return 0;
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

      rec->load_addr = (kal_uint32)g_brom_e5_buf;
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

   brom_imgAddRange(rec);
   r = dev->load(idx, rec, cb);
   bl_timeStampSetInfo(ts, idx, len, addr);
   /* FAKE MATCH: this check jumps to the next statement.  It gives the
      ROM's dead `mov r0, r4` after the call. */
   if (r >= 0xFF)
   {
      goto loaded;
   }
loaded:
   rec->state = BROM_REC_LOADED;

done:
   rec->status = (kal_uint16)r;

   if (0 == rec->detail)
   {
      rec->detail = (kal_uint16)g_brom_bdev_detail;
   }

   bl_timeStampMark(ts, 1);

   return r;

fail:
   rec->state = BROM_REC_FAILED;
   goto done;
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
   const brom_brlyt_t *brlyt = &g_brom_bl_param.hdr.brlyt;
   kal_uint32 i;
   kal_uint32 r;
   const brom_brlyt_entry_t *part;
   brom_bdev_rec_t *rec;

   for (i = 0; i < BROM_BL_PARAM_RECORDS; i++)
   {
      part = (const brom_brlyt_entry_t *)BROM_BRLYT_ENTRY(brlyt, i);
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
   brom_bdev_cb_t lcb;
   kal_uint32 i;
   kal_uint32 r;
   kal_uint32 r2;
   const brom_bdev_desc_t *d;
   brom_bdev_cb_t hcb;
   kal_bool   kept = KAL_FALSE;

   *dev     = 0;
   *load_cb = 0;
   bl_timeStampMark(BROM_TS_BDEV_OPEN, 0);

   for (i = 0; BROM_BDEV_END != g_brom_bdev_list[i].type; i++)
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
            d = brom_bdevFind(g_brom_bdev_list[i].type);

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

done:
            bl_timeStampMark(BROM_TS_BDEV_OPEN, 1);

            return r;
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
   goto done;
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
   const brom_brlyt_entry_t *part;
   const brom_bdev_desc_t *dev;
   brom_bdev_cb_t load_cb;
   kal_uint32 count = 0;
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
                        goto unmap;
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

unmap:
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
Description : Key for the signature check.  Without secure boot (SBC)
              none; with it the ROM key when the boot configuration is 2
              (*mode = 2), else the key in section 3 (+8), which must pass
              brom_secWrapB.
Input       : kind -- unused; sec3; key, mode -- outputs (mode only set
              for the ROM key)
Output      : 0, 0x8102 (no section 3) or the result of brom_secWrapB
Assumptions : was sub_FFF0A168 (0xFFF0A168).
***********************************************************/
kal_uint32 brom_imgPickKey(kal_uint32 kind, const kal_uint8 *sec3,
                           const kal_uint8 **key, kal_uint8 *mode)
{
   kal_uint32 r = 0;

   (void)kind;
   *key = 0;

   if (0 != brom_secSbc())
   {
      if (BROM_IMGV_KEY_MODE_ROM == g_brom_bootcfg)
      {
         *mode = BROM_IMGV_KEY_MODE_ROM;
         *key  = brom_secKeyTabA();
      }
      else if (0 == sec3)
      {
         r = BROM_IMGV_NO_SEC3;
      }
      else
      {
         r = brom_secWrapB((kal_uint32)(sec3 + 8), 1);

         if (r < 0xFF)
         {
            *key = sec3 + 8;
         }
      }
   }

   return r;
}
/**********************************************************
Description : Signature type (FILE_INFO +0x1B) allowed for the partition:
              2 for kind 3; with secure boot 3; else 1 or 3.
Input       : kind, fi -- FILE_INFO
Output      : 0 or 0x100C
Assumptions : was sub_FFF0A1B0 (0xFFF0A1B0).
***********************************************************/
kal_uint32 brom_imgCheckSigType(kal_uint32 kind, const kal_uint8 *fi)
{
   kal_uint32 r = 0;
   kal_uint32 t = BROM_IMG_U8(fi, 0x1B);

   if (BROM_PART_KIND3 == kind)
   {
      if (2 == t)
      {
         goto done;
      }
   }
   else if (0 != brom_secSbc())
   {
      if (3 == t)
      {
         goto done;
      }
   }
   else if ((1 == t) || (3 == t))
   {
      goto done;
   }

   r = BROM_IMGV_SIG_TYPE;

done:
   return r;
}
/**********************************************************
Description : GFH sections of a loaded image: FILE_INFO (checked, its type
              +0x18 must be the partition kind) and sections 2, 7, 8, 3.
              Section 7 is needed for kind 1; with secure boot section 8
              for kind 1 and section 3 for all but kind 3.
Input       : rec; fi, s2, s7, s8, s3 -- outputs (0 when missing)
Output      : 0, a GFH error, 0x100F, 0x810D, 0x810E or 0x8102
Assumptions : was sub_FFF0A1DE (0xFFF0A1DE).
***********************************************************/
kal_uint32 brom_imgSections(const brom_bdev_rec_t *rec, const kal_uint8 **fi,
                            const kal_uint8 **s2, const kal_uint8 **s7,
                            const kal_uint8 **s8, const kal_uint8 **s3)
{
   kal_uint32 r = 0;
   kal_uint32 st;
   kal_uint32 sbc;
   const kal_uint8 *img;
   const brom_brlyt_entry_t *part;

   *fi = 0;
   *s2 = 0;
   *s7 = 0;
   *s8 = 0;
   *s3 = 0;
   img = (const kal_uint8 *)rec->load_addr;

   st = brom_imgFindFirst(img, 0, fi);

   if (st >= 0xFF)
   {
      r = st;
      goto done;
   }

   st = brom_imgCheckLayout(*fi);

   if (st >= 0xFF)
   {
      r = st;
      goto done;
   }

   part = rec->part;

   if (part->kind != BROM_IMG_U16(*fi, 0x18))
   {
      r = BROM_BDEV_KIND;
      goto done;
   }

   (void)brom_imgFindFirst(img, 2, s2);

   if ((brom_imgFindFirst(img, 7, s7) >= 0xFF) && (BROM_PART_BOOT == part->kind))
   {
      r = BROM_IMGV_NO_SEC7;
      goto done;
   }

   sbc = brom_secSbc();

   if ((brom_imgFindFirst(img, 8, s8) >= 0xFF) && (0 != sbc) && (BROM_PART_BOOT == part->kind))
   {
      r = BROM_IMGV_NO_SEC8;
      goto done;
   }

   if ((brom_imgFindFirst(img, 3, s3) >= 0xFF) && (BROM_PART_KIND3 != part->kind) && (0 != sbc))
   {
      r = BROM_IMGV_NO_SEC3;
   }

done:
   return r;
}
/**********************************************************
Description : Check the image of one record: sections, brom_imgDecryptCheck,
              signature type and key, then the signature (brom_imgVerify
              with the BROM's handle; the clock is raised first for kind 3
              or secure boot).  For the boot partition the section
              pointers become the boot image records.
Input       : idx -- record number; rec
Output      : 0 or the first failure; 0x7027 when the signature check
              fails (its status goes to the detail word); 0x101A for a
              boot image whose FILE_INFO +0x30 is 0
Assumptions : was sub_FFF0A298 (0xFFF0A298).  The record ends in state 4.
              Time stamp 0x16 + 2 * idx.  `mode` is read even when
              brom_imgPickKey did not set it (ROM: a stack byte).
***********************************************************/
kal_uint32 brom_imgVerifyRec(kal_uint32 idx, brom_bdev_rec_t *rec)
{
   brom_imgv_req_t req;
   const kal_uint8 *fi;
   const kal_uint8 *s2;
   const kal_uint8 *s7;
   const kal_uint8 *s8;
   const kal_uint8 *s3;
   register const brom_brlyt_entry_t *part = rec->part;
   kal_uint32 sbc = brom_secSbc();
   register kal_uint32 r;
   kal_uint32 ts;
   kal_uint8  mode;

   IMGV_AS_ROM(mode, 0);

   r = brom_imgSections(rec, &fi, &s2, &s7, &s8, &s3);

   if (r >= 0xFF)
   {
      goto out;
   }

   r = brom_imgDecryptCheck(idx, fi, s2);

   if (r >= 0xFF)
   {
      goto out;
   }

   brom_imgvReqInit(&req, (const kal_uint8 *)BROM_IMG_U32(fi, 0x1C), 0 != sbc);
   r = brom_imgCheckSigType(part->kind, fi);

   if (r >= 0xFF)
   {
      goto out;
   }

   r = brom_imgPickKey(part->kind, s3, (const kal_uint8 **)&req.key, &mode);

   if (r >= 0xFF)
   {
      goto out;
   }

   if (BROM_IMGV_KEY_MODE_ROM == mode)
   {
      req.flags |= 8;
   }

   if ((BROM_PART_KIND3 == part->kind) || (0 != sbc))
   {
      brom_clockUp();
   }

   ts = BROM_TS_IMG_VERIFY(idx);
   bl_timeStampMark(ts, 0);
   r = brom_imgVerify((brom_sec_handle_t *)BROM_SEC_CTX_A, BROM_SEC_CTX_B2, &req, 0);
   bl_timeStampMark(ts, 1);
   bl_timeStampSetInfo(ts, sbc, BROM_IMG_U32(fi, 0x20), BROM_IMG_U32(fi, 0x1C));

   if (r >= 0xFF)
   {
      g_brom_bdev_detail = r;
      r = BROM_IMGV_FAILED;
   }
   else if ((BROM_PART_BOOT == part->kind) && (0 == BROM_IMG_U32(fi, 0x30)))
   {
      r = BROM_IMGV_NO_ENTRY;
   }

out:
   if (BROM_PART_BOOT == part->kind)
   {
      brom_bootImgSetRecords((void *)fi, (void *)s2, (void *)s7, (void *)s8);
   }

   rec->state  = BROM_REC_CHECKED;
   rec->status = (kal_uint16)r;

   if (0 == rec->detail)
   {
      rec->detail = (kal_uint16)g_brom_bdev_detail;
   }

   return r;
}
/**********************************************************
Description : Call entry 0 of the function table (brom_ftNull by default).
Input       : None
Output      : None
Assumptions : was sub_FFF0A3A6 (0xFFF0A3A6).
***********************************************************/
void brom_ftabCall0(void)
{
   ((void (*)(void))g_brom_func_table->fn0)();
}
/**********************************************************
Description : Check everything loaded: brom_patchRecCheck, then RC data (from
              0x70003640 when the RC area is locked, else brom_rcRecCheck),
              a certificate marked valid in SRAM, every loaded record
              (brom_imgVerifyRec; a record already checked keeps its
              status), an AGBD image marked in SRAM; then brom_ftabCall7
              with the boot records, and hand-over flag 8.
Input       : None
Output      : the first failure: brom_patchRecCheck, the RC result, 0x1017 (a
              record failed), 0x1019 (nothing counted) or 0x1007 (no boot
              partition); else 0
Assumptions : was sub_FFF0A3B2 (0xFFF0A3B2).  Log tags 'R' (RC), 'S'
              (certificate), 'V' (each record), 'M' (AGBD).
***********************************************************/
kal_uint32 brom_imgVerifyAll(void)
{
   brom_bdev_rec_t *rec;
   kal_uint32 first;
   kal_uint32 r;
   kal_uint32 i;
   const brom_brlyt_entry_t *part;
   kal_uint32 count = 0;

   first = brom_patchRecCheck();
   brom_clearStatus(2);
   brom_ftabCall0();

   if (0 != brom_rcLocked())
   {
      brom_clockUp();
      r = brom_rcLoad((kal_uint32)g_brom_e5_buf, 1);
      brom_logTagged((kal_uint16)r, (kal_uint16)g_brom_bdev_detail, 12, 'R');
   }
   else
   {
      r = brom_rcRecCheck();
   }

   if (0 == first)
   {
      first = r;
   }

   brom_clearStatus(2);

   if ((BROM_CERT_OK0 == g_brom_cert_ok0) && (BROM_CERT_OK1 == g_brom_cert_ok1))
   {
      brom_clockUp();
      r = brom_certCheck((kal_uint32)g_brom_cert_buf);
      brom_logTagged((kal_uint16)r, (kal_uint16)g_brom_bdev_detail, 12, 'S');
      brom_clearStatus(2);
   }

   count = 0;

   for (i = 0; i < BROM_BL_PARAM_RECORDS; i++)
   {
      brom_clearStatus(2);
      rec  = &g_brom_bl_param.rec[i];
      part = rec->part;

      if (BROM_REC_CHECKED == rec->state)
      {
         r = rec->status;
      }
      else if ((rec->state >= BROM_REC_LOADED) && (rec->status < 0xFF))
      {
         r = brom_imgVerifyRec(i, rec);
      }
      else
      {
         continue;
      }

      brom_logTagged3(rec->status, rec->detail, (kal_uint8)i, part->kind, 'V');
      brom_bdevCountKind(part->kind, &count);

      if ((r >= 0xFF) && (0 == first))
      {
         first = BROM_IMGV_NOT_LOADED;
      }
   }

   if (0 == first)
   {
      if (0 == count)
      {
         first = BROM_IMGV_NOTHING;
      }
      else if (0 == g_brom_bdev_state.rec_boot)
      {
         first = BROM_BOOTIMG_NO_DESC;
      }
   }

   if ((BROM_AGBD_OK0 == g_brom_agbd_ok0) && (BROM_AGBD_OK1 == g_brom_agbd_ok1))
   {
      r = brom_agbdRun(g_brom_agbd_img);
      brom_logTagged((kal_uint16)r, (kal_uint16)g_brom_bdev_detail, 13, 'M');
      brom_clearStatus(2);
   }

   brom_clockDown();
   brom_ftabCall7((const kal_uint8 *)g_brom_bdev_state.rec_boot, (const kal_uint8 *)g_brom_bdev_state.rec_type2,
                  (const kal_uint8 *)brom_bootImgRecord(8));

   if ((0 != brom_scBit0()) || ((0 != brom_secCtlBit16()) && (0 == brom_rebootFlag())))
   {
      g_brom_bl_param.flags |= BROM_HANDOFF_F_SEC8;
   }

   brom_clearStatus(2);

   return first;
}
/**********************************************************
Description : Whether to load again at the next boot level: not when
              brom_hwCfgBit8 is set or the level is past max_level
              (logged as 0x102C); else the level is raised and the answer
              is yes when the kind-9 record or the boot entry failed.
Input       : None
Output      : KAL_TRUE = try again
Assumptions : was sub_FFF0A57E (0xFFF0A57E).
***********************************************************/
kal_bool brom_bootNextLevel(void)
{
   kal_uint32 entry;

   if (0 == brom_hwCfgBit8())
   {
      if (g_brom_bootlevel.max_level >= g_brom_bootlevel.level)
      {
         g_brom_bootlevel.level++;

         if (brom_bootImgStatus2() >= 0xFF)
         {
            return KAL_TRUE;
         }

         if (brom_bootImgEntry(&entry) >= 0xFF)
         {
            return KAL_TRUE;
         }

         return KAL_FALSE;
      }
      else
      {
         brom_logError(BROM_BDEV_LEVEL, (kal_uint16)g_brom_bootlevel.level);
         return KAL_FALSE;
      }
   }

   return KAL_FALSE;
}
/**********************************************************
Description : Load and check the images, level after level, until both
              work or brom_bootNextLevel says stop.
Input       : None
Output      : 0 (hand-over flag 1 set), else the load or check status
Assumptions : was sub_FFF0A5C8 (0xFFF0A5C8).  Called by brom_bootMain.
***********************************************************/
kal_uint32 brom_bootLoadImage(void)
{
   kal_uint32 load;
   kal_uint32 check;

   for (;;)
   {
      load = brom_bdevLoadAll();
      brom_mpuModeBIfOn_1B2();
      check = brom_imgVerifyAll();

      if ((load < 0xFF) && (check < 0xFF))
      {
         break;
      }

      if (KAL_TRUE != brom_bootNextLevel())
      {
         if (load >= 0xFF)
         {
            return load;
         }

         if (check >= 0xFF)
         {
            return check;
         }

         break;
      }
   }

   g_brom_bl_param.flags |= BROM_HANDOFF_F_IMAGE;

   return 0;
}
/**********************************************************
Description : Function table entry 0 (empty).
Input       : None
Output      : None
Assumptions : was nullsub_21 (0xFFF0A60E).
***********************************************************/
void brom_ftNull(void)
{
}
