/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_file_info.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   GFH checks: the FILE_INFO section, the image layout against the
 *   load limits, and the block, certificate and AGBD sections.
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
Assumptions : The limit at +0x24 must be -1 or not below the length
              (+0x20); with a signature type set (+0x1B) the signature
              length (+0x2C) must be non-zero and leave room for the
              offset at +0x28 below the length (without one it must be
              0); a non-zero entry offset (+0x30) must be at least +0x28
              and below the length minus the signature.
***********************************************************/
kal_uint32 brom_imgCheckLayout(const kal_uint8 *img)
{
   kal_uint32 r = brom_imgCheckFileInfo(img);
   kal_uint32 sig_len;
   kal_uint32 entry;
   kal_uint8  sig_type;

   if (r >= 0xFF)
   {
      return r;
   }

   if ((0xFFFFFFFF != BROM_IMG_U32(img, 0x24)) && (BROM_IMG_U32(img, 0x24) < BROM_IMG_U32(img, 0x20)))
   {
      return BROM_IMG_ERR_REGION;
   }

   sig_type = BROM_IMG_U8(img, 0x1B);
   sig_len = BROM_IMG_U32(img, 0x2C);

   if ((0 == sig_type) && (0 != sig_len))
   {
      return BROM_IMG_ERR_LAYOUT;
   }

   if (0 != sig_type)
   {
      if ((0 == sig_len)
          || (BROM_IMG_U32(img, 0x20) <= sig_len)
          || (BROM_IMG_U32(img, 0x28) > BROM_IMG_U32(img, 0x20) - sig_len))
      {
         return BROM_IMG_ERR_LAYOUT;
      }
   }

   entry = BROM_IMG_U32(img, 0x30);

   if (0 != entry)
   {
      if ((BROM_IMG_U32(img, 0x28) > entry) || (BROM_IMG_U32(img, 0x20) - sig_len <= entry))
      {
         return BROM_IMG_ERR_LIMIT;
      }
   }

   return 0;
}
