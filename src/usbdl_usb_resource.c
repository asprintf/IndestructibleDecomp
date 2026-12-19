/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb_resource.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   USB device core: descriptor tables, EP0 state machine and the standard
 *   requests, interface registration.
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
 * Global variables
 *****************************************************************************/

/* This object's data, at 0x70004130 in SRAM . addresses */
kal_uint8       g_usbd_if_count;                    /* 0x70004130 */
usbd_devclass_t g_usbd_devclass;                    /* 0x70004132 */
usbd_if_entry_t g_UsbIfTab[USBD_IF_MAX];            /* 0x7000413C */
kal_uint8       g_usbd_conf_buf[USBD_CONF_BUF_SIZE]; /* 0x70004160 */

/*****************************************************************************
 * Forward declarations
 *****************************************************************************/

extern const kal_uint8 USBD_LANGID_DESC[];              /* 0xFFF0B4E0: 04 03 09 04 */

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Register an interface (at most 3).
Input       : name, init, enable, unused -- a hook the ROM passes but
              does not store
Output      : None
***********************************************************/
void usbd_addInterface(const kal_char *name, usbd_init_fn init, usbd_fn enable, usbd_fn unused)
{
   (void)unused;
   g_UsbIfTab[g_usbd_if_count].name   = name;
   g_UsbIfTab[g_usbd_if_count].init   = init;
   g_UsbIfTab[g_usbd_if_count].enable = enable;
   g_usbd_if_count++;
}
/**********************************************************
Description : Device class and default product id.
Input       : cls, sub, proto, pid
Output      : None
***********************************************************/
void usbd_setDevClass(kal_uint32 cls, kal_uint32 sub, kal_uint32 proto, kal_uint32 pid)
{
   g_usbd_devclass.dev_class    = (kal_uint8)cls;
   g_usbd_devclass.dev_subclass = (kal_uint8)sub;
   g_usbd_devclass.dev_protocol = (kal_uint8)proto;
   g_usbd_devclass.product_id   = (kal_uint16)pid;
   g_usbd_devclass.set    = 1;
}
/**********************************************************
Description : Forget the registered interfaces.
Input       : None
Output      : None
***********************************************************/
void usbd_clearInterfaces(void)
{
   g_usbd_if_count = 0;
}
/**********************************************************
Description : Clear the "class set" flag.
Input       : None
Output      : None
***********************************************************/
void usbd_clearDevClass(void)
{
   g_usbd_devclass.set = 0;
}
/**********************************************************
Description : Allocate the interrupt IN endpoint (always number 3).
Input       : num -- receives the endpoint number
Output      : the record
***********************************************************/
usbd_ep_t *usbd_allocIntrEp(kal_uint8 *num)
{
   g_UsbDev.n_intr++;
   *num = 3;
   return &g_UsbDev.ep_intr[0];
}
/**********************************************************
Description : Allocate the next bulk IN endpoint (numbered from 1).
Input       : num -- receives the endpoint number
Output      : the record
***********************************************************/
usbd_ep_t *usbd_allocInEp(kal_uint8 *num)
{
   g_UsbDev.n_in++;
   *num = g_UsbDev.n_in;
   return &g_UsbDev.ep_in[g_UsbDev.n_in - 1];
}
/**********************************************************
Description : Allocate the next bulk OUT endpoint (numbered from 1).
Input       : num -- receives the endpoint number
Output      : the record
***********************************************************/
usbd_ep_t *usbd_allocOutEp(kal_uint8 *num)
{
   g_UsbDev.n_out++;
   *num = g_UsbDev.n_out;
   return &g_UsbDev.ep_out[g_UsbDev.n_out - 1];
}
/**********************************************************
Description : Allocate the next interface (numbered from 0).
Input       : num -- receives the interface number
Output      : the record
***********************************************************/
usbd_iface_t *usbd_allocIface(kal_uint8 *num)
{
   g_UsbDev.n_iface++;
   *num = (kal_uint8)(g_UsbDev.n_iface - 1);
   return &g_UsbDev.iface[g_UsbDev.n_iface - 1];
}
/**********************************************************
Description : Add a string descriptor.
Input       : desc
Output      : its index
***********************************************************/
kal_uint8 usbd_addString(const kal_uint8 *desc)
{
   const kal_uint8 *d = desc;

   g_UsbDev.n_str++;
   g_UsbDev.str[g_UsbDev.n_str - 1] = d;
   return (kal_uint8)(g_UsbDev.n_str - 1);
}
/**********************************************************
Description : Concatenate configuration, interface and endpoint
              descriptors into the configuration buffer.
Input       : None
Output      : None
***********************************************************/
void usbd_buildConfDesc(kal_uint32 unused)
{
   kal_uint32 off;
   kal_uint32 i;
   kal_uint32 j;

   (void)unused;
   memcpy(g_UsbDev.conf_buf, g_UsbDev.cfg_desc, 9);

   off = 9;
   for (i = 0; i < g_UsbDev.n_iface; i++)
   {
      memcpy(g_UsbDev.conf_buf + off, g_UsbDev.iface[i].desc, g_UsbDev.iface[i].desc_len);
      off += g_UsbDev.iface[i].desc_len;

      for (j = 0; j < g_UsbDev.iface[i].desc[4]; j++)
      {
         memcpy(g_UsbDev.conf_buf + off, g_UsbDev.iface[i].ep[j]->desc, g_UsbDev.iface[i].ep[j]->desc_len);
         off += g_UsbDev.iface[i].ep[j]->desc_len;
      }
   }
}
/**********************************************************
Description : Reset the interface, endpoint and string counts.
Input       : None
Output      : None
***********************************************************/
void usbd_clearCounts(void)
{
   g_UsbDev.n_in = 0;
   g_UsbDev.n_out = 0;
   g_UsbDev.n_intr = 0;
   g_UsbDev.n_iface = 0;
   g_UsbDev.n_str = 0;
}
/**********************************************************
Description : Run the interface init functions and fill in the device
              and configuration descriptors.
Input       : None
Output      : None
Assumptions : Device ids: from
              usbdl_getDeviceIds when it reports some, else fixed values
              in mode 1, else from the ROM device data.
***********************************************************/
void usbd_buildDescriptors(void)
{
   kal_uint16 pid;
   register kal_uint32 total = 0;
   kal_uint8  mode  = g_usbdl_port.mode;
   kal_uint32 i;
   kal_uint32 j;
   kal_uint16 vid;
   kal_uint8 *d;

   usbd_clearCounts();
   usbd_addString(USBD_LANGID_DESC);

   for (i = 0; i < g_usbd_if_count; i++)
   {
      g_UsbIfTab[i].init(g_UsbIfTab[i].name);
   }

   d = g_UsbDev.dev_desc;
   d[0] = 18;
   d[1] = 1;
   *(kal_uint16 *)&d[2] = 0x110;
   d[4] = g_usbd_devclass.dev_class;
   d[5] = g_usbd_devclass.dev_subclass;
   d[6] = g_usbd_devclass.dev_protocol;
   d[7] = 64;

   if (1 == usbdl_getDeviceIds(&vid, &pid))
   {
      *(kal_uint16 *)&d[8]  = vid;
      *(kal_uint16 *)&d[10] = pid;
   }
   else if (1 == mode)
   {
      *(kal_uint16 *)&d[8]  = 0x1004;
      *(kal_uint16 *)&d[10] = 0x6000;
   }
   else
   {
      *(kal_uint16 *)&d[8]  = g_UsbDev.dev_info[0];
      *(kal_uint16 *)&d[10] = g_usbd_devclass.product_id;
   }

   *(kal_uint16 *)&g_UsbDev.dev_desc[12] = 0x100;
   d[14] = 0;
   d[15] = 0;
   d[16] = 0;
   d[17] = 1;

   g_UsbDev.cfg_desc[0] = 9;
   g_UsbDev.cfg_desc[1] = 2;
   g_UsbDev.cfg_desc[4] = g_UsbDev.n_iface;
   g_UsbDev.cfg_desc[5] = 1;
   g_UsbDev.cfg_desc[6] = 0;
   g_UsbDev.cfg_desc[7] = 0x80;
   g_UsbDev.cfg_desc[8] = 0;

   for (i = 0; i < g_UsbDev.n_iface; i++)
   {
      total += g_UsbDev.iface[i].desc_len;

      for (j = 0; j < g_UsbDev.iface[i].desc[4]; j++)
      {
         total += g_UsbDev.iface[i].ep[j]->desc_len;
      }
   }

   *(kal_uint16 *)&g_UsbDev.cfg_desc[2] = (kal_uint16)(total + 9);
   g_UsbDev.conf_buf = g_usbd_conf_buf;
   usbd_buildConfDesc(0);
}
/**********************************************************
Description : Call the enable function of every registered interface.
Input       : None
Output      : None
***********************************************************/
void usbd_enableInterfaces(void)
{
   kal_uint32 i;

   for (i = 0; i < g_usbd_if_count; i = (kal_uint8)(i + 1))
   {
      if (0 != g_UsbIfTab[i].enable)
      {
         g_UsbIfTab[i].enable();
      }
   }
}
