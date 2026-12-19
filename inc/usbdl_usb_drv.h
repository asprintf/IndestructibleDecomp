/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb_drv.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   USB device controller (registers at 0xA0900000) and the interrupt
 *   callback block in SRAM at 0x700040EC.
 *
 * Source:
 * -------
 *   ROM 0xFFF03F0C .. 0xFFF04382, 0xFFF04DF8
 *   File name: [guess]
 *   Register offsets/values: [dump].  Register names follow the public
 *   Mentor "MUSB" register layout, which the access pattern matches
 *   (8-bit registers, INDEX selects the endpoint, FIFOs at +0x20) [guess].
 *
 *============================================================================
 ****************************************************************************/
#ifndef __USBDL_USB_DRV_H__
#define __USBDL_USB_DRV_H__

#include "br_sw_types.h"

/* Controller registers, all 8 bits wide.  [dump] offsets, [guess] names */
#define USB_BASE                 (0xA0900000)
#define USB_FADDR                (USB_BASE + 0x00)   /* function address        */
#define USB_POWER                (USB_BASE + 0x01)
#define USB_INTRTX               (USB_BASE + 0x02)   /* EP0/TX interrupt status */
#define USB_INTRRX               (USB_BASE + 0x04)   /* RX interrupt status     */
#define USB_INTRUSB              (USB_BASE + 0x06)   /* bus event status        */
#define USB_INTRTXE              (USB_BASE + 0x07)   /* EP0/TX interrupt enable */
#define USB_INTRRXE              (USB_BASE + 0x09)   /* RX interrupt enable     */
#define USB_INTRUSBE             (USB_BASE + 0x0B)   /* bus event enable        */
#define USB_INDEX                (USB_BASE + 0x0E)   /* selects the endpoint    */
#define USB_RSTCTRL              (USB_BASE + 0x0F)   /* written 0x80 then 0     */
#define USB_TXMAXP               (USB_BASE + 0x10)
#define USB_CSR0                 (USB_BASE + 0x11)   /* EP0 CSR; TXCSR for EP>0 */
#define USB_TXCSR                (USB_BASE + 0x11)
#define USB_TXCSR2               (USB_BASE + 0x12)
#define USB_RXMAXP               (USB_BASE + 0x13)
#define USB_RXCSR                (USB_BASE + 0x14)
#define USB_RXCSR2               (USB_BASE + 0x15)
#define USB_COUNT0               (USB_BASE + 0x16)   /* EP0 / RX byte count     */
#define USB_RXCOUNT              (USB_BASE + 0x16)
#define USB_FIFO(ep)             (USB_BASE + 0x20 + 4 * (ep))
#define USB_PHY_CTRL             (USB_BASE + 0x240)  /* bit 0: pull-up [guess]  */
#define USB_PHY_REG8C0           (0xA09108C0)
#define USB_PHY_REG8C4           (0xA09108C4)
#define USB_PDN_SET              (0xA0010314)        /* 16-bit, write 4 [guess] clock off */
#define USB_PDN_CLR              (0xA0010324)        /* 16-bit, write 4 [guess] clock on  */

/* INTRUSB bits */
#define USB_INTRUSB_SUSPEND      (0x01)
#define USB_INTRUSB_RESUME       (0x02)
#define USB_INTRUSB_RESET        (0x04)

/* CSR0 bits */
#define USB_CSR0_RXPKTRDY        (0x01)
#define USB_CSR0_TXPKTRDY        (0x02)
#define USB_CSR0_SENTSTALL       (0x04)
#define USB_CSR0_DATAEND         (0x08)
#define USB_CSR0_SETUPEND        (0x10)
#define USB_CSR0_SENDSTALL       (0x20)
#define USB_CSR0_SVDRXPKTRDY     (0x40)
#define USB_CSR0_SVDSETUPEND     (0x80)

/* usbhw_ep0Ctrl operations */
#define USBHW_EP0_RX_DONE        (0)    /* serviced RXPKTRDY            */
#define USBHW_EP0_TX_READY       (1)    /* TXPKTRDY                     */
#define USBHW_EP0_SETUP_END      (2)    /* serviced SETUPEND            */
#define USBHW_EP0_CLR_STALL      (3)    /* clear SENTSTALL              */

/* usbhw_setCallback kinds */
#define USBHW_CB_RESET           (0)
#define USBHW_CB_EP0             (3)
#define USBHW_CB_TX              (4)
#define USBHW_CB_RX              (5)

typedef void (*usbhw_cb_t)(void);

/* Interrupt state at 0x700040EC.  [dump] offsets */
typedef struct
{
   kal_uint8  suspended;                /* 0x700040EC                           */
   kal_uint8  pad_01[3];
   usbhw_cb_t intr_cb[4];               /* 0x700040F0 by USBHW_CB_RESET .. _EP0 */
   usbhw_cb_t tx_cb[3];                 /* 0x70004100 endpoints 1..3            */
   usbhw_cb_t rx_cb[2];                 /* 0x7000410C endpoints 1..2            */
   kal_uint8  tx_halt[3];               /* 0x70004114 endpoints 1..3            */
   kal_uint8  rx_halt[2];               /* 0x70004117 endpoints 1..2            */
   kal_uint8  unk_2d[0x13];             /* not used by the ROM                  */
   kal_uint8  tx_latch;                 /* 0x7000412C INTRTX copy, bit 0 dropped */
} usbhw_state_t;

extern usbhw_state_t g_usbhw;                  /* 0x700040EC */

#define g_usbhw_tx_latch         (g_usbhw.tx_latch)
#define g_usbhw_suspended        (g_usbhw.suspended)
#define g_usbhw_reset_cb         (g_usbhw.intr_cb[USBHW_CB_RESET])
#define g_usbhw_ep0_cb           (g_usbhw.intr_cb[USBHW_CB_EP0])
#define USBHW_TX_CB(ep)          (g_usbhw.tx_cb[(ep) - 1])
#define USBHW_RX_CB(ep)          (g_usbhw.rx_cb[(ep) - 1])
#define USBHW_TX_HALT(ep)        (g_usbhw.tx_halt[(ep) - 1])
#define USBHW_RX_HALT(ep)        (g_usbhw.rx_halt[(ep) - 1])

extern void       usbhw_assert(kal_uint32 ep, kal_uint32 dir, kal_uint32 line);   /* sub_FFF03F0C (empty) */
extern void       usbhw_resetCallbacks(kal_uint32 unused);                        /* sub_FFF03F0E */
extern void       usbhw_clearHalts(void);                                         /* sub_FFF03F42 */
extern void       usbhw_setCallback(kal_uint32 kind, kal_uint32 ep, usbhw_cb_t fn); /* sub_FFF03F66 */
extern kal_uint8  usbhw_isHalted(kal_uint32 ep, kal_uint32 dir);                  /* sub_FFF03FA8 */
extern void       usbhw_setPullup(kal_uint32 on);                                 /* sub_FFF03FCA */
extern void       usbhw_power(kal_uint32 on);                                     /* sub_FFF03FE6 */
extern void       usbhw_powerViaTable(kal_uint32 on);                             /* sub_FFF0404A */
extern void       usbhw_pullupOn(void);                                           /* sub_FFF04056 */
extern void       usbhw_setPowerReg(void);                                        /* sub_FFF0405A */
extern void       usbhw_enableEp0Intr(void);                                      /* sub_FFF04062 */
extern void       usbhw_resetIntrEnables(void);                                   /* sub_FFF04070 */
extern void       usbhw_reinit(void);                                             /* sub_FFF04080 */
extern void       usbhw_setAddress(kal_uint32 addr, kal_uint32 defer);            /* sub_FFF0409A */
extern void       usbhw_cfgTxEp(kal_uint32 ep, kal_uint32 maxp, kal_uint32 type); /* sub_FFF040A4 */
extern void       usbhw_cfgRxEp(kal_uint32 ep, kal_uint32 maxp, kal_uint32 type); /* sub_FFF040B4 */
extern void       usbhw_txEpEnable(kal_uint32 ep, kal_uint32 type, kal_uint32 disable, kal_uint32 a, kal_uint32 b); /* sub_FFF040C4 */
extern void       usbhw_rxEpEnable(kal_uint32 ep, kal_uint32 type, kal_uint32 disable, kal_uint32 a, kal_uint32 b); /* sub_FFF040FC */
extern void       usbhw_readFifoEx(kal_uint32 ep, kal_uint32 count, kal_uint8 *buf, kal_uint32 mode); /* sub_FFF04134 */
extern void       usbhw_readFifo(kal_uint32 ep, kal_uint32 count, kal_uint8 *buf);        /* sub_FFF0415E */
extern void       usbhw_writeFifo(kal_uint32 ep, kal_uint32 count, const kal_uint8 *buf); /* sub_FFF04162 */
extern void       usbhw_setHalt(kal_uint8 ep, kal_uint32 dir, kal_uint32 set, kal_uint32 unused); /* sub_FFF0418C */
extern void       usbhw_ep0Status(kal_uint8 *setup_end, kal_uint8 *sent_stall);   /* sub_FFF04208 */
extern void       usbhw_ep0Ctrl(kal_uint32 op, kal_uint32 stall, kal_uint32 end); /* sub_FFF04230 */
extern kal_uint32 usbhw_ep0RxCount(void);                                         /* sub_FFF04278 */
extern void       usbhw_txReady(kal_uint32 ep);                                   /* sub_FFF0428E */
extern kal_uint32 usbhw_rxCount(kal_uint32 ep);                                   /* sub_FFF042C4 */
extern void       usbhw_rxClear(kal_uint32 ep);                                   /* sub_FFF042E8 */
extern void       usbhw_latchTxIntr(void);                                        /* sub_FFF04306 */
extern void       usbhw_isr(void);                                                /* sub_FFF04314 */
extern void       usbhw_clockOff(kal_uint32 unused);                              /* sub_FFF04370 */
extern void       usbhw_clockOn(kal_uint32 unused);                               /* sub_FFF04378 */
extern void       usbhw_phyHook(kal_uint32 on);                                   /* sub_FFF04382 (empty) */
extern kal_uint32 brom_waitA0710Idle(kal_uint32 us);                              /* sub_FFF04DF8 */

/* Time helpers in ROM (ARM). */
extern kal_uint32 bl_usToTicks(kal_uint32 us);                                    /* sub_FFF0AB4C */
extern void       bl_delayUs(kal_uint32 us);                                      /* sub_FFF0ABD8 */
extern void       brom_ftabCall5(kal_uint32 arg);                                 /* sub_FFF004B8 */

#endif /* __USBDL_USB_DRV_H__ */
