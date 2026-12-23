/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_regs.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Hardware registers (0xA0xxxxxx) seen in the BROM.
 *   0x7000xxxx is SRAM (BROM globals), not peripherals; see usbdl_usb.h.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_REGS_H__
#define __BR_REGS_H__

#include "br_sw_types.h"

#define DRV_Reg32(addr)          (*(volatile kal_uint32 *)(addr))
#define DRV_WriteReg32(addr,val) (*(volatile kal_uint32 *)(addr) = (kal_uint32)(val))
#define DRV_Reg16(addr)          (*(volatile kal_uint16 *)(addr))
#define DRV_WriteReg16(addr,val) (*(volatile kal_uint16 *)(addr) = (kal_uint16)(val))
#define DRV_Reg8(addr)           (*(volatile kal_uint8 *)(addr))
#define DRV_WriteReg8(addr,val)  (*(volatile kal_uint8 *)(addr) = (kal_uint8)(val))

/* Read-modify-write through a local (names as in the open-source MediaTek LK). */
#define DRV_SetBits32(addr,bits)   do { kal_uint32 drv_v_ = DRV_Reg32(addr); drv_v_ |= (bits); DRV_WriteReg32((addr), drv_v_); } while (0)
#define DRV_ClearBits32(addr,bits) do { kal_uint32 drv_v_ = DRV_Reg32(addr); drv_v_ &= ~(bits); DRV_WriteReg32((addr), drv_v_); } while (0)

/* UART used for the BROM log output. */
#define BROM_UART_BASE           (0xA0080000)
#define BROM_UART_THR            (BROM_UART_BASE + 0x00)   /* tx holding */
#define BROM_UART_RBR            (BROM_UART_BASE + 0x00)   /* rx buffer (read) */
#define BROM_UART_FCR            (BROM_UART_BASE + 0x08)   /* FIFO control (write) */
#define BROM_UART_DLL            (BROM_UART_BASE + 0x00)   /* divisor low, DLAB = 1 */
#define BROM_UART_DLM            (BROM_UART_BASE + 0x04)   /* divisor high, DLAB = 1 */
#define BROM_UART_LCR            (BROM_UART_BASE + 0x0C)   /* line control, 0x80 = DLAB */
#define BROM_UART_MCR            (BROM_UART_BASE + 0x10)   /* modem control */
#define BROM_UART_HIGHSPEED      (BROM_UART_BASE + 0x24)
#define BROM_UART_SAMPLE_COUNT   (BROM_UART_BASE + 0x28)
#define BROM_UART_SAMPLE_POINT   (BROM_UART_BASE + 0x2C)
#define BROM_UART_LSR            (BROM_UART_BASE + 0x14)   /* line status */
#define BROM_UART_LSR_THRE       (0x20)                    /* tx empty    */
#define BROM_UART_LSR_DR         (0x01)                    /* rx data ready */
#define BROM_UART_LSR_TEMT       (0x40)                    /* transmitter idle */

/* Free-running counter. */
#define BROM_TIMER_BASE          (0xA00C0000)
#define BROM_TIMER_CTRL          (BROM_TIMER_BASE + 0x28)   /* 0 stop, 1/3 run */
#define BROM_TIMER_COUNT         (BROM_TIMER_BASE + 0x2C)

/* Watchdog / reset generation unit. */
#define BROM_WDT_BASE            (0xA0030000)
#define BROM_WDT_MODE            (BROM_WDT_BASE + 0x00)   /* bit 0: enable; writes carry the key */
#define BROM_WDT_RESTART         (BROM_WDT_BASE + 0x08)
#define BROM_WDT_STATUS          (BROM_WDT_BASE + 0x0C)   /* bits 14-15: last reset was a watchdog reset */
#define BROM_WDT_SWRST           (BROM_WDT_BASE + 0x1C)   /* software reset */
#define BROM_WDT_RESTART_KEY     (0x1971)
#define BROM_WDT_MODE_KEY        (0x2200)
#define BROM_WDT_SWRST_KEY       (0x1209)
#define RGU_RETN_FLAG            (BROM_WDT_BASE + 0x0800)   /* bit 1: USBDL type, bit 2: by flag enable */
#define RGU_RETN_DAT0            (BROM_WDT_BASE + 0x0814)   /* USBDL timeout (seconds) */

/* L1 cache controller (BROM_MPU_CTRL) and memory protection unit (MPU).
 * 16 regions (start/end in 4 KB units, bit 8 = MPU_CACHEABLE, bits 5-7 = MPU_ATTR)
 * are programmed into MPU_PROT0..15 / MPU_PROT0_END..15_END, then enabled via
 * CACHE_CON (BROM_MPU_CTRL) and CACHE_EN / MPU_CHANNEL_EN (BROM_MPU_MASK).
 * CACHE_OP (BROM_CACHE_OP) triggers cache maintenance and CACHE_HCNT0L..CCNT1U
 * (BROM_MPU_STATUS) hold hit/cycle counters. */
#define BROM_MPU_CTRL            (0xA0530000)   /* CACHE_CON; bit 0 MCEN, 2 MPDEFEN, 3 CNTEN0, 8-9 CACHESIZE */
#define BROM_CACHE_OP            (0xA0530004)   /* CACHE_OP; 0x03 = CMDEN|OP_INVALL, 0x13 = CMDEN|OP_FLSALL  */
#define BROM_MPU_STATUS(i)       (0xA0530008 + 4 * (i))   /* CACHE_HCNT0L..CCNT1U, cleared at setup */
#define BROM_MPU_MASK            (0xA053002C)   /* CACHE_EN / MPU_CHANNEL_EN; bit n: region n enabled */
#define BROM_MPU_REGION_START(i) (0xA0540000 + 4 * (i))   /* MPU_PROT0..15 / MPU_RSTART */
#define BROM_MPU_REGION_END(i)   (0xA0540040 + 4 * (i))   /* MPU_PROT0_END..15_END / MPU_REND */

/* eFuse configuration block (BROM_HWCFG_BASE) and security engine (BROM_SECCTL).
 * BROM_HWCFG_120 bit 7: protection wrappers do nothing when set;
 *            bit 8: read by brom_efuseDisBootLevel.
 * BROM_BOOTCFG bits 0-3: boot configuration field. */
/* Clock registers used by the function-table entries (src/br_ftab.c). */
#define CONFIG_CLK_CON           (0xA0010108)   /* PLL_CLK_CONDC (bit 15: digital divider enable) */
#define PLL_CLK_CON              (0xA0170140)   /* PLL_UPLL_CON0 */
#define CONFIG_HW_MISC_224       (0xA0010224)   /* bit 6: POR/WDT-latched CMRST strap (2-COM USBDL, MT6260 Table 15/16) */
#define PMU_CHR_CON0             (0xA0700A00)
#define PMU_RGS_CHRDET           (0x0020)       /* bit 5: RGS_CHRDET */
#define RTC_BBPU                 (0xA0710000)   /* bit 6: CBUSY (RTC write busy) */

#define BROM_HWCFG_BASE          (0xA01C0000)   /* bit 0: ready, bit 2: request */
#define BROM_HWCFG_020           (BROM_HWCFG_BASE + 0x020)
#define BROM_HWCFG_120           (BROM_HWCFG_BASE + 0x120)
#define BROM_HWCFG_130           (BROM_HWCFG_BASE + 0x130)
#define BROM_BOOTCFG             (0xA0110000)

#endif /* __BR_REGS_H__ */
