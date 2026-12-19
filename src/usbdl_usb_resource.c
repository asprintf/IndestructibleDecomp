/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb_resource.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   USB device core: descriptor tables, EP0 state machine and the standard
 *   requests, interface registration.
 *
 * Source:
 * -------
 *   ROM 0xFFF04388 .. 0xFFF0462B, one object of the ROM (its literal pool, ARM/Thumb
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

/* This object's data, at 0x70004130 in SRAM (tools/build.py places it; the
 * code reaches every item from one base address).  [dump] addresses */
kal_uint8       g_usbd_if_count;                    /* 0x70004130 */
usbd_devclass_t g_usbd_devclass;                    /* 0x70004132 */
usbd_if_entry_t g_usbd_if_entry[USBD_IF_MAX];       /* 0x7000413C */
kal_uint8       g_usbd_conf_buf[USBD_CONF_BUF_SIZE]; /* 0x70004160 */

extern const kal_uint8 USBD_LANGID_DESC[];              /* 0xFFF0B4E0: 04 03 09 04 */

/**********************************************************
Description : Register an interface (at most 3).
Input       : name, init, enable, unused -- a hook the ROM passes but
              does not store
Output      : None
Assumptions : was sub_FFF04388 (0xFFF04388).
***********************************************************/
void usbd_addInterface(const kal_char *name, usbd_init_fn init, usbd_fn enable, usbd_fn unused)
{
   (void)unused;
   g_usbd_if_entry[g_usbd_if_count].name   = name;
   g_usbd_if_entry[g_usbd_if_count].init   = init;
   g_usbd_if_entry[g_usbd_if_count].enable = enable;
   g_usbd_if_count++;
}
/**********************************************************
Description : Device class and default product id.
Input       : cls, sub, proto, pid
Output      : None
Assumptions : was sub_FFF043A6 (0xFFF043A6).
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
Assumptions : was sub_FFF043BA (0xFFF043BA).
***********************************************************/
void usbd_clearInterfaces(void)
{
   g_usbd_if_count = 0;
}
/**********************************************************
Description : Clear the "class set" flag.
Input       : None
Output      : None
Assumptions : was sub_FFF043C2 (0xFFF043C2).
***********************************************************/
void usbd_clearDevClass(void)
{
   g_usbd_devclass.set = 0;
}
/**********************************************************
Description : Allocate the interrupt IN endpoint (always number 3).
Input       : num -- receives the endpoint number
Output      : the record
Assumptions : was sub_FFF043CC (0xFFF043CC).
***********************************************************/
usbd_ep_t *usbd_allocIntrEp(kal_uint8 *num)
{
   g_usbd.n_intr++;
   *num = 3;
   return &g_usbd.ep_intr[0];
}
/**********************************************************
Description : Allocate the next bulk IN endpoint (numbered from 1).
Input       : num -- receives the endpoint number
Output      : the record
Assumptions : was sub_FFF043E6 (0xFFF043E6).
***********************************************************/
usbd_ep_t *usbd_allocInEp(kal_uint8 *num)
{
   g_usbd.n_in++;
   *num = g_usbd.n_in;
   return &g_usbd.ep_in[g_usbd.n_in - 1];
}
/**********************************************************
Description : Allocate the next bulk OUT endpoint (numbered from 1).
Input       : num -- receives the endpoint number
Output      : the record
Assumptions : was sub_FFF04402 (0xFFF04402).
***********************************************************/
usbd_ep_t *usbd_allocOutEp(kal_uint8 *num)
{
   g_usbd.n_out++;
   *num = g_usbd.n_out;
   return &g_usbd.ep_out[g_usbd.n_out - 1];
}
/**********************************************************
Description : Allocate the next interface (numbered from 0).
Input       : num -- receives the interface number
Output      : the record
Assumptions : was sub_FFF0441E (0xFFF0441E).
***********************************************************/
usbd_iface_t *usbd_allocIface(kal_uint8 *num)
{
   g_usbd.n_iface++;
   *num = (kal_uint8)(g_usbd.n_iface - 1);
   return &g_usbd.iface[g_usbd.n_iface - 1];
}
/**********************************************************
Description : Add a string descriptor.
Input       : desc
Output      : its index
Assumptions : was sub_FFF0443C (0xFFF0443C).
***********************************************************/
kal_uint8 usbd_addString(const kal_uint8 *desc)
{
   const kal_uint8 *d = desc;

   g_usbd.n_str++;
   g_usbd.str[g_usbd.n_str - 1] = d;
   return (kal_uint8)(g_usbd.n_str - 1);
}
/**********************************************************
Description : Concatenate configuration, interface and endpoint
              descriptors into the configuration buffer.
Input       : None
Output      : None
Assumptions : was sub_FFF04464 (0xFFF04464).
***********************************************************/
void usbd_buildConfDesc(kal_uint32 unused)
{
   kal_uint32 off;
   kal_uint32 i;
   kal_uint32 j;

   (void)unused;
   __rt_memcpy(g_usbd.conf_buf, g_usbd.cfg_desc, 9);

   off = 9;
   for (i = 0; i < g_usbd.n_iface; i++)
   {
      __rt_memcpy(g_usbd.conf_buf + off, g_usbd.iface[i].desc, g_usbd.iface[i].desc_len);
      off += g_usbd.iface[i].desc_len;

      for (j = 0; j < g_usbd.iface[i].desc[4]; j++)
      {
         __rt_memcpy(g_usbd.conf_buf + off, g_usbd.iface[i].ep[j]->desc, g_usbd.iface[i].ep[j]->desc_len);
         off += g_usbd.iface[i].ep[j]->desc_len;
      }
   }
}
/**********************************************************
Description : Reset the interface, endpoint and string counts.
Input       : None
Output      : None
Assumptions : was sub_FFF044E2 (0xFFF044E2).
***********************************************************/
void usbd_clearCounts(void)
{
   g_usbd.n_in = 0;
   g_usbd.n_out = 0;
   g_usbd.n_intr = 0;
   g_usbd.n_iface = 0;
   g_usbd.n_str = 0;
}
/**********************************************************
Description : Run the interface init functions and fill in the device
              and configuration descriptors.
Input       : None
Output      : None
Assumptions : was sub_FFF044EC (0xFFF044EC).  Device ids: from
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
      g_usbd_if_entry[i].init(g_usbd_if_entry[i].name);
   }

   d = g_usbd.dev_desc;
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
      *(kal_uint16 *)&d[8]  = g_usbd.dev_info[0];
      *(kal_uint16 *)&d[10] = g_usbd_devclass.product_id;
   }

   *(kal_uint16 *)&g_usbd.dev_desc[12] = 0x100;
   d[14] = 0;
   d[15] = 0;
   d[16] = 0;
   d[17] = 1;

   g_usbd.cfg_desc[0] = 9;
   g_usbd.cfg_desc[1] = 2;
   g_usbd.cfg_desc[4] = g_usbd.n_iface;
   g_usbd.cfg_desc[5] = 1;
   g_usbd.cfg_desc[6] = 0;
   g_usbd.cfg_desc[7] = 0x80;
   g_usbd.cfg_desc[8] = 0;

   for (i = 0; i < g_usbd.n_iface; i++)
   {
      total += g_usbd.iface[i].desc_len;

      for (j = 0; j < g_usbd.iface[i].desc[4]; j++)
      {
         total += g_usbd.iface[i].ep[j]->desc_len;
      }
   }

   *(kal_uint16 *)&g_usbd.cfg_desc[2] = (kal_uint16)(total + 9);
   g_usbd.conf_buf = g_usbd_conf_buf;
   usbd_buildConfDesc(0);
}
/**********************************************************
Description : Call the enable function of every registered interface.
Input       : None
Output      : None
Assumptions : was sub_FFF045EA (0xFFF045EA).
***********************************************************/
void usbd_enableInterfaces(void)
{
   kal_uint32 i;

   for (i = 0; i < g_usbd_if_count; i = (kal_uint8)(i + 1))
   {
      if (0 != g_usbd_if_entry[i].enable)
      {
         g_usbd_if_entry[i].enable();
      }
   }
}
