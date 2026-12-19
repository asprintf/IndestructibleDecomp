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

#define BROM_SEC_KICK_ON         (0xA0010324)   /* half-word */

#define BROM_SEC_KICK_OFF        (0xA0010314)   /* half-word */

/*****************************************************************************
 * Forward declarations
 *****************************************************************************/

extern const kal_uint32 g_brom_sec_tab_a[];

extern const kal_uint32 g_brom_sec_tab_b[];

extern const kal_uint32 g_brom_sec_tab_c[];

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : All size checks for a work area of n bytes in a row:
              brom_secNeed16(16), then brom_secNeedWorkC/A/B(0xE60).
Input       : need -- receives the minimum of the first check that fails
Output      : 0 or the first failure
Assumptions : Not called in this ROM; the
              checks are made with the fixed sizes, so it returns 0.
***********************************************************/
kal_uint32 brom_secNeedAll(kal_uint32 *need)
{
   kal_uint32 r = brom_secNeed16(16, need);

   if (0 == r)
   {
      r = brom_secNeedWorkC(BROM_SEC_WORK_SIZE, need);

      if (0 == r)
      {
         r = brom_secNeedWorkA(BROM_SEC_WORK_SIZE, need);

         if (0 == r)
         {
            r = brom_secNeedWorkB(BROM_SEC_WORK_SIZE, need);
         }
      }
   }

   return r;
}
/**********************************************************
Description : ROM table accessors.
Input       : None
Output      : table address or its first word
              Contents [unknown].
***********************************************************/
const kal_uint32 *brom_secTabA(void)  { return BROM_SEC_TAB_A; }
kal_uint32 brom_secTabAWord(void)     { return BROM_SEC_TAB_A[0]; }
const kal_uint32 *brom_secTabB(void)  { return BROM_SEC_TAB_B; }
const kal_uint32 *brom_secTabC(void)  { return BROM_SEC_TAB_C; }
kal_uint32 brom_secTabCWord(void)     { return BROM_SEC_TAB_C[0]; }
/**********************************************************
Description : Write 1 to one of two engine registers.
Input       : which -- non-zero: 0xA0010324, zero: 0xA0010314
Output      : 0
Assumptions : clock gate
              set/clear of a crypto engine.
***********************************************************/
kal_uint32 brom_secEngineKick(kal_uint32 which)
{
   if (0 != which)
   {
      DRV_WriteReg16(BROM_SEC_KICK_ON, 1);
   }
   else
   {
      DRV_WriteReg16(BROM_SEC_KICK_OFF, 1);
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
