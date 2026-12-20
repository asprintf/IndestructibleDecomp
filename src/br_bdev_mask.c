/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_bdev_mask.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Boot-device mask and list.
 *
 *============================================================================
 ****************************************************************************/
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_mpu.h"
#include "br_hwcfg.h"
#include "br_range.h"
#include "br_imgrange.h"
#include "br_secflow.h"
#include "br_dacmd.h"
#include "br_clib.h"
#include "br_bl_param.h"
#include "br_bootdev.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Device mask from the configuration bits: serial NOR,
              SPI-NAND and SD (types 1, 8, 9), minus those disabled.
Input       : None
Output      : the mask
Assumptions : brom_efuseDisNorBoot drops the
              NOR, brom_efuseDisSdBoot the SD, brom_efuseDisSpiNandBoot the
              SPI-NAND.
***********************************************************/
kal_uint32 brom_bdevMask(void)
{
   kal_uint32 mask = BROM_BDEV_MASK_DEFAULT;

   if (0 != brom_efuseDisNorBoot())
   {
      mask -= 1 << 1;
   }

   if (0 != brom_efuseDisSdBoot())
   {
      mask &= ~(1 << 9);
   }

   if (0 != brom_efuseDisSpiNandBoot())
   {
      mask &= ~(1 << 8);
   }

   return mask;
}
/**********************************************************
Description : The device list.
Input       : None
Output      : BROM_BDEV_LIST
***********************************************************/
const brom_bdev_sel_t *brom_bdevList(void)
{
   return BROM_BDEV_LIST;
}
