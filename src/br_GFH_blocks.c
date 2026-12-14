/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_blocks.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   GFH: block check.
 *
 * Source:
 * -------
 *   ROM 0xFFF09BC8 .. 0xFFF09C0B, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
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
Description : Check the block count fields of an authentication record.
Input       : img -- must be non-NULL; auth
Output      : 0, 0x8005, 0x8107 (no record), 0x8108 (count +0x30 not
              1..10), 0x8109 (count below +0x2C or +0x2C zero)
Assumptions : was sub_FFF09BC8 (0xFFF09BC8).  Only checked when flag 0x1
              at +0x28 is set.
***********************************************************/
kal_uint32 brom_imgCheckBlocks(const kal_uint8 *img, const kal_uint8 *auth)
{
   kal_uint32 r = 0;
   kal_uint32 n;
   kal_uint32 min;

   if (0 == img)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == auth)
   {
      return BROM_IMG_ERR_BLK_NULL;
   }

   if (0 != (BROM_IMG_U32(auth, 0x28) & 1))
   {
      n = BROM_IMG_U32(auth, 0x30);

      if ((0 == n) || (n > 10))
      {
         return BROM_IMG_ERR_BLK_COUNT;
      }

      min = BROM_IMG_U32(auth, 0x2C);

      if ((0 == min) || (n < min))
      {
         return BROM_IMG_ERR_BLK_RANGE;
      }
   }

   return r;
}
