/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_spi_nand_dev.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   SPI-NAND device context initialisation (split from br_sd_flash_spi_nand.c
 *   at the ROM's object alignment boundary 0xFFF00AB6..0xFFF00AB7).
 *
 * Source:
 * -------
 *   ROM 0xFFF00AA8 .. 0xFFF00AB5
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_sd_flash_spi_nand.h"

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
