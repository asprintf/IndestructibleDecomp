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
   kal_uint8  desc[7];              /* +0x00 endpoint descriptor            */
   kal_uint8  pad_07[5];
   kal_uint16 desc_len;             /* +0x0C always 7                       */
   kal_uint8  pad_0e[2];
   usbd_fn    reset_cb;             /* +0x10 called after a bus reset       */
   kal_uint8  ep_num;               /* +0x14                                */
   kal_uint8  pad_15[7];
   kal_uint32 word_1c;              /* +0x1C -1 (IN) or 0 (OUT) at reset    */
   kal_uint32 word_20;              /* +0x20 OUT only, 0 at reset           */
} usbd_ep_t;

/* Interface record, 52 bytes. */
typedef struct
{
   const kal_char *name;            /* +0x00 "ACM DATA" etc.                */
   usbd_req_fn     class_req;       /* +0x04 class request handler or 0     */
   kal_uint16      desc_len;        /* +0x08 interface + class descriptors  */
   kal_uint8       desc[30];        /* +0x0A desc[4] = bNumEndpoints        */
   usbd_ep_t      *ep[3];           /* +0x28                                */
} usbd_iface_t;

/* EP0 transfer in progress (0x70005120). */
struct usbd_xfer_s
{
   kal_uint8        addr;           /* +0x00 address from SET_ADDRESS       */
   kal_uint8        pad_01[3];
   kal_int32        remain;         /* +0x04 bytes still to send            */
   const kal_uint8 *ptr;            /* +0x08                                */
   kal_uint32       unk_0c;
};

/* Device block at 0x70004F4C. */
typedef struct
{
   kal_uint8    dev_desc[18];       /* 0x70004F4C                           */
   kal_uint8    pad_12[2];
   kal_uint8    zero_14[4];         /* 0x70004F60 cleared, unused           */
   kal_uint8    cfg_desc[9];        /* 0x70004F64 configuration descriptor  */
   kal_uint8    pad_21[3];
   usbd_iface_t iface[3];           /* 0x70004F70                           */
   usbd_ep_t    ep_in[2];           /* 0x7000500C bulk IN                   */
   usbd_ep_t    ep_out[3];          /* 0x70005054 bulk OUT                  */
   usbd_ep_t    ep_intr[1];         /* 0x700050C0 interrupt IN              */
   const kal_uint8 *str[10];        /* 0x700050E4 string descriptors        */
   kal_uint8   *conf_buf;           /* 0x7000510C whole configuration       */
   kal_uint8    setup[8];           /* 0x70005110 last SETUP packet         */
   kal_uint8    enabled;            /* 0x70005118                           */
   kal_uint8    state;              /* 0x70005119 USBD_STATE_*              */
   kal_uint8    remote_wakeup;      /* 0x7000511A                           */
   kal_uint8    self_powered;       /* 0x7000511B                           */
   kal_uint8    unk_511c;
   kal_uint8    config;             /* 0x7000511D                           */
   kal_uint8    alt;                /* 0x7000511E                           */
   kal_uint8    ep0_state;          /* 0x7000511F USBD_EP0_*                */
   usbd_xfer_t  xfer;               /* 0x70005120                           */
   usbd_rx_fn   ep0_rx_cb;          /* 0x70005130 OUT data stage handler    */
   kal_uint8    n_in;               /* 0x70005134                           */
   kal_uint8    n_out;
   kal_uint8    n_intr;
   kal_uint8    n_iface;
   kal_uint8    n_str;              /* 0x70005138                           */
   kal_uint8    pad_1ed[3];
   const kal_uint16 *dev_info;      /* 0x7000513C ROM data, first half-word = vendor id */
} usbd_dev_t;

extern usbd_dev_t g_usbd;                               /* 0x70004F4C */

/* Bulk data buffers: a byte count and the bytes.  Defined in
 * usbdl_usb_port.c; usbdl_usbacm_drv.c loads the address of each on its
 * own. */
typedef struct
{
   kal_uint32   count;
   kal_uint8    buf[64];
} usbd_ring_t;

extern usbd_ring_t g_usbd_tx;                           /* 0x70005140 */
extern usbd_ring_t g_usbd_rx;                           /* 0x70005184 */

#define USBD_STATE_DEFAULT       (0)
#define USBD_STATE_ADDR_PENDING  (1)
#define USBD_STATE_ADDRESSED     (2)
#define USBD_STATE_CONFIGURED    (3)

#define USBD_EP0_IDLE            (0)
#define USBD_EP0_RX_DATA         (1)
#define USBD_EP0_TX_DATA         (2)
#define USBD_EP0_STATUS          (3)

/* Interface list, device class and configuration buffer at 0x70004130:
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
   kal_uint8       dev_class;       /* 0x70004132                           */
   kal_uint8       dev_subclass;
   kal_uint8       dev_protocol;
   kal_uint8       pad_03;
   kal_uint16      product_id;      /* 0x70004136                           */
   kal_uint8       set;             /* 0x70004138 usbd_setDevClass was called */
} usbd_devclass_t;

#define USBD_IF_MAX              (3)
#define USBD_CONF_BUF_SIZE       (92)

extern kal_uint8       g_usbd_if_count;                    /* 0x70004130 */
extern usbd_devclass_t g_usbd_devclass;                    /* 0x70004132 */
extern usbd_if_entry_t g_usbd_if_entry[USBD_IF_MAX];       /* 0x7000413C */
extern kal_uint8       g_usbd_conf_buf[USBD_CONF_BUF_SIZE]; /* 0x70004160 */
extern kal_uint16 g_usbd_status;               /* 0x700040E8: GET_STATUS reply */

/* USB download port state at 0x700041BC: a separate object, the ROM loads
 * its address on its own. */
typedef struct
{
   kal_uint8   mode;                /* 0x700041BC usbdl_getComMode()        */
   kal_uint8   configured;          /* 0x700041BD                           */
   kal_uint8   pad_02[2];
   kal_uint32  rx_index;            /* 0x700041C0                           */
} usbdl_port_t;

extern usbdl_port_t g_usbdl_port;                     /* 0x700041BC */

/* CDC-ACM line coding, USB form (SET/GET_LINE_CODING). */
typedef struct
{
   kal_uint32  rate;                /* +0 dwDTERate                         */
   kal_uint8   format;              /* +4 bCharFormat                       */
   kal_uint8   parity;              /* +5 bParityType                       */
   kal_uint8   bits;                /* +6 bDataBits                         */
   kal_uint8   pad_07;
} usbacm_lc_t;

/* The same, UART form (usbacm_lineCodingToUart). */
typedef struct
{
   kal_uint32  rate;                /* +0                                   */
   kal_uint8   bits;                /* +4                                   */
   kal_uint8   stop;                /* +5 bCharFormat + 1                   */
   kal_uint8   parity;              /* +6                                   */
   kal_uint8   pad_07;
   kal_uint32  unk_08;              /* +8 [unknown], not used by the driver */
} usbacm_uart_t;

/* CDC-ACM function state.  The objects of 0x700041C4 .. 0x70004213 are
 * defined in usbdl_usbacm_drv.c; usbdl_usb_port.c loads the address of
 * each on its own, which shows where one object ends. */
typedef struct
{
   kal_uint8  *tx_ep;               /* 0x700041D8 -> ep_num of the IN record  */
   kal_uint8  *rx_ep;               /* 0x700041DC -> ep_num of the OUT record */
   kal_uint8  *intr_ep;             /* 0x700041E0                           */
   usbacm_lc_t lc;                  /* 0x700041E4                           */
   usbd_ep_t  *intr_rec;            /* 0x700041EC                           */
   usbd_ep_t  *data_in;             /* 0x700041F0                           */
   usbd_ep_t  *data_out;            /* 0x700041F4                           */
   usbd_ep_t  *vcom_in;             /* 0x700041F8                           */
   usbd_ep_t  *vcom_out;            /* 0x700041FC                           */
   usbd_iface_t *comm_if;           /* 0x70004200                           */
   usbd_iface_t *data_if;           /* 0x70004204                           */
   usbd_iface_t *vcom_if;           /* 0x70004208                           */
   kal_uint8   data_ifnum;          /* 0x7000420C                           */
   kal_uint8   pad_35[3];
   const kal_uint32 *str_tab;       /* 0x70004210 ROM data: word 0 = product id, then string descriptor pointers */
} usbacm_state_t;

/* Transfer flags. offsets */
typedef struct
{
   kal_uint8   tx_done;             /* 0x700041C4 IN transfer done          */
   kal_uint8   pad_01[3];
   kal_uint8   opened;              /* 0x700041C8 port opened               */
   kal_uint8   pad_05[3];
} usbacm_flags_t;

extern usbacm_flags_t g_usbacm_flags;                   /* 0x700041C4 */
extern kal_uint8 g_usbacm_opened;                       /* 0x700041C8: g_usbacm_flags.opened by its own name (usbdl_usb_port.c) */
extern usbacm_uart_t  g_usbacm_uart;                    /* 0x700041CC */
extern usbacm_state_t g_usbacm;                         /* 0x700041D8 */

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
