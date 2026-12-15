/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_spi_nand_bmt.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   SPI-NAND boot device: ID vote, probe and the bad-block mapping table.
 *
 * Source:
 * -------
 *   ROM 0xFFF006D4 .. 0xFFF00AA7, one object of the ROM (its literal pool, ARM/Thumb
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

#define SNAND_INFO_MISMATCH      (23)

#define SNAND_DEV                (*(snand_dev_t **)g_brom_bdev_slot)

/* Local Function */
static const kal_char g_snand_nfi_tag[8]   = "NFIINFO";       /* 0xFFF0B420 */

static const kal_char g_snand_boot_tag[12] = "BOOTLOADER!";   /* 0xFFF0B428 */

static const snand_geom_t g_snand_geom[2]  =                  /* 0xFFF0B434 */
{
   {0, 2048, 3},
   {0,  512, 3}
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
   kal_uint32         *info;
   kal_uint8          *b;           /* FAKE MATCH: the ROM keeps a stack copy of buf */
   const snand_geom_t *g;
   snand_dev_t        *dev;
   kal_uint32          s;
   volatile kal_uint32 *p;
   volatile kal_uint32 *q;
   const kal_uint8    *rec;
   kal_uint32          i;
   kal_uint32          j;
   kal_uint32          k;
   kal_uint32          total;
   kal_uint32          size;
   kal_int32           result;
   kal_uint32          want;
   snand_spare_t       spare;

   b    = buf;
   g    = &g_snand_geom[geom];
   dev  = SNAND_DEV;
   info = (kal_uint32 *)&dev->info;
   p = (volatile kal_uint32 *)&dev->info;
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
      k = 0;
      while (k < SNAND_INFO_COPIES)
      {
         dev->sums[k] = 0;
         rec = b + (k << 7);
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
         want = g->page_size;
         if (size != want)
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
         want = g->addr_cycle;
         if (size != want)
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
         k++;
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
            s = dev->sums[i];
            for (j = i + 1; j < SNAND_INFO_COPIES; j++)
            {
               if (dev->sums[j] == s)
               {
                  p = (kal_uint32 *)(b + (i << 7));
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
      else if (total <= SNAND_INFO_MISMATCH)
      {
         for (i = 0; i < SNAND_INFO_COPIES; i++)
         {
            if (0 == dev->errs[i])
            {
               s = dev->sums[i];
               for (j = i + 1; j < SNAND_INFO_COPIES; j++)
               {
                  if ((0 == dev->errs[j]) && (dev->sums[j] == s))
                  {
                     p = (kal_uint32 *)(b + (i << 7));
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
      else
      {
         result = -4;
      }
   }

done:
   if (result >= 0)
   {
      i = dev->info.geom.page_size >> 9;
      spare.spare       = (kal_uint16)(dev->info.spare_size / ((0 != i) ? i : 1));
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
   kal_uint32     geom;
   kal_uint32     page   = 0;
   snand_spare_t  spare;
   kal_uint32     status = 0;
   kal_int32      last   = 0;
   volatile kal_uint16 blk;             /* FAKE MATCH: volatile only keeps blk on the stack as in the ROM */
   kal_uint32     max;
   snand_dev_t   *dev    = SNAND_DEV;
   kal_int32      r;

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
         if (-4 != r)
         {
            if (-3 != r)
            {
               if ((-2 == r) || (-1 == r))
               {
                  status = SNAND_PROBE_VOTE;
               }
            }
            else
            {
               status = SNAND_PROBE_READ;
            }
         }
         else
         {
            status = SNAND_PROBE_DIFFER;
         }
      }
   }
   else
   {
      geom = idx;
      blk  = 0;
      if (0 == dev->info.blocks)
      {
         max = 1024;
      }
      else
      {
         max = dev->info.blocks >> 2;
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
      if ((0 < blk) &&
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

   if ((0 < count) && (0 != table))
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

   memset(&dev->bmt_count, 0, 8);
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
   /* FAKE MATCH: the copy of phys and the division through off only reproduce the ROM's
    * register use; the real source is unknown. */
   snand_dev_t *dev;
   kal_uint32  *out;
   kal_uint32   unit;
   kal_uint32   blk;
   kal_uint32   off;

   out = phys;
   dev = SNAND_DEV;
   if (0 == dev->bmt_count)
   {
      *out = page;
      return 0;
   }
   off  = unit = dev->bmt_unit;
   blk  = BROM_UDIV(off, page);
   off  = (unit - 1) & page;
   if (dev->bmt_count <= blk)
   {
      return SNAND_ERR_REMAP;
   }
   *out = dev->bmt[blk] * unit + off;
   return 0;
}
