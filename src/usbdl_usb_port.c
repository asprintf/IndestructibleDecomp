/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb_port.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   USB download port: start/stop of the ACM link, polling and the byte
 *   receive/send/flush used by the command loop.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "bl_UART_SW.h"
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_boot.h"
#include "br_bootimg.h"
#include "br_io.h"
#include "usbdl_usb_drv.h"
#include "usbdl_usb_resource.h"
#include "usbdl_usb.h"

/*****************************************************************************
 * Global variables
 *****************************************************************************/

/* This object's data, at 0x70005140 in SRAM . addresses */
usbd_ring_t g_usbd_tx;                           /* 0x70005140 */
usbd_ring_t g_usbd_rx;                           /* 0x70005184 */

/*****************************************************************************
 * Forward declarations
 *****************************************************************************/

extern void  bl_watchdogKick(void);

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Still waiting for the host?  Also refreshes the
              "configured" flag.
Input       : None
Output      : 1 while waiting, 0 on time-out
***********************************************************/
kal_uint32 usbdl_hostAlive(void)
{
   if (1 == usbdl_hostWait())
   {
      if (USBD_STATE_CONFIGURED == g_UsbDev.state)
      {
         g_usbdl_port.configured = 1;
      }
      else
      {
         g_usbdl_port.configured = 0;
      }
      return 1;
   }

   g_usbdl_port.configured = 0;
   return 0;
}
/**********************************************************
Description : Event log, hook, controller power on.
Input       : None
Output      : None
***********************************************************/
void usbdl_powerUp(void)
{
   usbdl_evtLogInit();
   usbdl_hookUp();
   usbhw_powerViaTable(1);
}
/**********************************************************
Description : Register the CDC-ACM interfaces and start the core.
Input       : attach -- 1: register and attach; else only start the core
Output      : None
Assumptions : Mode 1 registers three
              interfaces (communication, data, vendor bulk), mode 0 two
              (data first).  The fourth argument of usbd_addInterface
              is not stored by it.  The names are string literals: the ROM
              places them after the function and loads them with adr.
***********************************************************/
void usbdl_registerAcm(kal_uint32 attach)
{
   kal_uint8 mode = g_usbdl_port.mode;

   g_UsbDev.dev_info = (const kal_uint16 *)usbdl_getInfoFns()[0]();
   g_UsbAcm.str_tab = (const kal_uint32 *)usbdl_getInfoFns()[1]();

   if (1 == attach)
   {
      if (1 == mode)
      {
         usbd_addInterface("ACM COMMU.", usbacm_commInit, usbacm_commEnable, usbacm_commHook);
         usbd_addInterface("ACM DATA", usbacm_dataInit, usbacm_dataEnable, usbacm_dataHook);
         usbd_addInterface("ACM VIRTUALCOM", usbacm_vcomInit, usbacm_vcomEnable, usbacm_vcomHook);
      }
      else
      {
         usbd_addInterface("ACM DATA", usbacm_dataInit, usbacm_dataEnable, usbacm_dataHook);
         usbd_addInterface("ACM COMMU.", usbacm_commInit, usbacm_commEnable, usbacm_commHook);
      }

      usbd_setDevClass(2, 0, 0, *(const kal_uint16 *)g_UsbAcm.str_tab);
      usbd_init(1, 1, 1);
   }
   else
   {
      usbd_init(1, 1, 0);
   }
}
/**********************************************************
Description : Start the USB device and wait until the host has
              configured it (or the wait times out).
Input       : None
Output      : 1 when configured, 0 otherwise
Assumptions : Kicks the watchdog every
              5000 polls.  On success the line coding is 115200 8N1 and
              the data endpoints are enabled.
***********************************************************/
kal_uint32 usbdl_usbStart(void)
{
   kal_uint32 polls = 0;

   g_usbdl_port.mode       = (kal_uint8)usbdl_getComMode();
   g_usbd_tx.count     = 0;
   g_usbd_rx.count     = 0;
   g_UsbDev.state        = USBD_STATE_DEFAULT;
   g_usbdl_port.configured = 0;
   bl_watchdogKick();
   usbdl_registerAcm(1);

   while ((1 == usbdl_hostAlive()) && (g_UsbDev.state != USBD_STATE_CONFIGURED))
   {
      polls++;
      usbhw_isr();

      if (5000 == polls)
      {
         bl_watchdogKick();
         polls = 0;
      }
   }

   bl_watchdogKick();

   if (USBD_STATE_CONFIGURED != g_UsbDev.state)
   {
      return 0;
   }

   g_UsbAcm.lc.rate   = 115200;
   g_UsbAcm.lc.format = 0;
   g_UsbAcm.lc.parity = 0;
   g_UsbAcm.lc.bits   = 8;
   g_usbacm_opened    = 1;
   usbhw_txEpEnable(*g_UsbAcm.tx_ep, 1, 0, 1, 0);
   usbhw_rxEpEnable(*g_UsbAcm.rx_ep, 1, 0, 1, 0);
   return 1;
}
/**********************************************************
Description : Stop the USB device and power the controller down.
Input       : None
Output      : None
***********************************************************/
void usbdl_usbStop(void)
{
   usbdl_evtLog(12, 0);
   usbacm_clearPtrs2();
   usbd_clearInterfaces();
   usbd_clearDevClass();
   usbhw_powerViaTable(0);
   usbdl_hookDown();
   g_usbdl_port.configured = 0;
}

/* Unreferenced. */
kal_uint32 usbdl_ret0(void)
{
   return 0;
}
/**********************************************************
Description : Serve USB events once.
Input       : None
Output      : None
Assumptions : Wrapper of usbhw_isr;
              called while brom_bootFail waits.
***********************************************************/
void usbdl_poll(void)
{
   usbhw_isr();
}
/**********************************************************
Description : Drop whatever waits in the bulk OUT endpoint.
Input       : None
Output      : None
***********************************************************/
void usbdl_rxReset(void)
{
   kal_uint32 n = usbhw_rxCount(*g_UsbAcm.rx_ep);

   if (0 != n)
   {
      usbhw_readFifo(*g_UsbAcm.rx_ep, (kal_uint16)n, g_usbd_rx.buf);
      usbhw_rxClear(*g_UsbAcm.rx_ep);
   }

   g_usbd_rx.count = 0;
}
/**********************************************************
Description : Queue a byte for the host; a full 64-byte packet is sent
              at once and waited for.
Input       : value
Output      : None
Assumptions : Nothing happens unless the
              device is configured.  Event 9 logs the queue length.
***********************************************************/
void usbdl_sendByte(kal_uint32 value)
{
   kal_uint8 ep;

   if (USBD_STATE_CONFIGURED != g_UsbDev.state)
   {
      return;
   }

   g_usbd_tx.buf[g_usbd_tx.count] = (kal_uint8)value;
   g_usbd_tx.count++;
   usbdl_evtLog(9, g_usbd_tx.count);

   if (64 == g_usbd_tx.count)
   {
      ep = *g_UsbAcm.tx_ep;
      g_usbacm_flags.tx_done = 0;
      usbhw_writeFifo(ep, 64, g_usbd_tx.buf);
      usbhw_txReady(ep);

      while (0 == g_usbacm_flags.tx_done)
      {
         usbhw_isr();
      }

      g_usbd_tx.count = 0;
   }
}
/**********************************************************
Description : Send the queued bytes and wait until they are gone.
Input       : None
Output      : the device state when not configured, 3 when nothing was
              queued, else the tx-done flag
Assumptions : Installed as flush and
              drain of the USB transport.  Event 10 logs the length.
***********************************************************/
kal_int32 usbdl_flush(void)
{
   kal_uint8 ep;
   kal_int32 r = g_UsbDev.state;

   if ((USBD_STATE_CONFIGURED == r) && (0 != g_usbd_tx.count))
   {
      usbdl_evtLog(10, g_usbd_tx.count);
      ep = *g_UsbAcm.tx_ep;
      g_usbacm_flags.tx_done = 0;
      usbhw_writeFifo(ep, (kal_uint16)g_usbd_tx.count, g_usbd_tx.buf);
      usbhw_txReady(ep);

      while (0 == (r = g_usbacm_flags.tx_done))
      {
         usbhw_isr();
      }

      g_usbd_tx.count = 0;
   }

   return r;
}
/**********************************************************
Description : Take the next received byte from the buffer.
Input       : out -- receives the byte
Output      : 1 when a byte was taken, 0 when the buffer is empty
***********************************************************/
kal_uint32 usbdl_rxPop(kal_uint8 *out)
{
   kal_uint32 ret = 0;
   kal_uint32 i, j;

   if (0 < g_usbd_rx.count)
   {
      i = g_usbdl_port.rx_index;
      g_usbdl_port.rx_index = i + 1;
      /* FAKE MATCH: the copy j = i inside the index keeps the ROM's operand order of the
         address add (adds r0, r0, r2); j is just i */
      *out = g_usbd_rx.buf[j = i];
      ret = 1;
      if (g_usbd_rx.count == j + 1)
      {
         g_usbd_rx.count       = 0;
         g_usbdl_port.rx_index = 0;
      }
   }

   return ret;
}
/**********************************************************
Description : Wait for a byte from the host.
Input       : None
Output      : the byte
Assumptions : Event 11 logs the
              buffered count.
***********************************************************/
kal_int32 usbdl_recvByteBlocking(void)
{
   kal_uint8 byte = 0;

   while (0 == g_usbd_rx.count)
   {
      usbhw_isr();
   }

   usbdl_evtLog(11, g_usbd_rx.count);
   usbdl_rxPop(&byte);
   return byte;
}
/**********************************************************
Description : Poll once, then take a byte if one is there.
Input       : out
Output      : 1 when a byte was taken, else 0
***********************************************************/
kal_uint32 usbdl_recvBytePoll(kal_uint8 *out)
{
   usbhw_isr();
   return usbdl_rxPop(out);
}
