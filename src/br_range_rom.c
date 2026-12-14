/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_range_rom.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   The ROM range table getter.
 *
 * Source:
 * -------
 *   ROM 0xFFF082B0 .. 0xFFF082BF, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_range.h"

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
