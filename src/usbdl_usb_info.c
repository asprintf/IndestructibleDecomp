/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb_info.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   USB download: device information and string tables in ROM data, and two
 *   empty hooks.
 *
 * Source:
 * -------
 *   ROM 0xFFF037FC .. 0xFFF03813, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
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

/**********************************************************
Description : ROM device data (vendor id, ...).
Input       : None
Output      : 0xFFF0B484
Assumptions : was sub_FFF037FC (0xFFF037FC).  Entry 0 of the table at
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
Assumptions : was sub_FFF03800 (0xFFF03800).  Entry 1 of the table at
              0xFFF0B47C.
***********************************************************/
const void *usbdl_getStrTable(void)
{
   return (const void *)(USBDL_DEV_INFO + 20);
}
/**********************************************************
Description : p + 20.
Input       : p
Output      : p + 20
Assumptions : was sub_FFF03802 (0xFFF03802).  The last two instructions
              of usbdl_getStrTable, listed as a function of its own.
***********************************************************/
const void *usbdl_addr20(const kal_uint8 *p)
{
   return p + 20;
}
/**********************************************************
Description : The table of the two ROM data getters.
Input       : None
Output      : 0xFFF0B47C
Assumptions : was sub_FFF03806 (0xFFF03806).
***********************************************************/
const usbdl_info_fn *usbdl_getInfoFns(void)
{
   return (const usbdl_info_fn *)USBDL_INFO_FNS;
}
/**********************************************************
Description : Hook before powering up (empty).
Input       : None
Output      : None
Assumptions : was nullsub_6 (0xFFF0380C).
***********************************************************/
void usbdl_hookUp(void)
{
}
/**********************************************************
Description : Hook after powering down (empty).
Input       : None
Output      : None
Assumptions : was nullsub_7 (0xFFF0380E).
***********************************************************/
void usbdl_hookDown(void)
{
}
