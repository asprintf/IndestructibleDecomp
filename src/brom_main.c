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
 *   Start of the BROM C code: register gate, time-stamp hand-over, log
 *   transport, then the boot logic.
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
Description : Bit 0 of the gate register.
Input       : None
Output      : KAL_TRUE when bit 0 is set
Assumptions : was sub_FFF00422 (0xFFF00422).  Meaning of the register unknown.
***********************************************************/
kal_bool brom_gateBitSet(void)
{
   if (0 != (DRV_Reg32(BROM_GATE_REG) & 1))
   {
      return KAL_TRUE;
   }

   return KAL_FALSE;
}

/**********************************************************
Description : Wrapper of brom_gateBitSet.
Input       : None
Output      : same as brom_gateBitSet
Assumptions : was sub_FFF00266 (0xFFF00266).
***********************************************************/
kal_bool brom_gateCheck(void)
{
   return brom_gateBitSet();
}

/**********************************************************
Description : Stop here forever when the gate is set.
Input       : None
Output      : None (does not return when gated)
Assumptions : was sub_FFF00140 (0xFFF00140).
***********************************************************/
void brom_haltIfGated(void)
{
   if (KAL_FALSE != brom_gateCheck())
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
   brom_haltIfGated();
   bl_timeStampInit();
   brom_selectTransport(0);
   brom_bootMain();
}
