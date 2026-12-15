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
 *   ROM 0xFFF00AA8 .. 0xFFF00ED3, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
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

/* Pin set-up.  [dump] addresses, names [guess] */
#define GPIO_DIR1                (0xA0010230)

#define GPIO_DOUT1               (0xA0010308)

#define GPIO_DOUT1_SET           (0xA0010318)

#define GPIO_MODE_A              (0xA0020C80)

#define GPIO_MODE_B              (0xA0020C90)

#define SNAND_MODE_A_KEEP        (0x77)

#define SNAND_MODE_A_SET         (0x11111000)

#define SNAND_MODE_B_KEEP        (0x77777770)

#define SNAND_MODE_B_SET         (0x1)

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
   kal_uint32 bp     = SNAND_DEV->info.block_pages;      /* the record's copy (+0x274) */
   kal_uint32 rest   = end & (bp - 1);
   kal_uint32 last;
   kal_uint32 b;

   if (0 != rest)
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
/**********************************************************
Description : Empty platform hook (called around power on/off).
Input       : None
Output      : None
Assumptions : was sub_FFF00E54 (0xFFF00E54).
***********************************************************/
void snand_hook(void)
{
}
/**********************************************************
Description : Pins for the flash: on saves the GPIO registers and selects
              mode 1 on the flash pins; off restores them.
Input       : on (1) / off
Output      : None
Assumptions : was sub_FFF00E56 (0xFFF00E56).  The off path ends with a
              read of 0xA0010318 that is not used.
***********************************************************/
void snand_pinmux(kal_uint32 on)
{
   snand_dev_t *dev = SNAND_DEV;

   if (1 == on)
   {
      dev->saved_dout = DRV_Reg16(GPIO_DOUT1);
      dev->saved_dir  = DRV_Reg16(GPIO_DIR1);
      DRV_WriteReg16(GPIO_DIR1, dev->saved_dir & ~on);
      dev->saved_mode0 = DRV_Reg32(GPIO_MODE_A);
      dev->saved_mode1 = DRV_Reg32(GPIO_MODE_B);
      DRV_WriteReg32(GPIO_MODE_A, (dev->saved_mode0 & SNAND_MODE_A_KEEP) + SNAND_MODE_A_SET);
      DRV_WriteReg32(GPIO_MODE_B, (dev->saved_mode1 & SNAND_MODE_B_KEEP) + SNAND_MODE_B_SET);
   }
   else
   {
      DRV_WriteReg32(GPIO_MODE_A, dev->saved_mode0);
      DRV_WriteReg32(GPIO_MODE_B, dev->saved_mode1);
      DRV_WriteReg16(GPIO_DIR1, dev->saved_dir);
      (void)DRV_Reg16(GPIO_DOUT1_SET);
   }
}
/**********************************************************
Description : Returns 1.  Not referenced.
Input       : None
Output      : 1
Assumptions : was sub_FFF00EBA (0xFFF00EBA).  Not in IDA's function list.
***********************************************************/
kal_uint32 snand_true(void)
{
   return 1;
}
/**********************************************************
Description : Empty platform hook (power on: 1, off: 0).
Input       : on
Output      : None
Assumptions : was sub_FFF00EBE (0xFFF00EBE).
***********************************************************/
void snand_hookOn(kal_uint32 on)
{
   (void)on;
}
