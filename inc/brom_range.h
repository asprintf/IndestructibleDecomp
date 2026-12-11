/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_range.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Memory range checks.  Groups of [start, end) ranges, each group with a
 *   mask bit; a caller asks whether an address range overlaps any range of
 *   the groups selected by its mask.  The fixed groups are a ROM table
 *   (0xFFF0BC60, 7 groups); one extra range can be added at run time.
 *   Called from the command handlers (not reconstructed yet).
 *
 * Source:
 * -------
 *   ROM 0xFFF08160 .. 0xFFF082BA
 *   File name: ours
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_RANGE_H__
#define __BROM_RANGE_H__

#include "brom_types.h"

typedef struct
{
   kal_uint32 start;
   kal_uint32 end;                  /* exclusive */
} brom_range_t;

typedef struct
{
   kal_uint32          mask;
   const brom_range_t *ranges;
   kal_uint32          count;
} brom_range_group_t;

/* brom_rangeCheck results.  [dump] */
#define BROM_RANGE_FREE         (1)        /* no overlap                           */
#define BROM_RANGE_PARTIAL      (2)        /* overlaps a range partly              */
#define BROM_RANGE_INSIDE       (3)        /* inside a range, or covering it       */
#define BROM_RANGE_ERR_EMPTY    (0x706A)   /* length 0                             */
#define BROM_RANGE_ERR_WRAP     (0x706B)   /* address + length wraps around        */

#define BROM_RANGE_ROM_TABLE    (0xFFF0BC60)
#define BROM_RANGE_ROM_COUNT    (7)
#define BROM_RANGE_EXTRA_MAX    (1)

/* Fixed in SRAM.  [dump] */
#define g_brom_range_table      (*(const brom_range_group_t *volatile *)0x700044FC)
#define g_brom_range_count      (*(volatile kal_uint32 *)0x70004500)
#define g_brom_range_extra      ((brom_range_t *)0x70004504)            /* BROM_RANGE_EXTRA_MAX entries */
#define g_brom_range_extra_grp  (*(volatile brom_range_group_t *)0x70004080) /* .data: mask 0x80, count 0 */

extern kal_uint32 brom_rangeCheck(kal_uint32 addr, kal_uint32 len, const brom_range_t *ranges, kal_uint32 count); /* sub_FFF08160 */
extern kal_uint32 brom_rangeCheckGroups(kal_uint32 addr, kal_uint32 len, const brom_range_group_t *groups,
                                        kal_uint32 count, kal_uint32 mask);                                   /* sub_FFF081D4 */
extern kal_uint32 brom_rangeCheckAll(kal_uint32 addr, kal_uint32 len, kal_uint32 mask);                      /* sub_FFF08234 */
extern void       brom_rangeAddExtra(kal_uint32 start, kal_uint32 len);                                       /* sub_FFF08274 */
extern void       brom_rangeGetRomTable(const brom_range_group_t **table_ptr, kal_uint32 *count_ptr);         /* sub_FFF082B0 */

#endif /* __BROM_RANGE_H__ */
