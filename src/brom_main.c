/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_main.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Start of the BROM C code: halt if the memory protection is already on,
 *   time-stamp hand-over, log transport, then the boot logic.
 *
 * Source:
 * -------
 *   ROM 0xFFF00140, 0xFFF00266, 0xFFF00422, 0xFFF08148
 *   File name: ours (no original name known)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_regs.h"
#include "bl_time_stamp_util.h"
#include "brom_main.h"

/**********************************************************
Description : Is the memory-protection controller already enabled?
Input       : None
Output      : KAL_TRUE when bit 0 of BROM_MPU_CTRL is set
Assumptions : was sub_FFF00422 (0xFFF00422).  The controller's role is a [guess];
              the BROM itself sets bit 0 later (sub_FFF00432), so a set bit at
              start means it was already configured.
***********************************************************/
kal_bool brom_mpuIsEnabled(void)
{
   if (0 != (DRV_Reg32(BROM_MPU_CTRL) & 1))
   {
      return KAL_TRUE;
   }

   return KAL_FALSE;
}

/**********************************************************
Description : Wrapper of brom_mpuIsEnabled.
Input       : None
Output      : same as brom_mpuIsEnabled
Assumptions : was sub_FFF00266 (0xFFF00266).
***********************************************************/
kal_bool brom_mpuCheck(void)
{
   return brom_mpuIsEnabled();
}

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
Description : C entry point called from the reset code.
Input       : None
Output      : None; in practice never returns
Assumptions : was sub_FFF08148 (0xFFF08148).  Sequence: gate, time-stamp
              hand-over, select the UART as transport (mode 0), run the
              boot logic.
***********************************************************/
void brom_main(void)
{
   brom_haltIfMpuEnabled();
   bl_timeStampInit();
   brom_selectTransport(0);
   brom_bootMain();
}
