/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_seckey.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Key registers and seed words of the engine at 0xA0110000; control bits 4
 *   and 6.
 *
 * Source:
 * -------
 *   ROM 0xFFF06510 .. 0xFFF0657B, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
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

#define BROM_SECSEED             (0xA0110080)   /* 3 words */

#define BROM_SECSEED_0           (0xAE0ACBEA)   /* [dump] */

#define BROM_SECSEED_1           (0xCD957018)

#define BROM_SECSEED_2           (0x46293911)

/**********************************************************
Description : Empty hook.
Input       : None
Output      : None
Assumptions : was nullsub_11 (0xFFF06510).
***********************************************************/
void brom_secNull(void)
{
}
/**********************************************************
Description : Load / clear the eight key words.
Input       : key -- 8 words (load only)
Output      : None
Assumptions : was sub_FFF06512 (0xFFF06512) and was sub_FFF06528 (0xFFF06528).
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
Assumptions : was sub_FFF0653C (0xFFF0653C).  Meaning [unknown].
***********************************************************/
void brom_secCtlBit4(void)
{
   DRV_SetBits32(BROM_SECCTL, 0x10);
}
/**********************************************************
Description : Set bit 6 of BROM_SECCTL.
Input       : None
Output      : None
Assumptions : was sub_FFF0654A (0xFFF0654A).  Meaning [unknown].
***********************************************************/
void brom_secCtlBit6(void)
{
   DRV_SetBits32(BROM_SECCTL, 0x40);
}
/**********************************************************
Description : Write three constant words to 0xA0110080 .. 0xA0110088.
Input       : None
Output      : None
Assumptions : was sub_FFF06558 (0xFFF06558).  Called by
              brom_secEngineSetup for boot configurations 1 and 3.
              [guess] seed or key registers of the engine.
***********************************************************/
void brom_secSetSeed(void)
{
   DRV_WriteReg32(BROM_SECSEED + 0, BROM_SECSEED_0);
   DRV_WriteReg32(BROM_SECSEED + 4, BROM_SECSEED_1);
   DRV_WriteReg32(BROM_SECSEED + 8, BROM_SECSEED_2);
}
