/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_blocks.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   GFH: block check.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_boot.h"
#include "br_bootimg.h"
#include "br_range.h"
#include "br_GFH.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Check the block count fields of an authentication record.
Input       : img -- must be non-NULL; auth
Output      : BROM_IMG_OK, BROM_IMG_ERR_HEADER, BROM_IMG_ERR_BLK_NULL (no
              record), BROM_IMG_ERR_BLK_COUNT (m_blocks not 1..10),
              BROM_IMG_ERR_BLK_RANGE (m_blocks below m_min_blocks or
              m_min_blocks zero)
Assumptions : Only checked when flag 0x1 of m_flags is set.
***********************************************************/
U32 brom_imgCheckBlocks(const U8 *img, const U8 *auth)
{
   U32 r = BROM_IMG_OK;
   U32 n;
   U32 min;

   if (0 == img)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == auth)
   {
      return BROM_IMG_ERR_BLK_NULL;
   }

   if (0 != (BROM_GFH_AUTH(auth)->m_flags & 1))
   {
      n = BROM_GFH_AUTH(auth)->m_blocks;

      if ((0 == n) || (n > 10))
      {
         return BROM_IMG_ERR_BLK_COUNT;
      }

      min = BROM_GFH_AUTH(auth)->m_min_blocks;

      if ((0 == min) || (n < min))
      {
         return BROM_IMG_ERR_BLK_RANGE;
      }
   }

   return r;
}
