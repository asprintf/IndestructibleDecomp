/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb_drv_clock.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   USB controller clock on/off and PHY hook.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_regs.h"
#include "br_boot.h"
#include "bl_UART_SW.h"
#include "bl_time_stamp_util.h"
#include "usbdl_usb_drv.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Gate the USB clock off.
Input       : unused
Output      : None
Assumptions : Register meaning.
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
Assumptions : Register meaning.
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
***********************************************************/
void usbhw_phyHook(kal_uint32 on)
{
   (void)on;
}
