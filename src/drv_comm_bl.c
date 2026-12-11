/*****************************************************************************
 *
 * Filename:
 * ---------
 *   drv_comm_bl.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Common driver helpers (watchdog restart).
 *
 * Source:
 * -------
 *   ROM 0xFFF089DC
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_regs.h"

extern void bl_watchdogKick(void);

/**********************************************************
Description : Restart (feed) the watchdog.
Input       : None
Output      : None
Assumptions : was sub_FFF089DC (0xFFF089DC).
***********************************************************/
void bl_watchdogKick(void)
{
   DRV_WriteReg32(BROM_WDT_RESTART, BROM_WDT_RESTART_KEY);
}
