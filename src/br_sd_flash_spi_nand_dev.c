/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_spi_nand_dev.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   SPI-NAND device context initialisation (split from br_sd_flash_spi_nand.c
 *   at the ROM's object alignment boundary 0xFFF00AB6..0xFFF00AB7).
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_sd_flash_spi_nand.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Clear the remap fields of a device context.
Input       : dev
Output      : None
***********************************************************/
void snand_devInit(snand_dev_t *dev)
{
   dev->bmt_unit  = 0;
   dev->bmt_count = 0;
   dev->bmt       = 0;
   dev->unk_00c   = 0;
   dev->unk_00d   = 0;
}
