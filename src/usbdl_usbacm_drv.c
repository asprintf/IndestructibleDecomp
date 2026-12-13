/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usbacm_drv.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   CDC-ACM function: communication interface (interrupt IN endpoint,
 *   class requests), data interface (bulk IN/OUT) and an optional
 *   second bulk pair ("ACM VIRTUALCOM") used in mode 1.
 *
 * Source:
 * -------
 *   ROM 0xFFF04960 .. 0xFFF04DF3
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *   Quirk kept: usbacm_vcomInit installs its endpoint reset callbacks on
 *   the records of the data interface, not on its own.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "usbdl_usb_drv.h"
#include "usbdl_usb_resource.h"
#include "usbdl_usb.h"

/**********************************************************
Description : Convert CDC line coding to the UART form.
Input       : src -- dwDTERate, bCharFormat, bParityType, bDataBits
              dst -- rate, data bits, stop (format + 1), parity
Output      : None
Assumptions : was sub_FFF04960 (0xFFF04960).
***********************************************************/
void usbacm_lineCodingToUart(const kal_uint8 *src, kal_uint8 *dst)
{
   *(kal_uint32 *)dst = *(const kal_uint32 *)src;
   dst[5] = (kal_uint8)(src[4] + 1);
   dst[6] = src[5];
   dst[4] = src[6];
}

/**********************************************************
Description : Data stage of SET_LINE_CODING.
Input       : xfer -- unused
Output      : None
Assumptions : was sub_FFF04974 (0xFFF04974).
***********************************************************/
void usbacm_setLineCodingDone(usbd_xfer_t *xfer)
{
   kal_uint32 n = usbhw_ep0RxCount();

   (void)xfer;

   if (0 != n)
   {
      usbhw_readFifo(0, (kal_uint16)n, (kal_uint8 *)&g_usbacm.lc_rate);
      usbacm_lineCodingToUart((const kal_uint8 *)&g_usbacm.lc_rate, (kal_uint8 *)&g_usbacm.uart_rate);
      g_usbd.ep0_state = USBD_EP0_STATUS;
      usbhw_ep0Ctrl(USBHW_EP0_RX_DONE, 0, 1);
   }
}

/**********************************************************
Description : CDC class requests of the communication interface.
Input       : xfer, setup
Output      : None
Assumptions : was sub_FFF049A8 (0xFFF049A8).  SET_LINE_CODING (0x20),
              GET_LINE_CODING (0x21), SET_CONTROL_LINE_STATE (0x22) and
              SEND_BREAK (0x23) are accepted; any other request hangs.
***********************************************************/
void usbacm_classRequest(usbd_xfer_t *xfer, const kal_uint8 *setup)
{
   switch (setup[1])
   {
      case 0x20:
         usbd_setEp0RxCb(usbacm_setLineCodingDone);
         g_usbd.ep0_state = USBD_EP0_RX_DATA;
         break;

      case 0x21:
         usbd_ep0Send(xfer, setup, &g_usbacm.lc_rate, 7);
         break;

      case 0x22:
      case 0x23:
         break;

      default:
         for (;;)
         {
         }
   }

   if (USBD_EP0_IDLE != g_usbd.ep0_state)
   {
      usbhw_ep0Ctrl(USBHW_EP0_RX_DONE, 0, 0);
   }
   else
   {
      g_usbd.ep0_state = USBD_EP0_STATUS;
      usbhw_ep0Ctrl(USBHW_EP0_RX_DONE, 0, 1);
   }
}

/**********************************************************
Description : Create the communication interface and its interrupt IN
              endpoint.
Input       : name
Output      : None
Assumptions : was sub_FFF04A00 (0xFFF04A00).  The union and call
              management descriptors name the data interface (1 in
              mode 1, else g_usbacm.data_ifnum as it is at this time).
***********************************************************/
void usbacm_commInit(const kal_char *name)
{
   kal_uint8 mode = g_usbacm.mode;
   kal_uint8 ifnum;
   kal_uint8 epnum;
   usbd_iface_t *iface;
   usbd_ep_t *ep;
   kal_uint8 *d;

   g_usbacm.comm_if  = usbd_allocIface(&ifnum);
   ep                = usbd_allocIntrEp(&epnum);
   g_usbacm.intr_rec = ep;
   iface = g_usbacm.comm_if;

   iface->name      = name;
   iface->desc_len  = 28;
   ep->desc_len     = 7;
   iface->ep[0]     = ep;
   iface->class_req = usbacm_classRequest;

   d = iface->desc;
   d[0] = 9;                      /* interface descriptor */
   d[1] = 4;
   d[2] = ifnum;
   d[3] = 0;
   d[4] = 1;
   d[5] = 2;
   d[6] = 2;
   d[7] = 1;
   d[8] = usbd_addString((const kal_uint8 *)g_usbacm.str_tab[1]);
   d[9]  = 5;                     /* header */
   d[10] = 0x24;
   d[11] = 0;
   *(kal_uint16 *)&d[12] = 0x110;
   d[14] = 4;                     /* abstract control management */
   d[15] = 0x24;
   d[16] = 2;
   d[17] = 0x0F;
   d[18] = 5;                     /* union */
   d[19] = 0x24;
   d[20] = 6;
   d[21] = ifnum;
   d[22] = (1 == mode) ? 1 : g_usbacm.data_ifnum;
   d[23] = 5;                     /* call management */
   d[24] = 0x24;
   d[25] = 1;
   d[26] = 3;
   d[27] = (1 == mode) ? 1 : g_usbacm.data_ifnum;

   usbhw_setCallback(USBHW_CB_TX, epnum, 0);

   ep = g_usbacm.intr_rec;
   ep->reset_cb = 0;
   ep->desc[0]  = 7;
   ep->desc[1]  = 5;
   ep->desc[2]  = (kal_uint8)(epnum | 0x80);
   ep->desc[3]  = 3;
   ep->desc[4]  = 16;
   ep->desc[5]  = 0;
   ep->desc[6]  = 1;
   ep->ep_num   = epnum;
   ep->word_1c  = 0xFFFFFFFF;
}

/**********************************************************
Description : Enable the communication interface.
Input       : None
Output      : None
Assumptions : was sub_FFF04AF6 (0xFFF04AF6).
***********************************************************/
void usbacm_commEnable(void)
{
   g_usbacm.intr_ep = &g_usbacm.intr_rec->ep_num;
}

/**********************************************************
Description : Unused hook of the communication interface (empty).
Input       : None
Output      : None
Assumptions : was nullsub_19 (0xFFF04B02).
***********************************************************/
void usbacm_commHook(void)
{
}

/**********************************************************
Description : Bus reset: select the data OUT endpoint, drop rx data.
Input       : None
Output      : None
Assumptions : was sub_FFF04B04 (0xFFF04B04).
***********************************************************/
void usbacm_dataRxReset(void)
{
   g_usbacm.rx_ep   = &g_usbacm.data_out->ep_num;
   g_usbd.rx_count = 0;
}

/**********************************************************
Description : RX interrupt: take a packet when the buffer is empty.
Input       : None
Output      : None
Assumptions : was sub_FFF04B16 (0xFFF04B16).
***********************************************************/
void usbacm_dataRx(void)
{
   if (0 == g_usbd.rx_count)
   {
      g_usbd.rx_count = usbhw_rxCount(*g_usbacm.rx_ep);
      usbhw_readFifo(*g_usbacm.rx_ep, (kal_uint16)g_usbd.rx_count, g_usbd.rx_buf);
      usbhw_rxClear(*g_usbacm.rx_ep);
   }
}

/**********************************************************
Description : Bus reset: select the data IN endpoint, drop tx data.
Input       : None
Output      : None
Assumptions : was sub_FFF04B48 (0xFFF04B48).
***********************************************************/
void usbacm_dataTxReset(void)
{
   g_usbacm.tx_ep   = &g_usbacm.data_in->ep_num;
   g_usbd.tx_count = 0;
}

/**********************************************************
Description : TX interrupt: the last packet was sent.
Input       : None
Output      : None
Assumptions : was sub_FFF04B5A (0xFFF04B5A).
***********************************************************/
void usbacm_dataTxDone(void)
{
   g_usbacm.tx_done = 1;
}

/**********************************************************
Description : Create the data interface with a bulk IN/OUT pair.
Input       : name
Output      : None
Assumptions : was sub_FFF04B64 (0xFFF04B64).
***********************************************************/
void usbacm_dataInit(const kal_char *name)
{
   kal_uint8 mode = g_usbacm.mode;
   kal_uint8 ifnum;
   kal_uint8 in_num;
   kal_uint8 out_num;
   usbd_iface_t *iface;
   usbd_ep_t *in;
   usbd_ep_t *out;

   g_usbacm.data_if    = usbd_allocIface(&ifnum);
   g_usbacm.data_ifnum = ifnum;
   g_usbacm.data_in    = usbd_allocInEp(&in_num);
   g_usbacm.data_out   = usbd_allocOutEp(&out_num);
   iface = g_usbacm.data_if;
   in    = g_usbacm.data_in;
   out   = g_usbacm.data_out;

   iface->name      = name;
   iface->desc_len  = 9;
   in->desc_len     = 7;
   out->desc_len    = 7;
   iface->ep[0]     = in;
   iface->ep[1]     = out;
   iface->class_req = 0;
   iface->desc[0] = 9;
   iface->desc[1] = 4;
   iface->desc[2] = ifnum;
   iface->desc[3] = 0;
   iface->desc[4] = 2;
   iface->desc[5] = 10;
   iface->desc[6] = (1 == mode) ? 0xFF : 0;
   iface->desc[7] = 0;
   g_usbacm.data_if->desc[8] = usbd_addString((const kal_uint8 *)g_usbacm.str_tab[3]);

   usbhw_setCallback(USBHW_CB_TX, in_num, usbacm_dataTxDone);
   g_usbacm.data_in->reset_cb = usbacm_dataTxReset;
   usbhw_setCallback(USBHW_CB_RX, out_num, usbacm_dataRx);
   g_usbacm.data_out->reset_cb = usbacm_dataRxReset;

   in = g_usbacm.data_in;
   in->desc[0] = 7;
   in->desc[1] = 5;
   in->desc[2] = (kal_uint8)(in_num | 0x80);
   in->desc[3] = 2;
   in->desc[4] = 64;
   in->desc[5] = 0;
   in->desc[6] = 0;
   in->ep_num  = in_num;
   in->word_1c = 0xFFFFFFFF;

   out = g_usbacm.data_out;
   out->desc[0] = 7;
   out->desc[1] = 5;
   out->desc[2] = out_num;
   out->desc[3] = 2;
   out->desc[4] = 64;
   out->desc[5] = 0;
   out->desc[6] = 0;
   out->ep_num  = out_num;
}

/**********************************************************
Description : Enable the data endpoints (mode 0 only).
Input       : None
Output      : None
Assumptions : was sub_FFF04C42 (0xFFF04C42).
***********************************************************/
void usbacm_dataEnable(void)
{
   if (0 == g_usbacm.mode)
   {
      g_usbacm.tx_ep = &g_usbacm.data_in->ep_num;
      g_usbacm.rx_ep = &g_usbacm.data_out->ep_num;
      usbhw_txEpEnable(*g_usbacm.tx_ep, 1, 0);
      usbhw_rxEpEnable(*g_usbacm.rx_ep, 1, 0);
   }
}

/**********************************************************
Description : Unused hook of the data interface (empty).
Input       : None
Output      : None
Assumptions : was nullsub_18 (0xFFF04C7E).
***********************************************************/
void usbacm_dataHook(void)
{
}

/**********************************************************
Description : Bus reset: select the second OUT endpoint.
Input       : None
Output      : None
Assumptions : was sub_FFF04C80 (0xFFF04C80).
***********************************************************/
void usbacm_vcomRxReset(void)
{
   g_usbacm.rx_ep   = &g_usbacm.vcom_out->ep_num;
   g_usbd.rx_count = 0;
}

/**********************************************************
Description : Bus reset: select the second IN endpoint.
Input       : None
Output      : None
Assumptions : was sub_FFF04C92 (0xFFF04C92).
***********************************************************/
void usbacm_vcomTxReset(void)
{
   g_usbacm.tx_ep   = &g_usbacm.vcom_in->ep_num;
   g_usbd.tx_count = 0;
}

/**********************************************************
Description : Create the second bulk interface (vendor class).
Input       : name
Output      : None
Assumptions : was sub_FFF04CA4 (0xFFF04CA4).  The reset callbacks go to
              g_usbacm.data_in / data_out (ROM behaviour).
***********************************************************/
void usbacm_vcomInit(const kal_char *name)
{
   kal_uint8 ifnum;
   kal_uint8 in_num;
   kal_uint8 out_num;
   usbd_iface_t *iface;
   usbd_ep_t *in;
   usbd_ep_t *out;

   g_usbacm.vcom_if  = usbd_allocIface(&ifnum);
   g_usbacm.vcom_in  = usbd_allocInEp(&in_num);
   g_usbacm.vcom_out = usbd_allocOutEp(&out_num);
   iface = g_usbacm.vcom_if;
   in    = g_usbacm.vcom_in;
   out   = g_usbacm.vcom_out;

   iface->name      = name;
   iface->desc_len  = 9;
   in->desc_len     = 7;
   out->desc_len    = 7;
   iface->ep[0]     = in;
   iface->ep[1]     = out;
   iface->class_req = 0;
   iface->desc[0] = 9;
   iface->desc[1] = 4;
   iface->desc[2] = ifnum;
   iface->desc[3] = 0;
   iface->desc[4] = 2;
   iface->desc[5] = 0xFF;
   iface->desc[6] = 0xFF;
   iface->desc[7] = 0;
   g_usbacm.vcom_if->desc[8] = usbd_addString((const kal_uint8 *)g_usbacm.str_tab[3]);

   usbhw_setCallback(USBHW_CB_TX, in_num, usbacm_dataTxDone);
   g_usbacm.data_in->reset_cb = usbacm_vcomTxReset;
   usbhw_setCallback(USBHW_CB_RX, out_num, usbacm_dataRx);
   g_usbacm.data_out->reset_cb = usbacm_vcomRxReset;

   in = g_usbacm.vcom_in;
   in->desc[0] = 7;
   in->desc[1] = 5;
   in->desc[2] = (kal_uint8)(in_num | 0x80);
   in->desc[3] = 2;
   in->desc[4] = 64;
   in->desc[5] = 0;
   in->desc[6] = 0;
   in->ep_num  = in_num;
   in->word_1c = 0xFFFFFFFF;

   out = g_usbacm.vcom_out;
   out->desc[0] = 7;
   out->desc[1] = 5;
   out->desc[2] = out_num;
   out->desc[3] = 2;
   out->desc[4] = 64;
   out->desc[5] = 0;
   out->desc[6] = 0;
   out->ep_num  = out_num;
}

/**********************************************************
Description : Enable the second bulk pair.
Input       : None
Output      : None
Assumptions : was sub_FFF04DA0 (0xFFF04DA0).
***********************************************************/
void usbacm_vcomEnable(void)
{
   g_usbacm.tx_ep = &g_usbacm.vcom_in->ep_num;
   g_usbacm.rx_ep = &g_usbacm.vcom_out->ep_num;
   usbhw_txEpEnable(*g_usbacm.tx_ep, 1, 0);
   usbhw_rxEpEnable(*g_usbacm.rx_ep, 1, 0);
}

/**********************************************************
Description : Unused hook of the second bulk interface (empty).
Input       : None
Output      : None
Assumptions : was nullsub_20 (0xFFF04DD2).
***********************************************************/
void usbacm_vcomHook(void)
{
}

/**********************************************************
Description : Forget the selected endpoints.
Input       : None
Output      : None
Assumptions : was sub_FFF04DD4 (0xFFF04DD4).
***********************************************************/
void usbacm_clearPtrs(void)
{
   g_usbacm.tx_ep      = 0;
   g_usbacm.rx_ep      = 0;
   g_usbacm.intr_ep    = 0;
   g_usbacm.data_ifnum = 0;
}

/**********************************************************
Description : Same as usbacm_clearPtrs (second copy in the ROM).
Input       : None
Output      : None
Assumptions : was sub_FFF04DE4 (0xFFF04DE4).
***********************************************************/
void usbacm_clearPtrs2(void)
{
   g_usbacm.tx_ep      = 0;
   g_usbacm.rx_ep      = 0;
   g_usbacm.intr_ep    = 0;
   g_usbacm.data_ifnum = 0;
}
