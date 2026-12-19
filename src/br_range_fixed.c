/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_range_fixed.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   The fixed range table getter.
 *
 *============================================================================
 ****************************************************************************/
#include "br_range.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Hand out the fixed group table.
Input       : table_ptr, count_ptr
Output      : None
***********************************************************/
void brom_rangeGetFixedTable(const brom_range_group_t **table_ptr, kal_uint32 *count_ptr)
{
   *table_ptr = g_brom_range_groups;
   *count_ptr = BROM_RANGE_FIXED_COUNT;
}
