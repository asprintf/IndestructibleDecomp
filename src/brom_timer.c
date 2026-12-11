/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_timer.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Control of the free-running counter read by bl_getTick().
 *
 * Source:
 * -------
 *   ROM 0xFFF0AA98, 0xFFF0AABC, 0xFFF0AACC
 *   File name: ours (no original name known)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_regs.h"
#include "brom_timer.h"

/**********************************************************
Description : Start the counter.
Input       : mode -- 0 writes 1, anything else writes 3
Output      : None
Assumptions : was sub_FFF0AA98 (0xFFF0AA98).  Meaning of the bits unknown.
***********************************************************/
void bl_timerStart(kal_int32 mode)
{
   if (0 == mode)
   {
      DRV_WriteReg32(BROM_TIMER_CTRL, 1);
   }
   else
   {
      DRV_WriteReg32(BROM_TIMER_CTRL, 3);
   }
}

/**********************************************************
Description : Stop the counter.
Input       : None
Output      : None
Assumptions : was sub_FFF0AABC (0xFFF0AABC).
***********************************************************/
void bl_timerStop(void)
{
   DRV_WriteReg32(BROM_TIMER_CTRL, 0);
}

/**********************************************************
Description : Reset the counter and restart it when `enable` is set.
Input       : enable -- reset code calls this with 1
Output      : None
Assumptions : was sub_FFF0AACC (0xFFF0AACC).  The original first calls an
              empty ROM function (0xFFF0AA94) with r0 = 1; kept here.
***********************************************************/
void bl_timerInit(kal_int32 enable)
{
   brom_nullsub_AA94(1);
   bl_timerStop();

   if (0 != enable)
   {
      bl_timerStart(0);
   }
}
