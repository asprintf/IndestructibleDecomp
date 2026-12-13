/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_epp_param.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   EPP_PARAM: the section test and the probe of the parameter block.
 *
 * Source:
 * -------
 *   ROM 0xFFF09C84 .. 0xFFF09CA7, 0xFFF0A7CC
 *   File name: [hint]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_boot.h"
#include "br_bootimg.h"
#include "br_range.h"
#include "br_GFH.h"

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

/**********************************************************
Description : Is an EPP_PARAM block present in the hand-over block?
Input       : out -- receives its address or NULL (may itself be NULL)
Output      : 1 or 0
Assumptions : was sub_FFF0A7CC (0xFFF0A7CC).  Bit 3 of
              GET_TARGET_CONFIG.
***********************************************************/
kal_uint32 brom_eppParamPresent(const kal_uint8 **out)
{
   kal_uint32 present = 0;
   const kal_uint8 *p = (const kal_uint8 *)BROM_EPP_PARAM_ADDR;

   if (0 == brom_isEppParam(p))
   {
      p = 0;
   }

   if (0 != p)
   {
      present = 1;
   }

   if (0 != out)
   {
      *out = p;
   }

   return present;
}
