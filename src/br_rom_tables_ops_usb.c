/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_rom_tables_ops_usb.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Constant operations tables, download start command, USB device info and
 *   string descriptors, security result pointer and function-table pointer.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_boot.h"
#include "br_secflow.h"
#include "br_sd_flash_spi_nand.h"
#include "br_sd_flash_msdc_export_v1.h"
#include "usbdl_usb.h"
#include "usbdl_usb_resource.h"

/*****************************************************************************
 * Global constant variable
 *****************************************************************************/

const snand_ops_t g_snand_ops =
{
   snand_devInit,
   snand_powerOn,
   snand_setInfo,
   snand_powerOff,
   snand_isBadBlock,
   snand_read,
   snand_setBmt,
   snand_clearBmt
};

const msdc_ops_t g_msdc_ops =
{
   msdc_cardInit,
   msdc_read,
   (kal_uint32 (*)(msdc_ctx_t *, msdc_delay_t))msdc_cardOff,
   msdc_tune,
   msdc_pinsOn,
   msdc_pinsOff
};

const kal_uint8 USBDL_START_CMD[4] = { 0xA0, 0x0A, 0x50, 0x05 };

const usbdl_info_fn g_usbdl_info_fns[2] =
{
   usbdl_getDevInfo,
   usbdl_getStrTable
};

extern const kal_uint8 usb_str_0[2];
extern const kal_uint8 usb_str_1[2];
extern const kal_uint8 usb_str_comm[16];
extern const kal_uint8 usb_str_data[16];

const kal_uint32 g_usbdl_dev_info[] =
{
   0x00000E8D, (kal_uint32)usb_str_0, 0x00000001,
   (kal_uint32)usb_str_1, 0x00000001, 0x00000003,
   (kal_uint32)usb_str_comm, 0x00000008,
   (kal_uint32)usb_str_data, 0x00000008,
   0, 0, 0, 0
};

const kal_uint8 usb_str_0[2] = { 0x1A, 0x03 };
const kal_uint8 usb_str_1[2] = { 0x10, 0x03 };
const kal_uint8 usb_str_comm[16] =
{
   0x26, 0x03, 'c', 0, 'o', 0, 'm', 0, 'm', 0, '_', 0, 'i', 0, 'f', 0
};
const kal_uint8 usb_str_data[16] =
{
   0x26, 0x03, 'd', 0, 'a', 0, 't', 0, 'a', 0, '_', 0, 'i', 0, 'f', 0
};

const kal_uint8 USBD_LANGID_DESC[4] = { 0x04, 0x03, 0x09, 0x04 };

kal_uint8 *const BROM_SEC_OUTBUF = g_brom_sec_buf;

brom_func_table_t *const g_brom_func_table = (brom_func_table_t *)BROM_PATCH_FTAB;
