/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_bootdev_epp.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   EPP_PARAM string check (split from br_bootdev.c at the ROM's literal
 *   pool boundary 0xFFF09C9C..0xFFF09CA7).
 *
 * Source:
 * -------
 *   ROM 0xFFF09C84 .. 0xFFF09CA7
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"

/**********************************************************
Description : Does p hold the string "EPP_PARAM"?
Input       : p (may be NULL)
Output      : 1 or 0
Assumptions : was sub_FFF09C84 (0xFFF09C84).
***********************************************************/
kal_uint32 brom_isEppParam(const kal_uint8 *p)
{
   if ((0 != p) && (0 == strcmp((const kal_char *)p, "EPP_PARAM")))
   {
      return 1;
   }

   return 0;
}
