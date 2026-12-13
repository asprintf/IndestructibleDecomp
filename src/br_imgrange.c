/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_imgrange.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Image ranges: the list of loaded image ranges that the memory
 *   commands may access, and the scrub of loaded images before a
 *   download agent runs.
 *
 * Source:
 * -------
 *   ROM 0xFFF09D04 .. 0xFFF09D4B, 0xFFF0A6B0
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
#include "br_imgrange.h"

/**********************************************************
Description : Append a loaded image to the list of image ranges.
Input       : rec -- {start, length, descriptor}
Output      : None
Assumptions : was sub_FFF09D04 (0xFFF09D04).  No bounds check (the
              caller adds at most 8).  Words +8/+12 of the descriptor go
              to the second table.
***********************************************************/
void brom_imgAddRange(const kal_uint32 *rec)
{
   kal_uint32 i = g_brom_img_count;
   const kal_uint8 *desc = (const kal_uint8 *)rec[2];
   volatile kal_uint32 *range = (volatile kal_uint32 *)(BROM_IMG_RANGES + 8 * i);
   volatile kal_uint32 *extra = (volatile kal_uint32 *)(BROM_IMG_HASHES + 8 * i);

   extra[0] = BROM_IMG_U32(desc, 8);
   extra[1] = BROM_IMG_U32(desc, 12);
   range[0] = rec[0];
   range[1] = rec[0] + rec[1];
   g_brom_img_count = g_brom_img_count + 1;
}

/**********************************************************
Description : Is [addr, addr + len) inside one of the image ranges?
Input       : addr, len
Output      : 0 when inside, 0x100B when not, or an error >= 0xFF from
              brom_rangeCheck
Assumptions : was sub_FFF09D2E (0xFFF09D2E).  Used by the memory
              commands (src/br_cmd.c).
***********************************************************/
kal_uint32 brom_imgCheckRange(kal_uint32 addr, kal_uint32 len)
{
   kal_uint32 r = brom_rangeCheck(addr, len, (const brom_range_t *)BROM_IMG_RANGES, g_brom_img_count);

   if (r >= 0xFF)
   {
      return r;
   }

   if (1 == r)
   {
      return 0;
   }

   return BROM_IMG_ERR_RANGE;
}

/**********************************************************
Description : Before a download agent runs, once: rebuild the image
              range list from the loaded images of type 9 or 10 and fill
              every other loaded image with 0x42.
Input       : None
Output      : 0x1016
Assumptions : was sub_FFF0A6B0 (0xFFF0A6B0).  A record counts as loaded
              when its state byte (+13) is 3 or more; a scrubbed record
              gets status 0x1009 (+14).  The boot image records are
              cleared afterwards.
***********************************************************/
kal_uint32 brom_imgScrub(void)
{
   kal_uint32 i;
   kal_uint8 *rec;
   kal_uint16 type;

   if (0 == g_brom_img_scrubbed)
   {
      __rt_memclr_w((void *)BROM_IMG_RANGES, BROM_IMG_RANGE_AREA);

      for (i = 0; i < BROM_IMG_REC_COUNT; i++)
      {
         rec = (kal_uint8 *)(BROM_IMG_RECORDS + BROM_IMG_REC_SIZE * i);

         if (BROM_IMG_U8(rec, 13) >= 3)
         {
            type = BROM_IMG_U16(BROM_IMG_U32(rec, 8), 6);

            if ((9 == type) || (10 == type))
            {
               brom_imgAddRange((const kal_uint32 *)rec);
            }
            else
            {
               __rt_memset((void *)BROM_IMG_U32(rec, 0), 0x42, BROM_IMG_U32(rec, 4));
               *(volatile kal_uint16 *)(rec + 14) = BROM_IMG_ERR_SCRUBBED;
            }
         }
      }

      brom_bootImgSetRecords(0, 0, 0, 0);
      g_brom_img_scrubbed = 1;
   }

   return BROM_IMG_SCRUB_DONE;
}
