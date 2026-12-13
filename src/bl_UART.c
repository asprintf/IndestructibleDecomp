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
 *   UART byte I/O, the check for a host on the UART at boot, and the UART
 *   transport routines of the download protocol.
 *
 * Source:
 * -------
 *   ROM 0xFFF09860 .. 0xFFF099CD (0xFFF09880: UART host check)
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

/* Start command of a download host, A0 0A 50 05 (bl_uartWaitHost).  [dump] */
static const kal_uint8 bl_uartStartCmd[4] = { 0xA0, 0x0A, 0x50, 0x05 };   /* 0xFFF0BDA0 */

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
Description : Look for a download host on the UART for 150 ms: it has to
              send the start command A0 0A 50 05.  Each matching byte is
              answered with its complement and restarts the 150 ms; a
              wrong byte is answered with byte + 1 and restarts the match.
Input       : None
Output      : 1 = host found, 0 = timeout
Assumptions : was sub_FFF09880 (0xFFF09880).  Time stamp 0x13.  The ROM
              keeps its own copy of the command (0xFFF0BDA0).  Same
              protocol as the USB one (usbdl_waitStartCmd).
***********************************************************/
kal_uint32 bl_uartWaitHost(void)
{
   kal_uint8  matched = 0;
   kal_uint32 found = 0;
   kal_uint32 ms = BL_UART_HOST_WAIT_MS;
   kal_uint32 ticks;
   kal_uint32 start;
   kal_uint8  ch;

   bl_timeStampMark(BL_TS_UART_HOST, 0);
   ticks = bl_msToTicks(ms);
   start = bl_getTick();
   DRV_WriteReg8(BROM_UART_FCR, 0x93);

   while (KAL_FALSE == bl_isTimeout(start, ticks))
   {
      if (0 != (DRV_Reg8(BROM_UART_LSR) & BROM_UART_LSR_DR))
      {
         ch = DRV_Reg8(BROM_UART_RBR);

         if (bl_uartStartCmd[matched] == ch)
         {
            bl_uartPutChar((kal_uint8)~ch);
            start = bl_getTick();
            matched++;

            if (4 == matched)
            {
               found = 1;
               break;
            }
         }
         else
         {
            bl_uartPutChar((kal_uint8)(ch + 1));
            matched = 0;
         }
      }
   }

   bl_timeStampMark(BL_TS_UART_HOST, 1);
   bl_timeStampSetInfo(BL_TS_UART_HOST, found, ms, 0);

   return found;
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

/**********************************************************
Description : Hook called before the baud rate is changed (empty).
Input       : None
Output      : None
Assumptions : was nullsub_13 (0xFFF099CC).
***********************************************************/
void bl_uartBaudHook(void)
{
}

/**********************************************************
Description : Program the UART for 8N1 at `baud` from input `clock`.
Input       : clock -- UART input clock in Hz, baud
Output      : None
Assumptions : was sub_FFF0996A (0xFFF0996A).  The divisor is
              round(clock / baud) / 256 rounded up, with a fractional
              step count in +0x28/+0x2C.  DLAB is set around the
              divisor writes and the old LCR written back; the FIFO is
              set up with 0x47 then 0x97.  (IDA drops the DLAB steps and
              the first FCR write.)
***********************************************************/
void bl_uartSetBaud(kal_uint32 clock, kal_uint32 baud)
{
   kal_uint32 count;
   kal_uint32 div;
   kal_uint32 step;
   kal_uint8  lcr;

   bl_uartBaudHook();
   DRV_WriteReg8(BROM_UART_LCR, 3);
   DRV_WriteReg8(BROM_UART_HIGHSPEED, 3);
   count = BROM_UDIV(baud, (baud >> 1) + clock);
   div   = (count + 255) >> 8;
   step  = BROM_UDIV(div, count) - 1;
   DRV_WriteReg8(BROM_UART_SAMPLE_COUNT, step);
   DRV_WriteReg8(BROM_UART_SAMPLE_POINT, step >> 1);
   lcr = DRV_Reg8(BROM_UART_LCR);
   DRV_WriteReg8(BROM_UART_LCR, lcr | 0x80);
   DRV_WriteReg8(BROM_UART_DLL, div);
   DRV_WriteReg8(BROM_UART_DLM, (div >> 8) & 0xFF);
   DRV_WriteReg8(BROM_UART_LCR, lcr);
   DRV_WriteReg8(BROM_UART_FCR, 0x47);
   DRV_WriteReg8(BROM_UART_MCR, 3);
   DRV_WriteReg8(BROM_UART_FCR, 0x97);
}
