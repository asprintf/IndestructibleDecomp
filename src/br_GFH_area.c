/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_area.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   GFH: area check.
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
Description : Check that an area of the image (m_area_off, m_area_len of
              a section) fits in the room left by FILE_INFO: m_file_len
              minus m_content_off minus m_sig_len.
Input       : img -- FILE_INFO; sec -- section, flags m_flag_a / m_flag_b
Output      : BROM_IMG_OK (fits, or neither flag set), BROM_IMG_ERR_HEADER
              (no img), BROM_IMG_ERR_SEC_NULL (no section),
              BROM_IMG_ERR_AREA_FULL (m_content_off + m_sig_len fill
              m_file_len), BROM_IMG_ERR_AREA (does not fit or zero length)
Assumptions : Called by brom_imgDecryptCheck when
              one of the two flags is set.  Meaning of the area [unknown].
***********************************************************/
U32 brom_imgCheckArea(const U8 *img, const U8 *sec)
{
   U32 off;
   U32 len;
   U32 used;
   U32 extra;
   U32 room;

   if (0 == img)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == sec)
   {
      return BROM_IMG_ERR_SEC_NULL;
   }

   if ((0 == BROM_GFH_AREA(sec)->m_flag_a) && (0 == BROM_GFH_AREA(sec)->m_flag_b))
   {
      return 0;
   }

   off   = BROM_GFH_AREA(sec)->m_area_off;
   len   = BROM_GFH_AREA(sec)->m_area_len;
   used  = BROM_GFH_FI(img)->m_content_off;
   extra = BROM_GFH_FI(img)->m_sig_len;
   room  = BROM_GFH_FI(img)->m_file_len;

   if (used + extra >= room)
   {
      return BROM_IMG_ERR_AREA_FULL;
   }

   room = room - used - extra;

   if ((0 == len) || (room <= off) || (room <= len) || (room - off <= len))
   {
      return BROM_IMG_ERR_AREA;
   }

   return BROM_IMG_OK;
}
