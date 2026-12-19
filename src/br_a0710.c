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
 *   Lock, unlock and busy wait of the engine block at BROM_A0710_BASE.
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

#define BROM_A0710_BASE          (0xA0710000)

#define BROM_A0710_KEY           (BROM_A0710_BASE + 0x68)   /* half-word */

#define BROM_A0710_START         (BROM_A0710_BASE + 0x74)   /* half-word */

#define BROM_A0710_UNLOCK1       (0x586A)

#define BROM_A0710_UNLOCK2       (0x9136)

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Wait until bit 6 of the half-word at BROM_A0710_BASE clears.
Input       : us -- time-out in microseconds
Output      : 1 when clear, 0 on time-out
Assumptions : Called from brom_a0710Start
              (outside the USB code); the block is unknown.
***********************************************************/
kal_uint32 brom_waitA0710Idle(kal_uint32 us)
{
   kal_uint32 ticks = bl_usToTicks(us);
   kal_uint32 start = bl_getTick();

   while (0 != (DRV_Reg16(RTC_BBPU) & 0x40))
   {
      if (bl_isTimeout(start, ticks))
      {
         return 0;
      }
   }

   return 1;
}
/**********************************************************
Description : Start an operation of the BROM_A0710_BASE block and wait for
              it to finish.
Input       : n -- the time-out is 30 * n + 90 microseconds
Output      : 0, or 0x7039 on time-out
Assumptions : What the block is, is
              unknown.
***********************************************************/
kal_uint32 brom_a0710Start(kal_uint32 n)
{
   kal_uint32 status = 0;
   kal_uint32 timeout = 30 * n + 90;

   DRV_WriteReg16(BROM_A0710_START, 1);

   if (0 == brom_waitA0710Idle(timeout))
   {
      status = BROM_SEC_ERR_A0710_TIMEOUT;
   }

   return status;
}
/**********************************************************
Description : Wait up to 840 us for the BROM_A0710_BASE block.
Input       : None
Output      : 0, or 0x7035 on time-out
Assumptions : Called by brom_bootMain.
***********************************************************/
kal_uint32 brom_a0710WaitLong(void)
{
   kal_uint32 status = 0;

   if (0 == brom_waitA0710Idle(840))
   {
      status = BROM_SEC_ERR_A0710_WAIT;
   }

   return status;
}
/**********************************************************
Description : Write the two unlock keys, each followed by a start.
Input       : None
Output      : 0, 0x7036 or 0x7037
***********************************************************/
kal_uint32 brom_a0710Unlock(void)
{
   kal_uint32 r;

   DRV_WriteReg16(BROM_A0710_KEY, BROM_A0710_UNLOCK1);

   if (brom_a0710Start(1) >= 0xFF)
   {
      return BROM_SEC_ERR_A0710_UNLOCK1;
   }

   DRV_WriteReg16(BROM_A0710_KEY, BROM_A0710_UNLOCK2);
   r = brom_a0710Start(1);

   if (r >= 0xFF)
   {
      return BROM_SEC_ERR_A0710_UNLOCK2;
   }

   return r;
}
/**********************************************************
Description : Clear the key register again if it holds the second key.
Input       : None
Output      : 0, or 0x7038
***********************************************************/
kal_uint32 brom_a0710Lock(void)
{
   kal_uint32 r = 0;

   if (BROM_A0710_UNLOCK2 == DRV_Reg16(BROM_A0710_KEY))
   {
      DRV_WriteReg16(BROM_A0710_KEY, 0);
      r = brom_a0710Start(1);

      if (r >= 0xFF)
      {
         return BROM_SEC_ERR_A0710_LOCK;
      }
   }

   return r;
}
