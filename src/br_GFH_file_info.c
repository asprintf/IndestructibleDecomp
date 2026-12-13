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
 *   ROM 0xFFF09A9C .. 0xFFF09C83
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
