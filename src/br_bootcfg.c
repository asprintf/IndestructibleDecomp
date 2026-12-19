/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_bootcfg.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Boot configuration read.
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_hwcfg.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Read the 4-bit boot configuration field.
Input       : raw_ptr -- receives the raw field (0..15)
Output      : 1, 2 or 3 for raw 1, 2, 3; BROM_BOOTCFG_7 (4) for raw 7;
              BROM_BOOTCFG_INVALID (0xFF) otherwise
***********************************************************/
kal_uint32 brom_getBootCfg(kal_uint32 *raw_ptr)
{
   kal_uint32 result = BROM_BOOTCFG_INVALID;
   kal_uint32 raw;

   raw = DRV_Reg32(BROM_BOOTCFG) & 0xF;
   *raw_ptr = raw;

   switch (raw)
   {
      case 1:
         return 1;
      case 2:
         return 2;
      case 3:
         return 3;
      case 7:
         result = BROM_BOOTCFG_7;
         break;
   }

   return result;
}
