/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb_info.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   USB download: device information and string tables in ROM data, and two
 *   empty hooks.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "bl_UART_SW.h"
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_boot.h"
#include "br_bootimg.h"
#include "br_io.h"
#include "usbdl_usb_drv.h"
#include "usbdl_usb_resource.h"
#include "usbdl_usb.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : ROM device data (vendor id, ...).
Input       : None
Output      : 0xFFF0B484
Assumptions : Entry 0 of the table at
              0xFFF0B47C.
***********************************************************/
const void *usbdl_getDevInfo(void)
{
   return (const void *)USBDL_DEV_INFO;
}
/**********************************************************
Description : ROM string table (product id, string descriptors).
Input       : None
Output      : 0xFFF0B498
Assumptions : Entry 1 of the device-info table.
***********************************************************/
const void *usbdl_getStrTable(void)
{
   return (const void *)(USBDL_DEV_INFO + 20);
}
/**********************************************************
Description : The table of the two ROM data getters.
Input       : None
Output      : 0xFFF0B47C
***********************************************************/
const usbdl_info_fn *usbdl_getInfoFns(void)
{
   return (const usbdl_info_fn *)USBDL_INFO_FNS;
}
/**********************************************************
Description : Hook before powering up (empty).
Input       : None
Output      : None
***********************************************************/
void usbdl_hookUp(void)
{
}
/**********************************************************
Description : Hook after powering down (empty).
Input       : None
Output      : None
***********************************************************/
void usbdl_hookDown(void)
{
}
