/*****************************************************************************
 * bl_UART.c -- BROM UART output.  [guess] file name, [dump] behaviour.
 *****************************************************************************/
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
