/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_regs.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Hardware registers (0xA0xxxxxx) seen in the BROM.
 *   0x7000xxxx is SRAM (BROM globals), not peripherals; see usbdl_usb.h.
 *
 * Source:
 * -------
 *   UART 0xA0080000, counter 0xA00C0000, watchdog 0xA0030000
 *   File name: ours
 *   Values: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_REGS_H__
#define __BROM_REGS_H__

#include "brom_types.h"

#define DRV_Reg32(addr)          (*(volatile kal_uint32 *)(addr))
#define DRV_WriteReg32(addr,val) (*(volatile kal_uint32 *)(addr) = (kal_uint32)(val))

/* UART used for the BROM log output.  [dump] sub_FFF09870 */
#define BROM_UART_BASE           (0xA0080000)
#define BROM_UART_THR            (BROM_UART_BASE + 0x00)   /* tx holding */
#define BROM_UART_LSR            (BROM_UART_BASE + 0x14)   /* line status */
#define BROM_UART_LSR_THRE       (0x20)                    /* tx empty    */

/* Free-running counter.  [dump] sub_FFF0AAF8 reads 0xA00C002C */
#define BROM_TIMER_BASE          (0xA00C0000)
#define BROM_TIMER_CTRL          (BROM_TIMER_BASE + 0x28)   /* [dump] 0 stop, 1/3 run */
#define BROM_TIMER_COUNT         (BROM_TIMER_BASE + 0x2C)

/* Watchdog block.  [dump] sub_FFF089DC writes 0x1971 to +0x08 */
#define BROM_WDT_BASE            (0xA0030000)
#define BROM_WDT_RESTART         (BROM_WDT_BASE + 0x08)
#define BROM_WDT_RESTART_KEY     (0x1971)

/* Register whose bit 0 makes brom_main hang forever.  [dump] sub_FFF00422.
 * Meaning unknown. */
#define BROM_GATE_REG            (0xA0530000)

#endif /* __BROM_REGS_H__ */
