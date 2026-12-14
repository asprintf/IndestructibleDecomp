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
 * Source:
 * -------
 *   ROM 0xFFF099CC .. 0xFFF099CF, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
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
Assumptions : was nullsub_13 (0xFFF099CC).
***********************************************************/
void bl_uartBaudHook(void)
{
}
