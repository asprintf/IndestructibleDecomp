/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_io.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Transport layer of the download protocol: choose UART or USB by filling the
 *   SRAM function pointers, then send/receive bytes, 16/32-bit words (most
 *   significant byte first) and buffers through them.
 *
 * Source:
 * -------
 *   ROM 0xFFF08A10 .. 0xFFF08BE7, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_io.h"
#include "bl_UART_SW.h"
#include "usbdl_usb.h"

/**********************************************************
Description : Currently selected transport.
Input       : None
Output      : low byte of g_brom_io.transport (0 = UART, 1 = USB)
Assumptions : was sub_FFF08A10 (0xFFF08A10).
***********************************************************/
kal_uint8 brom_getTransport(void)
{
   return *(volatile kal_uint8 *)&g_brom_io.transport;
}
/**********************************************************
Description : Select the transport used by the download protocol.
Input       : kind -- BROM_IO_UART or BROM_IO_USB; any other value is ignored
Output      : None
Assumptions : was sub_FFF08A16 (0xFFF08A16).  Only the low byte of the
              transport word is written.  The UART has no flush; selecting
              it also programs 115200 baud.  USB uses its flush for both
              flush and drain.
***********************************************************/
void brom_selectTransport(kal_uint8 kind)
{
   switch (kind)
   {
      case BROM_IO_UART:
         g_brom_io.read  = bl_uartReadBytes;
         g_brom_io.write = bl_uartWriteBytes;
         g_brom_io.flush = 0;
         g_brom_io.drain = bl_uartWaitTxEmpty;
         *(volatile kal_uint8 *)&g_brom_io.transport = BROM_IO_UART;
         bl_uartSetBaud(brom_uartClock(), BROM_UART_BAUD);
         break;

      case BROM_IO_USB:
         g_brom_io.read  = usbdl_readBytes;
         g_brom_io.write = usbdl_writeBytes;
         g_brom_io.flush = usbdl_flush;
         g_brom_io.drain = (brom_drain_fn)usbdl_flush;
         *(volatile kal_uint8 *)&g_brom_io.transport = kind;
         break;
   }
}
/**********************************************************
Description : Receive one byte (blocks until it arrives).
Input       : None
Output      : the byte
Assumptions : was sub_FFF08A54 (0xFFF08A54).
***********************************************************/
kal_uint8 brom_recvByte(void)
{
   kal_uint8 byte;

   g_brom_io.read(&byte, 1, BROM_IO_NO_TIMEOUT);
   return byte;
}
/**********************************************************
Description : Send one byte, optionally flush.
Input       : value, flush -- nonzero to call flush() (if there is one)
Output      : None
Assumptions : was sub_FFF08A6A (0xFFF08A6A).  Both pointers are read
              before the write, as in brom_sendWord32.
***********************************************************/
void brom_sendByte(kal_uint8 value, kal_int32 flush)
{
   brom_flush_fn flush_fn = g_brom_io.flush;

   g_brom_io.write(&value, 1, BROM_IO_NO_TIMEOUT);

   if ((0 != flush) && (0 != flush_fn))
   {
      flush_fn();
   }
}
/**********************************************************
Description : Receive a 16-bit value, most significant byte first.
Input       : None
Output      : the value
Assumptions : was sub_FFF08A8A (0xFFF08A8A).  The read pointer is read
              once before the loop.
***********************************************************/
kal_uint16 brom_recvWord16(void)
{
   register brom_read_fn read_fn = g_brom_io.read;
   kal_uint16 value = 0;
   kal_uint8 byte[1];
   kal_uint8 i;

   for (i = 0; i < 2; i++)
   {
      read_fn(byte, 1, BROM_IO_NO_TIMEOUT);
      value = (kal_uint16)(value | (byte[0] << (8 - 8 * i)));
   }

   return value;
}
/**********************************************************
Description : Send a 16-bit value, most significant byte first; optionally flush.
Input       : value, flush -- nonzero to call flush() (if there is one)
Output      : None
Assumptions : was sub_FFF08AC0 (0xFFF08AC0).  Both pointers are read
              once before the loop.
***********************************************************/
void brom_sendWord16(kal_uint16 value, kal_int32 flush)
{
   register brom_write_fn write_fn = g_brom_io.write;
   register brom_flush_fn flush_fn = g_brom_io.flush;
   kal_uint8 byte;
   kal_uint8 i;

   for (i = 0; i < 2; i++)
   {
      byte = (kal_uint8)(value >> (8 - 8 * i));
      write_fn(&byte, 1, BROM_IO_NO_TIMEOUT);
   }

   if ((0 != flush) && (0 != flush_fn))
   {
      flush_fn();
   }
}
/**********************************************************
Description : Receive a 32-bit value, most significant byte first.
Input       : None
Output      : the value
Assumptions : was sub_FFF08B00 (0xFFF08B00).  The read pointer is read
              once before the loop.
***********************************************************/
kal_uint32 brom_recvWord32(void)
{
   register brom_read_fn read_fn = g_brom_io.read;
   kal_uint32 value = 0;
   kal_uint8 byte[1];
   kal_uint8 i;

   for (i = 0; i < 4; i++)
   {
      read_fn(byte, 1, BROM_IO_NO_TIMEOUT);
      value |= (kal_uint32)byte[0] << (24 - 8 * i);
   }

   return value;
}
/**********************************************************
Description : Send a 32-bit value, most significant byte first, using
              the currently selected transport; optionally flush.
Input       : value -- word to send, flush -- nonzero to call flush()
Output      : None (r0 is left over from the flush test or call; no
              caller reads it)
Assumptions : was sub_FFF08B32 (0xFFF08B32).  The write pointer is read
              once before the loop, as the original does (so a flush that
              changes the pointers cannot affect the bytes already queued).
***********************************************************/
void brom_sendWord32(kal_uint32 value, kal_int32 flush)
{
   register brom_write_fn write_fn = g_brom_io.write;
   register brom_flush_fn flush_fn = g_brom_io.flush;
   kal_uint8 byte;
   kal_uint8 i;

   for (i = 0; i < 4; i++)
   {
      byte = (kal_uint8)(value >> (24 - 8 * i));
      write_fn(&byte, 1, -1);
   }

   if ((0 != flush) && (0 != flush_fn))
   {
      flush_fn();
   }
}
/**********************************************************
Description : Receive a buffer; optionally answer with its 16-bit XOR checksum.
Input       : buf, len,
              checksum -- bit 0 set: send the XOR of all 16-bit words of the
              buffer (an odd last byte is XORed in on its own) and flush
Output      : None
Assumptions : was sub_FFF08B72 (0xFFF08B72).  The words are read as
              halfwords, so buf is expected to be 2-byte aligned.
***********************************************************/
void brom_ioReadBuf(kal_uint8 *buf, kal_uint32 len, kal_uint32 checksum)
{
   kal_uint32 words;
   kal_uint32 odd;
   kal_uint16 sum;
   kal_uint32 i;

   g_brom_io.read(buf, len, BROM_IO_NO_TIMEOUT);

   if (0 != (checksum & 1))
   {
      words = len >> 1;
      odd   = len & 1;
      sum   = 0;
      for (i = 0; i < words; i++)
      {
         sum ^= ((const kal_uint16 *)buf)[i];
      }
      if (0 < odd)
      {
         sum ^= buf[words * 2];
      }
      brom_sendWord16(sum, 1);
   }
}
/**********************************************************
Description : Send a buffer over the selected transport, then flush.
Input       : buf, len, unused -- third argument, ignored (callers pass 0)
Output      : None
Assumptions : was sub_FFF08BB6 (0xFFF08BB6).  The write is called with a
              timeout of -1; the flush pointer is read before the write.
***********************************************************/
void brom_ioWriteBuf(const kal_uint8 *buf, kal_uint32 len, kal_uint32 unused)
{
   brom_flush_fn flush_fn = g_brom_io.flush;
   brom_write_fn write_fn = g_brom_io.write;

   (void)unused;
   write_fn(buf, len, -1);

   if (0 != flush_fn)
   {
      flush_fn();
   }
}
