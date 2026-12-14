/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sectab.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Crypto engine descriptor tables and the engine kick.
 *
 * Source:
 * -------
 *   ROM 0xFFF06754 .. 0xFFF067CF, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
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

extern const kal_uint32 g_brom_sec_tab_a[];  /* 0xFFF0BC34 */
#define BROM_SEC_TAB_A           (g_brom_sec_tab_a)

extern const kal_uint32 g_brom_sec_tab_b[];  /* 0xFFF0BC1C */
#define BROM_SEC_TAB_B           (g_brom_sec_tab_b)

extern const kal_uint32 g_brom_sec_tab_c[];  /* 0xFFF0BC44 */
#define BROM_SEC_TAB_C           (g_brom_sec_tab_c)

#define BROM_SEC_KICK_ON         (0xA0010324)   /* half-word */

#define BROM_SEC_KICK_OFF        (0xA0010314)   /* half-word */

/**********************************************************
Description : All size checks for a work area of n bytes in a row:
              brom_secNeed16(16), then brom_secNeedWorkC/A/B(0xE60).
Input       : need -- receives the minimum of the first check that fails
Output      : 0 or the first failure
Assumptions : was sub_FFF06754 (0xFFF06754).  Not called in this ROM; the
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
Assumptions : was sub_FFF0678A (0xFFF0678A), was sub_FFF0678E (0xFFF0678E),
              was sub_FFF06794 (0xFFF06794), was sub_FFF06798 (0xFFF06798),
              was sub_FFF0679C (0xFFF0679C).  Contents [unknown].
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
Assumptions : was sub_FFF067A2 (0xFFF067A2).  [guess] clock gate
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
Assumptions : was sub_FFF067BA (0xFFF067BA).
***********************************************************/
kal_uint32 brom_secZero2(void)
{
   return 0;
}
