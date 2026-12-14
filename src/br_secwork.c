/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_secwork.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Work size B and the word XOR helper.
 *
 * Source:
 * -------
 *   ROM 0xFFF06704 .. 0xFFF06753, one object of the ROM (its literal pool, ARM/Thumb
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

/* remainder of the library divide (divisor first)  [dump] */
static kal_uint32 brom_umod(kal_uint32 n, kal_uint32 d)
{
   return BROM_DIV_REM(__rt_udiv(d, n));
}

/**********************************************************
Description : Size check: is n at least 0xE60 (work area B)?
Input       : n; need (may be NULL)
Output      : 0, or 0x602A
Assumptions : was sub_FFF06704 (0xFFF06704).
***********************************************************/
kal_uint32 brom_secNeedWorkB(kal_uint32 n, kal_uint32 *need)
{
   if (n < BROM_SEC_WORK_SIZE)
   {
      if (0 != need)
      {
         *need = BROM_SEC_WORK_SIZE;
      }

      return BROM_SEC_ERR_BUF_E60_B;
   }

   return 0;
}
/**********************************************************
Description : dst[i] = src[i] ^ key[i mod key words], for len / 4 words.
Input       : dst, len (bytes), src, key, key_len (bytes)
Output      : None
Assumptions : was sub_FFF0671C (0xFFF0671C).  The remainder comes from the
              ARM library divide (a zero key length behaves as that
              routine does).
***********************************************************/
void brom_xorWords(kal_uint32 *dst, kal_uint32 len, const kal_uint32 *src, const kal_uint32 *key, kal_uint32 key_len)
{
   kal_uint32 i;
   kal_uint32 n = len >> 2;
   kal_uint32 k = key_len >> 2;

   for (i = 0; i < n; i++)
   {
      dst[i] = key[brom_umod(i, k)] ^ src[i];
   }
}
