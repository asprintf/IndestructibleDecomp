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
 *   The time-stamp profiling table.
 *
 * Source:
 * -------
 *   ROM 0xFFF00578 .. 0xFFF006BB, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_timer.h"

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
   kal_uint32 i;
   kal_uint8 mode;
   ts_entry_t *e;

   g_ts_ctrl.table = 0;
   g_ts_ctrl.magic = 0;

   if ((TS_SIG1 == g_ts_ctrl.sig1) && (TS_SIG2 == g_ts_ctrl.sig2) && (0 != g_ts_ctrl.src_table))
   {
      g_ts_ctrl.magic = TS_MAGIC;
   }

   if (TS_MAGIC == g_ts_ctrl.magic)
   {
      g_ts_ctrl.table = g_ts_ctrl.src_table;
      bl_timeStampClear(g_ts_ctrl.src_table);

      for (i = 0; i < TS_MAX_ID; i++)
      {
         e = &g_ts_ctrl.table->entry[i];
         e->id = 0xFF;
      }

      mode = g_ts_ctrl.mode;

      if ((0 != mode) && (1 != mode) && (2 != mode))
      {
         g_ts_ctrl.mode = 2;
      }
   }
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

      if (0 == isEnd)
      {
         entry->start = now;
      }
      else
      {
         entry->end = now;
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

   if ((g_ts_ctrl.magic == TS_MAGIC) && (id < TS_MAX_ID))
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
   ts_entry_t *e;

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
            *(kal_uint16 *)&e->pad[1] = (kal_uint16)(e->end - e->start);
         }
      }
   }
}
