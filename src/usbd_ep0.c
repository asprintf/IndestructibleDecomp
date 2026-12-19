/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbd_ep0.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   USB device core: device state, standard requests on endpoint 0, SETUP
 *   handling, endpoint-0 interrupt, bus reset and initialisation.
 *
 * Source:
 * -------
 *   ROM 0xFFF03814 .. 0xFFF03F0B, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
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

#define USBD_REQ_TYPE(s)         ((s)[0])

#define USBD_REQ(s)              ((s)[1])

#define USBD_WVALUE(s)           (((const kal_uint16 *)(s))[1])

#define USBD_WINDEX(s)           (((const kal_uint16 *)(s))[2])

#define USBD_WLENGTH(s)          (((const kal_uint16 *)(s))[3])

#define USBD_EP_MAXP(ep)         ((kal_uint16)((ep)->desc[4] | ((ep)->desc[5] << 8)))

/**********************************************************
Description : Clear the descriptor tables and the core state.
Input       : None
Output      : None
Assumptions : was sub_FFF03814 (0xFFF03814).
***********************************************************/
void usbd_clearState(void)
{
   kal_uint8 i = 0;

   memset(g_usbd.zero_14, 0, 16);

   while (i < 3)
   {
      __rt_memclr_w(&g_usbd.iface[i], sizeof(usbd_iface_t));
      i++;
   }

   i = 0;
   while (i < 2)
   {
      __rt_memclr_w(&g_usbd.ep_in[i], sizeof(usbd_ep_t));
      i++;
   }

   i = 0;
   while (i < 3)
   {
      __rt_memclr_w(&g_usbd.ep_out[i], sizeof(usbd_ep_t));
      i++;
   }

   i = 0;
   while (i < 1)
   {
      __rt_memclr_w(&g_usbd.ep_intr[i], sizeof(usbd_ep_t));
      i++;
   }

   i = 0;
   while (i < 10)
   {
      g_usbd.str[i] = 0;
      i++;
   }

   g_usbd.conf_buf      = 0;
   *(kal_uint32 *)&g_usbd.enabled = 0;     /* enabled, state, remote_wakeup, self_powered */
   g_usbd.config        = 0;
   g_usbd.alt           = 0;
   g_usbd.ep0_rx_cb     = 0;
   g_usbd.n_in          = 0;
   g_usbd.n_out         = 0;
   g_usbd.n_intr        = 0;
   g_usbd.n_iface       = 0;
   g_usbd.n_str         = 0;
}
/**********************************************************
Description : Install the handler for the next EP0 OUT data stage.
Input       : fn
Output      : None
Assumptions : was sub_FFF038CE (0xFFF038CE).
***********************************************************/
void usbd_setEp0RxCb(usbd_rx_fn fn)
{
   g_usbd.ep0_rx_cb = fn;
}
/**********************************************************
Description : Start an EP0 IN data stage.
Input       : xfer, setup, data, len -- cut to wLength
Output      : None
Assumptions : was sub_FFF038D4 (0xFFF038D4).  The comparison with
              wLength is signed, as in the ROM.
***********************************************************/
void usbd_ep0Send(usbd_xfer_t *xfer, const kal_uint8 *setup, const void *data, kal_int32 len)
{
   kal_int32 wlength;

   xfer->remain = len;
   xfer->ptr    = (const kal_uint8 *)data;

   wlength = USBD_WLENGTH(setup);
   if (wlength < len)
   {
      xfer->remain = wlength;
   }

   g_usbd.ep0_state = USBD_EP0_TX_DATA;
}
/**********************************************************
Description : Back to the default state after a bus reset: program all
              endpoints, clear the request state, enable the interfaces.
Input       : None
Output      : None
Assumptions : was sub_FFF038EA (0xFFF038EA).
***********************************************************/
void usbd_resetEps(void)
{
   kal_uint32 i;
   kal_uint32 hi;
   kal_uint32 maxp;

   g_usbd.state = USBD_STATE_DEFAULT;

   for (i = 0; i < g_usbd.n_in; i = (kal_uint8)(i + 1))
   {
      hi   = g_usbd.ep_in[i].desc[5];
      maxp = (kal_uint16)(hi << 8);
      maxp |= g_usbd.ep_in[i].desc[4];
      usbhw_cfgTxEp(g_usbd.ep_in[i].desc[2] & ~0x80, maxp, 1);
      g_usbd.ep_in[i].word_1c = 0xFFFFFFFF;
   }

   for (i = 0; i < g_usbd.n_out; i = (kal_uint8)(i + 1))
   {
      hi   = g_usbd.ep_out[i].desc[5];
      maxp = (kal_uint16)(hi << 8);
      maxp |= g_usbd.ep_out[i].desc[4];
      usbhw_cfgRxEp(g_usbd.ep_out[i].desc[2] & ~0x80, maxp, 1);
      g_usbd.ep_out[i].word_1c = 0;
      g_usbd.ep_out[i].word_20 = 0;
   }

   for (i = 0; i < g_usbd.n_intr; i = (kal_uint8)(i + 1))
   {
      hi   = g_usbd.ep_intr[i].desc[5];
      maxp = (kal_uint16)(hi << 8);
      maxp |= g_usbd.ep_intr[i].desc[4];
      usbhw_cfgTxEp(g_usbd.ep_intr[i].desc[2] & ~0x80, maxp, 2);
      g_usbd.ep_intr[i].word_1c = 0xFFFFFFFF;
   }

   g_usbd.self_powered  = 0;
   g_usbd.remote_wakeup = 0;
   g_usbd.config        = 0;
   g_usbd.alt           = 0;
   g_usbd.ep0_state     = USBD_EP0_IDLE;
   g_usbd.xfer.addr     = 0xFF;

   usbd_enableInterfaces();
}
/**********************************************************
Description : Send the next EP0 IN packet (at most 64 bytes).
Input       : None
Output      : None
Assumptions : was sub_FFF039C2 (0xFFF039C2).  A full packet keeps the
              data stage open, a short one ends it.
***********************************************************/
void usbd_ep0TxData(void)
{
   kal_int32 n;

   if (g_usbd.xfer.remain <= 64)
   {
      n = g_usbd.xfer.remain;
      g_usbd.xfer.remain = 0;
   }
   else
   {
      n = 64;
      g_usbd.xfer.remain -= 64;
   }

   usbhw_writeFifo(0, (kal_uint16)n, g_usbd.xfer.ptr);
   g_usbd.xfer.ptr += n;

   if (n < 64)
   {
      g_usbd.ep0_state = USBD_EP0_IDLE;
      usbhw_ep0Ctrl(USBHW_EP0_TX_READY, 0, 1);
   }
   else
   {
      usbhw_ep0Ctrl(USBHW_EP0_TX_READY, 0, 0);
   }
}
/**********************************************************
Description : GET_STATUS.
Input       : xfer, setup
Output      : 0 = handled, 1 = stall
Assumptions : was sub_FFF03A14 (0xFFF03A14).  For an interface the
              previous reply is sent again.
***********************************************************/
kal_uint32 usbd_getStatus(usbd_xfer_t *xfer, const kal_uint8 *setup)
{
   kal_uint32 r = 0;
   kal_uint16 index;

   switch (USBD_REQ_TYPE(setup))
   {
      case 0x80:
         g_usbd_status = (kal_uint16)((g_usbd.remote_wakeup << 1) | g_usbd.self_powered);
         usbd_ep0Send(xfer, setup, (const void *)&g_usbd_status, 2);
         break;

      case 0x81:
         usbd_ep0Send(xfer, setup, (const void *)&g_usbd_status, 2);
         break;

      case 0x82:
         index = USBD_WINDEX(setup);

         if (0 != (index & 0x80))
         {
            g_usbd_status = usbhw_isHalted(index & 0xF, 0);
         }
         else
         {
            g_usbd_status = usbhw_isHalted(index & 0xF, 1);
         }

         usbd_ep0Send(xfer, setup, (const void *)&g_usbd_status, 2);
         break;

      default:
         r = 1;
         break;
   }

   return r;
}
/**********************************************************
Description : CLEAR_FEATURE / SET_FEATURE.
Input       : setup, set -- 1 for SET_FEATURE
Output      : 0 = handled, 1 = stall
Assumptions : was sub_FFF03A88 (0xFFF03A88).  Device: remote wake-up
              only.  Endpoint: ENDPOINT_HALT on IN 1..3 / OUT 1..2;
              wIndex 0 is accepted and ignored.
***********************************************************/
kal_uint32 usbd_feature(const kal_uint8 *setup, kal_uint32 set)
{
   kal_uint32 r = 0;
   kal_uint16 index;

   switch (USBD_REQ_TYPE(setup))
   {
      case 0:
         if (1 == USBD_WVALUE(setup))
         {
            g_usbd.remote_wakeup = (kal_uint8)set;
         }
         else
         {
            r = 1;
         }
         break;
      case 2:
         if (0 == USBD_WVALUE(setup))
         {
            index = USBD_WINDEX(setup);
            if (0 != index)
            {
               if (0 != (index & 0x80))
               {
                  if (((index & 0xF) > 3) || (0 == (index & 0xF)))
                  {
                     r = 1;
                  }
                  else
                  {
                     usbhw_setHalt(index & 0xF, 0, set, 0);
                  }
               }
               else
               {
                  if (((index & 0xF) > 2) || (0 == (index & 0xF)))
                  {
                     r = 1;
                  }
                  else
                  {
                     usbhw_setHalt(index & 0xF, 1, set, 0);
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
Input       : xfer, setup
Output      : 0
Assumptions : was sub_FFF03AFC (0xFFF03AFC).
***********************************************************/
kal_uint32 usbd_getInterface(usbd_xfer_t *xfer, const kal_uint8 *setup)
{
   kal_uint32 status = 0;

   usbd_ep0Send(xfer, setup, &g_usbd.alt, 1);
   return status;
}
/**********************************************************
Description : GET_CONFIGURATION.
Input       : xfer, setup
Output      : 0 = handled, 1 = stall
Assumptions : was sub_FFF03B0E (0xFFF03B0E).  In the addressed state the
              reply byte is taken from wValue (which must be 0).
***********************************************************/
kal_uint32 usbd_getConfiguration(usbd_xfer_t *xfer, const kal_uint8 *setup)
{
   kal_uint32 status = 0;
   kal_uint8  state  = g_usbd.state;

   if ((USBD_STATE_ADDRESSED == state) && (0 == USBD_WVALUE(setup)))
   {
      usbd_ep0Send(xfer, setup, setup + 2, 1);
   }
   else if (USBD_STATE_CONFIGURED == state)
   {
      usbd_ep0Send(xfer, setup, &g_usbd.config, 1);
   }
   else
   {
      status = 1;
   }

   return status;
}
/**********************************************************
Description : SET_INTERFACE: only remembers the alternate setting.
Input       : xfer -- unused, setup
Output      : 0
Assumptions : was sub_FFF03B42 (0xFFF03B42).
***********************************************************/
kal_uint32 usbd_setInterface(usbd_xfer_t *xfer, const kal_uint8 *setup)
{
   kal_uint32 r = 0;

   (void)xfer;
   g_usbd.alt = (kal_uint8)USBD_WVALUE(setup);
   return r;
}
/**********************************************************
Description : SET_CONFIGURATION.
Input       : xfer -- unused, setup
Output      : 0 = handled, 1 = stall
Assumptions : was sub_FFF03B4E (0xFFF03B4E).
***********************************************************/
kal_uint32 usbd_setConfiguration(usbd_xfer_t *xfer, const kal_uint8 *setup)
{
   kal_uint32 r = 0;
   kal_uint32 value = USBD_WVALUE(setup) & 0xFF;

   (void)xfer;

   if (USBD_STATE_DEFAULT == g_usbd.state)
   {
      return 1;
   }

   if (g_usbd.dev_desc[17] < value)
   {
      return 1;
   }

   if (0 == value)
   {
      g_usbd.state  = USBD_STATE_ADDRESSED;
      g_usbd.config = 0;
   }
   else
   {
      g_usbd.state  = USBD_STATE_CONFIGURED;
      g_usbd.config = (kal_uint8)value;
   }

   return r;
}
/**********************************************************
Description : GET_DESCRIPTOR: device, configuration, string.
Input       : xfer, setup
Output      : 0 = handled, 1 = stall
Assumptions : was sub_FFF03B8E (0xFFF03B8E).
***********************************************************/
kal_uint32 usbd_getDescriptor(usbd_xfer_t *xfer, const kal_uint8 *setup)
{
   kal_uint32 r = 0;
   kal_uint32 index;

   if (0x80 != USBD_REQ_TYPE(setup))
   {
      r = 1;
   }
   else
   {
      switch (USBD_WVALUE(setup) & 0xFF00)
      {
         case 0x100:
            usbd_ep0Send(xfer, setup, g_usbd.dev_desc, 18);
            break;

         case 0x200:
            index = USBD_WVALUE(setup) & 0xFF;

            if (g_usbd.dev_desc[17] <= index)
            {
               r = 1;
            }
            else
            {
               usbd_ep0Send(xfer, setup, g_usbd.conf_buf, ((const kal_uint16 *)g_usbd.conf_buf)[1]);
            }
            break;

         case 0x300:
            index = USBD_WVALUE(setup) & 0xFF;

            if (g_usbd.n_str <= index)
            {
               r = 1;
            }
            else
            {
               usbd_ep0Send(xfer, setup, g_usbd.str[index], g_usbd.str[index][0]);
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
Input       : xfer, setup
Output      : 0 = handled, 1 = stall
Assumptions : was sub_FFF03C18 (0xFFF03C18).
***********************************************************/
kal_uint32 usbd_setAddress(usbd_xfer_t *xfer, const kal_uint8 *setup)
{
   kal_uint32 status = 0;
   kal_uint32 addr;

   if (0 != USBD_REQ_TYPE(setup))
   {
      status = 1;
   }
   else if (g_usbd.state <= USBD_STATE_ADDRESSED)
   {
      addr = USBD_WVALUE(setup) & 0xFF;
      xfer->addr = (kal_uint8)addr;

      if ((USBD_STATE_DEFAULT == g_usbd.state) && (addr <= 0x7F))
      {
         g_usbd.state = USBD_STATE_ADDR_PENDING;
         usbhw_setAddress(xfer->addr, 0);
      }
      else
      {
         g_usbd.state = USBD_STATE_DEFAULT;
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
Input       : xfer, setup
Output      : None
Assumptions : was sub_FFF03C5A (0xFFF03C5A).  Unknown requests are
              logged (event 5) and stalled; SET_CONFIGURATION is logged
              as event 1.
***********************************************************/
void usbd_stdRequest(usbd_xfer_t *xfer, const kal_uint8 *setup)
{
   kal_uint32 stall;

   switch (USBD_REQ(setup))
   {
      case 5:  stall = usbd_setAddress(xfer, setup);         break;
      case 6:  stall = usbd_getDescriptor(xfer, setup);      break;
      case 9:
         usbdl_evtLog(1, USBD_WVALUE(setup));
         stall = usbd_setConfiguration(xfer, setup);
         break;
      case 11: stall = usbd_setInterface(xfer, setup);       break;
      case 8:  stall = usbd_getConfiguration(xfer, setup);   break;
      case 10: stall = usbd_getInterface(xfer, setup);       break;
      case 3:  stall = usbd_feature(setup, 1);               break;
      case 1:  stall = usbd_feature(setup, 0);               break;
      case 0:  stall = usbd_getStatus(xfer, setup);          break;
      case 12:                                    /* SYNCH_FRAME */
      default:
         usbdl_evtLog(5, USBD_WVALUE(setup));
         stall = 1;
         break;
   }

   if (USBD_EP0_IDLE == g_usbd.ep0_state)
   {
      g_usbd.ep0_state = USBD_EP0_STATUS;
      usbhw_ep0Ctrl(USBHW_EP0_RX_DONE, stall, 1);
   }
   else
   {
      usbhw_ep0Ctrl(USBHW_EP0_RX_DONE, stall, 0);
   }
}
/**********************************************************
Description : A SETUP packet arrived: read it and dispatch.
Input       : None
Output      : None
Assumptions : was sub_FFF03D10 (0xFFF03D10).  Class requests 0x21/0xA1
              go to the interface named by the low byte of wIndex;
              everything else that is not standard is stalled.
***********************************************************/
void usbd_setup(void)
{
   kal_uint8 type;
   usbd_req_fn fn;

   usbhw_readFifo(0, 8, g_usbd.setup);
   switch (g_usbd.setup[0] & 0x60)
   {
      case 0:
         usbd_stdRequest(&g_usbd.xfer, g_usbd.setup);
         break;
      case 0x20:
         type = g_usbd.setup[0];
         if ((0xA1 == type) || (0x21 == type))
         {
            fn = g_usbd.iface[USBD_WINDEX(g_usbd.setup) & 0xFF].class_req;

            if (0 != fn)
            {
               fn(&g_usbd.xfer, g_usbd.setup);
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
Assumptions : was sub_FFF03D8A (0xFFF03D8A).  Hangs when none is set.
***********************************************************/
void usbd_ep0RxData(void)
{
   if (0 != g_usbd.ep0_rx_cb)
   {
      g_usbd.ep0_rx_cb(&g_usbd.xfer);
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
Assumptions : was sub_FFF03DA2 (0xFFF03DA2).
***********************************************************/
void usbd_ep0Isr(void)
{
   kal_uint8 setup_end;
   kal_uint8 sent_stall;

   usbhw_ep0Status(&setup_end, &sent_stall);

   if (1 == sent_stall)
   {
      usbhw_ep0Ctrl(USBHW_EP0_CLR_STALL, 0, 0);
      g_usbd.ep0_state = USBD_EP0_IDLE;
   }

   if (1 == setup_end)
   {
      usbhw_ep0Ctrl(USBHW_EP0_SETUP_END, 0, 0);
      g_usbd.ep0_state = USBD_EP0_IDLE;
   }

   if (USBD_EP0_IDLE == g_usbd.ep0_state)
   {
      if (0 != usbhw_ep0RxCount())
      {
         usbd_setup();
      }
   }
   else if (USBD_EP0_RX_DATA == g_usbd.ep0_state)
   {
      usbd_ep0RxData();
   }
   else if (USBD_EP0_STATUS == g_usbd.ep0_state)
   {
      if (USBD_STATE_ADDR_PENDING == g_usbd.state)
      {
         usbhw_setAddress(g_usbd.xfer.addr, 1);
         g_usbd.state = USBD_STATE_ADDRESSED;
      }

      g_usbd.ep0_state = USBD_EP0_IDLE;

      if (0 != usbhw_ep0RxCount())
      {
         usbhw_latchTxIntr();
         usbd_setup();
      }
   }

   if (USBD_EP0_TX_DATA == g_usbd.ep0_state)
   {
      usbd_ep0TxData();
   }
}
/**********************************************************
Description : Bus reset callback.
Input       : None
Output      : None
Assumptions : was sub_FFF03E34 (0xFFF03E34).
***********************************************************/
void usbd_onReset(void)
{
   kal_uint32 i;

   usbhw_clearHalts();
   usbhw_reinit();
   usbd_resetEps();

   for (i = 0; i < g_usbd.n_in; i = (kal_uint8)(i + 1))
   {
      if (0 != g_usbd.ep_in[i].reset_cb)
      {
         g_usbd.ep_in[i].reset_cb();
      }
   }

   for (i = 0; i < g_usbd.n_out; i = (kal_uint8)(i + 1))
   {
      if (0 != g_usbd.ep_out[i].reset_cb)
      {
         g_usbd.ep_out[i].reset_cb();
      }
   }

   for (i = 0; i < g_usbd.n_intr; i = (kal_uint8)(i + 1))
   {
      if (0 != g_usbd.ep_intr[i].reset_cb)
      {
         g_usbd.ep_intr[i].reset_cb();
      }
   }
}
/**********************************************************
Description : Set up the device core and build the descriptors.
Input       : unused0, unused1, attach -- 1 also attaches to the bus
Output      : None
Assumptions : was sub_FFF03EB0 (0xFFF03EB0).
***********************************************************/
void usbd_init(kal_uint32 unused0, kal_uint32 unused1, kal_uint32 attach)
{
   (void)unused0;
   (void)unused1;

   usbhw_resetCallbacks(0);
   usbd_clearState();
   usbacm_clearPtrs();
   g_usbd.enabled = 1;
   usbhw_setCallback(USBHW_CB_RESET, 0, usbd_onReset);
   usbhw_setCallback(USBHW_CB_EP0, 0, usbd_ep0Isr);
   usbd_buildDescriptors();

   if (1 == attach)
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
