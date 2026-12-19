/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_handoff_nop.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Empty prelude callback (split from br_handoff.c at the ROM's object
 *   alignment boundary 0xFFF0AA22..0xFFF0AA23).
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"

/**********************************************************
Description : Empty.
Input       : None
Output      : None
Assumptions : Called by the boot prelude.
***********************************************************/
void brom_nullsub_AA20(void)
{
}
