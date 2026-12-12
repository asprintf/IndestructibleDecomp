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
 *   UART byte I/O and the UART transport routines of the download protocol.
 *
 * Source:
 * -------
 *   ROM 0xFFF09860 .. 0xFFF09969 (bl_uartSetBaud 0xFFF0996A still in ROM)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_regs.h"
#include "bl_UART_SW.h"
#include "bl_time_stamp_util.h"

/**********************************************************
Description : Blocking receive of one byte on the UART.
Input       : None
Output      : the byte
Assumptions : was sub_FFF09860 (0xFFF09860).  Busy-waits on LSR.DR.
***********************************************************/
kal_uint8 bl_uartGetChar(void)
{
   while (0 == (DRV_Reg8(BROM_UART_LSR) & BROM_UART_LSR_DR))
   {
      /* wait */
   }

   return DRV_Reg8(BROM_UART_RBR);
}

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

/**********************************************************
Description : UART transport read: receive count bytes (no timeout).
Input       : buf, count, timeout -- ignored (always -1 from the callers)
Output      : 0
Assumptions : was sub_FFF0990E (0xFFF0990E).  Installed as g_brom_io.read.
***********************************************************/
kal_int32 bl_uartReadBytes(kal_uint8 *buf, kal_uint32 count, kal_int32 timeout)
{
   kal_uint32 i;

   (void)timeout;

   for (i = 0; i < count; i++)
   {
      buf[i] = bl_uartGetChar();
   }

   return 0;
}

/**********************************************************
Description : UART transport write: send count bytes.
Input       : buf, count, timeout -- ignored (always -1 from the callers)
Output      : 0
Assumptions : was sub_FFF09928 (0xFFF09928).  Installed as g_brom_io.write.
***********************************************************/
kal_int32 bl_uartWriteBytes(const kal_uint8 *buf, kal_uint32 count, kal_int32 timeout)
{
   kal_uint32 i;

   (void)timeout;

   for (i = 0; i < count; i++)
   {
      bl_uartPutChar(buf[i]);
   }

   return 0;
}

/**********************************************************
Description : Wait until the transmitter is idle, at most 3 ms.
Input       : None
Output      : None
Assumptions : was sub_FFF09942 (0xFFF09942).  Installed as g_brom_io.drain
              for the UART.  The timeout is checked before the status.
***********************************************************/
void bl_uartWaitTxEmpty(void)
{
   kal_uint32 ticks = bl_msToTicks(BL_UART_TX_WAIT_MS);
   kal_uint32 start = bl_getTick();

   while (!bl_isTimeout(start, ticks))
   {
      if (0 != (DRV_Reg8(BROM_UART_LSR) & BROM_UART_LSR_TEMT))
      {
         break;
      }
   }
}
