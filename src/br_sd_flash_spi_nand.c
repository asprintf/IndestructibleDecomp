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
 *   Probe: for each of the two page geometries the first page is read and
 *   its four 128-byte copies of the "NFIINFO" device record are compared
 *   (tags, page size, address cycles); two equal copies win.  The first good
 *   block is then found from the spare-area marker (fewer than 7 bits set in
 *   the first spare byte of page 0 or 1, and of the last pages on 2 KB parts
 *   = bad) and its record is read again.  The pages after it hold the boot
 *   layout "BRLYT" and, for layouts of device type 10, the remap table
 *   "BRTTBL" (block -> physical block).  Reads skip bad blocks between the
 *   partition's start and end.
 *
 * Source:
 * -------
 *   ROM 0xFFF006D4 .. 0xFFF016CF, constants 0xFFF0B420 .. 0xFFF0B45F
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

#define SNAND_RDY_US             (6000)
#define SNAND_RESET_US           (10000)
#define SNAND_POWER_US           (10000)
#define SNAND_CTRL_US            (10)
#define SNAND_CHUNK              (128)
#define SNAND_SFC_MISC_CLR       (0x10000000)
#define SNAND_SFC_BUSY_MASK      (0x1F0F0000)   /* a 16-bit read never has these bits */
#define SNAND_SPARE_BAD_BITS     (7)
#define SNAND_INFO_MISMATCH      (23)

#define SNAND_DEV                (*(snand_dev_t **)g_brom_bdev_slot)
#define SNAND_GPRAM8(i)          (*(volatile kal_uint8 *)(SNANDC_GPRAM + (i)))

/* Local Function */
static const kal_char g_snand_nfi_tag[8]   = "NFIINFO";       /* 0xFFF0B420 */
static const kal_char g_snand_boot_tag[12] = "BOOTLOADER!";   /* 0xFFF0B428 */
static const snand_geom_t g_snand_geom[2]  =                  /* 0xFFF0B434 */
{
   {0, 2048, 3},
   {0,  512, 3}
};

/* 0xFFF0B440 */
const snand_ops_t g_snand_ops =
{
   snand_devInit,
   snand_powerOn,
   snand_setInfo,
   snand_powerOff,
   snand_isBadBlock,
   snand_read,
   snand_setBmt,
   snand_clearBmt
};

/**********************************************************
Description : Read the first page of `page` and vote over its four copies
              of the device record; the winner goes to dev->info and sets
              the geometry.
Input       : page, geom (index into the geometry table), buf (page buffer)
Output      : 0 two error-free equal copies, 1 two equal copies after
              mismatches, -1 no two equal copies, -2 too few good copies,
              -3 read failed, -4 more than 23 mismatches
Assumptions : was sub_FFF006D4 (0xFFF006D4).
***********************************************************/
kal_int32 snand_voteInfo(kal_uint32 page, kal_uint32 geom, kal_uint8 *buf)
{
   const snand_geom_t *g     = &g_snand_geom[geom];
   snand_dev_t        *dev   = SNAND_DEV;
   kal_uint32         *info  = (kal_uint32 *)&dev->info;
   kal_uint32         *p;
   kal_uint32         *q;
   const kal_uint8    *rec;
   kal_uint32          i;
   kal_uint32          j;
   kal_uint32          k;
   kal_uint32          total;
   kal_uint32          size;
   kal_int32           result;
   snand_spare_t       spare;

   p = info;
   for (i = 0; i < SNAND_INFO_LEN / 4; i++)
   {
      *p++ = 0;
   }
   for (i = 0; i < SNAND_INFO_COPIES; i++)
   {
      dev->errs[i] = 0;
   }

   if (snand_readPage(page, 0, 1, buf, dev->spare, 0, 0, 1) >= SNAND_OK_LIMIT)
   {
      result = -3;
   }
   else
   {
      for (k = 0; k < SNAND_INFO_COPIES; k++)
      {
         dev->sums[k] = 0;
         rec = buf + (k << 7);
         p = (kal_uint32 *)rec;
         for (i = 0; i < SNAND_INFO_LEN / 4; i++)
         {
            dev->sums[k] ^= *p++;
         }
         for (i = 0; i < 12; i++)
         {
            if (rec[i] != g_snand_boot_tag[i])
            {
               dev->errs[k]++;
            }
         }
         for (i = 0; i < 8; i++)
         {
            if (rec[16 + i] != g_snand_nfi_tag[i])
            {
               dev->errs[k]++;
            }
         }
         size = *(const kal_uint16 *)(rec + 26);
         if (size != g->page_size)
         {
            if ((512 == size) || (2048 == size) || ((4096 == size) && (g->page_size < 2048)))
            {
               dev->errs[k] += SNAND_INFO_MISMATCH;
            }
            else if ((4096 != size) || (2048 != g->page_size))
            {
               dev->errs[k]++;
            }
         }
         size = *(const kal_uint16 *)(rec + 28);
         if (size != g->addr_cycle)
         {
            if ((3 == size) || (4 == size) || (5 == size) || (6 == size))
            {
               dev->errs[k] += SNAND_INFO_MISMATCH;
            }
            else
            {
               dev->errs[k]++;
            }
         }
      }

      total = 0;
      for (i = 0; i < SNAND_INFO_COPIES; i++)
      {
         total += dev->errs[i];
      }

      if (0 == total)
      {
         for (i = 0; i < SNAND_INFO_COPIES; i++)
         {
            for (j = i + 1; j < SNAND_INFO_COPIES; j++)
            {
               if (dev->sums[j] == dev->sums[i])
               {
                  p = (kal_uint32 *)(buf + (i << 7));
                  q = info;
                  for (k = 0; k < SNAND_INFO_LEN / 4; k++)
                  {
                     *q++ = *p++;
                  }
                  result = 0;
                  goto done;
               }
            }
         }
         result = -1;
      }
      else if (total > SNAND_INFO_MISMATCH)
      {
         result = -4;
      }
      else
      {
         for (i = 0; i < SNAND_INFO_COPIES; i++)
         {
            if (0 == dev->errs[i])
            {
               for (j = i + 1; j < SNAND_INFO_COPIES; j++)
               {
                  if ((0 == dev->errs[j]) && (dev->sums[j] == dev->sums[i]))
                  {
                     p = (kal_uint32 *)(buf + (i << 7));
                     q = info;
                     for (k = 0; k < SNAND_INFO_LEN / 4; k++)
                     {
                        *q++ = *p++;
                     }
                     i = 100;
                     break;
                  }
               }
            }
         }
         if (i >= 100)
         {
            result = 1;
         }
         else
         {
            result = -2;
         }
      }
   }

done:
   if (result >= 0)
   {
      i = 1;
      if (0 != (dev->info.geom.page_size >> 9))
      {
         i = dev->info.geom.page_size >> 9;
      }
      spare.spare       = (kal_uint16)BROM_UDIV(i, dev->info.spare_size);
      spare.block_pages = dev->info.block_pages;
      snand_setGeometry(&dev->info.geom, &spare);
   }
   return result;
}

/**********************************************************
Description : Find the device record: try both geometries on page 0, then
              skip the bad blocks at the start and read the record of the
              first good block.
Input       : first_page (out: first page of that block), buf (page buffer)
Output      : 0 or SNAND_PROBE_*
Assumptions : was sub_FFF00906 (0xFFF00906).
***********************************************************/
kal_uint32 snand_probe(kal_uint32 *first_page, kal_uint8 *buf)
{
   kal_uint8      idx    = 0;
   kal_uint8      same   = 0;
   kal_uint32     page   = 0;
   kal_uint32     status = 0;
   kal_int32      last   = 0;
   kal_int32      r;
   kal_uint32     geom;
   kal_uint16     blk;
   kal_uint32     max;
   snand_dev_t   *dev    = SNAND_DEV;
   snand_spare_t  spare;

   *first_page       = 0;
   spare.spare       = 16;
   spare.block_pages = 32;
   do
   {
      snand_setGeometry(&g_snand_geom[idx], &spare);
      r = snand_voteInfo(page, idx, buf);
      snand_waitReady(dev->unk_00d);
      if (r >= 0)
      {
         break;
      }
      idx++;
      if (r != last)
      {
         same = 0;
         last = r;
      }
      same++;
   } while (idx < 2);

   if (idx >= 2)
   {
      status = SNAND_PROBE_NO_INFO;
      if (idx == same)
      {
         if (-4 == r)
         {
            status = SNAND_PROBE_DIFFER;
         }
         else if (-3 == r)
         {
            status = SNAND_PROBE_READ;
         }
         else if ((-2 == r) || (-1 == r))
         {
            status = SNAND_PROBE_VOTE;
         }
      }
   }
   else
   {
      geom = idx;
      blk  = 0;
      if (0 != dev->info.blocks)
      {
         max = dev->info.blocks >> 2;
      }
      else
      {
         max = 1024;
      }
      while (1 == snand_isBadBlock(blk))
      {
         blk++;
         if (blk >= max)
         {
            status = SNAND_PROBE_NO_GOOD;
            goto out;
         }
      }
      if ((blk > 0) &&
          (snand_voteInfo((kal_uint32)blk << (dev->info.block_shift - dev->info.page_shift), geom, buf) < 0))
      {
         status = SNAND_PROBE_COPY;
      }
      else
      {
         *first_page = dev->info.block_pages * blk;
      }
   }
out:
   dev->unk_00d = 0;
   return status;
}

/**********************************************************
Description : Install the remap table (block -> physical block).
Input       : count, table
Output      : None
Assumptions : was sub_FFF00A04 (0xFFF00A04).  Ignored if either is 0.
***********************************************************/
void snand_setBmt(kal_uint32 count, kal_uint32 *table)
{
   snand_dev_t *dev = SNAND_DEV;

   if ((0 != count) && (0 != table))
   {
      dev->bmt_count = count;
      dev->bmt       = table;
      dev->bmt_unit  = dev->block_pages;
   }
}

/**********************************************************
Description : Drop the remap table.
Input       : None
Output      : None
Assumptions : was sub_FFF00A22 (0xFFF00A22).
***********************************************************/
void snand_clearBmt(void)
{
   snand_dev_t *dev = SNAND_DEV;

   dev->bmt_count = 0;
   dev->bmt       = 0;
   dev->bmt_unit  = 0;
}

/**********************************************************
Description : Translate a page through the remap table.
Input       : page, phys (out)
Output      : 0, or SNAND_ERR_REMAP when the block is past the table
Assumptions : was sub_FFF00A34 (0xFFF00A34).
***********************************************************/
kal_uint32 snand_mapPage(kal_uint32 page, kal_uint32 *phys)
{
   snand_dev_t *dev   = SNAND_DEV;
   kal_uint32   count = dev->bmt_count;
   kal_uint32   unit;
   kal_uint32   blk;
   kal_uint32   off;

   if (0 == count)
   {
      *phys = page;
      return 0;
   }
   unit = dev->bmt_unit;
   blk  = BROM_UDIV(unit, page);
   off  = (unit - 1) & page;
   if (count <= blk)
   {
      return SNAND_ERR_REMAP;
   }
   *phys = dev->bmt[blk] * unit + off;
   return 0;
}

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
   snand_dev_t *dev = (snand_dev_t *)SNAND_DEV_ADDR;
   kal_uint32   on  = 1;

   brom_bdevSetCtx(dev);
   snand_devInit(dev);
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
   kal_uint32   st    = 0;
   kal_uint32   ret;
   snand_dev_t *dev   = SNAND_DEV;
   kal_uint8   *hdr   = (kal_uint8 *)blk + BROM_BDEV_HDR_OFS;
   kal_uint32  *brlyt = (kal_uint32 *)((kal_uint8 *)blk + BROM_BDEV_BRLYT_OFS);
   kal_uint32  *bbt   = (kal_uint32 *)((kal_uint8 *)blk + BROM_BDEV_BBT_OFS);
   kal_uint8   *ext   = (kal_uint8 *)blk + BROM_BDEV_EXT_OFS;
   kal_uint32   page;
   kal_uint8    type;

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

   st = snand_read(page + 1, (kal_uint8 *)brlyt, BROM_BDEV_BRLYT_LEN, 5, 0, 0);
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
   if ((brlyt[BROM_BRLYT_END_WORD] > page + 2) && (10 == type))
   {
      st = snand_read(page + 2, (kal_uint8 *)bbt, BROM_BDEV_SECTOR, 5, 0, 0);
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
   if (brlyt[BROM_BRLYT_END_WORD] > page + 3)
   {
      st = snand_read(page + 3, ext, BROM_BDEV_SECTOR, 5, 0, 0);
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

   last = BROM_UDIV(bp, end);
   if (0 != rest)
   {
      last++;
   }
   b = BROM_UDIV(bp, page);
   while (++b < last)
   {
      if (1 != snand_isBadBlock(b))
      {
         goto found;
      }
   }
   status = SNAND_ERR_NO_BLOCK;
found:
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
   kal_uint8        buf[56];
   const kal_uint8 *hdr;
   kal_uint32       next = 0;
   kal_uint32       left = 0;
   kal_uint32       page = rec->part->start;
   kal_uint32       end  = rec->part->end;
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
   if (st < SNAND_OK_LIMIT)
   {
      ret = brom_imgFindFirst(buf, 0, &hdr);
      if (ret < 0xFF)
      {
         ret = brom_imgCheckLayout(hdr);
         if (ret < 0xFF)
         {
            rec->load_addr = BROM_IMG_U32(hdr, 28);
            rec->load_len  = BROM_IMG_U32(hdr, 32);
         }
      }
   }
   else
   {
      ret = SNAND_ERR_IMG_READ;
   }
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
   kal_uint32  done;

   while (0 != len)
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
      done = len;
      len  = left;
      dst += done - left;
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

/**********************************************************
Description : bl_delayUs wrapper.  Not referenced.
Input       : us
Output      : None
Assumptions : was sub_FFF00ED4 (0xFFF00ED4).  Not in IDA's function list.
***********************************************************/
void snand_delayUs(kal_uint32 us)
{
   bl_delayUs(us);
}

/**********************************************************
Description : bl_delayMs wrapper.  Not referenced.
Input       : ms
Output      : None
Assumptions : was sub_FFF00EDC (0xFFF00EDC).
***********************************************************/
void snand_delayMs(kal_uint32 ms)
{
   bl_delayMs(ms);
}

/**********************************************************
Description : Byte swap.
Input       : v
Output      : v with its bytes reversed
Assumptions : was sub_FFF00EE4 (0xFFF00EE4).
***********************************************************/
kal_uint32 snand_swap32(kal_uint32 v)
{
   kal_uint32 r = 0;

   r |= v >> 24;
   r |= (v >> 8) & 0xFF00;
   r |= (v << 8) & 0xFF0000;
   r |= v << 24;
   return r;
}

/**********************************************************
Description : Command word for the GPRAM: command byte, then the three
              low bytes of addr, most significant first.
Input       : cmd, addr
Output      : the word
Assumptions : was sub_FFF00F02 (0xFFF00F02).
***********************************************************/
kal_uint32 snand_cmdAddr(kal_uint32 cmd, kal_uint32 addr)
{
   return ((snand_swap32(addr) >> 8) << 8) | (kal_uint8)cmd;
}

/**********************************************************
Description : Controller transfer mode (1: single line).
Input       : mode
Output      : None
Assumptions : was sub_FFF00F18 (0xFFF00F18).
***********************************************************/
void snandc_setMode(kal_uint32 mode)
{
   kal_uint32 v = DRV_Reg32(SNANDC_MAC_CTL);

   if (1 == mode)
   {
      v = (v & ~0x10) | 0x8;
   }
   else
   {
      v |= 0x18;
   }
   DRV_WriteReg32(SNANDC_MAC_CTL, v);
}

/**********************************************************
Description : Start the transfer and wait for its end (no timeout).
Input       : None
Output      : None
Assumptions : was sub_FFF00F32 (0xFFF00F32).
***********************************************************/
void snandc_run(void)
{
   DRV_SetBits32(SNANDC_MAC_CTL, 0xC);
   while (0 == (DRV_Reg32(SNANDC_MAC_CTL) & 0x2))
   {
   }
   while (0 != (DRV_Reg32(SNANDC_MAC_CTL) & 0x1))
   {
   }
}

/**********************************************************
Description : Leave the transfer mode.
Input       : None
Output      : None
Assumptions : was sub_FFF00F4A (0xFFF00F4A).
***********************************************************/
void snandc_stop(void)
{
   DRV_ClearBits32(SNANDC_MAC_CTL, 0x1C);
}

/**********************************************************
Description : Send a command of up to 4 bytes, nothing received.
Input       : word (command byte in the low byte), len
Output      : None
Assumptions : was sub_FFF00F56 (0xFFF00F56).
***********************************************************/
void snand_cmdWord(kal_uint32 word, kal_uint32 len)
{
   DRV_WriteReg32(SNANDC_GPRAM, word);
   DRV_WriteReg32(SNANDC_MAC_OUTL, len);
   DRV_WriteReg32(SNANDC_MAC_INL, 0);
   snandc_setMode(1);
   snandc_run();
   snandc_stop();
}

/**********************************************************
Description : General transfer: copy out_len bytes into the GPRAM, run,
              copy in_len reply bytes out of it.
Input       : mode, out, in, out_len, in_len
Output      : None
Assumptions : was sub_FFF00F74 (0xFFF00F74).
***********************************************************/
void snand_cmd(kal_uint32 mode, const kal_uint8 *out, kal_uint8 *in, kal_uint32 out_len, kal_uint32 in_len)
{
   volatile kal_uint32 *g = (volatile kal_uint32 *)SNANDC_GPRAM;
   volatile kal_uint8  *r;
   kal_uint32           i = 0;
   kal_uint32           k;
   kal_uint32           w;

   while (i < out_len)
   {
      k = 0;
      w = 0;
      while ((i < out_len) && (k < 4))
      {
         ((kal_uint8 *)&w)[k] = out[i];
         i++;
         k++;
      }
      *g = w;
      g++;
   }
   DRV_WriteReg32(SNANDC_MAC_OUTL, out_len);
   DRV_WriteReg32(SNANDC_MAC_INL, in_len);
   snandc_setMode(mode);
   snandc_run();
   snandc_stop();
   r = (volatile kal_uint8 *)(SNANDC_GPRAM + out_len);
   for (i = 0; i < in_len; i++)
   {
      *in++ = *r++;
   }
}

/**********************************************************
Description : Read sectors of one page: load the page into the cache
              (remapped), wait for ready (6 ms), then read the data in
              128-byte pieces from column col and, if spare is given, the
              first fdm_size spare bytes of each sector.
Input       : page, col, nsect, buf, spare (may be 0)
Output      : 0, SNAND_ERR_ECC (uncorrectable) or the remap error
Assumptions : was sub_FFF00FDC (0xFFF00FDC).
***********************************************************/
kal_uint32 snand_readSectors(kal_uint32 page, kal_uint32 col, kal_uint32 nsect, kal_uint8 *buf, kal_uint8 *spare)
{
   snand_dev_t *dev  = SNAND_DEV;
   kal_uint32   phys = 0;
   kal_uint32   pos  = col;
   kal_uint32   status;
   kal_uint32   sta;
   kal_uint32   dur;
   kal_uint32   start;
   kal_uint32   t;
   kal_uint32   n;
   kal_uint32   chunk;
   kal_uint32   j;
   kal_uint32   from;
   volatile kal_uint8 *src;
   kal_uint8   *dst;

   status = snand_mapPage(page, &phys);
   if (status >= SNAND_OK_LIMIT)
   {
      return status;
   }
   DRV_WriteReg32(SNANDC_GPRAM, snand_cmdAddr(SNAND_CMD_PAGE_READ, phys));
   DRV_WriteReg32(SNANDC_MAC_OUTL, 4);
   DRV_WriteReg32(SNANDC_MAC_INL, 0);
   snandc_setMode(1);
   snandc_run();
   snandc_stop();

   sta = (SNAND_FEAT_STATUS << 8) | SNAND_CMD_GET_FEATURE;
   DRV_WriteReg32(SNANDC_GPRAM, sta);
   DRV_WriteReg32(SNANDC_MAC_OUTL, 2);
   DRV_WriteReg32(SNANDC_MAC_INL, 1);
   dur   = bl_usToTicks(SNAND_RDY_US);
   start = bl_getTick();
   for (t = 0; 1 != t; t = bl_isTimeout(start, dur))
   {
      snandc_setMode(1);
      snandc_run();
      snandc_stop();
      sta = SNAND_GPRAM8(2);
      if (0 == (sta & SNAND_STA_BUSY))
      {
         break;
      }
   }
   if (2 == ((sta << 26) >> 30))
   {
      status = SNAND_ERR_ECC;
   }

   n = dev->page_size - pos;
   if ((nsect << 9) < n)
   {
      n = nsect << 9;
   }
   dst = buf;
   while (0 != n)
   {
      DRV_WriteReg32(SNANDC_GPRAM, snand_cmdAddr(SNAND_CMD_READ_CACHE, pos << 8));
      DRV_WriteReg32(SNANDC_MAC_OUTL, 4);
      src = (volatile kal_uint8 *)(SNANDC_GPRAM + 4);
      if (n < SNAND_CHUNK)
      {
         chunk = n;
         n     = 0;
      }
      else
      {
         chunk = SNAND_CHUNK;
         n    -= SNAND_CHUNK;
      }
      DRV_WriteReg32(SNANDC_MAC_INL, chunk);
      snandc_setMode(1);
      snandc_run();
      snandc_stop();
      for (j = 0; j < chunk; j++)
      {
         *dst++ = *src++;
      }
      pos += chunk;
   }

   if (0 != spare)
   {
      from = (col >> 9) * dev->spare_size + dev->page_size;
      n    = dev->spare_size * dev->sectors + dev->page_size - from;
      DRV_WriteReg32(SNANDC_GPRAM, snand_cmdAddr(SNAND_CMD_READ_CACHE, from << 8));
      DRV_WriteReg32(SNANDC_MAC_OUTL, 4);
      DRV_WriteReg32(SNANDC_MAC_INL, n);
      snandc_setMode(1);
      snandc_run();
      snandc_stop();
      for (t = 0; t < nsect; t++)
      {
         for (j = 0; j < dev->fdm_size; j++)
         {
            spare[dev->fdm_size * t + j] = SNAND_GPRAM8(4 + dev->spare_size * t + j);
         }
      }
   }
   return status;
}

/**********************************************************
Description : snand_readSectors with the sector count of the context.
Input       : page, col, buf, spare
Output      : as snand_readSectors
Assumptions : was sub_FFF0115A (0xFFF0115A).
***********************************************************/
kal_uint32 snand_readCur(kal_uint32 page, kal_uint32 col, kal_uint8 *buf, kal_uint8 *spare)
{
   snand_dev_t *dev = SNAND_DEV;

   return snand_readSectors(page, col, dev->nsect, buf, spare);
}

/**********************************************************
Description : Read nsect sectors of a page from raw position pos (data and
              spare interleaved; turned into a data column).
Input       : page, pos, nsect, buf, spare, three arguments not used
Output      : as snand_readSectors
Assumptions : was sub_FFF01178 (0xFFF01178).
***********************************************************/
kal_uint32 snand_readPage(kal_uint32 page, kal_uint32 pos, kal_uint32 nsect, kal_uint8 *buf,
                          kal_uint8 *spare, kal_uint32 unused1, kal_uint32 unused2, kal_uint32 unused3)
{
   snand_dev_t *dev = SNAND_DEV;

   (void)unused1;
   (void)unused2;
   (void)unused3;
   dev->nsect = nsect;
   return snand_readCur(page, BROM_UDIV(dev->spare_size + 512, pos) << 9, buf, spare);
}

/**********************************************************
Description : Set the page geometry and the spare layout.
Input       : geom, spare
Output      : None
Assumptions : was sub_FFF011A8 (0xFFF011A8).  Unknown spare sizes keep the
              previous layout.
***********************************************************/
void snand_setGeometry(const snand_geom_t *geom, const snand_spare_t *spare)
{
   snand_dev_t *dev  = SNAND_DEV;
   kal_uint32   size = geom->page_size;

   dev->page_size = (kal_uint16)size;
   dev->sectors   = (kal_uint8)(size >> 9);
   switch (spare->spare)
   {
      case 16:
         dev->fdm_size   = 8;
         dev->spare_size = 16;
         break;
      case 26:
      case 27:
         dev->fdm_size   = 8;
         dev->spare_size = 26;
         break;
      case 28:
         dev->fdm_size   = 8;
         dev->spare_size = 28;
         break;
      default:
         break;
   }
   dev->addr_cycle  = (kal_uint8)geom->addr_cycle;
   dev->block_pages = spare->block_pages;
   dev->sector_bits = (dev->fdm_size + 512) << 3;
}

/**********************************************************
Description : Number of set bits among the low `bits` bits.
Input       : v, bits
Output      : count
Assumptions : was sub_FFF01202 (0xFFF01202).
***********************************************************/
kal_uint32 snand_countOnes(kal_uint32 v, kal_uint32 bits)
{
   kal_uint32 i = 0;
   kal_uint32 n = 0;

   while (i < bits)
   {
      if (0 != ((v >> i) & 1))
      {
         n++;
      }
      i++;
   }
   return n;
}

/**********************************************************
Description : Bad-block check: the first spare byte of pages 0 and 1 (and,
              on pages of 2 KB or more, of the third- and last-but-one
              page) must have at least 7 bits set.  Pages that cannot be
              read are not counted.
Input       : block
Output      : 1 bad, 0 good
Assumptions : was sub_FFF0121E (0xFFF0121E).
***********************************************************/
kal_uint32 snand_isBadBlock(kal_uint32 block)
{
   snand_dev_t *dev    = SNAND_DEV;
   kal_uint8   *spare  = dev->spare;
   kal_uint8   *marker = dev->spare;
   kal_uint32   n      = 1;
   kal_uint8   *buf    = dev->page;
   kal_uint32   p;
   kal_uint32   i;

   for (p = 0; p < 2; p++)
   {
      for (i = 0; i < n; i++)
      {
         if (snand_readPage(dev->block_pages * block + p, (dev->spare_size + 512) * i, 1, buf, spare,
                            0, 1, 1) >= SNAND_ERR_BAD_LIMIT)
         {
            break;
         }
         if (snand_countOnes(*marker, 8) < SNAND_SPARE_BAD_BITS)
         {
            return 1;
         }
      }
   }
   if (dev->page_size >= 2048)
   {
      for (p = dev->block_pages - 3; p < dev->block_pages; p += 2)
      {
         for (i = 0; i < n; i++)
         {
            if (snand_readPage(dev->block_pages * block + p, (dev->spare_size + 512) * i, 1, buf, spare,
                               0, 1, 1) >= SNAND_ERR_BAD_LIMIT)
            {
               break;
            }
            if (snand_countOnes(*marker, 8) < SNAND_SPARE_BAD_BITS)
            {
               return 1;
            }
         }
      }
   }
   return 0;
}

/**********************************************************
Description : Read len bytes from page on (whole pages, then whole sectors,
              then a partial sector through the context buffer).  Stops
              at a bad block (0x30) or, with SNAND_RD_STOP_AT_BLOCK, at the
              end of a block (2).
Input       : page, buf (word aligned), len, flags, next_page / left (out,
              may be 0)
Output      : status (< 0x30 ok)
Assumptions : was sub_FFF0130C (0xFFF0130C).
***********************************************************/
kal_uint32 snand_read(kal_uint32 page, kal_uint8 *buf, kal_uint32 len, kal_uint32 flags,
                      kal_uint32 *next_page, kal_uint32 *left)
{
   kal_uint32     status = 0;
   snand_dev_t   *dev    = SNAND_DEV;
   kal_uint32     psz;
   kal_uint32     ppb;
   kal_uint8     *p;
   kal_uint32     rest;
   kal_uint32     col;
   kal_uint32     cnt;
   kal_uint32     full;
   kal_uint32     sects;
   kal_uint32     tail;
   brom_divres_t  d;

   if ((0 == buf) || (0 == len))
   {
      return SNAND_ERR_ARG;
   }
   if (0 != ((kal_uint32)buf << 30))
   {
      return SNAND_ERR_ALIGN;
   }
   psz  = dev->page_size;
   ppb  = dev->block_pages;
   p    = buf;
   rest = len;
   col  = 0;
   cnt  = 0;
   if (psz > 512)
   {
      d     = __rt_udiv(psz, len);
      full  = BROM_DIV_QUOT(d);
      sects = BROM_DIV_REM(d) >> 9;
      tail  = BROM_DIV_REM(d) & 0x1FF;
   }
   else
   {
      d     = __rt_udiv(psz, len);
      full  = BROM_DIV_QUOT(d);
      sects = 0;
      tail  = BROM_DIV_REM(d);
   }
   if ((0 == (flags & SNAND_RD_NO_BAD_CHECK)) && (1 == snand_isBadBlock(BROM_UDIV(ppb, page))))
   {
      status = SNAND_ERR_BAD_BLOCK;
      goto out;
   }
   while (cnt < full)
   {
      status = snand_readPage(page, 0, dev->sectors, p, dev->spare, 0, 1, 1);
      if (status >= SNAND_OK_LIMIT)
      {
         goto out;
      }
      p += psz;
      cnt++;
      page++;
      rest -= psz;
      if ((0 != rest) && (0 == ((ppb - 1) & page)))
      {
         if (0 != (flags & SNAND_RD_STOP_AT_BLOCK))
         {
            status = SNAND_STOP_AT_BLOCK;
            goto out;
         }
         if (1 == snand_isBadBlock(BROM_UDIV(ppb, page)))
         {
            status = SNAND_ERR_BAD_BLOCK;
            goto out;
         }
      }
   }
   if (sects > 0)
   {
      status = snand_readPage(page, 0, sects, p, dev->spare, 0, 1, 1);
      if (status >= SNAND_OK_LIMIT)
      {
         goto out;
      }
      p    += sects << 9;
      col   = (sects << 9) + dev->spare_size * sects;
      rest -= sects << 9;
   }
   if (tail > 0)
   {
      status = snand_readPage(page, col, 1, dev->page, dev->spare, 0, 1, 1);
      if (status >= SNAND_OK_LIMIT)
      {
         goto out;
      }
      __rt_memcpy(p, dev->page, tail);
      rest -= tail;
   }
   if ((sects > 0) || (tail > 0))
   {
      page++;
   }
out:
   if (0 != next_page)
   {
      *next_page = page;
   }
   if (0 != left)
   {
      *left = rest;
   }
   return status;
}

/**********************************************************
Description : Take a device record (the next stage's entry) and set the
              geometry from it.
Input       : info (64 bytes)
Output      : None
Assumptions : was sub_FFF014AE (0xFFF014AE).
***********************************************************/
void snand_setInfo(const snand_info_t *info)
{
   snand_dev_t   *dev = SNAND_DEV;
   kal_uint32     sect;
   snand_spare_t  spare;

   __rt_memcpy_w(&dev->info, info, SNAND_INFO_LEN);
   sect = 1;
   if (0 != (dev->info.geom.page_size >> 9))
   {
      sect = dev->info.geom.page_size >> 9;
   }
   spare.spare       = (kal_uint16)BROM_UDIV(sect, dev->info.spare_size);
   spare.block_pages = dev->info.block_pages;
   snand_setGeometry(&dev->info.geom, &spare);
}

/**********************************************************
Description : READ ID: three bytes (dummy, maker, device).
Input       : id (out, 3 bytes)
Output      : None
Assumptions : was sub_FFF014F4 (0xFFF014F4).
***********************************************************/
void snand_readId(kal_uint8 *id)
{
   kal_uint8 cmd = SNAND_CMD_READ_ID;

   snand_cmd(1, &cmd, id, 1, 3);
}

/**********************************************************
Description : Reset.  Bit 0: controller (wait for its FIFO, reset, clear
              bit 28 of 0xA0240538); bit 1: flash (RESET command, 30 us,
              then poll the status byte for up to 10 ms).
Input       : what
Output      : None
Assumptions : was sub_FFF0150E (0xFFF0150E).  The controller busy wait
              tests 16-bit reads against 0x1F0F0000 and never loops; the
              flash poll re-runs the command in the GPRAM.
***********************************************************/
void snand_reset(kal_uint32 what)
{
   kal_uint8  sta = SNAND_CMD_RESET;
   kal_uint32 dur;
   kal_uint32 start;
   kal_uint32 t;
   kal_uint32 v;

   if (0 != (what & 1))
   {
      dur   = bl_usToTicks(SNAND_CTRL_US);
      start = bl_getTick();
      for (t = 0; 1 != t; t = bl_isTimeout(start, dur))
      {
         if (0 == (DRV_Reg16(SNANDC_FIFO_STA) << 20))
         {
            break;
         }
      }
      DRV_WriteReg16(SNANDC_RESET, 3);
      dur   = bl_usToTicks(SNAND_CTRL_US);
      start = bl_getTick();
      while (0 != (DRV_Reg16(SNANDC_BUSY) & SNAND_SFC_BUSY_MASK))
      {
         bl_isTimeout(start, dur);
      }
      v = DRV_Reg32(SNANDC_MISC) | SNAND_SFC_MISC_CLR;
      DRV_WriteReg32(SNANDC_MISC, v);
      DRV_WriteReg32(SNANDC_MISC, v & ~SNAND_SFC_MISC_CLR);
   }
   if (0 != (what & 2))
   {
      snand_cmd(1, &sta, 0, 1, 0);
      bl_delayUs(30);
      dur   = bl_usToTicks(SNAND_RESET_US);
      start = bl_getTick();
      for (t = 0; 1 != t; t = bl_isTimeout(start, dur))
      {
         snandc_setMode(1);
         snandc_run();
         snandc_stop();
         sta = SNAND_GPRAM8(2);
         if (0 == (sta & SNAND_STA_BUSY))
         {
            break;
         }
      }
   }
}

/**********************************************************
Description : Wait for the flash after an operation (snand_reset(2)).
Input       : unused
Output      : None
Assumptions : was sub_FFF015D0 (0xFFF015D0).
***********************************************************/
void snand_waitReady(kal_uint32 unused)
{
   snand_reset(2);

   (void)unused;
}

/**********************************************************
Description : Switch the on-chip ECC (feature 0xB0 bit 4) if needed.
Input       : on (1) / off
Output      : None
Assumptions : was sub_FFF015D4 (0xFFF015D4).
***********************************************************/
void snand_setEcc(kal_uint32 on)
{
   kal_uint32 cfg;
   kal_uint32 v;

   DRV_WriteReg32(SNANDC_GPRAM, (SNAND_FEAT_CONFIG << 8) | SNAND_CMD_GET_FEATURE);
   DRV_WriteReg32(SNANDC_MAC_OUTL, 2);
   DRV_WriteReg32(SNANDC_MAC_INL, 1);
   snandc_setMode(1);
   snandc_run();
   snandc_stop();
   cfg = SNAND_GPRAM8(2);
   if (1 == on)
   {
      v = cfg | SNAND_CFG_ECC_EN;
   }
   else
   {
      v = cfg & ~SNAND_CFG_ECC_EN;
   }
   if (cfg != v)
   {
      snand_cmdWord(SNAND_CMD_WRITE_ENABLE, 1);
      snand_cmdWord((v << 16) | (SNAND_FEAT_CONFIG << 8) | SNAND_CMD_SET_FEATURE, 3);
   }
}

/**********************************************************
Description : Power on: controller reset, pins, 10 ms, ECC on, flash reset.
Input       : a, b (not used)
Output      : None
Assumptions : was sub_FFF01624 (0xFFF01624).
***********************************************************/
void snand_powerOn(kal_uint32 a, kal_uint32 b)
{
   kal_uint32 dur;

   (void)a;
   (void)b;
   snand_reset(1);
   snand_hook();
   snand_clearBmt();
   snand_hookOn(1);
   snand_pinmux(1);
   dur = bl_usToTicks(SNAND_POWER_US);
   while (0 == bl_isTimeout(0, dur))
   {
   }
   snand_setEcc(1);
   snand_reset(2);
}

/**********************************************************
Description : Power off: pins back, controller reset.
Input       : None
Output      : None
Assumptions : was sub_FFF01662 (0xFFF01662).
***********************************************************/
void snand_powerOff(void)
{
   snand_pinmux(0);
   snand_hookOn(0);
   snand_reset(1);
   snand_hook();
}

/**********************************************************
Description : Is a SPI-NAND there?  READ ID gives a dummy byte (0x00 or
              0xFF) and then an ID that differs from it.
Input       : None
Output      : 1 found, 0 not
Assumptions : was sub_FFF0167C (0xFFF0167C).
***********************************************************/
kal_uint32 snand_detect(void)
{
   kal_uint8  id[4];
   kal_uint32 ret = 0;
   kal_uint32 i;

   snand_readId(id);
   if ((0 == id[0]) || (0xFF == id[0]))
   {
      for (i = 1; i < 3; i++)
      {
         if (id[i] != id[0])
         {
            ret = 1;
         }
      }
   }
   return ret;
}
