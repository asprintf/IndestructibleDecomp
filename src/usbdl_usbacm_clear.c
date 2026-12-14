/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usbacm_clear.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   CDC-ACM: clearing of the endpoint pointers (second copy).
 *
 * Source:
 * -------
 *   ROM 0xFFF04DE4 .. 0xFFF04DF7, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "usbdl_usb_drv.h"
#include "usbdl_usb_resource.h"
#include "usbdl_usb.h"

/**********************************************************
Description : Same as usbacm_clearPtrs (second copy in the ROM).
Input       : None
Output      : None
Assumptions : was sub_FFF04DE4 (0xFFF04DE4).
***********************************************************/
void usbacm_clearPtrs2(void)
{
   g_usbacm.tx_ep      = 0;
   g_usbacm.rx_ep      = 0;
   g_usbacm.intr_ep    = 0;
   g_usbacm.data_ifnum = 0;
}
