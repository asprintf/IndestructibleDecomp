/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_spi_nand.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   SPI-NAND boot device (descriptor type 8).  The flash hangs on the serial
 *   flash controller at 0xA0240000: a command is written to its GPRAM
 *   (0xA0240800, command byte first), the controller sends OUTL bytes and
 *   receives INL bytes behind them.
 *
 * Source:
 * -------
 *   ROM 0xFFF00AA8 .. 0xFFF00E53, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends; the pool at 0xFFF00E22
 *       ends it, br_sd_flash_spi_nand_pins.c follows)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"
#include "br_GFH.h"
#include "br_imgrange.h"
#include "br_shared_flash_drv.h"
#include "br_sd_flash_spi_nand.h"

#define SNAND_DEV                (*(snand_dev_t **)g_brom_bdev_slot)

/**********************************************************
Description : Clear the remap fields of a device context.
Input       : dev
Output      : None
Assumptions : was sub_FFF00AA8 (0xFFF00AA8).
***********************************************************/
void snand_devInit(snand_dev_t *dev)
{
   dev->bmt_unit  = 0;
   dev->bmt_count = 0;
   dev->bmt       = 0;
   dev->unk_00c   = 0;
   dev->unk_00d   = 0;
}
/**********************************************************
Description : Descriptor init: publish the context, clear it, power on.
Input       : None
Output      : 0
Assumptions : was sub_FFF00AB8 (0xFFF00AB8).
***********************************************************/
kal_uint32 snand_init(void)
{
   kal_uint32   on  = 1;

   brom_bdevSetCtx(&g_snand_dev);
   snand_devInit(&g_snand_dev);
   snand_powerOn(on, 0x30C77FFF);
   return 0;
}
/**********************************************************
Description : Descriptor deinit: power off.
Input       : None
Output      : 0
Assumptions : was sub_FFF00AD6 (0xFFF00AD6).
***********************************************************/
kal_uint32 snand_deinit(void)
{
   snand_powerOff();
   return 0;
}
/**********************************************************
Description : Device type of the used layout entries: 9 or 10, all the
              same; 9 when no entry names one.
Input       : brlyt, type (out)
Output      : 0, SNAND_ERR_DEV_TYPE or SNAND_ERR_DEV_MIX
Assumptions : was sub_FFF00AE0 (0xFFF00AE0).
***********************************************************/
kal_uint32 snand_brlytType(const kal_uint8 *brlyt, kal_uint8 *type)
{
   kal_uint32                found = 0;
   kal_uint32                i;
   kal_uint32                t;
   const brom_brlyt_entry_t *e;

   for (i = 0; i < BROM_BRLYT_ENTRIES; i++)
   {
      e = (const brom_brlyt_entry_t *)BROM_BRLYT_ENTRY(brlyt, i);
      if ((BROM_BRLYT_ENTRY_MAGIC == e->magic) && (0 != (e->flags & 1)))
      {
         t = e->dev_type;
         if (0 != t)
         {
            if ((9 != t) && (10 != t))
            {
               return SNAND_ERR_DEV_TYPE;
            }
            if (0 == found)
            {
               found = t;
            }
            else if (found != t)
            {
               return SNAND_ERR_DEV_MIX;
            }
         }
      }
   }
   if (0 == found)
   {
      found = 9;
   }
   *type = (kal_uint8)found;
   return 0;
}
/**********************************************************
Description : Descriptor header read: probe, then the device record (512
              bytes, record first), the boot layout from the next page, the
              remap table (device type 10) and one more sector.
Input       : blk (header block, see br_header_block.h), cb (may be 0)
Output      : 0 or SNAND_ERR_*; the last read status goes to 0x70004540
Assumptions : was sub_FFF00B32 (0xFFF00B32).
***********************************************************/
kal_uint32 snand_readHeader(kal_uint32 *blk, brom_bdev_cb_t cb)
{
   kal_uint32   st;
   kal_uint8    type;
   kal_uint32   page;
   kal_uint8   *hdr;
   kal_uint32  *brlyt;
   kal_uint32  *bbt;
   kal_uint8   *ext;
   snand_dev_t *dev;
   kal_uint32   ret;
   kal_uint32   next;

   st    = 0;
   dev   = SNAND_DEV;
   hdr   = (kal_uint8 *)blk + BROM_BDEV_HDR_OFS;
   brlyt = (kal_uint32 *)((kal_uint8 *)blk + BROM_BDEV_BRLYT_OFS);
   bbt   = (kal_uint32 *)((kal_uint8 *)blk + BROM_BDEV_BBT_OFS);
   ext   = (kal_uint8 *)blk + BROM_BDEV_EXT_OFS;

   if (0 == snand_detect())
   {
      ret = SNAND_ERR_NO_DEVICE;
      goto out;
   }
   brom_bdevSelect(8);
   bl_timeStampMark(SNAND_TS_PROBE, 0);
   st = snand_probe(&page, hdr);
   bl_timeStampMark(SNAND_TS_PROBE, 1);
   bl_timeStampSetInfo(SNAND_TS_PROBE, st, page, 0);
   blk[0] = page;
   if (0 != cb)
   {
      cb(0, st, hdr, BROM_BDEV_SECTOR);
   }
   if (st >= SNAND_OK_LIMIT)
   {
      ret = SNAND_ERR_PROBE;
      goto out;
   }
   __rt_memclr_w(hdr, BROM_BDEV_SECTOR);
   __rt_memcpy_w(hdr, &dev->info, SNAND_INFO_LEN);

   next = page + 1;
   st = snand_read(next, (kal_uint8 *)brlyt, BROM_BDEV_BRLYT_LEN, 5, 0, 0);
   if (0 != cb)
   {
      cb(1, st, brlyt, BROM_BDEV_BRLYT_LEN);
   }
   if (st >= SNAND_OK_LIMIT)
   {
      ret = SNAND_ERR_BRLYT_READ;
      goto out;
   }
   if (0 != strcmp((const kal_char *)brlyt, "BRLYT"))
   {
      ret = SNAND_ERR_BRLYT;
      goto out;
   }
   ret = snand_brlytType((const kal_uint8 *)brlyt, &type);
   if (ret >= 0xFF)
   {
      goto out;
   }
   next = page + 2;
   if ((brlyt[BROM_BRLYT_END_WORD] > next) && (10 == type))
   {
      st = snand_read(next, (kal_uint8 *)bbt, BROM_BDEV_SECTOR, 5, 0, 0);
      if (0 != cb)
      {
         cb(2, st, bbt, BROM_BDEV_SECTOR);
      }
      if (st >= SNAND_OK_LIMIT)
      {
         ret = SNAND_ERR_BBT_READ;
         goto out;
      }
      if (0 != strcmp((const kal_char *)bbt, "BRTTBL"))
      {
         ret = SNAND_ERR_BBT;
         goto out;
      }
      if ((0 == bbt[3]) || (bbt[3] > SNAND_BMT_MAX))
      {
         ret = SNAND_ERR_BBT_COUNT;
         goto out;
      }
      snand_setBmt(bbt[3], bbt + 4);
   }
   next = page + 3;
   if (brlyt[BROM_BRLYT_END_WORD] > next)
   {
      st = snand_read(next, ext, BROM_BDEV_SECTOR, 5, 0, 0);
      if (0 != cb)
      {
         cb(3, st, ext, BROM_BDEV_SECTOR);
      }
      if (st >= SNAND_OK_LIMIT)
      {
         ret = SNAND_ERR_EXT_READ;
      }
   }
out:
   g_brom_bdev_detail = st;
   return ret;
}
/**********************************************************
Description : First page of the next good block after the one holding
              `page`, before the block holding `end` (rounded up).
Input       : page, end, next (out)
Output      : 0 or SNAND_ERR_NO_BLOCK
Assumptions : was sub_FFF00CC8 (0xFFF00CC8).
***********************************************************/
kal_uint32 snand_nextBlock(kal_uint32 page, kal_uint32 end, kal_uint32 *next)
{
   kal_uint32 status = 0;
   snand_dev_t *dev  = SNAND_DEV;
   kal_uint32 bp     = dev->info.block_pages;      /* the record's copy (+0x274) */
   kal_uint32 last;
   kal_uint32 b;

   if (0 != (end & (bp - 1)))
   {
      last = BROM_UDIV(SNAND_DEV->info.block_pages, end) + 1;
   }
   else
   {
      last = BROM_UDIV(SNAND_DEV->info.block_pages, end);
   }
   b = BROM_UDIV(bp, page);
   for (;;)
   {
      b++;

      if (last <= b)
      {
         status = SNAND_ERR_NO_BLOCK;
         break;
      }

      if (1 != snand_isBadBlock(b))
      {
         break;
      }
   }

   *next = b * bp;
   return status;
}
/**********************************************************
Description : Descriptor image lookup: read the image header from the
              partition's first good page, check it, and take the load
              address and length.
Input       : idx, rec
Output      : status (< 0xFF ok); the read status goes to 0x70004540
Assumptions : was sub_FFF00D26 (0xFFF00D26).
***********************************************************/
kal_uint32 snand_findImage(kal_uint32 idx, brom_bdev_rec_t *rec)
{
   kal_uint32       next = 0;
   kal_uint32       left = 0;
   kal_uint32       page = rec->part->start;
   kal_uint32       end  = rec->part->end;
   const kal_uint8 *hdr;
   kal_uint8        buf[56];
   kal_uint32       st;
   kal_uint32       ret;

   (void)idx;
   for (;;)
   {
      st = snand_read(page, buf, sizeof(buf), 0, &next, &left);
      if (SNAND_ERR_BAD_BLOCK != st)
      {
         break;
      }
      ret = snand_nextBlock(next, end, &page);
      if (ret >= 0xFF)
      {
         goto out;
      }
   }
   if (st >= SNAND_OK_LIMIT)
   {
      ret = SNAND_ERR_IMG_READ;
      goto out;
   }
   ret = brom_imgFindFirst(buf, 0, &hdr);
   if (ret >= 0xFF)
   {
      goto out;
   }
   ret = brom_imgCheckLayout(hdr);
   if (ret >= 0xFF)
   {
      goto out;
   }
   rec->load_addr = BROM_IMG_U32(hdr, 28);
   rec->load_len  = BROM_IMG_U32(hdr, 32);
out:
   g_brom_bdev_detail = st;
   return ret;
}
/**********************************************************
Description : Descriptor load: read the image into its load address,
              moving to the next good block whenever a bad one is met.
Input       : idx, rec, cb (may be 0)
Output      : status (< 0xFF ok); the read status goes to 0x70004540
Assumptions : was sub_FFF00D9C (0xFFF00D9C).
***********************************************************/
kal_uint32 snand_load(kal_uint32 idx, brom_bdev_rec_t *rec, brom_bdev_cb_t cb)
{
   kal_uint32  st   = 0;
   kal_uint32  ret  = 0;
   kal_uint32  next = 0;
   kal_uint32  left = 0;
   kal_uint32  page = rec->part->start;
   kal_uint8  *dst  = (kal_uint8 *)rec->load_addr;
   kal_uint32  len  = rec->load_len;
   kal_uint32  end  = rec->part->end;

   while (0 < len)
   {
      st = snand_read(page, dst, len, 0, &next, &left);
      if (SNAND_ERR_BAD_BLOCK == st)
      {
         ret = snand_nextBlock(next, end, &page);
         if (ret >= 0xFF)
         {
            break;
         }
      }
      else
      {
         if (st >= SNAND_OK_LIMIT)
         {
            ret = SNAND_ERR_LOAD;
            break;
         }
         page = next;
      }
      dst += len - left;
      len  = left;
   }
   if (0 != cb)
   {
      cb(idx, st, (void *)rec->load_addr, rec->load_len);
   }
   g_brom_bdev_detail = st;
   return ret;
}
