/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_hwcfg_a0700.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Bit 5 of PMU_REG_A00 and a constant.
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
Description : Bit 5 of the half-word at PMU_REG_A00.
Input       : None
Output      : 0 or 1
Assumptions : Block unknown; used as
              the "cable" detection source of USB download.
***********************************************************/
kal_uint32 brom_a0700Bit5(void)
{
   if (0 != (DRV_Reg16(PMU_REG_A00) & 0x20))
   {
      return 1;
   }

   return 0;
}
/**********************************************************
Description : Constant 1.
Input       : None
Output      : 1
***********************************************************/
kal_uint32 brom_one(void)
{
   return 1;
}
