/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sectab.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Crypto engine descriptor tables and the engine kick.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_mpu.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"
#include "br_sec.h"
#include "br_seccfg.h"
#include "br_secsvc.h"
#include "br_boot.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define BROM_SEC_TAB_A           (g_brom_sec_tab_a)
#define BROM_SEC_TAB_B           (g_brom_sec_tab_b)
#define BROM_SEC_TAB_C           (g_brom_sec_tab_c)

#define BROM_SEJ_PDN_CLR         (0xA0010324)   /* half-word */

#define BROM_SEJ_PDN_SET         (0xA0010314)   /* half-word */

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : All size checks for a work area of n bytes in a row:
              brom_secNeed16(16), then brom_imgvNeedWork / brom_sigNeedWork /
              brom_secNeedWork(0xE60).
Input       : need -- receives the minimum of the first check that fails
Output      : 0 or the first failure
***********************************************************/
kal_uint32 brom_secNeedAll(kal_uint32 *need)
{
   kal_uint32 r = brom_secNeed16(16, need);

   if (0 == r)
   {
      r = brom_imgvNeedWork(BROM_SEC_WORK_SIZE, need);

      if (0 == r)
      {
         r = brom_sigNeedWork(BROM_SEC_WORK_SIZE, need);

         if (0 == r)
         {
            r = brom_secNeedWork(BROM_SEC_WORK_SIZE, need);
         }
      }
   }

   return r;
}
/**********************************************************
Description : Crypto algorithm descriptor and constant accessors (SHA-1
              hash, RSA public key, and 3DES block cipher).
Input       : None
Output      : descriptor pointer, digest size, or block size
***********************************************************/
const kal_uint32 *brom_hashDesc(void)  { return BROM_SEC_TAB_A; }
kal_uint32 brom_hashDigestLen(void)    { return BROM_SEC_TAB_A[0]; }
const kal_uint32 *brom_pkDesc(void)    { return BROM_SEC_TAB_B; }
const kal_uint32 *brom_cipherDesc(void){ return BROM_SEC_TAB_C; }
kal_uint32 brom_cipherBlockLen(void)   { return BROM_SEC_TAB_C[0]; }
/**********************************************************
Description : Power on or off the SEJ hardware block (CP_Power_On_SEJ_HW).
Input       : on -- non-zero: BROM_SEJ_PDN_CLR, zero: BROM_SEJ_PDN_SET
Output      : 0
***********************************************************/
kal_uint32 brom_sejPowerOn(kal_uint32 on)
{
   if (0 != on)
   {
      DRV_WriteReg16(BROM_SEJ_PDN_CLR, 1);
   }
   else
   {
      DRV_WriteReg16(BROM_SEJ_PDN_SET, 1);
   }

   return 0;
}
/**********************************************************
Description : Constant 0.
Input       : None
Output      : 0
***********************************************************/
kal_uint32 brom_secZero2(void)
{
   return 0;
}
