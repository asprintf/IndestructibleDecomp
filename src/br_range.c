/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_range.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Memory range overlap checks (see br_range.h).
 *
 *============================================================================
 ****************************************************************************/
#include "br_range.h"
#include "bl_time_stamp_util.h"
#include "bl_UART_SW.h"
#include "usbdl_usb.h"
#include "br_io.h"
#include "br_log.h"
#include "br_hwcfg.h"
#include "br_mpu.h"
#include "br_bootimg.h"
#include "br_retry.h"
#include "br_boot.h"
#include "br_shared_flash_drv.h"
#include "br_cmd.h"
#include "br_clib.h"
#include "br_secflow.h"
#include "br_bl_param.h"
#include "br_bootdev.h"

/*****************************************************************************
 * Forward declarations
 *****************************************************************************/

static __inline const brom_range_group_t *brom_rangeGetTablePtr(const brom_range_group_t * const *p);
static __inline kal_uint32 brom_rangeCheckWrap(kal_uint32 addr,
                                               kal_uint32 len,
                                               const brom_range_group_t *table,
                                               kal_uint32 count,
                                               kal_uint32 mask);

/*****************************************************************************
 * Global variables
 *****************************************************************************/

/* This object's data, at 0x700044FC in SRAM . addresses */
const brom_range_group_t *g_brom_range_table;                  /* 0x700044FC */
kal_uint32                g_brom_range_count;                  /* 0x70004500 */
brom_range_t              g_brom_range_extra[BROM_RANGE_EXTRA_MAX]; /* 0x70004504 */

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

/* Where the first and the last byte lie relative to one range. */
#define POS_FIRST_BEFORE   (0x02)

#define POS_FIRST_INSIDE   (0x01)

#define POS_FIRST_AFTER    (0x04)

#define POS_LAST_BEFORE    (0x10)

#define POS_LAST_INSIDE    (0x08)

#define POS_LAST_AFTER     (0x20)

/*****************************************************************************
 * Code
 *****************************************************************************/

/* FAKE MATCH: inline wrappers prevent base-literal CSE and let ADS interleave the two loads. */
static __inline const brom_range_group_t *brom_rangeGetTablePtr(const brom_range_group_t * const *p)
{
   return *p;
}
static __inline kal_uint32 brom_rangeCheckWrap(kal_uint32 addr, kal_uint32 len,
                                               const brom_range_group_t *table,
                                               kal_uint32 count, kal_uint32 mask)
{
   return brom_rangeCheckGroups(addr, len, table, count, mask);
}

/**********************************************************
Description : Does [addr, addr + len) overlap one of the ranges?
Input       : addr, len, ranges, count
Output      : BROM_RANGE_FREE, _PARTIAL or _INSIDE for the first range hit;
              BROM_RANGE_ERR_EMPTY / _ERR_WRAP for a bad request
Assumptions : "Inside" also covers a request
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
      else if (ranges->end <= addr)
      {
         pos = POS_FIRST_AFTER;
      }
      else
      {
         pos = POS_FIRST_INSIDE;
      }

      if (ranges->start > last)
      {
         pos |= POS_LAST_BEFORE;
      }
      else if (ranges->end <= last)
      {
         pos |= POS_LAST_AFTER;
      }
      else
      {
         pos |= POS_LAST_INSIDE;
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
***********************************************************/
kal_uint32 brom_rangeCheckGroups(kal_uint32 addr, kal_uint32 len, const brom_range_group_t *groups,
                                 kal_uint32 count, kal_uint32 mask)
{
   kal_uint32 result = BROM_RANGE_FREE;
   const brom_range_group_t *g = groups;
   kal_uint32 i;

   for (i = 0; i < count; i++)
   {
      if (0 != (g->mask & mask))
      {
         result = brom_rangeCheck(addr, len, g->ranges, g->count);
         if ((result >= 0xFF) || (BROM_RANGE_FREE != result))
         {
            return result;
         }
      }
      g++;
   }

   return result;
}
/**********************************************************
Description : SRAM set-up before the boot: clear the "RESV" area unless
              it is already marked, clear the scratch words and install
              the fixed memory range table.
Input       : None
Output      : None
***********************************************************/
void brom_sramInit(void)
{
   if (*(volatile kal_uint32 *)g_brom_resv != BROM_RESV_SIG)
   {
      __rt_memclr_w(g_brom_resv, g_brom_scratch - (kal_uint8 *)g_brom_resv);
      g_brom_resv[0] = BROM_RESV_SIG;
   }

   __rt_memclr_w(g_brom_scratch, g_brom_scratch_end - g_brom_scratch);
   brom_rangeGetRomTable(&g_brom_range_table, &g_brom_range_count);
}
/**********************************************************
Description : Check against the fixed groups, then the extra range.
Input       : addr, len, mask
Output      : as brom_rangeCheckGroups
***********************************************************/
kal_uint32 brom_rangeCheckAll(kal_uint32 addr, kal_uint32 len, kal_uint32 mask)
{
   kal_uint32 result;

   result = brom_rangeCheckWrap(addr, len, brom_rangeGetTablePtr(&g_brom_range_table),
                                g_brom_range_count, mask);

   if ((result < 0xFF) && (BROM_RANGE_FREE == result) && (0 < g_brom_range_extra_grp.count))
   {
      result = brom_rangeCheckGroups(addr, len, (const brom_range_group_t *)&g_brom_range_extra_grp, 1, mask);
   }

   return result;
}
/**********************************************************
Description : Add [start, start + len) to the extra group (one slot).
Input       : start, len
Output      : None; ignored when the slot is taken
***********************************************************/
void brom_rangeAddExtra(kal_uint32 start, kal_uint32 len)
{
   kal_uint32 n = g_brom_range_extra_grp.count;

   if (n < BROM_RANGE_EXTRA_MAX)
   {
      g_brom_range_extra[n].start = start;
      g_brom_range_extra[n].end   = start + len;
      g_brom_range_extra_grp.count++;
   }
}
