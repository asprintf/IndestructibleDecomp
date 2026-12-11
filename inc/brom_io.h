/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_io.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Transport abstraction: function pointers in SRAM that point to either the UART or the USB routines.
 *
 * Source:
 * -------
 *   SRAM block at 0x70004558, ROM 0xFFF08A16 / 0xFFF08B32
 *   File name: ours
 *   Layout: [dump] offsets, [guess] meanings
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_IO_H__
#define __BROM_IO_H__

#include "brom_types.h"

typedef kal_int32 (*brom_read_fn)(kal_uint8 *buf, kal_uint32 count);
typedef kal_int32 (*brom_write_fn)(const kal_uint8 *buf, kal_uint32 count, kal_int32 timeout);
typedef kal_int32 (*brom_flush_fn)(void);
typedef void      (*brom_close_fn)(void);

/* Fixed in SRAM at 0x70004558.  [dump] offsets from sub_FFF08A16/08B32 */
typedef struct
{
   kal_uint32     transport;        /* 0x70004558 0 = UART, 1 = USB   [guess] */
   brom_read_fn   read;             /* 0x7000455C                     [dump]  */
   brom_write_fn  write;            /* 0x70004560                     [dump]  */
   brom_flush_fn  flush;            /* 0x70004564 may be NULL         [dump]  */
   brom_close_fn  close;            /* 0x70004568 called before jumping to the next stage [dump] */
} brom_io_t;

#define BROM_IO_ADDR      (0x70004558)
#define g_brom_io         (*(volatile brom_io_t *)BROM_IO_ADDR)

extern kal_int32 brom_sendWord32(kal_uint32 value, kal_int32 flush);   /* sub_FFF08B32 */
extern kal_uint8 brom_getTransport(void);                               /* sub_FFF08A10 */
extern void      brom_ioWriteBuf(const kal_uint8 *buf, kal_uint32 len, kal_uint32 unused); /* sub_FFF08BB6 */

#endif /* __BROM_IO_H__ */
