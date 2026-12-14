/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb_drv_clock.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   USB controller clock on/off and PHY hook.
 *
 * Source:
 * -------
 *   ROM 0xFFF04370 .. 0xFFF04387, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_regs.h"
#include "br_boot.h"
#include "bl_UART_SW.h"
#include "bl_time_stamp_util.h"
#include "usbdl_usb_drv.h"

/**********************************************************
Description : Gate the USB clock off.
Input       : unused
Output      : None
Assumptions : was sub_FFF04370 (0xFFF04370).  Register meaning [guess].
***********************************************************/
void usbhw_clockOff(kal_uint32 unused)
{
   (void)unused;
   DRV_WriteReg16(USB_PDN_SET, 4);
}
/**********************************************************
Description : Gate the USB clock on.
Input       : unused
Output      : None
Assumptions : was sub_FFF04378 (0xFFF04378).  Register meaning [guess].
***********************************************************/
void usbhw_clockOn(kal_uint32 unused)
{
   (void)unused;
   DRV_WriteReg16(USB_PDN_CLR, 4);
}
/**********************************************************
Description : PHY hook (empty in the ROM).
Input       : on
Output      : None
Assumptions : was nullsub_9 (0xFFF04382).
***********************************************************/
void usbhw_phyHook(kal_uint32 on)
{
   (void)on;
}
