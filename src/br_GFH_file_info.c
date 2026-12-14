/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_file_info.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   GFH checks: the FILE_INFO section, the image layout against the
 *   load limits, and the block, certificate and AGBD sections.
 *
 * Source:
 * -------
 *   ROM 0xFFF09A9C .. 0xFFF09B67, one object of the ROM (its literal pool, ARM/Thumb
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
Description : Check the first section: "MMM", type 0, name "FILE_INFO",
              sizes in range.
Input       : img
Output      : 0, 0x8005 (header), 0x8006 (size +0x28 is 0, above 1 MiB or
              above +0x20), 0x8007 (+0x20 is 0 or above 0x80000000)
Assumptions : was sub_FFF09A9C (0xFFF09A9C).
***********************************************************/
kal_uint32 brom_imgCheckFileInfo(const kal_uint8 *img)
{
   kal_uint32 size;
   kal_uint32 max;

   if (((BROM_IMG_U32(img, 0) & 0xFFFFFF) != BROM_IMG_MAGIC)
       || (0 != BROM_IMG_U16(img, 6))
       || (0 != strcmp((const kal_char *)(img + 8), "FILE_INFO")))
   {
      return BROM_IMG_ERR_HEADER;
   }

   if ((0 == BROM_IMG_U32(img, 0x28)) || (BROM_IMG_U32(img, 0x28) > 0x100000))
   {
      return BROM_IMG_ERR_SIZE;
   }
   size = BROM_IMG_U32(img, 0x28);

   max = BROM_IMG_U32(img, 0x20);

   if ((0 == max) || (max > 0x80000000))
   {
      return BROM_IMG_ERR_MAXSIZE;
   }

   if (size > max)
   {
      return BROM_IMG_ERR_SIZE;
   }

   return 0;
}
/**********************************************************
Description : Check the layout fields of the FILE_INFO section.
Input       : img
Output      : 0 or 0x8008/0x8009/0x800A (or a header error)
Assumptions : was sub_FFF09AF0 (0xFFF09AF0).  +0x24 must be -1 or not
              below +0x20; with the byte at +0x1B set, +0x2C must be
              non-zero and leave room for +0x28 below +0x20 (without it,
              +0x2C must be 0); a non-zero +0x30 must be at least +0x28
              and below +0x20 - +0x2C.  Field meanings [unknown].
***********************************************************/
kal_uint32 brom_imgCheckLayout(const kal_uint8 *img)
{
   kal_uint32 r = brom_imgCheckFileInfo(img);
   kal_uint32 v2c;
   kal_uint32 v30;
   kal_uint8  b1b;

   if (r >= 0xFF)
   {
      return r;
   }

   if ((0xFFFFFFFF != BROM_IMG_U32(img, 0x24)) && (BROM_IMG_U32(img, 0x24) < BROM_IMG_U32(img, 0x20)))
   {
      return BROM_IMG_ERR_REGION;
   }

   b1b = BROM_IMG_U8(img, 0x1B);
   v2c = BROM_IMG_U32(img, 0x2C);

   if ((0 == b1b) && (0 != v2c))
   {
      return BROM_IMG_ERR_LAYOUT;
   }

   if (0 != b1b)
   {
      if ((0 == v2c)
          || (BROM_IMG_U32(img, 0x20) <= v2c)
          || (BROM_IMG_U32(img, 0x28) > BROM_IMG_U32(img, 0x20) - v2c))
      {
         return BROM_IMG_ERR_LAYOUT;
      }
   }

   v30 = BROM_IMG_U32(img, 0x30);

   if (0 != v30)
   {
      if ((BROM_IMG_U32(img, 0x28) > v30) || (BROM_IMG_U32(img, 0x20) - v2c <= v30))
      {
         return BROM_IMG_ERR_LIMIT;
      }
   }

   return 0;
}
