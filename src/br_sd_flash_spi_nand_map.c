/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_spi_nand_map.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   SPI-NAND BMT remap table helpers (split from br_sd_flash_spi_nand_bmt.c
 *   at the ROM literal pool boundary 0xFFF009FA..0xFFF00A03).
 *
 * Source:
 * -------
 *   ROM 0xFFF00A04 .. 0xFFF00AA7
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_shared_flash_drv.h"
#include "br_sd_flash_spi_nand.h"

#define SNAND_DEV                (*(snand_dev_t **)g_brom_bdev_slot)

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

/* Unreferenced in ROM (0xFFF00A76..0xFFF00AA1).  [dump] */
kal_uint32 snand_eccBits(kal_uint32 idx)
{
   switch (idx)
   {
      case 0: return 4;
      case 1: return 6;
      case 2: return 8;
      case 3: return 10;
      case 4: return 12;
      default: return 0;
   }
}
