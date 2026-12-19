/*****************************************************************************
 *
 * Filename:
 * ---------
 *   drv_comm_bl.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Common driver helpers (watchdog restart).
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "drv_comm_bl.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Switch the watchdog on or off (bit 0 of the mode register).
Input       : enable
Output      : None
Assumptions : Every write carries the key
              0x2200; the other mode bits are kept.
***********************************************************/
void bl_watchdogEnable(kal_int32 enable)
{
   kal_uint32 mode = DRV_Reg32(BROM_WDT_MODE) | BROM_WDT_MODE_KEY;

   if (0 != enable)
   {
      mode |= 1;
   }
   else
   {
      mode &= ~1UL;
   }

   DRV_WriteReg32(BROM_WDT_MODE, mode);
}
/**********************************************************
Description : Reset the chip through the watchdog.
Input       : None
Output      : None
***********************************************************/
void bl_watchdogSwReset(void)
{
   DRV_WriteReg32(BROM_WDT_SWRST, BROM_WDT_SWRST_KEY);
}
/**********************************************************
Description : Restart (feed) the watchdog.
Input       : None
Output      : None
***********************************************************/
void bl_watchdogKick(void)
{
   DRV_WriteReg32(BROM_WDT_RESTART, BROM_WDT_RESTART_KEY);
}
/**********************************************************
Description : Was the last reset caused by the watchdog?
Input       : None
Output      : 1 when status bits 14-15 are not both clear, else 0
***********************************************************/
kal_uint32 bl_watchdogWasReset(void)
{
   if (0 != ((DRV_Reg32(BROM_WDT_STATUS) >> 14) & 3))
   {
      return 1;
   }

   return 0;
}
/**********************************************************
Description : Write the mode register back with the key (bits unchanged).
Input       : None
Output      : None
***********************************************************/
void bl_watchdogRewriteMode(void)
{
   DRV_SetBits32(BROM_WDT_MODE, BROM_WDT_MODE_KEY);
}
