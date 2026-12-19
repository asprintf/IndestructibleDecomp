/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_range_rom.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   The ROM range table getter.
 *
 *============================================================================
 ****************************************************************************/
#include "br_range.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Hand out the fixed group table in ROM.
Input       : table_ptr, count_ptr
Output      : None
***********************************************************/
void brom_rangeGetRomTable(const brom_range_group_t **table_ptr, kal_uint32 *count_ptr)
{
   *table_ptr = (const brom_range_group_t *)BROM_RANGE_ROM_TABLE;
   *count_ptr = BROM_RANGE_ROM_COUNT;
}
