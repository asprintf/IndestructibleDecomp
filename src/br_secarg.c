/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_secarg.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Security work sizes and argument block set-up.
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
 * Code
 *****************************************************************************/

/**********************************************************
Description : Size check: is n at least 16?
Input       : n; need -- receives the minimum when n is too small (may
              be NULL)
Output      : 0, or 0x6027
***********************************************************/
kal_uint32 brom_secNeed16(kal_uint32 n, kal_uint32 *need)
{
   if (n < 16)
   {
      if (0 != need)
      {
         *need = 16;
      }

      return BROM_SEC_ERR_BUF16;
   }

   return 0;
}
/**********************************************************
Description : Fill an argument block {buf, len, mark_cb, info_cb}.
Input       : arg; buf (word aligned, may be 0); len (at least 256 when
              buf is given); mark_cb; info_cb
Output      : 0, 0x6026 (no block), 0x6022 (len 0), 0x6021 (len below
              256), 0x6023 (buf not aligned)
Assumptions : The block is cleared first,
              so a refused buf leaves zeros.
***********************************************************/
kal_uint32 brom_secArgInit(brom_sec_arg_t *arg, kal_uint32 buf, kal_uint32 len, kal_uint32 mark_cb, kal_uint32 info_cb)
{
   if (0 == arg)
   {
      return BROM_SEC_ERR_ARG_NULL;
   }

   memset(arg, 0, sizeof(*arg));

   if (0 != buf)
   {
      if (0 == len)
      {
         return BROM_SEC_ERR_ARG_ZERO;
      }

      if (len < 256)
      {
         return BROM_SEC_ERR_ARG_LEN;
      }

      if (0 != (buf & 3))
      {
         return BROM_SEC_ERR_ARG_ALIGN;
      }

      arg->buf = buf;
      arg->len = len;
   }

   arg->mark_cb = mark_cb;
   arg->info_cb = info_cb;
   return 0;
}
