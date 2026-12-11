/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_range.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Memory range overlap checks (see brom_range.h).
 *
 * Source:
 * -------
 *   ROM 0xFFF08160, 0xFFF081D4, 0xFFF08234, 0xFFF08274, 0xFFF082B0
 *   File name: ours (no original name known)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_range.h"

/* Where the first and the last byte lie relative to one range. [dump] */
#define POS_FIRST_BEFORE   (0x02)
#define POS_FIRST_INSIDE   (0x01)
#define POS_FIRST_AFTER    (0x04)
#define POS_LAST_BEFORE    (0x10)
#define POS_LAST_INSIDE    (0x08)
#define POS_LAST_AFTER     (0x20)

/**********************************************************
Description : Does [addr, addr + len) overlap one of the ranges?
Input       : addr, len, ranges, count
Output      : BROM_RANGE_FREE, _PARTIAL or _INSIDE for the first range hit;
              BROM_RANGE_ERR_EMPTY / _ERR_WRAP for a bad request
Assumptions : was sub_FFF08160 (0xFFF08160).  "Inside" also covers a request
              that spans a whole range.
***********************************************************/
kal_uint32 brom_rangeCheck(kal_uint32 addr, kal_uint32 len, const brom_range_t *ranges, kal_uint32 count)
{
   kal_uint32 end;
   kal_uint32 last;
   kal_uint32 pos;
   kal_uint32 i;

   if (0 == len)
   {
      return BROM_RANGE_ERR_EMPTY;
   }

   end = addr + len;
   if (end < addr)
   {
      return BROM_RANGE_ERR_WRAP;
   }

   last = end - 1;

   for (i = 0; i < count; i++)
   {
      if (ranges->start > addr)
      {
         pos = POS_FIRST_BEFORE;
      }
      else if (ranges->end > addr)
      {
         pos = POS_FIRST_INSIDE;
      }
      else
      {
         pos = POS_FIRST_AFTER;
      }

      if (ranges->start > last)
      {
         pos |= POS_LAST_BEFORE;
      }
      else if (ranges->end > last)
      {
         pos |= POS_LAST_INSIDE;
      }
      else
      {
         pos |= POS_LAST_AFTER;
      }

      if ((POS_FIRST_INSIDE | POS_LAST_INSIDE) == pos)
      {
         return BROM_RANGE_INSIDE;
      }

      if ((POS_FIRST_BEFORE | POS_LAST_AFTER) == pos)
      {
         return BROM_RANGE_INSIDE;
      }

      if ((0 != (pos & POS_FIRST_INSIDE)) || (0 != (pos & POS_LAST_INSIDE)))
      {
         return BROM_RANGE_PARTIAL;
      }

      ranges++;
   }

   return BROM_RANGE_FREE;
}

/**********************************************************
Description : brom_rangeCheck over every group whose mask matches.
Input       : addr, len, groups, count, mask
Output      : BROM_RANGE_FREE, or the first other result
Assumptions : was sub_FFF081D4 (0xFFF081D4).
***********************************************************/
kal_uint32 brom_rangeCheckGroups(kal_uint32 addr, kal_uint32 len, const brom_range_group_t *groups,
                                 kal_uint32 count, kal_uint32 mask)
{
   kal_uint32 result = BROM_RANGE_FREE;
   kal_uint32 i;

   for (i = 0; i < count; i++)
   {
      if (0 != (groups->mask & mask))
      {
         result = brom_rangeCheck(addr, len, groups->ranges, groups->count);
         if ((result >= 0xFF) || (BROM_RANGE_FREE != result))
         {
            return result;
         }
      }
      groups++;
   }

   return result;
}

/**********************************************************
Description : Check against the fixed groups, then the extra range.
Input       : addr, len, mask
Output      : as brom_rangeCheckGroups
Assumptions : was sub_FFF08234 (0xFFF08234).
***********************************************************/
kal_uint32 brom_rangeCheckAll(kal_uint32 addr, kal_uint32 len, kal_uint32 mask)
{
   kal_uint32 result;

   result = brom_rangeCheckGroups(addr, len, g_brom_range_table, g_brom_range_count, mask);

   if ((result < 0xFF) && (BROM_RANGE_FREE == result) && (g_brom_range_extra_grp.count > 0))
   {
      result = brom_rangeCheckGroups(addr, len, (const brom_range_group_t *)&g_brom_range_extra_grp, 1, mask);
   }

   return result;
}

/**********************************************************
Description : Add [start, start + len) to the extra group (one slot).
Input       : start, len
Output      : None; ignored when the slot is taken
Assumptions : was sub_FFF08274 (0xFFF08274).
***********************************************************/
void brom_rangeAddExtra(kal_uint32 start, kal_uint32 len)
{
   kal_uint32 n = g_brom_range_extra_grp.count;

   if (n < BROM_RANGE_EXTRA_MAX)
   {
      g_brom_range_extra[n].start = start;
      g_brom_range_extra[n].end   = start + len;
      g_brom_range_extra_grp.count = n + 1;
   }
}

/**********************************************************
Description : Hand out the fixed group table in ROM.
Input       : table_ptr, count_ptr
Output      : None
Assumptions : was sub_FFF082B0 (0xFFF082B0).
***********************************************************/
void brom_rangeGetRomTable(const brom_range_group_t **table_ptr, kal_uint32 *count_ptr)
{
   *table_ptr = (const brom_range_group_t *)BROM_RANGE_ROM_TABLE;
   *count_ptr = BROM_RANGE_ROM_COUNT;
}
