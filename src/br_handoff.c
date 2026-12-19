/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_handoff.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Hand-over tables for the next stage and the device context.
 *
 *============================================================================
 ****************************************************************************/
#include "bl_time_stamp_util.h"
#include "bl_UART_SW.h"
#include "usbdl_usb.h"
#include "br_io.h"
#include "br_log.h"
#include "br_hwcfg.h"
#include "br_mpu.h"
#include "br_range.h"
#include "br_bootimg.h"
#include "br_retry.h"
#include "br_boot.h"
#include "br_shared_flash_drv.h"
#include "br_cmd.h"
#include "br_clib.h"
#include "br_secflow.h"
#include "br_bl_param.h"
#include "br_bootdev.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Store the active boot device context in the hand-over block
              (slot 5 of its tables, g_brom_bdev_slot).
Input       : ctx
Output      : None
Assumptions : The SPI-NAND driver passes
              its device context.
***********************************************************/
void brom_bdevSetCtx(void *ctx)
{
   g_brom_bl_param.tables[5] = (kal_uint32)ctx;
}

/*****************************************************************************
 * Global variables
 *****************************************************************************/

/* Hand-over slot of the active boot device context (set by
 * brom_bdevSetCtx).  Its address is kept in this constant,
 * which the device drivers use. */
void **const g_brom_bdev_slot = (void **)&g_brom_bl_param.tables[5];

/*****************************************************************************
 * Forward declarations
 *****************************************************************************/

extern const kal_uint32 BROM_SECSVC_TABLE[];
extern const kal_uint32 BROM_BDEV_OPS_PAIRS[];
extern const kal_uint32 BROM_BDEV_OPS_LIST[];

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Put the addresses of three constant tables into the hand-over
              block, and the index of the boot device's entry.
Input       : None
Output      : None
Assumptions : The block gets BROM_SECSVC_TABLE,
              BROM_EPP_ARG_TABLE and BROM_BDEV_OPS_PAIRS (pairs, ended by
              a first word of 10).  For the pair whose first word is the
              first byte of g_brom_bdev_state, the block gets the index of its
              second word in the list (0-terminated).
              The pairs map a boot device type to its operations table:
              8 (SPI-NAND) -> g_snand_ops (src/br_sd_flash_spi_nand.c), 9 -> g_msdc_ops
              (SD, src/br_sd_flash_msdc.c); BROM_BDEV_OPS_LIST lists the two tables.
***********************************************************/
void brom_handoffTables(void)
{
   kal_uint32 i;
   kal_uint32 j;

   g_brom_bl_param.tables[7]  = (kal_uint32)BROM_SECSVC_TABLE;
   g_brom_bl_param.tables[8]  = (kal_uint32)BROM_EPP_ARG_TABLE;
   g_brom_bl_param.tables[12] = (kal_uint32)BROM_BDEV_OPS_PAIRS;

   for (i = 0; 10 != BROM_BDEV_OPS_PAIRS[2 * i]; i++)
   {
      if (BROM_BDEV_OPS_PAIRS[2 * i] == g_brom_bdev_state.keep.dev->type)
      {
         for (j = 0; 0 != BROM_BDEV_OPS_LIST[j]; j++)
         {
            if (BROM_BDEV_OPS_PAIRS[2 * i + 1] == BROM_BDEV_OPS_LIST[j])
            {
               g_brom_bl_param.tables[11] = j;
            }
         }
      }
   }
}
