/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_imghdr.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Image header checks: a "MMM" section list that starts with a
 *   "FILE_INFO" section, ends with "EEEE"; section search; checks of the
 *   certificate/parameter sections; the list of image ranges that the
 *   memory commands may access; the scrub of loaded images before a
 *   download agent runs; the EPP_PARAM probe.
 *
 * Source:
 * -------
 *   ROM 0xFFF099D0 .. 0xFFF09A6B, 0xFFF09A9C .. 0xFFF09B67, 0xFFF09BC8 ..
 *       0xFFF09CA7, 0xFFF09D04 .. 0xFFF09D4B, 0xFFF0A6B0, 0xFFF0A7CC
 *   File name: ours
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_types.h"
#include "brom_clib.h"
#include "brom_boot.h"
#include "brom_bootimg.h"
#include "brom_range.h"
#include "brom_imghdr.h"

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
   kal_uint32 total;
   kal_uint32 off;
   kal_uint32 len;
   kal_uint32 r;
   const kal_uint8 *sec;

   (void)unused;

   if (0 != ((kal_uint32)img & 3))
   {
      return BROM_IMG_ERR_ALIGN;
   }

   r = brom_imgCheckFileInfo(img);

   if (r >= 0xFF)
   {
      return r;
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
         return BROM_IMG_ERR_NOT_FOUND;
      }

      len  = BROM_IMG_U16(sec, 4);
      off += len;

      if ((len < 8) || (total < off))
      {
         return BROM_IMG_ERR_SECTION;
      }

      if (BROM_IMG_U16(sec, 6) == type)
      {
         if (seen == index)
         {
            *out = sec;
            return 0;
         }

         seen++;
      }
   }

   return BROM_IMG_ERR_NOT_FOUND;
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

   if ((BROM_IMG_MAGIC != (BROM_IMG_U32(img, 0) & 0xFFFFFF))
       || (0 != BROM_IMG_U16(img, 6))
       || (0 != strcmp((const kal_char *)(img + 8), "FILE_INFO")))
   {
      return BROM_IMG_ERR_HEADER;
   }

   size = BROM_IMG_U32(img, 0x28);

   if ((0 == size) || (size > 0x100000))
   {
      return BROM_IMG_ERR_SIZE;
   }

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
   kal_uint32 v24;
   kal_uint32 v2c;
   kal_uint32 v30;
   kal_uint8  b1b;

   if (r >= 0xFF)
   {
      return r;
   }

   v24 = BROM_IMG_U32(img, 0x24);

   if ((0xFFFFFFFF != v24) && (v24 < BROM_IMG_U32(img, 0x20)))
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

/**********************************************************
Description : Check the block count fields of an authentication record.
Input       : img -- must be non-NULL; auth
Output      : 0, 0x8005, 0x8107 (no record), 0x8108 (count +0x30 not
              1..10), 0x8109 (count below +0x2C or +0x2C zero)
Assumptions : was sub_FFF09BC8 (0xFFF09BC8).  Only checked when flag 0x1
              at +0x28 is set.
***********************************************************/
kal_uint32 brom_imgCheckBlocks(const kal_uint8 *img, const kal_uint8 *auth)
{
   kal_uint32 n;
   kal_uint32 min;

   if (0 == img)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == auth)
   {
      return BROM_IMG_ERR_BLK_NULL;
   }

   if (0 == (BROM_IMG_U32(auth, 0x28) & 1))
   {
      return 0;
   }

   n = BROM_IMG_U32(auth, 0x30);

   if ((0 == n) || (n > 10))
   {
      return BROM_IMG_ERR_BLK_COUNT;
   }

   min = BROM_IMG_U32(auth, 0x2C);

   if ((0 == min) || (n < min))
   {
      return BROM_IMG_ERR_BLK_RANGE;
   }

   return 0;
}

/**********************************************************
Description : Check the "SCTL" "CERT" signature of a section.
Input       : img, cert
Output      : 0, 0x8005, 0x8104 (no section), 0x8105 (bad signature)
Assumptions : was sub_FFF09C0C (0xFFF09C0C).
***********************************************************/
kal_uint32 brom_imgCheckCert(const kal_uint8 *img, const kal_uint8 *cert)
{
   if (0 == img)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == cert)
   {
      return BROM_IMG_ERR_CERT_NULL;
   }

   if ((0x4C544353 == BROM_IMG_U32(cert, 8)) && (0x54524543 == BROM_IMG_U32(cert, 12)))
   {
      return 0;
   }

   return BROM_IMG_ERR_CERT_SIG;
}

/**********************************************************
Description : Check the "AGBD" "_KTM" signature of a section.
Input       : img, sec
Output      : 0, 0x8005, 0x810B (no section), 0x810C (bad signature)
Assumptions : was sub_FFF09C48 (0xFFF09C48).
***********************************************************/
kal_uint32 brom_imgCheckAgbd(const kal_uint8 *img, const kal_uint8 *sec)
{
   if (0 == img)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == sec)
   {
      return BROM_IMG_ERR_AGBD_NULL;
   }

   if ((0x44424741 == BROM_IMG_U32(sec, 8)) && (0x4D544B5F == BROM_IMG_U32(sec, 12)))
   {
      return 0;
   }

   return BROM_IMG_ERR_AGBD_SIG;
}

/**********************************************************
Description : Does p hold the string "EPP_PARAM"?
Input       : p (may be NULL)
Output      : 1 or 0
Assumptions : was sub_FFF09C84 (0xFFF09C84).
***********************************************************/
kal_uint32 brom_isEppParam(const kal_uint8 *p)
{
   if ((0 != p) && (0 == strcmp((const kal_char *)p, "EPP_PARAM")))
   {
      return 1;
   }

   return 0;
}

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
              commands (src/brom_cmd.c).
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

/**********************************************************
Description : Is an EPP_PARAM block present in the hand-over block?
Input       : out -- receives its address or NULL (may itself be NULL)
Output      : 1 or 0
Assumptions : was sub_FFF0A7CC (0xFFF0A7CC).  Bit 3 of
              GET_TARGET_CONFIG.
***********************************************************/
kal_uint32 brom_eppParamPresent(const kal_uint8 **out)
{
   kal_uint32 present = 0;
   const kal_uint8 *p = (const kal_uint8 *)BROM_EPP_PARAM_ADDR;

   if (0 == brom_isEppParam(p))
   {
      p = 0;
   }

   if (0 != p)
   {
      present = 1;
   }

   if (0 != out)
   {
      *out = p;
   }

   return present;
}
