/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_spi_nand_map.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   SPI-NAND BMT remap table helpers (used by br_sd_flash_spi_nand_bmt.c).
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_shared_flash_drv.h"
#include "br_sd_flash_spi_nand.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define SNAND_DEV                (*(snand_dev_t **)g_brom_bdev_slot)

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Install the remap table (block -> physical block).
Input       : count, table
Output      : None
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
***********************************************************/
kal_uint32 snand_mapPage(kal_uint32 page, kal_uint32 *phys)
{
   snand_dev_t *dev = SNAND_DEV;
   kal_uint32   blk;
   kal_uint32   off;

   if (0 == dev->bmt_count)
   {
      *phys = page;
      return 0;
   }
   blk = page / dev->bmt_unit;
   off = page & (dev->bmt_unit - 1);
   if (blk >= dev->bmt_count)
   {
      return SNAND_ERR_REMAP;
   }
   *phys = dev->bmt[blk] * dev->bmt_unit + off;
   return 0;
}

/**********************************************************
Description : Map an ECC strength index (0..4) to bit count (4..12, else 0).
Input       : idx -- ECC strength index
Output      : ECC bit count, or 0
***********************************************************/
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
