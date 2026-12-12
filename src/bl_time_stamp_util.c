/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_time_stamp_util.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Free-running counter helpers and the time-stamp profiling table.
 *
 * Source:
 * -------
 *   ROM 0xFFF0AAF8, 0xFFF0AB04, 0xFFF0AB98, 0xFFF006BC, 0xFFF005EC, 0xFFF0061C,
 *       0xFFF00646 .. 0xFFF006D3
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_regs.h"
#include "bl_time_stamp_util.h"
#include "brom_timer.h"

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

/**********************************************************
Description : Current time stamp.
Input       : None
Output      : counter value
Assumptions : was sub_FFF006BC (0xFFF006BC); plain wrapper of bl_getTick.
***********************************************************/
kal_uint32 bl_getTimeStamp(void)
{
   return bl_getTick();
}

/**********************************************************
Description : Record a begin or end time stamp for event `id`.
Input       : id -- event number (< TS_MAX_ID), isEnd -- 0 begin, else end
Output      : None
Assumptions : was sub_FFF005EC (0xFFF005EC).  Does nothing unless the
              control block carries TS_MAGIC.  Always tags the entry's id.
***********************************************************/
void bl_timeStampMark(kal_uint32 id, kal_int32 isEnd)
{
   kal_uint32 now;
   ts_entry_t *entry;

   if ((TS_MAGIC == g_ts_ctrl.magic) && (id < TS_MAX_ID))
   {
      now = bl_getTimeStamp();
      entry = &g_ts_ctrl.table->entry[id];
      entry->id = (kal_uint8)id;

      if (0 != isEnd)
      {
         entry->end = now;
      }
      else
      {
         entry->start = now;
      }
   }
}

/**********************************************************
Description : Store three free-form info words in an event's entry.
Input       : id, a, b, c
Output      : None
Assumptions : was sub_FFF0061C (0xFFF0061C).  Skips entries whose id is
              0xFF (never marked).
***********************************************************/
void bl_timeStampSetInfo(kal_uint32 id, kal_uint32 a, kal_uint32 b, kal_uint32 c)
{
   ts_entry_t *entry;

   if ((TS_MAGIC == g_ts_ctrl.magic) && (id < TS_MAX_ID))
   {
      entry = &g_ts_ctrl.table->entry[id];

      if (0xFF != entry->id)
      {
         entry->info[0] = a;
         entry->info[1] = b;
         entry->info[2] = c;
      }
   }
}

/**********************************************************
Description : Zero a whole time-stamp table (271 words).
Input       : table
Output      : None
Assumptions : was sub_FFF00578 (0xFFF00578).  271 words = header + 45 entries.
***********************************************************/
void bl_timeStampClear(ts_table_t *table)
{
   kal_uint32 *words = (kal_uint32 *)table;
   kal_uint32 i;

   for (i = 0; i < (sizeof(ts_table_t) / 4); i++)
   {
      words[i] = 0;
   }
}

/**********************************************************
Description : Adopt a time-stamp table handed over by an earlier stage.
Input       : None
Output      : None
Assumptions : was sub_FFF00590 (0xFFF00590).  Needs the "TIME"/"STMP"
              signature and a non-NULL table pointer; then clears the table
              and marks every entry unused (id 0xFF).  A mode byte outside
              0..2 is forced to 2.
***********************************************************/
void bl_timeStampInit(void)
{
   ts_table_t *src = g_ts_ctrl.src_table;
   kal_uint32 i;
   kal_uint8 mode;

   g_ts_ctrl.table = 0;
   g_ts_ctrl.magic = 0;

   if ((TS_SIG1 == g_ts_ctrl.sig1) && (TS_SIG2 == g_ts_ctrl.sig2) && (0 != src))
   {
      g_ts_ctrl.magic = TS_MAGIC;
   }

   if (TS_MAGIC == g_ts_ctrl.magic)
   {
      g_ts_ctrl.table = src;
      bl_timeStampClear(src);

      for (i = 0; i < TS_MAX_ID; i++)
      {
         g_ts_ctrl.table->entry[i].id = 0xFF;
      }

      mode = g_ts_ctrl.mode;

      if ((0 != mode) && (1 != mode) && (2 != mode))
      {
         g_ts_ctrl.mode = 2;
      }
   }
}

/**********************************************************
Description : Counter ticks to microseconds (wrapper).
Input       : ticks
Output      : bl_ticksToUs(ticks)
Assumptions : was sub_FFF006C4 (0xFFF006C4).
***********************************************************/
kal_uint32 bl_timeStampToUs(kal_uint32 ticks)
{
   return bl_ticksToUs(ticks);
}

/**********************************************************
Description : Counter ticks to milliseconds (wrapper).
Input       : ticks
Output      : bl_ticksToMs(ticks)
Assumptions : was sub_FFF006CC (0xFFF006CC).
***********************************************************/
kal_uint32 bl_timeStampToMs(kal_uint32 ticks)
{
   return bl_ticksToMs(ticks);
}

/**********************************************************
Description : Convert the time-stamp table from ticks to the unit of
              the mode (1: microseconds, 2: milliseconds), once.
Input       : None
Output      : None
Assumptions : was sub_FFF00646 (0xFFF00646).  Only when the table is set
              up (TS_MAGIC) and its header byte is still 0; the header
              byte then records the mode.  In millisecond mode the
              duration (end - start, when both are non-zero) goes to the
              half-word at +2 of the entry.
***********************************************************/
void bl_timeStampConvert(void)
{
   kal_uint32 i;
   volatile ts_entry_t *e;

   if (TS_MAGIC != g_ts_ctrl.magic)
   {
      return;
   }

   if (0 != *(volatile kal_uint8 *)g_ts_ctrl.table)
   {
      return;
   }

   *(volatile kal_uint8 *)g_ts_ctrl.table = g_ts_ctrl.mode;

   for (i = 0; i < TS_MAX_ID; i++)
   {
      e = &g_ts_ctrl.table->entry[i];

      if (1 == g_ts_ctrl.mode)
      {
         e->start = bl_timeStampToUs(e->start);
         e->end   = bl_timeStampToUs(e->end);
      }
      else if (2 == g_ts_ctrl.mode)
      {
         e->start = bl_timeStampToMs(e->start);
         e->end   = bl_timeStampToMs(e->end);

         if ((0 != e->start) && (0 != e->end))
         {
            *(volatile kal_uint16 *)&e->pad[1] = (kal_uint16)(e->end - e->start);
         }
      }
   }
}
