/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_mpu_ctrl.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Start and stop of the memory-region protection (MPU) around outside calls, and
 *   the mode switches that depend on it being active.
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_mpu.h"
#include "br_boot.h"
#include "br_main.h"
#include "sfnor.h"
#include "br_hwcfg.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Stop here forever when the protection is already enabled.
Input       : None
Output      : None (does not return when gated)
***********************************************************/
void brom_haltIfMpuEnabled(void)
{
   if (KAL_FALSE != brom_mpuCheck())
   {
      while (1)
      {
         /* hang */
      }
   }
}
/**********************************************************
Description : Turn the protection on: program the regions (first call
              only), then enable them.
Input       : None
Output      : None
Assumptions : Last step of the boot prelude.
              The "programmed" flag is the first byte of .bss.
***********************************************************/
void brom_mpuStart(void)
{
   if (0 != brom_efuseDisCache())
   {
      return;
   }

   if (0 == g_brom_mpu_programmed)
   {
      brom_mpuProgramRegions();
      g_brom_mpu_programmed = 1;
   }

   brom_mpuHookBefore();
   brom_mpuSetupRegions();
}
/**********************************************************
Description : Turn the protection off.
Input       : None
Output      : None
***********************************************************/
void brom_mpuStop(void)
{
   if (0 != brom_efuseDisCache())
   {
      return;
   }

   brom_mpuDisableRegions();
   brom_mpuHookAfter();
}
/**********************************************************
Description : Is the protection active?
Input       : None
Output      : KAL_FALSE when switched off by configuration, else
              brom_mpuCheck()
***********************************************************/
kal_bool brom_mpuIsActive(void)
{
   if (0 == brom_efuseDisCache())
   {
      return brom_mpuCheck();
   }

   return KAL_FALSE;
}
/**********************************************************
Description : Restart the protection without the region at address 0.
Input       : None
Output      : None
Assumptions : Called from the command loop
              area.
***********************************************************/
void brom_mpuRestartOpenAddr0(void)
{
   if (0 != brom_efuseDisCache())
   {
      return;
   }

   brom_mpuStop();
   brom_mpuUnprotectAddr0();
   brom_mpuStart();
}
/**********************************************************
Description : Clean all L1 cache lines when cache/MPU is enabled.
Input       : None
Output      : None
***********************************************************/
void brom_cacheCleanIfOnA(void)
{
   if ((0 == brom_efuseDisCache()) && (KAL_FALSE != brom_mpuCheck()))
   {
      brom_cacheCleanAllOpA();
   }
}
/**********************************************************
Description : Clean and invalidate all L1 cache lines when cache/MPU is enabled.
Input       : None
Output      : None
***********************************************************/
void brom_cacheCleanInvIfOn(void)
{
   if ((0 == brom_efuseDisCache()) && (KAL_FALSE != brom_mpuCheck()))
   {
      brom_cacheCleanInvAll();
   }
}
/**********************************************************
Description : Clean all L1 cache lines when cache/MPU is enabled (second copy).
Input       : None
Output      : None
***********************************************************/
void brom_cacheCleanIfOnB(void)
{
   if ((0 == brom_efuseDisCache()) && (KAL_FALSE != brom_mpuCheck()))
   {
      brom_cacheCleanAllOpB();
   }
}
