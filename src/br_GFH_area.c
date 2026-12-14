/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_area.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   GFH: area check.
 *
 * Source:
 * -------
 *   ROM 0xFFF09B68 .. 0xFFF09BC7, one object of the ROM (its literal pool, ARM/Thumb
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
Description : Check that an area of the image (offset +12, length +16 of
              a section) fits in the room left by FILE_INFO: +0x20 minus
              +0x28 minus +0x2C.
Input       : img -- FILE_INFO; sec -- section, flags at +8 and +9
Output      : 0 (fits, or neither flag set), 0x8005 (no img), 0x8101 (no
              section), 0x7007 (+0x28 + +0x2C fill +0x20), 0x7004 (does
              not fit or zero length)
Assumptions : was sub_FFF09B68 (0xFFF09B68).  Called by sub_FFF06234 when
              one of the two flags is set.  Meaning of the area [unknown].
***********************************************************/
kal_uint32 brom_imgCheckArea(const kal_uint8 *img, const kal_uint8 *sec)
{
   kal_uint32 off;
   kal_uint32 len;
   kal_uint32 used;
   kal_uint32 extra;
   kal_uint32 room;

   if (0 == img)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == sec)
   {
      return BROM_IMG_ERR_SEC_NULL;
   }

   if ((0 == BROM_IMG_U8(sec, 8)) && (0 == BROM_IMG_U8(sec, 9)))
   {
      return 0;
   }

   off   = BROM_IMG_U32(sec, 12);
   len   = BROM_IMG_U32(sec, 16);
   used  = BROM_IMG_U32(img, 0x28);
   extra = BROM_IMG_U32(img, 0x2C);
   room  = BROM_IMG_U32(img, 0x20);

   if (used + extra >= room)
   {
      return BROM_IMG_ERR_AREA_FULL;
   }

   room = room - used - extra;

   if ((0 == len) || (room <= off) || (room <= len) || (room - off <= len))
   {
      return BROM_IMG_ERR_AREA;
   }

   return 0;
}
