/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_agbd.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   GFH: AGBD image check.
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
Description : Check the "AGBD" "_KTM" signature of a section.
Input       : img, sec
Output      : BROM_IMG_OK, BROM_IMG_ERR_HEADER, BROM_IMG_ERR_AGBD_NULL (no
              section), BROM_IMG_ERR_AGBD_SIG (bad signature)
***********************************************************/
U32 brom_imgCheckAgbd(const U8 *img, const U8 *sec)
{
   U32 r = BROM_IMG_OK;

   if (0 == img)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == sec)
   {
      return BROM_IMG_ERR_AGBD_NULL;
   }

   if ((0x44424741 != BROM_GFH_TAG(sec)->m_tag0) || (0x4D544B5F != BROM_GFH_TAG(sec)->m_tag1))
   {
      return BROM_IMG_ERR_AGBD_SIG;
   }

   return r;
}
