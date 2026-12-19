/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_rom_tables_bdev.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Boot-device descriptor table, device list, and operations-table maps.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_shared_flash_drv.h"
#include "br_bootdev.h"
#include "br_sd_flash_spi_nand.h"
#include "br_sd_flash_msdc_export_v1.h"
#include "sfnor.h"

/*****************************************************************************
 * Global constant variable
 *****************************************************************************/

const brom_bdev_desc_t BROM_BDEV_TABLE[] =
{
   { 1, sfnor_init, sfnor_deinit, sfnor_map, sfnor_readHeader, sfnor_findImage,
     sfnor_load, 0 },
   { 8, snand_init, snand_deinit, 0, snand_readHeader, snand_findImage,
     snand_load, 0 },
   { 9, msdc_init, msdc_deinit, 0, msdc_readHeader, msdc_findImage,
     msdc_load, 3 },
   { 10, 0, 0, 0, 0, 0, 0, 0 }
};

const brom_bdev_sel_t BROM_BDEV_LIST[] =
{
   { 1,  0, 0x03FF },
   { 8,  0, 0x03FF },
   { 9,  0, 0x03FF },
   { 10, 0, 0xFFFF }
};

const kal_uint32 BROM_BDEV_OPS_PAIRS[] =
{
   8, (kal_uint32)&g_snand_ops,
   9, (kal_uint32)&g_msdc_ops,
   10, 0
};

const kal_uint32 BROM_BDEV_OPS_LIST[] =
{
   (kal_uint32)&g_snand_ops,
   (kal_uint32)&g_msdc_ops,
   0
};
