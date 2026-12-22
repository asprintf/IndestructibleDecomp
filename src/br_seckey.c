/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_seckey.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Key registers and seed words of the engine at BROM_SECCTL; control bits 4
 *   and 6.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_boot.h"
#include "br_log.h"
#include "usbdl_usb_drv.h"
#include "br_sec.h"
#include "br_secsvc.h"
#include "br_seccfg.h"
#include "br_des.h"
#include "br_secflow.h"
#include "br_cmd.h"
#include "bl_time_stamp_util.h"
#include "br_mpu.h"
#include "br_timer.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define HACC_SECINIT0            (0xA0110080)   /* 3 words: HACC_SECINIT0..2 */

#define HACC_SECINIT0_MAGIC      (0xAE0ACBEA)

#define HACC_SECINIT1_MAGIC      (0xCD957018)

#define HACC_SECINIT2_MAGIC      (0x46293911)

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Empty hook.
Input       : None
Output      : None
***********************************************************/
void brom_secNull(void)
{
}
/**********************************************************
Description : Load / clear the eight key words.
Input       : key -- 8 words (load only)
Output      : None
***********************************************************/
void brom_secKeyLoad(const kal_uint32 *key)
{
   kal_uint32 i;

   for (i = 0; i < BROM_SECKEY_WORDS; i++)
   {
      DRV_WriteReg32(BROM_SECKEY + 4 * i, key[i]);
   }
}

void brom_secKeyClear(void)
{
   kal_uint32 i;

   for (i = 0; i < BROM_SECKEY_WORDS; i++)
   {
      DRV_WriteReg32(BROM_SECKEY + 4 * i, 0);
   }
}
/**********************************************************
Description : Set bit 4 of the control word BROM_SECCTL.
Input       : None
Output      : None
***********************************************************/
void brom_secCtlBit4(void)
{
   DRV_SetBits32(BROM_SECCTL, 0x10);
}
/**********************************************************
Description : Set bit 6 of BROM_SECCTL.
Input       : None
Output      : None
***********************************************************/
void brom_secCtlBit6(void)
{
   DRV_SetBits32(BROM_SECCTL, 0x40);
}
/**********************************************************
Description : Write three HACC_SECINIT magic words to HACC_SECINIT0..2.
Input       : None
Output      : None
***********************************************************/
void brom_secSetSeed(void)
{
   DRV_WriteReg32(HACC_SECINIT0 + 0, HACC_SECINIT0_MAGIC);
   DRV_WriteReg32(HACC_SECINIT0 + 4, HACC_SECINIT1_MAGIC);
   DRV_WriteReg32(HACC_SECINIT0 + 8, HACC_SECINIT2_MAGIC);
}
