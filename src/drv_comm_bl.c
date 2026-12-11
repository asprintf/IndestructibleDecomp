/*****************************************************************************
 * drv_comm_bl.c -- common driver helpers.  File name is a [guess]; the
 * behaviour is [dump].
 *****************************************************************************/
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
