/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_UART_SW.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   UART software interface.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BL_UART_SW_H__
#define __BL_UART_SW_H__

#include "br_sw_types.h"

extern kal_uint8 bl_uartGetChar(void);
extern void      bl_uartPutChar(kal_uint8 ch);
extern kal_int32 bl_uartReadBytes(kal_uint8 *buf, kal_uint32 count, kal_int32 timeout);
extern kal_int32 bl_uartWriteBytes(const kal_uint8 *buf, kal_uint32 count, kal_int32 timeout);
extern void      bl_uartSetBaud(kal_uint32 clock, kal_uint32 baud);
extern void      bl_uartBaudHook(void);                                    /* nullsub_13 (0xFFF099CC) */
extern void      bl_uartWaitTxEmpty(void);
extern kal_uint32 bl_uartWaitHost(void);

#define BL_UART_TX_WAIT_MS   (3)     /* bl_uartWaitTxEmpty gives up after 3 ms */
#define BL_UART_HOST_WAIT_MS (150)   /* bl_uartWaitHost window, restarted per matching byte */
#define BL_TS_UART_HOST      (0x13)  /* time stamp id of bl_uartWaitHost */

#endif /* __BL_UART_SW_H__ */
