/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbd_ep0.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   USB device core: device state, standard requests on endpoint 0, SETUP
 *   handling, endpoint-0 interrupt, bus reset and initialisation.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_log.h"
#include "usbdl_usb_drv.h"
#include "br_boot.h"
#include "usbdl_usb_resource.h"
#include "usbdl_usb.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define USBD_REQ_TYPE(s)         ((s)[0])

#define USBD_REQ(s)              ((s)[1])

#define USBD_WVALUE(s)           (((const kal_uint16 *)(s))[1])

#define USBD_WINDEX(s)           (((const kal_uint16 *)(s))[2])

#define USBD_WLENGTH(s)          (((const kal_uint16 *)(s))[3])

#define USBD_EP_MAXP(ep)         ((kal_uint16)((ep)->desc[4] | ((ep)->desc[5] << 8)))

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Clear the descriptor tables and the core state.
Input       : None
Output      : None
***********************************************************/
void usbd_clearState(void)
{
   kal_uint8 i = 0;

   memset(g_UsbDev.zero_14, 0, 16);

   while (i < 3)
   {
      memset(&g_UsbDev.iface[i], 0, sizeof(usbd_iface_t));
      i++;
   }

   i = 0;
   while (i < 2)
   {
      memset(&g_UsbDev.ep_in[i], 0, sizeof(usbd_ep_t));
      i++;
   }

   i = 0;
   while (i < 3)
   {
      memset(&g_UsbDev.ep_out[i], 0, sizeof(usbd_ep_t));
      i++;
   }

   i = 0;
   while (i < 1)
   {
      memset(&g_UsbDev.ep_intr[i], 0, sizeof(usbd_ep_t));
      i++;
   }

   i = 0;
   while (i < 10)
   {
      g_UsbDev.str[i] = 0;
      i++;
   }

   g_UsbDev.conf_buf      = 0;
   *(kal_uint32 *)&g_UsbDev.enabled = 0;     /* enabled, state, remote_wakeup, self_powered */
   g_UsbDev.config        = 0;
   g_UsbDev.alt           = 0;
   g_UsbDev.ep0_rx_cb     = 0;
   g_UsbDev.n_in          = 0;
   g_UsbDev.n_out         = 0;
   g_UsbDev.n_intr        = 0;
   g_UsbDev.n_iface       = 0;
   g_UsbDev.n_str         = 0;
}
/**********************************************************
Description : Install the handler for the next EP0 OUT data stage.
Input       : fn
Output      : None
***********************************************************/
void usbd_setEp0RxCb(usbd_rx_fn fn)
{
   g_UsbDev.ep0_rx_cb = fn;
}
/**********************************************************
Description : Start an EP0 IN data stage.
Input       : pXfer, pSetup, pData, nLen -- cut to wLength
Output      : None
Assumptions : The comparison with
              wLength is signed, as in the ROM.
***********************************************************/
void usbd_ep0Send(usbd_xfer_t *pXfer, const kal_uint8 *pSetup, const void *pData, kal_int32 nLen)
{
   kal_int32 wLength;

   pXfer->remain = nLen;
   pXfer->ptr    = (const kal_uint8 *)pData;

   wLength = USBD_WLENGTH(pSetup);
   if (wLength < nLen)
   {
      pXfer->remain = wLength;
   }

   g_UsbDev.ep0_state = USBD_EP0_TX_DATA;
}
/**********************************************************
Description : Back to the default state after a bus reset: program all
              endpoints, clear the request state, enable the interfaces.
Input       : None
Output      : None
***********************************************************/
void usbd_resetEps(void)
{
   kal_uint32 i;
   kal_uint32 bHi;
   kal_uint32 wMaxp;

   g_UsbDev.state = USBD_STATE_DEFAULT;

   for (i = 0; i < g_UsbDev.n_in; i = (kal_uint8)(i + 1))
   {
      bHi   = g_UsbDev.ep_in[i].desc[5];
      wMaxp = (kal_uint16)(bHi << 8);
      wMaxp |= g_UsbDev.ep_in[i].desc[4];
      usbhw_cfgTxEp(g_UsbDev.ep_in[i].desc[2] & ~0x80, wMaxp, 1);
      g_UsbDev.ep_in[i].word_1c = 0xFFFFFFFF;
   }

   for (i = 0; i < g_UsbDev.n_out; i = (kal_uint8)(i + 1))
   {
      bHi   = g_UsbDev.ep_out[i].desc[5];
      wMaxp = (kal_uint16)(bHi << 8);
      wMaxp |= g_UsbDev.ep_out[i].desc[4];
      usbhw_cfgRxEp(g_UsbDev.ep_out[i].desc[2] & ~0x80, wMaxp, 1);
      g_UsbDev.ep_out[i].word_1c = 0;
      g_UsbDev.ep_out[i].word_20 = 0;
   }

   for (i = 0; i < g_UsbDev.n_intr; i = (kal_uint8)(i + 1))
   {
      bHi   = g_UsbDev.ep_intr[i].desc[5];
      wMaxp = (kal_uint16)(bHi << 8);
      wMaxp |= g_UsbDev.ep_intr[i].desc[4];
      usbhw_cfgTxEp(g_UsbDev.ep_intr[i].desc[2] & ~0x80, wMaxp, 2);
      g_UsbDev.ep_intr[i].word_1c = 0xFFFFFFFF;
   }

   g_UsbDev.self_powered  = 0;
   g_UsbDev.remote_wakeup = 0;
   g_UsbDev.config        = 0;
   g_UsbDev.alt           = 0;
   g_UsbDev.ep0_state     = USBD_EP0_IDLE;
   g_UsbDev.xfer.addr     = 0xFF;

   usbd_enableInterfaces();
}
/**********************************************************
Description : Send the next EP0 IN packet (at most 64 bytes).
Input       : None
Output      : None
Assumptions : A full packet keeps the
              data stage open, a short one ends it.
***********************************************************/
void usbd_ep0TxData(void)
{
   kal_int32 nLen;

   if (g_UsbDev.xfer.remain <= 64)
   {
      nLen = g_UsbDev.xfer.remain;
      g_UsbDev.xfer.remain = 0;
   }
   else
   {
      nLen = 64;
      g_UsbDev.xfer.remain -= 64;
   }

   usbhw_writeFifo(0, (kal_uint16)nLen, g_UsbDev.xfer.ptr);
   g_UsbDev.xfer.ptr += nLen;

   if (nLen < 64)
   {
      g_UsbDev.ep0_state = USBD_EP0_IDLE;
      usbhw_ep0Ctrl(USBHW_EP0_TX_READY, 0, 1);
   }
   else
   {
      usbhw_ep0Ctrl(USBHW_EP0_TX_READY, 0, 0);
   }
}
/**********************************************************
Description : GET_STATUS.
Input       : pXfer, pSetup
Output      : 0 = handled, 1 = stall
Assumptions : For an interface the
              previous reply is sent again.
***********************************************************/
kal_uint32 usbd_getStatus(usbd_xfer_t *pXfer, const kal_uint8 *pSetup)
{
   kal_uint32 r = 0;
   kal_uint16 wIndex;

   switch (USBD_REQ_TYPE(pSetup))
   {
      case 0x80:
         g_usbd_status = (kal_uint16)((g_UsbDev.remote_wakeup << 1) | g_UsbDev.self_powered);
         usbd_ep0Send(pXfer, pSetup, (const void *)&g_usbd_status, 2);
         break;

      case 0x81:
         usbd_ep0Send(pXfer, pSetup, (const void *)&g_usbd_status, 2);
         break;

      case 0x82:
         wIndex = USBD_WINDEX(pSetup);

         if (0 != (wIndex & 0x80))
         {
            g_usbd_status = usbhw_isHalted(wIndex & 0xF, 0);
         }
         else
         {
            g_usbd_status = usbhw_isHalted(wIndex & 0xF, 1);
         }

         usbd_ep0Send(pXfer, pSetup, (const void *)&g_usbd_status, 2);
         break;

      default:
         r = 1;
         break;
   }

   return r;
}
/**********************************************************
Description : CLEAR_FEATURE / SET_FEATURE.
Input       : pSetup, bSet -- 1 for SET_FEATURE
Output      : 0 = handled, 1 = stall
Assumptions : Device: remote wake-up
              only.  Endpoint: ENDPOINT_HALT on IN 1..3 / OUT 1..2;
              wIndex 0 is accepted and ignored.
***********************************************************/
kal_uint32 usbd_feature(const kal_uint8 *pSetup, kal_uint32 bSet)
{
   kal_uint32 r = 0;
   kal_uint16 wIndex;

   switch (USBD_REQ_TYPE(pSetup))
   {
      case 0:
         if (1 == USBD_WVALUE(pSetup))
         {
            g_UsbDev.remote_wakeup = (kal_uint8)bSet;
         }
         else
         {
            r = 1;
         }
         break;
      case 2:
         if (0 == USBD_WVALUE(pSetup))
         {
            wIndex = USBD_WINDEX(pSetup);
            if (0 != wIndex)
            {
               if (0 != (wIndex & 0x80))
               {
                  if (((wIndex & 0xF) > 3) || (0 == (wIndex & 0xF)))
                  {
                     r = 1;
                  }
                  else
                  {
                     usbhw_setHalt(wIndex & 0xF, 0, bSet, 0);
                  }
               }
               else
               {
                  if (((wIndex & 0xF) > 2) || (0 == (wIndex & 0xF)))
                  {
                     r = 1;
                  }
                  else
                  {
                     usbhw_setHalt(wIndex & 0xF, 1, bSet, 0);
                  }
               }
            }
         }
         else
         {
            r = 1;
         }
         break;
      case 1:
      default:
         r = 1;
         break;
   }

   return r;
}
/**********************************************************
Description : GET_INTERFACE.
Input       : pXfer, pSetup
Output      : 0
***********************************************************/
kal_uint32 usbd_getInterface(usbd_xfer_t *pXfer, const kal_uint8 *pSetup)
{
   kal_uint32 status = 0;

   usbd_ep0Send(pXfer, pSetup, &g_UsbDev.alt, 1);
   return status;
}
/**********************************************************
Description : GET_CONFIGURATION.
Input       : pXfer, pSetup
Output      : 0 = handled, 1 = stall
Assumptions : In the addressed state the
              reply byte is taken from wValue (which must be 0).
***********************************************************/
kal_uint32 usbd_getConfiguration(usbd_xfer_t *pXfer, const kal_uint8 *pSetup)
{
   kal_uint32 status = 0;
   kal_uint8  bState = g_UsbDev.state;

   if ((USBD_STATE_ADDRESSED == bState) && (0 == USBD_WVALUE(pSetup)))
   {
      usbd_ep0Send(pXfer, pSetup, pSetup + 2, 1);
   }
   else if (USBD_STATE_CONFIGURED == bState)
   {
      usbd_ep0Send(pXfer, pSetup, &g_UsbDev.config, 1);
   }
   else
   {
      status = 1;
   }

   return status;
}
/**********************************************************
Description : SET_INTERFACE: only remembers the alternate setting.
Input       : pXfer -- unused, pSetup
Output      : 0
***********************************************************/
kal_uint32 usbd_setInterface(usbd_xfer_t *pXfer, const kal_uint8 *pSetup)
{
   kal_uint32 r = 0;

   (void)pXfer;
   g_UsbDev.alt = (kal_uint8)USBD_WVALUE(pSetup);
   return r;
}
/**********************************************************
Description : SET_CONFIGURATION.
Input       : pXfer -- unused, pSetup
Output      : 0 = handled, 1 = stall
***********************************************************/
kal_uint32 usbd_setConfiguration(usbd_xfer_t *pXfer, const kal_uint8 *pSetup)
{
   kal_uint32 r = 0;
   kal_uint32 wValue = USBD_WVALUE(pSetup) & 0xFF;

   (void)pXfer;

   if (USBD_STATE_DEFAULT == g_UsbDev.state)
   {
      return 1;
   }

   if (g_UsbDev.dev_desc[17] < wValue)
   {
      return 1;
   }

   if (0 == wValue)
   {
      g_UsbDev.state  = USBD_STATE_ADDRESSED;
      g_UsbDev.config = 0;
   }
   else
   {
      g_UsbDev.state  = USBD_STATE_CONFIGURED;
      g_UsbDev.config = (kal_uint8)wValue;
   }

   return r;
}
/**********************************************************
Description : GET_DESCRIPTOR: device, configuration, string.
Input       : pXfer, pSetup
Output      : 0 = handled, 1 = stall
***********************************************************/
kal_uint32 usbd_getDescriptor(usbd_xfer_t *pXfer, const kal_uint8 *pSetup)
{
   kal_uint32 r = 0;
   kal_uint32 nIndex;

   if (0x80 != USBD_REQ_TYPE(pSetup))
   {
      r = 1;
   }
   else
   {
      switch (USBD_WVALUE(pSetup) & 0xFF00)
      {
         case 0x100:
            usbd_ep0Send(pXfer, pSetup, g_UsbDev.dev_desc, 18);
            break;

         case 0x200:
            nIndex = USBD_WVALUE(pSetup) & 0xFF;

            if (g_UsbDev.dev_desc[17] <= nIndex)
            {
               r = 1;
            }
            else
            {
               usbd_ep0Send(pXfer, pSetup, g_UsbDev.conf_buf, ((const kal_uint16 *)g_UsbDev.conf_buf)[1]);
            }
            break;

         case 0x300:
            nIndex = USBD_WVALUE(pSetup) & 0xFF;

            if (g_UsbDev.n_str <= nIndex)
            {
               r = 1;
            }
            else
            {
               usbd_ep0Send(pXfer, pSetup, g_UsbDev.str[nIndex], g_UsbDev.str[nIndex][0]);
            }
            break;

         default:
            r = 1;
            break;
      }
   }

   return r;
}
/**********************************************************
Description : SET_ADDRESS.  The address is written at once; the state
              moves on in the status stage (usbd_ep0Isr).
Input       : pXfer, pSetup
Output      : 0 = handled, 1 = stall
***********************************************************/
kal_uint32 usbd_setAddress(usbd_xfer_t *pXfer, const kal_uint8 *pSetup)
{
   kal_uint32 status = 0;
   kal_uint32 bAddr;

   if (0 != USBD_REQ_TYPE(pSetup))
   {
      status = 1;
   }
   else if (g_UsbDev.state <= USBD_STATE_ADDRESSED)
   {
      bAddr = USBD_WVALUE(pSetup) & 0xFF;
      pXfer->addr = (kal_uint8)bAddr;

      if ((USBD_STATE_DEFAULT == g_UsbDev.state) && (bAddr <= 0x7F))
      {
         g_UsbDev.state = USBD_STATE_ADDR_PENDING;
         usbhw_setAddress(pXfer->addr, 0);
      }
      else
      {
         g_UsbDev.state = USBD_STATE_DEFAULT;
      }
   }
   else
   {
      status = 1;
   }

   return status;
}
/**********************************************************
Description : Dispatch a standard request and answer on EP0.
Input       : pXfer, pSetup
Output      : None
Assumptions : Unknown requests are
              logged (event 5) and stalled; SET_CONFIGURATION is logged
              as event 1.
***********************************************************/
void usbd_stdRequest(usbd_xfer_t *pXfer, const kal_uint8 *pSetup)
{
   kal_uint32 bStall;

   switch (USBD_REQ(pSetup))
   {
      case 5:  bStall = usbd_setAddress(pXfer, pSetup);        break;
      case 6:  bStall = usbd_getDescriptor(pXfer, pSetup);     break;
      case 9:
         usbdl_evtLog(1, USBD_WVALUE(pSetup));
         bStall = usbd_setConfiguration(pXfer, pSetup);
         break;
      case 11: bStall = usbd_setInterface(pXfer, pSetup);      break;
      case 8:  bStall = usbd_getConfiguration(pXfer, pSetup);  break;
      case 10: bStall = usbd_getInterface(pXfer, pSetup);      break;
      case 3:  bStall = usbd_feature(pSetup, 1);              break;
      case 1:  bStall = usbd_feature(pSetup, 0);              break;
      case 0:  bStall = usbd_getStatus(pXfer, pSetup);         break;
      case 12:                                    /* SYNCH_FRAME */
      default:
         usbdl_evtLog(5, USBD_WVALUE(pSetup));
         bStall = 1;
         break;
   }

   if (USBD_EP0_IDLE == g_UsbDev.ep0_state)
   {
      g_UsbDev.ep0_state = USBD_EP0_STATUS;
      usbhw_ep0Ctrl(USBHW_EP0_RX_DONE, bStall, 1);
   }
   else
   {
      usbhw_ep0Ctrl(USBHW_EP0_RX_DONE, bStall, 0);
   }
}
/**********************************************************
Description : A SETUP packet arrived: read it and dispatch.
Input       : None
Output      : None
Assumptions : Class requests 0x21/0xA1
              go to the interface named by the low byte of wIndex;
              everything else that is not standard is stalled.
***********************************************************/
void usbd_setup(void)
{
   kal_uint8 bType;
   usbd_req_fn pfnReq;

   usbhw_readFifo(0, 8, g_UsbDev.setup);
   switch (g_UsbDev.setup[0] & 0x60)
   {
      case 0:
         usbd_stdRequest(&g_UsbDev.xfer, g_UsbDev.setup);
         break;
      case 0x20:
         bType = g_UsbDev.setup[0];
         if ((0xA1 == bType) || (0x21 == bType))
         {
            pfnReq = g_UsbDev.iface[USBD_WINDEX(g_UsbDev.setup) & 0xFF].class_req;

            if (0 != pfnReq)
            {
               pfnReq(&g_UsbDev.xfer, g_UsbDev.setup);
            }
            else
            {
               usbhw_ep0Ctrl(USBHW_EP0_RX_DONE, 1, 0);
            }
         }
         else
         {
            usbhw_ep0Ctrl(USBHW_EP0_RX_DONE, 1, 0);
         }
         break;
      default:
         usbhw_ep0Ctrl(USBHW_EP0_RX_DONE, 1, 0);
         break;
   }
}
/**********************************************************
Description : EP0 OUT data stage: hand over to the installed handler.
Input       : None
Output      : None
Assumptions : Hangs when none is set.
***********************************************************/
void usbd_ep0RxData(void)
{
   if (0 != g_UsbDev.ep0_rx_cb)
   {
      g_UsbDev.ep0_rx_cb(&g_UsbDev.xfer);
   }
   else
   {
      for (;;)
      {
      }
   }
}
/**********************************************************
Description : EP0 interrupt: stall/setup-end handling, then the state
              machine.
Input       : None
Output      : None
***********************************************************/
void usbd_ep0Isr(void)
{
   kal_uint8 bSetupEnd;
   kal_uint8 bSentStall;

   usbhw_ep0Status(&bSetupEnd, &bSentStall);

   if (1 == bSentStall)
   {
      usbhw_ep0Ctrl(USBHW_EP0_CLR_STALL, 0, 0);
      g_UsbDev.ep0_state = USBD_EP0_IDLE;
   }

   if (1 == bSetupEnd)
   {
      usbhw_ep0Ctrl(USBHW_EP0_SETUP_END, 0, 0);
      g_UsbDev.ep0_state = USBD_EP0_IDLE;
   }

   if (USBD_EP0_IDLE == g_UsbDev.ep0_state)
   {
      if (0 != usbhw_ep0RxCount())
      {
         usbd_setup();
      }
   }
   else if (USBD_EP0_RX_DATA == g_UsbDev.ep0_state)
   {
      usbd_ep0RxData();
   }
   else if (USBD_EP0_STATUS == g_UsbDev.ep0_state)
   {
      if (USBD_STATE_ADDR_PENDING == g_UsbDev.state)
      {
         usbhw_setAddress(g_UsbDev.xfer.addr, 1);
         g_UsbDev.state = USBD_STATE_ADDRESSED;
      }

      g_UsbDev.ep0_state = USBD_EP0_IDLE;

      if (0 != usbhw_ep0RxCount())
      {
         usbhw_latchTxIntr();
         usbd_setup();
      }
   }

   if (USBD_EP0_TX_DATA == g_UsbDev.ep0_state)
   {
      usbd_ep0TxData();
   }
}
/**********************************************************
Description : Bus reset callback.
Input       : None
Output      : None
***********************************************************/
void usbd_onReset(void)
{
   kal_uint32 i;

   usbhw_clearHalts();
   usbhw_reinit();
   usbd_resetEps();

   for (i = 0; i < g_UsbDev.n_in; i = (kal_uint8)(i + 1))
   {
      if (0 != g_UsbDev.ep_in[i].reset_cb)
      {
         g_UsbDev.ep_in[i].reset_cb();
      }
   }

   for (i = 0; i < g_UsbDev.n_out; i = (kal_uint8)(i + 1))
   {
      if (0 != g_UsbDev.ep_out[i].reset_cb)
      {
         g_UsbDev.ep_out[i].reset_cb();
      }
   }

   for (i = 0; i < g_UsbDev.n_intr; i = (kal_uint8)(i + 1))
   {
      if (0 != g_UsbDev.ep_intr[i].reset_cb)
      {
         g_UsbDev.ep_intr[i].reset_cb();
      }
   }
}
/**********************************************************
Description : Set up the device core and build the descriptors.
Input       : unused0, unused1, bAttach -- 1 also attaches to the bus
Output      : None
***********************************************************/
void usbd_init(kal_uint32 unused0, kal_uint32 unused1, kal_uint32 bAttach)
{
   (void)unused0;
   (void)unused1;

   usbhw_resetCallbacks(0);
   usbd_clearState();
   usbacm_clearPtrs();
   g_UsbDev.enabled = 1;
   usbhw_setCallback(USBHW_CB_RESET, 0, usbd_onReset);
   usbhw_setCallback(USBHW_CB_EP0, 0, usbd_ep0Isr);
   usbd_buildDescriptors();

   if (1 == bAttach)
   {
      usbhw_setPowerReg();
      usbhw_reinit();
      usbd_resetEps();
      usbhw_pullupOn();
   }
   else
   {
      usbd_enableInterfaces();
   }
}
