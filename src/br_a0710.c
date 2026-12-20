/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_a0710.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Lock, unlock and write trigger of the RTC block (RTC_BBPU / RTC_PROT /
 *   RTC_WRTGR).
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_regs.h"
#include "br_boot.h"
#include "bl_UART_SW.h"
#include "bl_time_stamp_util.h"
#include "usbdl_usb_drv.h"
#include "br_clib.h"
#include "br_log.h"
#include "br_sec.h"
#include "br_secsvc.h"
#include "br_seccfg.h"
#include "br_des.h"
#include "br_secflow.h"
#include "br_cmd.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define RTC_BASE                 (0xA0710000)
#define RTC_PROT                 (RTC_BASE + 0x68)          /* half-word */
#define RTC_WRTGR                (RTC_BASE + 0x74)          /* half-word */
#define RTC_PROTECT1             (0x586A)
#define RTC_PROTECT2             (0x9136)
#define RTC_BBPU_CBUSY           (0x0040)
#define RTC_WRTGR_WRTGR          (0x0001)

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Wait until RTC_BBPU_CBUSY (bit 6 of RTC_BBPU) clears.
Input       : us -- time-out in microseconds
Output      : 1 when clear, 0 on time-out
***********************************************************/
kal_uint32 brom_rtcWaitBusy(kal_uint32 us)
{
   kal_uint32 ticks = bl_usToTicks(us);
   kal_uint32 start = bl_getTick();

   while (0 != (DRV_Reg16(RTC_BBPU) & RTC_BBPU_CBUSY))
   {
      if (bl_isTimeout(start, ticks))
      {
         return 0;
      }
   }

   return 1;
}
/**********************************************************
Description : Trigger an RTC register write and wait for CBUSY to clear.
Input       : n -- the time-out is 30 * n + 90 microseconds
Output      : 0, or 0x7039 on time-out
***********************************************************/
kal_uint32 brom_rtcWriteTrigger(kal_uint32 n)
{
   kal_uint32 status = 0;
   kal_uint32 timeout = 30 * n + 90;

   DRV_WriteReg16(RTC_WRTGR, RTC_WRTGR_WRTGR);

   if (0 == brom_rtcWaitBusy(timeout))
   {
      status = BROM_SEC_ERR_A0710_TIMEOUT;
   }

   return status;
}
/**********************************************************
Description : Wait up to 840 us for RTC_BBPU_CBUSY to clear.
Input       : None
Output      : 0, or 0x7035 on time-out
Assumptions : Called by brom_bootMain.
***********************************************************/
kal_uint32 brom_rtcWaitIdle(void)
{
   kal_uint32 status = 0;

   if (0 == brom_rtcWaitBusy(840))
   {
      status = BROM_SEC_ERR_A0710_WAIT;
   }

   return status;
}
/**********************************************************
Description : Write the two RTC_PROT unlock keys, triggering after each.
Input       : None
Output      : 0, 0x7036 or 0x7037
***********************************************************/
kal_uint32 brom_rtcUnlock(void)
{
   kal_uint32 r;

   DRV_WriteReg16(RTC_PROT, RTC_PROTECT1);

   if (brom_rtcWriteTrigger(1) >= 0xFF)
   {
      return BROM_SEC_ERR_A0710_UNLOCK1;
   }

   DRV_WriteReg16(RTC_PROT, RTC_PROTECT2);
   r = brom_rtcWriteTrigger(1);

   if (r >= 0xFF)
   {
      return BROM_SEC_ERR_A0710_UNLOCK2;
   }

   return r;
}
/**********************************************************
Description : Clear RTC_PROT if it holds the second unlock key.
Input       : None
Output      : 0, or 0x7038
***********************************************************/
kal_uint32 brom_rtcLock(void)
{
   kal_uint32 r = 0;

   if (RTC_PROTECT2 == DRV_Reg16(RTC_PROT))
   {
      DRV_WriteReg16(RTC_PROT, 0);
      r = brom_rtcWriteTrigger(1);

      if (r >= 0xFF)
      {
         return BROM_SEC_ERR_A0710_LOCK;
      }
   }

   return r;
}
