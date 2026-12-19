/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_parser.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   GFH section list: an image starts with a "MMM" section list whose
 *   first section is "FILE_INFO" and which ends with "EEEE"; section
 *   search by type and index.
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
Description : Find the index-th section of a given type.
Input       : img -- image (word aligned); unused; type; out -- receives
              the section; index -- 0 = first match
Output      : BROM_IMG_OK when found, else BROM_IMG_ERR_ALIGN (misaligned),
              BROM_IMG_ERR_NOT_FOUND (not found or bad magic),
              BROM_IMG_ERR_SECTION (bad section length) or the result of
              brom_imgCheckFileInfo
Assumptions : The search stops at the
              "EEEE" marker or the total size (m_content_off).  The ROM keeps a
              flag for `unused` that it never acts on.
***********************************************************/
U32 brom_imgFindSection(const U8 *img, U32 unused, U32 type,
                        const U8 **out, U32 index)
{
   U32 seen = 0;
   U32 any  = 0;
   U32 found = 0;
   U32 total;
   U32 off;
   U32 len;
   U32 r;
   register const U8 *sec;

   if (0 != unused)
   {
      any = 1;
   }

   if (0 != ((U32)img & 3))
   {
      r = BROM_IMG_ERR_ALIGN;
      goto done;
   }

   r = brom_imgCheckFileInfo(img);

   if (r >= 0xFF)
   {
      goto done;
   }

   total = BROM_GFH_FI(img)->m_content_off;
   off   = 0;

   while (off < total)
   {
      sec = img + off;

      if (BROM_IMG_END == BROM_GFH_HDR(sec)->m_magic_ver)
      {
         break;
      }

      if (BROM_IMG_MAGIC != (BROM_GFH_HDR(sec)->m_magic_ver & 0xFFFFFF))
      {
         r = BROM_IMG_ERR_NOT_FOUND;
         goto done;
      }

      len  = BROM_GFH_HDR(sec)->m_size;
      off  = len + off;

      if ((len < 8) || (total < off))
      {
         r = BROM_IMG_ERR_SECTION;
         goto done;
      }

      if (total && total)   /* FAKE MATCH: this extra use gives total r3 (off r2, sec r1, len r7), as in the ROM */
      {
      }

      if (BROM_GFH_HDR(sec)->m_type == type)
      {
         if (seen == index)
         {
            *out = sec;
            r = BROM_IMG_OK;
            goto done;
         }

         seen++;
      }
   }

   if ((0 != any) && (0 != found))
   {
      r = BROM_IMG_OK;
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
***********************************************************/
U32 brom_imgFindFirst(const U8 *img, U32 type, const U8 **out)
{
   return brom_imgFindSection(img, 0, type, out, 0);
}
/**********************************************************
Description : index-th section of a type, with a checked output pointer.
Input       : img, type, out -- set to NULL first; index
Output      : BROM_IMG_ERR_OUT_NULL when out is NULL, else as brom_imgFindSection
Assumptions : No direct caller in the ROM.
***********************************************************/
U32 brom_imgFindNth(const U8 *img, U32 type, const U8 **out,
                    U32 index)
{
   if (0 == out)
   {
      return BROM_IMG_ERR_OUT_NULL;
   }

   *out = 0;

   return brom_imgFindSection(img, 0, type, out, index);
}
