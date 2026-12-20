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
 *   PMU charger-detect status (CHR_CON0 RGS_CHRDET) and a constant helper.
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
Description : RGS_CHRDET (bit 5) of PMU CHR_CON0.
Input       : None
Output      : 0 or 1
Assumptions : Used as the "cable" detection source for USB download.
***********************************************************/
kal_uint32 brom_pmuChrDet(void)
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
