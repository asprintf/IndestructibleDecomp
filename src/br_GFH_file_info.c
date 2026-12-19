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

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Check the first section: "MMM", type 0, name "FILE_INFO",
              sizes in range.
Input       : img
Output      : BROM_IMG_OK, BROM_IMG_ERR_HEADER, BROM_IMG_ERR_SIZE
              (m_content_off is 0, above 1 MiB or above m_file_len),
              BROM_IMG_ERR_MAXSIZE (m_file_len is 0 or above 0x80000000)
***********************************************************/
U32 brom_imgCheckFileInfo(const U8 *img)
{
   U32 size;
   U32 max;

   if (((BROM_GFH_FI(img)->m_magic_ver & 0xFFFFFF) != BROM_IMG_MAGIC)
       || (0 != BROM_GFH_FI(img)->m_type)
       || (0 != strcmp((const kal_char *)(img + 8), "FILE_INFO")))
   {
      return BROM_IMG_ERR_HEADER;
   }

   if ((0 == BROM_GFH_FI(img)->m_content_off) || (BROM_GFH_FI(img)->m_content_off > 0x100000))
   {
      return BROM_IMG_ERR_SIZE;
   }
   size = BROM_GFH_FI(img)->m_content_off;

   max = BROM_GFH_FI(img)->m_file_len;

   if ((0 == max) || (max > 0x80000000))
   {
      return BROM_IMG_ERR_MAXSIZE;
   }

   if (size > max)
   {
      return BROM_IMG_ERR_SIZE;
   }

   return BROM_IMG_OK;
}
/**********************************************************
Description : Check the layout fields of the FILE_INFO section.
Input       : img
Output      : BROM_IMG_OK, BROM_IMG_ERR_LAYOUT / _REGION / _LIMIT (or a
              header error)
Assumptions : m_max_len must be -1 or not below m_file_len; with a
              signature type set (m_sig_type) m_sig_len must be non-zero
              and leave room for m_content_off below m_file_len (without
              one it must be 0); a non-zero m_entry_off must be at least
              m_content_off and below m_file_len minus the signature.
***********************************************************/
U32 brom_imgCheckLayout(const U8 *img)
{
   U32 r = brom_imgCheckFileInfo(img);
   U32 sig_len;
   U32 entry;
   U8  sig_type;

   if (r >= 0xFF)
   {
      return r;
   }

   if ((0xFFFFFFFF != BROM_GFH_FI(img)->m_max_len) && (BROM_GFH_FI(img)->m_max_len < BROM_GFH_FI(img)->m_file_len))
   {
      return BROM_IMG_ERR_REGION;
   }

   sig_type = BROM_GFH_FI(img)->m_sig_type;
   sig_len = BROM_GFH_FI(img)->m_sig_len;

   if ((0 == sig_type) && (0 != sig_len))
   {
      return BROM_IMG_ERR_LAYOUT;
   }

   if (0 != sig_type)
   {
      if ((0 == sig_len)
          || (BROM_GFH_FI(img)->m_file_len <= sig_len)
          || (BROM_GFH_FI(img)->m_content_off > BROM_GFH_FI(img)->m_file_len - sig_len))
      {
         return BROM_IMG_ERR_LAYOUT;
      }
   }

   entry = BROM_GFH_FI(img)->m_entry_off;

   if (0 != entry)
   {
      if ((BROM_GFH_FI(img)->m_content_off > entry) || (BROM_GFH_FI(img)->m_file_len - sig_len <= entry))
      {
         return BROM_IMG_ERR_LIMIT;
      }
   }

   return BROM_IMG_OK;
}
