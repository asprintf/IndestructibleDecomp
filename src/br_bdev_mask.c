/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_bdev_mask.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Boot-device mask and list.
 *
 * Source:
 * -------
 *   ROM 0xFFF0A904 .. 0xFFF0A93F, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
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

/**********************************************************
Description : Device mask from the configuration bits: serial NOR,
              SPI-NAND and SD (types 1, 8, 9), minus those disabled.
Input       : None
Output      : the mask
Assumptions : was sub_FFF0A904 (0xFFF0A904).  brom_hwCfgBit5 drops the
              NOR, brom_hwCfg20Bit8 the SD, brom_hwCfg20Bit6 the
              SPI-NAND.
***********************************************************/
kal_uint32 brom_bdevMask(void)
{
   kal_uint32 mask = BROM_BDEV_MASK_DEFAULT;

   if (0 != brom_hwCfgBit5())
   {
      mask -= 1 << 1;
   }

   if (0 != brom_hwCfg20Bit8())
   {
      mask &= ~(1 << 9);
   }

   if (0 != brom_hwCfg20Bit6())
   {
      mask &= ~(1 << 8);
   }

   return mask;
}
/**********************************************************
Description : The device list.
Input       : None
Output      : ROM table 0xFFF0BE24
Assumptions : was sub_FFF0A932 (0xFFF0A932).
***********************************************************/
const brom_bdev_sel_t *brom_bdevList(void)
{
   return BROM_BDEV_LIST;
}
