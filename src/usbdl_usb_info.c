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
 *   USB download: device information and string tables in constant data, and two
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
Description : Device data (vendor id, ...).
Input       : None
Output      : g_usbdl_dev_info
Assumptions : Entry 0 of the getter table.
***********************************************************/
const void *usbdl_getDevInfo(void)
{
   return g_usbdl_dev_info;
}
/**********************************************************
Description : String table (product id, string descriptors).
Input       : None
Output      : g_usbdl_dev_info + 20 bytes
Assumptions : Entry 1 of the device-info table.
***********************************************************/
const void *usbdl_getStrTable(void)
{
   return (const kal_uint8 *)g_usbdl_dev_info + 20;
}
/**********************************************************
Description : The table of the two data getters.
Input       : None
Output      : the getter table
Assumptions : The two getters sit just before
              g_usbdl_dev_info.
***********************************************************/
const usbdl_info_fn *usbdl_getInfoFns(void)
{
   return (const usbdl_info_fn *)((kal_uint32)g_usbdl_dev_info - 2 * sizeof(usbdl_info_fn));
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
