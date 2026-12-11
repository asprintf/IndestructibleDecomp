/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_io.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Transport-independent output helper (sends through the SRAM function pointers).
 *
 * Source:
 * -------
 *   ROM 0xFFF08B32, 0xFFF08BB6
 *   File name: ours (no original name known)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_io.h"

/**********************************************************
Description : Send a 32-bit value, most significant byte first, using
              the currently selected transport; optionally flush.
Input       : value -- word to send, flush -- nonzero to call flush()
Output      : the flush result when it was called, otherwise `flush`
Assumptions : was sub_FFF08B32 (0xFFF08B32).  The write pointer is read
              once before the loop, as the original does (so a flush that
              changes the pointers cannot affect the bytes already queued).
***********************************************************/
kal_int32 brom_sendWord32(kal_uint32 value, kal_int32 flush)
{
   brom_write_fn write_fn = g_brom_io.write;
   brom_flush_fn flush_fn = g_brom_io.flush;
   kal_uint8 byte;
   kal_uint32 i;

   for (i = 0; i < 4; i++)
   {
      byte = (kal_uint8)(value >> (24 - 8 * i));
      write_fn(&byte, 1, -1);
   }

   if ((0 != flush) && (0 != flush_fn))
   {
      return flush_fn();
   }

   return flush;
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
   brom_write_fn write_fn = g_brom_io.write;
   brom_flush_fn flush_fn = g_brom_io.flush;

   (void)unused;
   write_fn(buf, len, -1);

   if (0 != flush_fn)
   {
      flush_fn();
   }
}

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
