/*****************************************************************************
 * bl_time_stamp_util.c -- free-running counter helpers.
 * File name is a [guess]; the behaviour is [dump] (raw ARM disassembly).
 *****************************************************************************/
#include "brom_regs.h"
#include "bl_time_stamp_util.h"

#define TICKS_PER_MS_INT      (26041)   /* 0x65B9 */
#define MS_SATURATE_LIMIT     (0x2843E)
#define MS_ROUND_MUL          (666)     /* 2 * 333 (0x14D) */
#define MS_ROUND_ADD          (999)     /* 3 * 333 */

/**********************************************************
Description : Read the free-running counter.
Input       : None
Output      : counter value
Assumptions : was sub_FFF0AAF8 (0xFFF0AAF8). Reads 0xA00C002C.
***********************************************************/
kal_uint32 bl_getTick(void)
{
   return DRV_Reg32(BROM_TIMER_COUNT);
}

/**********************************************************
Description : TRUE once at least `duration` ticks passed since `start`.
Input       : start -- earlier timestamp, duration -- ticks
Output      : KAL_TRUE if duration <= elapsed
Assumptions : was sub_FFF0AB04 (0xFFF0AB04), args in r0/r1 (IDA shows none).
              If the counter wrapped (start > now) the original computes
              now - (start + 1), not now - start; reproduced as-is.
***********************************************************/
kal_bool bl_isTimeout(kal_uint32 start, kal_uint32 duration)
{
   kal_uint32 now = bl_getTick();
   kal_uint32 elapsed;

   if (start > now)
   {
      elapsed = now - (start + 1);
   }
   else
   {
      elapsed = now - start;
   }

   if (duration <= elapsed)
   {
      return KAL_TRUE;
   }

   return KAL_FALSE;
}

/**********************************************************
Description : Convert milliseconds to counter ticks.
Input       : ms
Output      : ticks (~26041.67 per ms, rounded), or MS_SATURATE_LIMIT
Assumptions : was sub_FFF0AB98 (0xFFF0AB98).  QUIRK [dump]: for
              ms >= 0x2843E the original returns 0x2843E itself, i.e. the
              millisecond limit and not a tick count; reproduced as-is.
***********************************************************/
kal_uint32 bl_msToTicks(kal_uint32 ms)
{
   if (ms >= MS_SATURATE_LIMIT)
   {
      return MS_SATURATE_LIMIT;
   }

   return ((MS_ROUND_MUL * ms + MS_ROUND_ADD) / 1000) + (TICKS_PER_MS_INT * ms);
}
