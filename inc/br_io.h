/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_io.h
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
 *   SRAM block at 0x70004558, ROM 0xFFF08A10 .. 0xFFF08BCB
 *   File name: [guess]
 *   Layout: [dump] offsets, [guess] meanings
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_IO_H__
#define __BR_IO_H__

#include "br_sw_types.h"

typedef kal_int32 (*brom_read_fn)(kal_uint8 *buf, kal_uint32 count, kal_int32 timeout);
typedef kal_int32 (*brom_write_fn)(const kal_uint8 *buf, kal_uint32 count, kal_int32 timeout);
typedef kal_int32 (*brom_flush_fn)(void);
typedef void      (*brom_drain_fn)(void);

/* Fixed in SRAM at 0x70004558.  [dump] offsets from sub_FFF08A16/08B32 */
typedef struct
{
   kal_uint32     transport;        /* 0x70004558 0 = UART, 1 = USB   [guess] */
   brom_read_fn   read;             /* 0x7000455C                     [dump]  */
   brom_write_fn  write;            /* 0x70004560                     [dump]  */
   brom_flush_fn  flush;            /* 0x70004564 may be NULL         [dump]  */
   brom_drain_fn  drain;            /* 0x70004568 wait until all output has left: after a
                                       read reply and before jumping to the next stage [dump]
                                       (UART: wait for TX empty, USB: flush) */
} brom_io_t;

#define BROM_IO_ADDR      (0x70004558)
extern volatile brom_io_t g_brom_io;                   /* BROM_IO_ADDR */

/* g_brom_io.drain as the other files see it: the ROM's callers outside
 * br_io load 0x70004568 on its own, so it was a global of its own (br_io
 * reaches it from its data-area base).  [dump] */
extern brom_drain_fn g_brom_io_drain;           /* 0x70004568 */

#define BROM_IO_UART      (0)
#define BROM_IO_USB       (1)
#define BROM_IO_NO_TIMEOUT (-1)          /* timeout argument of every read/write call  [dump] */
#define BROM_UART_BAUD    (115200)       /* set when the UART transport is selected  [dump] */

extern void       brom_selectTransport(kal_uint8 kind);                  /* sub_FFF08A16 */
extern kal_uint8  brom_recvByte(void);                                  /* sub_FFF08A54 */
extern void       brom_sendByte(kal_uint8 value, kal_int32 flush);      /* sub_FFF08A6A */
extern kal_uint16 brom_recvWord16(void);                                /* sub_FFF08A8A */
extern void       brom_sendWord16(kal_uint16 value, kal_int32 flush);   /* sub_FFF08AC0 */
extern kal_uint32 brom_recvWord32(void);                                /* sub_FFF08B00 */
extern void       brom_sendWord32(kal_uint32 value, kal_int32 flush);   /* sub_FFF08B32 */
extern void       brom_ioReadBuf(kal_uint8 *buf, kal_uint32 len, kal_uint32 checksum); /* sub_FFF08B72 */
extern kal_uint8 brom_getTransport(void);                               /* sub_FFF08A10 */
extern void      brom_ioWriteBuf(const kal_uint8 *buf, kal_uint32 len, kal_uint32 unused); /* sub_FFF08BB6 */

/* Transport routines installed by brom_selectTransport (still in ROM).  [dump] */
/* usbdl_readBytes / usbdl_writeBytes: see usbdl_usb.h */
extern kal_int32  usbdl_flush(void);                                                            /* 0xFFF04844 */
extern kal_uint32 brom_uartClock(void);         /* sub_FFF0047C: UART clock, entry 2 of the function table */
extern void       bl_uartSetBaud(kal_uint32 clock, kal_uint32 baud);                            /* sub_FFF0996A, bl_UART.c */

#endif /* __BR_IO_H__ */
