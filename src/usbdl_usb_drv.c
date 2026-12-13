/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb_drv.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   USB device controller access: endpoint set-up, FIFOs, EP0 control,
 *   halt flags, power/clock, and the polled interrupt dispatcher.
 *
 * Source:
 * -------
 *   ROM 0xFFF03F0C .. 0xFFF04382, 0xFFF04DF8
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *   The ROM writes some CSRs twice in a row and reads the interrupt
 *   status registers once after power-up without using the values;
 *   both are kept.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_regs.h"
#include "br_boot.h"
#include "bl_UART_SW.h"
#include "bl_time_stamp_util.h"
#include "usbdl_usb_drv.h"

typedef void (*usbhw_power_fn)(kal_uint32 on);

/**********************************************************
Description : Parameter check hook (empty in the ROM).
Input       : ep, dir, line -- what was checked and where
Output      : None
Assumptions : was nullsub_8 (0xFFF03F0C).  Probably an assert that was
              compiled out; the callers still pass the arguments.
***********************************************************/
void usbhw_assert(kal_uint32 ep, kal_uint32 dir, kal_uint32 line)
{
   (void)ep;
   (void)dir;
   (void)line;
}

/**********************************************************
Description : Forget all interrupt callbacks and halt flags.
Input       : None
Output      : None
Assumptions : was sub_FFF03F0E (0xFFF03F0E).
***********************************************************/
void usbhw_resetCallbacks(void)
{
   kal_uint32 i;

   g_usbhw_suspended = 0;
   g_usbhw_reset_cb  = 0;
   g_usbhw_ep0_cb    = 0;

   for (i = 0; i < 3; i++)
   {
      USBHW_TX_CB(i + 1)   = 0;
      USBHW_TX_HALT(i + 1) = 0;
   }

   for (i = 0; i < 2; i++)
   {
      USBHW_RX_CB(i + 1)   = 0;
      USBHW_RX_HALT(i + 1) = 0;
   }
}

/**********************************************************
Description : Clear the suspend flag and all halt flags.
Input       : None
Output      : None
Assumptions : was sub_FFF03F42 (0xFFF03F42).
***********************************************************/
void usbhw_clearHalts(void)
{
   kal_uint32 i;

   g_usbhw_suspended = 0;

   for (i = 0; i < 3; i++)
   {
      USBHW_TX_HALT(i + 1) = 0;
   }

   for (i = 0; i < 2; i++)
   {
      USBHW_RX_HALT(i + 1) = 0;
   }
}

/**********************************************************
Description : Install an interrupt callback.
Input       : kind -- USBHW_CB_RESET / _EP0 / _TX / _RX, others ignored
              ep   -- endpoint number (TX/RX only)
              fn   -- callback
Output      : None
Assumptions : was sub_FFF03F66 (0xFFF03F66).
***********************************************************/
void usbhw_setCallback(kal_uint32 kind, kal_uint32 ep, usbhw_cb_t fn)
{
   if (USBHW_CB_RESET == kind)
   {
      g_usbhw_reset_cb = fn;
   }
   else if (USBHW_CB_EP0 == kind)
   {
      g_usbhw_ep0_cb = fn;
   }
   else if (USBHW_CB_TX == kind)
   {
      usbhw_assert(ep, 0, 0xC0);
      USBHW_TX_CB(ep) = fn;
   }
   else if (USBHW_CB_RX == kind)
   {
      usbhw_assert(ep, 1, 0xC4);
      USBHW_RX_CB(ep) = fn;
   }
}

/**********************************************************
Description : Halt flag of an endpoint.
Input       : ep, dir -- 0 = TX (IN), otherwise RX (OUT)
Output      : the flag byte
Assumptions : was sub_FFF03FA8 (0xFFF03FA8).
***********************************************************/
kal_uint8 usbhw_isHalted(kal_uint32 ep, kal_uint32 dir)
{
   usbhw_assert(ep, dir, 0xCD);

   if (0 == dir)
   {
      return USBHW_TX_HALT(ep);
   }

   return USBHW_RX_HALT(ep);
}

/**********************************************************
Description : Switch bit 0 of the PHY control register.
Input       : on -- 1 sets the bit, anything else clears it
Output      : None
Assumptions : was sub_FFF03FCA (0xFFF03FCA).  Probably the D+ pull-up
              (set last when the device is ready) [guess].
***********************************************************/
void usbhw_setPullup(kal_uint32 on)
{
   if (1 == on)
   {
      DRV_WriteReg8(USB_PHY_CTRL, DRV_Reg8(USB_PHY_CTRL) | 1);
   }
   else
   {
      DRV_WriteReg8(USB_PHY_CTRL, (DRV_Reg8(USB_PHY_CTRL) >> 1) << 1);
   }
}

/**********************************************************
Description : Power the USB block up or down.
Input       : on -- 0 = down, otherwise up
Output      : None
Assumptions : was sub_FFF03FE6 (0xFFF03FE6).  Entry 6 of the function
              table at 0x70004060 (called via usbhw_powerViaTable).
***********************************************************/
void usbhw_power(kal_uint32 on)
{
   if (0 != on)
   {
      brom_ftabCall5(1);
      usbhw_clockOn(0);
      usbhw_phyHook(1);
      bl_delayUs(50);
      (void)DRV_Reg8(USB_INTRUSB);           /* read to clear [guess] */
      (void)DRV_Reg8(USB_INTRTX);
      (void)DRV_Reg8(USB_INTRRX);
      DRV_WriteReg32(USB_PHY_REG8C4, DRV_Reg32(USB_PHY_REG8C4) & ~0x8000);
      DRV_WriteReg32(USB_PHY_REG8C0, DRV_Reg32(USB_PHY_REG8C0) | 0x800);
      bl_delayUs(2000);
   }
   else
   {
      usbhw_setPullup(0);
      DRV_WriteReg32(USB_PHY_REG8C0, DRV_Reg32(USB_PHY_REG8C0) & ~0x800);
      usbhw_phyHook(0);
      usbhw_clockOff(0);
      brom_ftabCall5(0);
   }
}

/**********************************************************
Description : Call entry 6 of the function table (usbhw_power).
Input       : on
Output      : None
Assumptions : was sub_FFF0404A (0xFFF0404A).
***********************************************************/
void usbhw_powerViaTable(kal_uint32 on)
{
   ((usbhw_power_fn)g_brom_func_table->fn2_7[4])(on);
}

/**********************************************************
Description : Set the pull-up bit.
Input       : None
Output      : None
Assumptions : was sub_FFF04056 (0xFFF04056).
***********************************************************/
void usbhw_pullupOn(void)
{
   usbhw_setPullup(1);
}

/**********************************************************
Description : Write 0x11 to the POWER register.
Input       : None
Output      : None
Assumptions : was sub_FFF0405A (0xFFF0405A).
***********************************************************/
void usbhw_setPowerReg(void)
{
   DRV_WriteReg8(USB_POWER, 0x11);
}

/**********************************************************
Description : Enable the EP0 interrupt.
Input       : None
Output      : None
Assumptions : was sub_FFF04062 (0xFFF04062).
***********************************************************/
void usbhw_enableEp0Intr(void)
{
   DRV_WriteReg8(USB_INTRTXE, DRV_Reg8(USB_INTRTXE) | 1);
}

/**********************************************************
Description : Disable all endpoint interrupts, enable the bus events
              suspend/resume/reset.
Input       : None
Output      : None
Assumptions : was sub_FFF04070 (0xFFF04070).  INTRUSBE is written 0
              and then 7, as in the ROM.
***********************************************************/
void usbhw_resetIntrEnables(void)
{
   DRV_WriteReg8(USB_INTRTXE, 0);
   DRV_WriteReg8(USB_INTRRXE, 0);
   DRV_WriteReg8(USB_INTRUSBE, 0);
   DRV_WriteReg8(USB_INTRUSBE, 7);
}

/**********************************************************
Description : Re-initialise the controller after a bus reset.
Input       : None
Output      : None
Assumptions : was sub_FFF04080 (0xFFF04080).
***********************************************************/
void usbhw_reinit(void)
{
   DRV_WriteReg8(USB_RSTCTRL, 0x80);
   DRV_WriteReg8(USB_RSTCTRL, 0);
   DRV_WriteReg8(USB_POWER, 0x11);
   usbhw_resetIntrEnables();
   usbhw_enableEp0Intr();
}

/**********************************************************
Description : Program the function address.
Input       : addr, defer -- nothing is written unless defer == 0
Output      : None
Assumptions : was sub_FFF0409A (0xFFF0409A).
***********************************************************/
void usbhw_setAddress(kal_uint32 addr, kal_uint32 defer)
{
   if (0 == defer)
   {
      DRV_WriteReg8(USB_FADDR, addr);
   }
}

/**********************************************************
Description : Configure a TX (IN) endpoint.
Input       : ep, maxp -- max packet size, type -- unused
Output      : None
Assumptions : was sub_FFF040A4 (0xFFF040A4).
***********************************************************/
void usbhw_cfgTxEp(kal_uint32 ep, kal_uint32 maxp, kal_uint32 type)
{
   (void)type;
   DRV_WriteReg8(USB_INDEX, ep);
   DRV_WriteReg8(USB_TXCSR, 0x48);
   DRV_WriteReg8(USB_TXMAXP, maxp);
}

/**********************************************************
Description : Configure an RX (OUT) endpoint.
Input       : ep, maxp -- max packet size, type -- unused
Output      : None
Assumptions : was sub_FFF040B4 (0xFFF040B4).
***********************************************************/
void usbhw_cfgRxEp(kal_uint32 ep, kal_uint32 maxp, kal_uint32 type)
{
   (void)type;
   DRV_WriteReg8(USB_INDEX, ep);
   DRV_WriteReg8(USB_RXCSR, 0x90);
   DRV_WriteReg8(USB_RXMAXP, maxp);
}

/**********************************************************
Description : Enable or disable a TX endpoint and its interrupt.
Input       : ep, type -- unused, disable -- 1 disables
Output      : None
Assumptions : was sub_FFF040C4 (0xFFF040C4).
***********************************************************/
void usbhw_txEpEnable(kal_uint32 ep, kal_uint32 type, kal_uint32 disable)
{
   kal_uint8 bit = (kal_uint8)(1 << ep);

   (void)type;
   DRV_WriteReg8(USB_INDEX, ep);

   if (1 == disable)
   {
      DRV_WriteReg8(USB_INTRTXE, DRV_Reg8(USB_INTRTXE) & ~bit);
      DRV_WriteReg8(USB_TXCSR, 0x48);
      DRV_WriteReg8(USB_TXCSR, 0x48);
      DRV_WriteReg8(USB_TXCSR2, 0);
      DRV_WriteReg8(USB_TXCSR2, 0x90);
   }
   else
   {
      DRV_WriteReg8(USB_TXCSR, 0x48);
      DRV_WriteReg8(USB_TXCSR, 0x48);
      DRV_WriteReg8(USB_TXCSR2, 0);
      DRV_WriteReg8(USB_INTRTXE, DRV_Reg8(USB_INTRTXE) | bit);
   }
}

/**********************************************************
Description : Enable or disable an RX endpoint and its interrupt.
Input       : ep, type -- unused, disable -- 1 disables
Output      : None
Assumptions : was sub_FFF040FC (0xFFF040FC).
***********************************************************/
void usbhw_rxEpEnable(kal_uint32 ep, kal_uint32 type, kal_uint32 disable)
{
   kal_uint8 bit = (kal_uint8)(1 << ep);

   (void)type;
   DRV_WriteReg8(USB_INDEX, ep);

   if (1 == disable)
   {
      DRV_WriteReg8(USB_INTRRXE, DRV_Reg8(USB_INTRRXE) & ~bit);
      DRV_WriteReg8(USB_RXCSR, 0x90);
      DRV_WriteReg8(USB_RXCSR, 0x90);
      DRV_WriteReg8(USB_RXCSR2, 0);
      DRV_WriteReg8(USB_RXCSR2, 0xA0);
   }
   else
   {
      DRV_WriteReg8(USB_RXCSR, 0x90);
      DRV_WriteReg8(USB_RXCSR, 0x90);
      DRV_WriteReg8(USB_RXCSR2, 0);
      DRV_WriteReg8(USB_INTRRXE, DRV_Reg8(USB_INTRRXE) | bit);
   }
}

/**********************************************************
Description : Read bytes from an endpoint FIFO.
Input       : ep, count, buf
Output      : None
Assumptions : was sub_FFF0415E (0xFFF0415E).  Hangs when count != 0
              and buf is NULL.  The count is truncated to 16 bits after
              the first byte, as in the ROM.
***********************************************************/
void usbhw_readFifo(kal_uint32 ep, kal_uint32 count, kal_uint8 *buf)
{
   volatile kal_uint8 *fifo;

   if ((0 != count) && (0 == buf))
   {
      for (;;)
      {
      }
   }

   DRV_WriteReg8(USB_INDEX, ep);
   fifo = (volatile kal_uint8 *)USB_FIFO(ep);

   while (0 != count)
   {
      *buf++ = *fifo;
      count = (kal_uint16)(count - 1);
   }
}

/**********************************************************
Description : Write bytes into an endpoint FIFO.
Input       : ep, count, buf
Output      : None
Assumptions : was sub_FFF04162 (0xFFF04162).  Same checks as
              usbhw_readFifo.
***********************************************************/
void usbhw_writeFifo(kal_uint32 ep, kal_uint32 count, const kal_uint8 *buf)
{
   volatile kal_uint8 *fifo;

   if ((0 != count) && (0 == buf))
   {
      for (;;)
      {
      }
   }

   DRV_WriteReg8(USB_INDEX, ep);
   fifo = (volatile kal_uint8 *)USB_FIFO(ep);

   while (0 != count)
   {
      *fifo = *buf++;
      count = (kal_uint16)(count - 1);
   }
}

/**********************************************************
Description : Set or clear the halt (stall) state of an endpoint.
Input       : ep, dir -- 1 = RX, otherwise TX; set -- 1 sets
Output      : None
Assumptions : was sub_FFF0418C (0xFFF0418C).
***********************************************************/
void usbhw_setHalt(kal_uint32 ep, kal_uint32 dir, kal_uint32 set)
{
   kal_uint8 v;

   usbhw_assert(ep, dir, 0x4CD);

   if (1 == set)
   {
      DRV_WriteReg8(USB_INDEX, ep);

      if (1 == dir)
      {
         v = (kal_uint8)(DRV_Reg8(USB_RXCSR) | 0x20 | 0x90);
         DRV_WriteReg8(USB_RXCSR, v);
         DRV_WriteReg8(USB_RXCSR, v);
         USBHW_RX_HALT(ep) = 1;
      }
      else
      {
         v = (kal_uint8)(DRV_Reg8(USB_TXCSR) | 0x10 | 0x48);
         DRV_WriteReg8(USB_TXCSR, v);
         DRV_WriteReg8(USB_TXCSR, v);
         USBHW_TX_HALT(ep) = 1;
      }
   }
   else
   {
      DRV_WriteReg8(USB_INDEX, ep);

      if (1 == dir)
      {
         v = (kal_uint8)((DRV_Reg8(USB_RXCSR) & ~0x20) | 0x90);
         DRV_WriteReg8(USB_RXCSR, v);
         DRV_WriteReg8(USB_RXCSR, v);
         USBHW_RX_HALT(ep) = 0;
      }
      else
      {
         v = (kal_uint8)((DRV_Reg8(USB_TXCSR) & ~0x10) | 0x48);
         DRV_WriteReg8(USB_TXCSR, v);
         DRV_WriteReg8(USB_TXCSR, v);
         USBHW_TX_HALT(ep) = 0;
      }
   }
}

/**********************************************************
Description : Read the EP0 SETUPEND and SENTSTALL flags.
Input       : setup_end, sent_stall -- receive 1 or 0
Output      : None
Assumptions : was sub_FFF04208 (0xFFF04208).
***********************************************************/
void usbhw_ep0Status(kal_uint8 *setup_end, kal_uint8 *sent_stall)
{
   kal_uint8 csr;

   DRV_WriteReg8(USB_INDEX, 0);
   csr = DRV_Reg8(USB_CSR0);
   *sent_stall = (kal_uint8)((0 != (csr & USB_CSR0_SENTSTALL)) ? 1 : 0);
   *setup_end  = (kal_uint8)((0 != (csr & USB_CSR0_SETUPEND)) ? 1 : 0);
}

/**********************************************************
Description : EP0 handshake.
Input       : op    -- USBHW_EP0_* ; other values act like TX_READY
              stall -- 1 adds SENDSTALL, end -- 1 adds DATAEND
Output      : None
Assumptions : was sub_FFF04230 (0xFFF04230).
***********************************************************/
void usbhw_ep0Ctrl(kal_uint32 op, kal_uint32 stall, kal_uint32 end)
{
   kal_uint8 v;

   if (USBHW_EP0_CLR_STALL == op)
   {
      DRV_WriteReg8(USB_INDEX, 0);
      DRV_WriteReg8(USB_CSR0, DRV_Reg8(USB_CSR0) & ~USB_CSR0_SENTSTALL);
      return;
   }

   if (USBHW_EP0_SETUP_END == op)
   {
      DRV_WriteReg8(USB_INDEX, 0);
      DRV_WriteReg8(USB_CSR0, USB_CSR0_SVDSETUPEND);
      return;
   }

   v = (USBHW_EP0_RX_DONE == op) ? USB_CSR0_SVDRXPKTRDY : USB_CSR0_TXPKTRDY;

   if (1 == stall)
   {
      v |= USB_CSR0_SENDSTALL;
   }

   if (1 == end)
   {
      v |= USB_CSR0_DATAEND;
   }

   DRV_WriteReg8(USB_INDEX, 0);
   DRV_WriteReg8(USB_CSR0, v);
}

/**********************************************************
Description : Bytes waiting in the EP0 FIFO.
Input       : None
Output      : COUNT0 when RXPKTRDY is set, else 0
Assumptions : was sub_FFF04278 (0xFFF04278).
***********************************************************/
kal_uint32 usbhw_ep0RxCount(void)
{
   DRV_WriteReg8(USB_INDEX, 0);

   if (0 != (DRV_Reg8(USB_CSR0) & USB_CSR0_RXPKTRDY))
   {
      return DRV_Reg8(USB_COUNT0);
   }

   return 0;
}

/**********************************************************
Description : Mark the TX FIFO of an endpoint as ready to send.
Input       : ep
Output      : None
Assumptions : was sub_FFF0428E (0xFFF0428E).
***********************************************************/
void usbhw_txReady(kal_uint32 ep)
{
   usbhw_assert(ep, 0, 0x658);
   DRV_WriteReg8(USB_INDEX, ep);
   DRV_WriteReg8(USB_TXCSR, 1);
}

/**********************************************************
Description : Bytes waiting in an RX endpoint.
Input       : ep
Output      : RXCOUNT when RXPKTRDY is set, else 0
Assumptions : was sub_FFF042C4 (0xFFF042C4).
***********************************************************/
kal_uint32 usbhw_rxCount(kal_uint32 ep)
{
   kal_uint32 count = 0;

   usbhw_assert(ep, 1, 0x673);
   DRV_WriteReg8(USB_INDEX, ep);

   if (0 != (DRV_Reg8(USB_RXCSR) & 1))
   {
      count = DRV_Reg8(USB_RXCOUNT);
   }

   return count;
}

/**********************************************************
Description : Release the RX FIFO of an endpoint.
Input       : ep
Output      : None
Assumptions : was sub_FFF042E8 (0xFFF042E8).
***********************************************************/
void usbhw_rxClear(kal_uint32 ep)
{
   usbhw_assert(ep, 1, 0x673 + 30);
   DRV_WriteReg8(USB_INDEX, ep);
   DRV_WriteReg8(USB_RXCSR, 0);
}

/**********************************************************
Description : Keep a copy of INTRTX without the EP0 bit.
Input       : None
Output      : None
Assumptions : was sub_FFF04306 (0xFFF04306).
***********************************************************/
void usbhw_latchTxIntr(void)
{
   g_usbhw_tx_latch = (kal_uint8)((DRV_Reg8(USB_INTRTX) >> 1) << 1);
}

/**********************************************************
Description : Poll the controller and run the interrupt callbacks.
Input       : None
Output      : None
Assumptions : was sub_FFF04314 (0xFFF04314).  Status registers are read
              once, in the order INTRUSB, INTRTX, INTRRX.  Only EP0, TX 1
              and RX 1 are served.  The ROM returns a leftover value that
              no caller uses.
***********************************************************/
void usbhw_isr(void)
{
   kal_uint8 usb = DRV_Reg8(USB_INTRUSB);
   kal_uint8 tx  = DRV_Reg8(USB_INTRTX);
   kal_uint8 rx  = DRV_Reg8(USB_INTRRX);

   if (0 == (usb | tx | rx))
   {
      return;
   }

   if (0 != (usb & USB_INTRUSB_RESUME))
   {
      g_usbhw_suspended = 0;
   }

   if (0 != (usb & USB_INTRUSB_RESET))
   {
      usbhw_reinit();
      g_usbhw_reset_cb();
   }

   if (0 != (tx & 1))
   {
      g_usbhw_ep0_cb();
   }

   if (0 != (tx & 2))
   {
      USBHW_TX_CB(1)();
   }

   if (0 != (rx & 2))
   {
      USBHW_RX_CB(1)();
   }

   if (0 != (usb & USB_INTRUSB_SUSPEND))
   {
      g_usbhw_suspended = 1;
   }
}

/**********************************************************
Description : Gate the USB clock off.
Input       : unused
Output      : None
Assumptions : was sub_FFF04370 (0xFFF04370).  Register meaning [guess].
***********************************************************/
void usbhw_clockOff(kal_uint32 unused)
{
   (void)unused;
   DRV_WriteReg16(USB_PDN_SET, 4);
}

/**********************************************************
Description : Gate the USB clock on.
Input       : unused
Output      : None
Assumptions : was sub_FFF04378 (0xFFF04378).  Register meaning [guess].
***********************************************************/
void usbhw_clockOn(kal_uint32 unused)
{
   (void)unused;
   DRV_WriteReg16(USB_PDN_CLR, 4);
}

/**********************************************************
Description : PHY hook (empty in the ROM).
Input       : on
Output      : None
Assumptions : was nullsub_9 (0xFFF04382).
***********************************************************/
void usbhw_phyHook(kal_uint32 on)
{
   (void)on;
}

/**********************************************************
Description : Wait until bit 6 of the half-word at 0xA0710000 clears.
Input       : us -- time-out in microseconds
Output      : 1 when clear, 0 on time-out
Assumptions : was sub_FFF04DF8 (0xFFF04DF8).  Called from 0xFFF04E24
              (outside the USB code); the block is unknown.
***********************************************************/
kal_uint32 brom_waitA0710Idle(kal_uint32 us)
{
   kal_uint32 ticks = bl_usToTicks(us);
   kal_uint32 start = bl_getTick();

   while (0 != (DRV_Reg16(0xA0710000) & 0x40))
   {
      if (bl_isTimeout(start, ticks))
      {
         return 0;
      }
   }

   return 1;
}
