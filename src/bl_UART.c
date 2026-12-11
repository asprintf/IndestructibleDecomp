/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_UART.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Blocking byte output on the BROM log UART.
 *
 * Source:
 * -------
 *   ROM 0xFFF09870
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_regs.h"
#include "bl_UART_SW.h"

/**********************************************************
Description : Blocking transmit of one byte on the log UART.
Input       : ch -- byte to send
Output      : None
Assumptions : was sub_FFF09870 (0xFFF09870).  Busy-waits on LSR.THRE.
***********************************************************/
void bl_uartPutChar(kal_uint8 ch)
{
   while (0 == (DRV_Reg32(BROM_UART_LSR) & BROM_UART_LSR_THRE))
   {
      /* wait */
   }

   DRV_WriteReg32(BROM_UART_THR, ch);
}
