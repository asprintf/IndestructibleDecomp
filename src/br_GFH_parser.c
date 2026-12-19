/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_parser.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   GFH section list: an image starts with a "MMM" section list whose
 *   first section is "FILE_INFO" and which ends with "EEEE"; section
 *   search by type and index.
 *
 * Source:
 * -------
 *   ROM 0xFFF099D0 .. 0xFFF09A9B, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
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
Description : Find the index-th section of a given type.
Input       : img -- image (word aligned); unused; type; out -- receives
              the section; index -- 0 = first match
Output      : 0 when found, else 0x800C (misaligned), 0x8001 (not found
              or bad magic), 0x8004 (bad section length) or the result of
              brom_imgCheckFileInfo
Assumptions : was sub_FFF099D0 (0xFFF099D0).  The search stops at the
              "EEEE" marker or the total size (+0x28).  The ROM keeps a
              flag for `unused` that it never acts on.
***********************************************************/
kal_uint32 brom_imgFindSection(const kal_uint8 *img, kal_uint32 unused, kal_uint32 type,
                               const kal_uint8 **out, kal_uint32 index)
{
   kal_uint32 seen = 0;
   kal_uint32 any  = 0;
   kal_uint32 found = 0;
   kal_uint32 total;
   kal_uint32 off;
   kal_uint32 len;
   kal_uint32 r;
   register const kal_uint8 *sec;

   if (0 != unused)
   {
      any = 1;
   }

   if (0 != ((kal_uint32)img & 3))
   {
      r = BROM_IMG_ERR_ALIGN;
      goto done;
   }

   r = brom_imgCheckFileInfo(img);

   if (r >= 0xFF)
   {
      goto done;
   }

   total = BROM_IMG_U32(img, 0x28);
   off   = 0;

   while (off < total)
   {
      sec = img + off;

      if (BROM_IMG_END == BROM_IMG_U32(sec, 0))
      {
         break;
      }

      if (BROM_IMG_MAGIC != (BROM_IMG_U32(sec, 0) & 0xFFFFFF))
      {
         r = BROM_IMG_ERR_NOT_FOUND;
         goto done;
      }

      len  = BROM_IMG_U16(sec, 4);
      off  = len + off;

      if ((len < 8) || (total < off))
      {
         r = BROM_IMG_ERR_SECTION;
         goto done;
      }

      if (total && total)   /* FAKE MATCH: this extra use gives total r3 (off r2, sec r1, len r7), as in the ROM */
      {
      }

      if (BROM_IMG_U16(sec, 6) == type)
      {
         if (seen == index)
         {
            *out = sec;
            r = 0;
            goto done;
         }

         seen++;
      }
   }

   if ((0 != any) && (0 != found))
   {
      r = 0;
      goto done;
   }
   return BROM_IMG_ERR_NOT_FOUND;

done:
   return r;
}
/**********************************************************
Description : First section of a type.
Input       : img, type, out
Output      : as brom_imgFindSection
Assumptions : was sub_FFF09A5A (0xFFF09A5A).
***********************************************************/
kal_uint32 brom_imgFindFirst(const kal_uint8 *img, kal_uint32 type, const kal_uint8 **out)
{
   return brom_imgFindSection(img, 0, type, out, 0);
}
/**********************************************************
Description : index-th section of a type, with a checked output pointer.
Input       : img, type, out -- set to NULL first; index
Output      : 0x8002 when out is NULL, else as brom_imgFindSection
Assumptions : was sub_FFF09A6C (0xFFF09A6C).  No direct caller in the ROM.
***********************************************************/
kal_uint32 brom_imgFindNth(const kal_uint8 *img, kal_uint32 type, const kal_uint8 **out,
                           kal_uint32 index)
{
   if (0 == out)
   {
      return BROM_IMG_ERR_OUT_NULL;
   }

   *out = 0;

   return brom_imgFindSection(img, 0, type, out, index);
}
