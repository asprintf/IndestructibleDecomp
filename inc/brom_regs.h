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
#define DRV_Reg16(addr)          (*(volatile kal_uint16 *)(addr))
#define DRV_WriteReg16(addr,val) (*(volatile kal_uint16 *)(addr) = (kal_uint16)(val))
#define DRV_Reg8(addr)           (*(volatile kal_uint8 *)(addr))
#define DRV_WriteReg8(addr,val)  (*(volatile kal_uint8 *)(addr) = (kal_uint8)(val))

/* Read-modify-write through a local (the open-source MediaTek LK names); ADS
 * then keeps the address in r0 and the value in r1, as the ROM does.  [dump] */
#define DRV_SetBits32(addr,bits)   do { kal_uint32 drv_v_ = DRV_Reg32(addr); drv_v_ |= (bits); DRV_WriteReg32((addr), drv_v_); } while (0)
#define DRV_ClearBits32(addr,bits) do { kal_uint32 drv_v_ = DRV_Reg32(addr); drv_v_ &= ~(bits); DRV_WriteReg32((addr), drv_v_); } while (0)

/* UART used for the BROM log output.  [dump] sub_FFF09870 */
#define BROM_UART_BASE           (0xA0080000)
#define BROM_UART_THR            (BROM_UART_BASE + 0x00)   /* tx holding */
#define BROM_UART_RBR            (BROM_UART_BASE + 0x00)   /* rx buffer (read)       [guess] */
#define BROM_UART_FCR            (BROM_UART_BASE + 0x08)   /* FIFO control (write)   [guess] */
#define BROM_UART_DLL            (BROM_UART_BASE + 0x00)   /* divisor low, DLAB = 1  [guess] */
#define BROM_UART_DLM            (BROM_UART_BASE + 0x04)   /* divisor high, DLAB = 1 [guess] */
#define BROM_UART_LCR            (BROM_UART_BASE + 0x0C)   /* line control, 0x80 = DLAB [guess] */
#define BROM_UART_MCR            (BROM_UART_BASE + 0x10)   /* modem control          [guess] */
#define BROM_UART_HIGHSPEED      (BROM_UART_BASE + 0x24)   /* [guess] */
#define BROM_UART_SAMPLE_COUNT   (BROM_UART_BASE + 0x28)   /* [guess] */
#define BROM_UART_SAMPLE_POINT   (BROM_UART_BASE + 0x2C)   /* [guess] */
#define BROM_UART_LSR            (BROM_UART_BASE + 0x14)   /* line status */
#define BROM_UART_LSR_THRE       (0x20)                    /* tx empty    */
#define BROM_UART_LSR_DR         (0x01)                    /* rx data ready          [guess] */
#define BROM_UART_LSR_TEMT       (0x40)                    /* transmitter idle       [guess] */

/* Free-running counter.  [dump] sub_FFF0AAF8 reads 0xA00C002C */
#define BROM_TIMER_BASE          (0xA00C0000)
#define BROM_TIMER_CTRL          (BROM_TIMER_BASE + 0x28)   /* [dump] 0 stop, 1/3 run */
#define BROM_TIMER_COUNT         (BROM_TIMER_BASE + 0x2C)

/* Watchdog block.  [dump] sub_FFF089DC writes 0x1971 to +0x08 */
#define BROM_WDT_BASE            (0xA0030000)
#define BROM_WDT_MODE            (BROM_WDT_BASE + 0x00)   /* bit 0: enable; writes carry the key */
#define BROM_WDT_RESTART         (BROM_WDT_BASE + 0x08)
#define BROM_WDT_STATUS          (BROM_WDT_BASE + 0x0C)   /* bits 14-15: last reset was a watchdog reset */
#define BROM_WDT_SWRST           (BROM_WDT_BASE + 0x1C)   /* software reset */
#define BROM_WDT_RESTART_KEY     (0x1971)
#define BROM_WDT_MODE_KEY        (0x2200)
#define BROM_WDT_SWRST_KEY       (0x1209)

/* Memory-region protection block (name is a [guess], addresses are [dump]).
 * The BROM programs 16 regions (start/end in 4 KB units, bit 8 = enabled) into
 * 0xA0540000+4*i / 0xA0540040+4*i, then sets the enable bits in the control
 * register.  A live read after boot gave 0x0000010D = 0xD | 0x100. */
#define BROM_MPU_CTRL            (0xA0530000)   /* bit 0: enabled; set via |= 0xD    */
#define BROM_MPU_MODE            (0xA0530004)   /* written with 3 or 0x13            */
#define BROM_MPU_STATUS(i)       (0xA0530008 + 4 * (i))   /* i = 0..7, cleared at setup */
#define BROM_MPU_MASK            (0xA053002C)   /* bit n: region n enabled           */
#define BROM_MPU_REGION_START(i) (0xA0540000 + 4 * (i))   /* i = 0..15 */
#define BROM_MPU_REGION_END(i)   (0xA0540040 + 4 * (i))

/* Configuration registers (addresses [dump], meaning [guess]).
 * 0xA01C0120 bit 7: protection wrappers do nothing when set (sub_FFF0A9D0);
 *            bit 8: read by sub_FFF0A9DA.
 * 0xA0110000 bits 0-3: boot configuration field (sub_FFF0A9EC). */
/* Clock registers used by the function-table entries (src/brom_ftab.c).  [dump] addresses, meaning [guess] */
#define BROM_CLK_A0010108        (0xA0010108)
#define BROM_CLK_A0170140        (0xA0170140)

#define BROM_HWCFG_BASE          (0xA01C0000)   /* bit 0: ready, bit 2: request (sub_FFF0A94C/A940) */
#define BROM_HWCFG_020           (BROM_HWCFG_BASE + 0x020)   /* bit 5 read by sub_FFF0A956 */
#define BROM_HWCFG_120           (BROM_HWCFG_BASE + 0x120)
#define BROM_HWCFG_130           (BROM_HWCFG_BASE + 0x130)   /* bit 10 read by sub_FFF06616 */
#define BROM_BOOTCFG             (0xA0110000)

#endif /* __BROM_REGS_H__ */
