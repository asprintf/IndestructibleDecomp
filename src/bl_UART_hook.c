/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_UART_hook.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Empty hook after the baud-rate change.
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_UART_SW.h"
#include "bl_time_stamp_util.h"
#include "br_timer.h"
#include "br_clib.h"

/**********************************************************
Description : Hook called before the baud rate is changed (empty).
Input       : None
Output      : None
***********************************************************/
void bl_uartBaudHook(void)
{
}
