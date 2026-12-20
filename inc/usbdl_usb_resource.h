/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb_resource.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   USB device core (descriptors, EP0 standard requests) and the CDC-ACM
 *   function the BROM enumerates as.  SRAM layouts and prototypes.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __USBDL_USB_RESOURCE_H__
#define __USBDL_USB_RESOURCE_H__

#include "br_sw_types.h"

typedef struct usbd_xfer_s usbd_xfer_t;
typedef void (*usbd_req_fn)(usbd_xfer_t *xfer, const kal_uint8 *setup);
typedef void (*usbd_fn)(void);
typedef void (*usbd_rx_fn)(usbd_xfer_t *xfer);
typedef void (*usbd_init_fn)(const kal_char *name);

/* Endpoint record, 36 bytes. */
typedef struct
{
   kal_uint8  desc[7];              /* endpoint descriptor            */
   kal_uint8  reserved0[5];
   kal_uint16 desc_len;             /* always 7                       */
   usbd_fn    reset_cb;             /* called after a bus reset       */
   kal_uint8  ep_num;
   kal_uint8  reserved1[7];
   kal_uint32 ep_state;              /* -1 (IN) or 0 (OUT) at reset    */
   kal_uint32 out_state;              /* OUT only, 0 at reset           */
} usbd_ep_t;

/* Interface record, 52 bytes. */
typedef struct
{
   const kal_char *name;            /* "ACM DATA" etc.                */
   usbd_req_fn     class_req;       /* class request handler or 0     */
   kal_uint16      desc_len;        /* interface + class descriptors  */
   kal_uint8       desc[30];        /* desc[4] = bNumEndpoints        */
   usbd_ep_t      *ep[3];
} usbd_iface_t;

/* EP0 transfer in progress. */
struct usbd_xfer_s
{
   kal_uint8        addr;           /* address from SET_ADDRESS       */
   kal_int32        remain;         /* bytes still to send            */
   const kal_uint8 *ptr;
   kal_uint32       reserved0;
};

/* Device block. */
typedef struct
{
   kal_uint8    dev_desc[18];
   kal_uint8    reserved0[2];
   kal_uint8    zero_14[4];         /* cleared, unused                      */
   kal_uint8    cfg_desc[9];        /* configuration descriptor             */
   usbd_iface_t iface[3];
   usbd_ep_t    ep_in[2];           /* bulk IN                              */
   usbd_ep_t    ep_out[3];          /* bulk OUT                             */
   usbd_ep_t    ep_intr[1];         /* interrupt IN                         */
   const kal_uint8 *str[10];        /* string descriptors                   */
   kal_uint8   *conf_buf;           /* whole configuration                  */
   kal_uint8    setup[8];           /* last SETUP packet                    */
   kal_uint8    enabled;
   kal_uint8    state;              /* USBD_STATE_*                         */
   kal_uint8    remote_wakeup;
   kal_uint8    self_powered;
   kal_uint8    reserved1;
   kal_uint8    config;
   kal_uint8    alt;
   kal_uint8    ep0_state;          /* USBD_EP0_*                           */
   usbd_xfer_t  xfer;
   usbd_rx_fn   ep0_rx_cb;          /* OUT data stage handler               */
   kal_uint8    n_in;
   kal_uint8    n_out;
   kal_uint8    n_intr;
   kal_uint8    n_iface;
   kal_uint8    n_str;
   const kal_uint16 *dev_info;      /* constant data, first half-word = vendor id */
} usbd_dev_t;

extern usbd_dev_t g_UsbDev;

/* Bulk data buffers: a byte count and the bytes.  Defined in
 * usbdl_usb_port.c; usbdl_usbacm_drv.c loads the address of each on its
 * own. */
typedef struct
{
   kal_uint32   count;
   kal_uint8    buf[64];
} usbd_ring_t;

extern usbd_ring_t g_usbd_tx;
extern usbd_ring_t g_usbd_rx;

#define USBD_STATE_DEFAULT       (0)
#define USBD_STATE_ADDR_PENDING  (1)
#define USBD_STATE_ADDRESSED     (2)
#define USBD_STATE_CONFIGURED    (3)

#define USBD_EP0_IDLE            (0)
#define USBD_EP0_RX_DATA         (1)
#define USBD_EP0_TX_DATA         (2)
#define USBD_EP0_STATUS          (3)

/* Interface list, device class and configuration buffer:
 * separate globals of usbdl_usb_resource.c, which reaches them from one
 * base address. */
typedef struct
{
   const kal_char *name;
   usbd_init_fn    init;
   usbd_fn         enable;
} usbd_if_entry_t;

typedef struct
{
   kal_uint8       dev_class;
   kal_uint8       dev_subclass;
   kal_uint8       dev_protocol;
   kal_uint16      product_id;
   kal_uint8       set;             /* usbd_setDevClass was called */
} usbd_devclass_t;

#define USBD_IF_MAX              (3)
#define USBD_CONF_BUF_SIZE       (92)

extern kal_uint8       g_usbd_if_count;
extern usbd_devclass_t g_usbd_devclass;
extern usbd_if_entry_t g_UsbIfTab[USBD_IF_MAX];
extern kal_uint8       g_usbd_conf_buf[USBD_CONF_BUF_SIZE];
extern kal_uint16 g_usbd_status;               /* GET_STATUS reply */

/* USB download port state: a separate object. */
typedef struct
{
   kal_uint8   mode;                /* usbdl_getComMode()                   */
   kal_uint8   configured;
   kal_uint32  rx_index;
} usbdl_port_t;

extern usbdl_port_t g_usbdl_port;

/* CDC-ACM line coding, USB form (SET/GET_LINE_CODING). */
typedef struct
{
   kal_uint32  rate;                /* dwDTERate                            */
   kal_uint8   format;              /* bCharFormat                          */
   kal_uint8   parity;              /* bParityType                          */
   kal_uint8   bits;                /* bDataBits                            */
} usbacm_lc_t;

/* The same, UART form (usbacm_lineCodingToUart). */
typedef struct
{
   kal_uint32  rate;
   kal_uint8   bits;
   kal_uint8   stop;                /* bCharFormat + 1                      */
   kal_uint8   parity;
   kal_uint32  reserved0;
} usbacm_uart_t;

/* CDC-ACM function state.  The objects from g_usbacm_flags on are
 * defined in usbdl_usbacm_drv.c; usbdl_usb_port.c loads the address of
 * each on its own, which shows where one object ends. */
typedef struct
{
   kal_uint8  *tx_ep;               /* -> ep_num of the IN record             */
   kal_uint8  *rx_ep;               /* -> ep_num of the OUT record */
   kal_uint8  *intr_ep;
   usbacm_lc_t lc;
   usbd_ep_t  *intr_rec;
   usbd_ep_t  *data_in;
   usbd_ep_t  *data_out;
   usbd_ep_t  *vcom_in;
   usbd_ep_t  *vcom_out;
   usbd_iface_t *comm_if;
   usbd_iface_t *data_if;
   usbd_iface_t *vcom_if;
   kal_uint8   data_ifnum;
   const kal_uint32 *str_tab;       /* constant data: word 0 = product id, then string descriptor pointers */
} usbacm_state_t;

/* Transfer flags. */
typedef struct
{
   kal_uint8   tx_done;             /* IN transfer done                     */
   kal_uint8   reserved0[3];
   kal_uint8   opened;              /* port opened                          */
   kal_uint8   reserved1[3];
} usbacm_flags_t;

extern usbacm_flags_t g_usbacm_flags;
extern kal_uint8 g_usbacm_opened;                       /* g_usbacm_flags.opened by its own name (usbdl_usb_port.c) */
extern usbacm_uart_t  g_usbacm_uart;
extern usbacm_state_t g_UsbAcm;

/* ---- device core (src/usbdl_usb_resource.c) */
extern void       usbd_clearState(void);
extern void       usbd_setEp0RxCb(usbd_rx_fn fn);
extern void       usbd_ep0Send(usbd_xfer_t *xfer, const kal_uint8 *setup, const void *data, kal_int32 len);
extern void       usbd_resetEps(void);
extern void       usbd_ep0TxData(void);
extern kal_uint32 usbd_getStatus(usbd_xfer_t *xfer, const kal_uint8 *setup);
extern kal_uint32 usbd_feature(const kal_uint8 *setup, kal_uint32 set);
extern kal_uint32 usbd_getInterface(usbd_xfer_t *xfer, const kal_uint8 *setup);
extern kal_uint32 usbd_getConfiguration(usbd_xfer_t *xfer, const kal_uint8 *setup);
extern kal_uint32 usbd_setInterface(usbd_xfer_t *xfer, const kal_uint8 *setup);
extern kal_uint32 usbd_setConfiguration(usbd_xfer_t *xfer, const kal_uint8 *setup);
extern kal_uint32 usbd_getDescriptor(usbd_xfer_t *xfer, const kal_uint8 *setup);
extern kal_uint32 usbd_setAddress(usbd_xfer_t *xfer, const kal_uint8 *setup);
extern void       usbd_stdRequest(usbd_xfer_t *xfer, const kal_uint8 *setup);
extern void       usbd_setup(void);
extern void       usbd_ep0RxData(void);
extern void       usbd_ep0Isr(void);
extern void       usbd_onReset(void);
extern void       usbd_init(kal_uint32 unused0, kal_uint32 unused1, kal_uint32 attach);
extern void       usbd_addInterface(const kal_char *name, usbd_init_fn init, usbd_fn enable, usbd_fn unused);
extern void       usbd_setDevClass(kal_uint32 cls, kal_uint32 sub, kal_uint32 proto, kal_uint32 pid);
extern void       usbd_clearInterfaces(void);
extern void       usbd_clearDevClass(void);
extern usbd_ep_t *usbd_allocIntrEp(kal_uint8 *num);
extern usbd_ep_t *usbd_allocInEp(kal_uint8 *num);
extern usbd_ep_t *usbd_allocOutEp(kal_uint8 *num);
extern usbd_iface_t *usbd_allocIface(kal_uint8 *num);
extern kal_uint8  usbd_addString(const kal_uint8 *desc);
extern void       usbd_buildConfDesc(kal_uint32 unused);
extern void       usbd_clearCounts(void);
extern void       usbd_buildDescriptors(void);
extern void       usbd_enableInterfaces(void);

/* ---- CDC-ACM function (src/usbdl_usbacm_drv.c) */
extern void       usbacm_lineCodingToUart(const kal_uint8 *src, kal_uint8 *dst);
extern void       usbacm_setLineCodingDone(usbd_xfer_t *xfer);
extern void       usbacm_classRequest(usbd_xfer_t *xfer, const kal_uint8 *setup);
extern void       usbacm_commInit(const kal_char *name);
extern void       usbacm_commEnable(void);
extern void       usbacm_commHook(void);
extern void       usbacm_dataRxReset(void);
extern void       usbacm_dataRx(void);
extern void       usbacm_dataTxReset(void);
extern void       usbacm_dataTxDone(void);
extern void       usbacm_dataInit(const kal_char *name);
extern void       usbacm_dataEnable(void);
extern void       usbacm_dataHook(void);
extern void       usbacm_vcomRxReset(void);
extern void       usbacm_vcomTxReset(void);
extern void       usbacm_vcomInit(const kal_char *name);
extern void       usbacm_vcomEnable(void);
extern void       usbacm_vcomHook(void);
extern void       usbacm_clearPtrs(void);
extern void       usbacm_clearPtrs2(void);

#endif /* __USBDL_USB_RESOURCE_H__ */
