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
 *   ROM 0xFFF08B32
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
