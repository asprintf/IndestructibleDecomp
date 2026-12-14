/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_mpu_ctrl.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Start and stop of the memory-region protection (MPU) around ROM calls, and
 *   the mode switches that depend on it being active.
 *
 * Source:
 * -------
 *   ROM 0xFFF00140 .. 0xFFF001FF, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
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

/**********************************************************
Description : Stop here forever when the protection is already enabled.
Input       : None
Output      : None (does not return when gated)
Assumptions : was sub_FFF00140 (0xFFF00140).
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
Assumptions : was sub_FFF0014E (0xFFF0014E).  Last step of the boot prelude.
              The "programmed" flag is the first byte of .bss (0x70004090).
***********************************************************/
void brom_mpuStart(void)
{
   if (0 != brom_hwCfgBit7())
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
Assumptions : was sub_FFF00172 (0xFFF00172).
***********************************************************/
void brom_mpuStop(void)
{
   if (0 != brom_hwCfgBit7())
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
Assumptions : was sub_FFF00186 (0xFFF00186).
***********************************************************/
kal_bool brom_mpuIsActive(void)
{
   if (0 == brom_hwCfgBit7())
   {
      return brom_mpuCheck();
   }

   return KAL_FALSE;
}
/**********************************************************
Description : Restart the protection without the region at address 0.
Input       : None
Output      : None
Assumptions : was sub_FFF0019A (0xFFF0019A).  Called from the command loop
              area (0xFFF096CA).
***********************************************************/
void brom_mpuRestartOpenAddr0(void)
{
   if (0 != brom_hwCfgBit7())
   {
      return;
   }

   brom_mpuStop();
   brom_mpuUnprotectAddr0();
   brom_mpuStart();
}
/**********************************************************
Description : Mode 0x13 when the protection is on.
Input       : None
Output      : None
Assumptions : was sub_FFF001B2 (0xFFF001B2).
***********************************************************/
void brom_mpuModeBIfOn_1B2(void)
{
   if ((0 == brom_hwCfgBit7()) && (KAL_FALSE != brom_mpuCheck()))
   {
      brom_mpuModeB_31A();
   }
}
/**********************************************************
Description : Mode 0x13 then 3 when the protection is on.
Input       : None
Output      : None
Assumptions : was sub_FFF001CA (0xFFF001CA).
***********************************************************/
void brom_mpuModeBAIfOn(void)
{
   if ((0 == brom_hwCfgBit7()) && (KAL_FALSE != brom_mpuCheck()))
   {
      brom_mpuModeBA();
   }
}
/**********************************************************
Description : Mode 0x13 when the protection is on (second copy).
Input       : None
Output      : None
Assumptions : was sub_FFF001E2 (0xFFF001E2).
***********************************************************/
void brom_mpuModeBIfOn_1E2(void)
{
   if ((0 == brom_hwCfgBit7()) && (KAL_FALSE != brom_mpuCheck()))
   {
      brom_mpuModeB_32E();
   }
}
