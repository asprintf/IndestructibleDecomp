/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_rom_tables_init.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Image of the initialised data copied to SRAM at reset: MPU region
 *   tables, seed buffers, function-table image, extra range group, retry
 *   enable and boot-device type.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_boot.h"
#include "br_sec.h"
#include "br_secflow.h"
#include "br_seccfg.h"
#include "br_range.h"
#include "br_mpu.h"
#include "br_ftab.h"
#include "usbdl_usb_drv.h"

/*****************************************************************************
 * Global constant variable
 *****************************************************************************/

const kal_uint32 g_brom_init_data[0x4C] =
{
   0xFFF00000, 0x00010000, 0x00000001, 0xFFFFFFFF, 0x00001000,
   0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
   0x00400000, 0x00000001, 0xFFFFFFFF, 0x00001000,
   0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
   (kal_uint32)BROM_CHAL_BUF, 0x00000040,
   (kal_uint32)g_brom_chal_key, 0x00000020,
   (kal_uint32)g_brom_chal_efg, 0x00000030,
   (kal_uint32)BROM_ME_SRC, 0x00000010,
   (kal_uint32)g_brom_me_iv, 0x00000010,
   (kal_uint32)g_brom_me_key, 0x00000020,
   (kal_uint32)g_brom_me_efg, 0x00000030,
   (kal_uint32)g_brom_rnd_pool, 0x00000080,
   (kal_uint32)brom_ftNull, (kal_uint32)brom_jump,
   (kal_uint32)brom_ftUartClock, (kal_uint32)brom_ftClockIsHigh,
   (kal_uint32)brom_ftClockSwitch, (kal_uint32)brom_ftZero,
   (kal_uint32)usbhw_power, (kal_uint32)brom_ftRebootCheck,
   0x00000080, (kal_uint32)g_brom_range_extra,
   0x00000000, 0x00000A01
};
