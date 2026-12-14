/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_rc.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   RC record (0x700051DC): validity, lock, key, sections, load and check.
 *
 * Source:
 * -------
 *   ROM 0xFFF05E04 .. 0xFFF06233, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_log.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"
#include "br_range.h"
#include "br_bootimg.h"
#include "br_GFH.h"
#include "br_imgrange.h"
#include "br_cmd.h"
#include "br_dacmd.h"
#include "br_sec.h"
#include "br_seccfg.h"
#include "br_secsvc.h"
#include "br_secflow.h"
#include "br_des.h"
#include "br_boot.h"
#include "br_bootdev.h"

#define BROM_SF_OK(s)            ((s) < 0xFF)

#define BROM_SF_HANDLE           ((brom_sec_handle_t *)BROM_SEC_CTX_A)

#define BROM_TS_RC               (3)        /* time-stamp ids  [dump] */

/* The loaded RC image, one .bss area at 0x700043B0 (brom_prepareHandoff hands it over).  [dump] */
kal_uint32 g_brom_rc_img;                    /* 0x700043B0 */
kal_uint32 g_brom_rc_len;                    /* 0x700043B4 */


/**********************************************************
Description : Address of the RC receive buffer (0x70003640).
Input       : None
Output      : the buffer
Assumptions : was sub_FFF05E04 (0xFFF05E04).
***********************************************************/
kal_uint8 *brom_rcBuf(void)
{
   return g_brom_e5_buf;
}
/**********************************************************
Description : RC record state: loaded and valid (brom_rcLocked: and
              locked).
Input       : None
Output      : 1 or 0
Assumptions : was sub_FFF05E08 (0xFFF05E08), was sub_FFF05E1C
              (0xFFF05E1C).
***********************************************************/
kal_uint32 brom_rcValid(void)
{
   kal_uint32 f = g_brom_rc.flags;

   if ((0 != (f & BROM_RC_LOADED)) && (0 != (f & BROM_RC_VALID)))
   {
      return 1;
   }

   return 0;
}

kal_uint32 brom_rcLocked(void)
{
   kal_uint32 f = g_brom_rc.flags;

   if ((0 != (f & BROM_RC_LOADED)) && (0 != (f & BROM_RC_VALID)) && (0 != (f & BROM_RC_LOCKED)))
   {
      return 1;
   }

   return 0;
}
/**********************************************************
Description : Configuration bit 6 set and one of SBC, SLA, DAA on.
Input       : None
Output      : 1 or 0
Assumptions : was sub_FFF05E34 (0xFFF05E34).  Evaluated in this order.
***********************************************************/
kal_uint32 brom_secCfgActive(void)
{
   if ((0 != brom_scBit6()) && ((0 != brom_scSbc()) || (0 != brom_scSla()) || (0 != brom_scDaa())))
   {
      return 1;
   }

   return 0;
}
/**********************************************************
Description : Length check of the RC buffer: 1 .. its size.
Input       : len
Output      : 0, or BROM_RC_ERR_LEN (0x420)
Assumptions : was sub_FFF05E5E (0xFFF05E5E).
***********************************************************/
kal_uint32 brom_rcLenCheck(kal_uint32 len)
{
   kal_uint32 max = (kal_uint32)(g_brom_e5_buf_end - g_brom_e5_buf);

   if ((0 == len) || (max < len))
   {
      return BROM_RC_ERR_LEN;
   }

   return 0;
}
/**********************************************************
Description : Command 0xE6: the kept copy of section 11 and the index.
Input       : data -- receives the copy (48 bytes); index
Output      : 0, or the last load status when the record is not valid
              (outputs untouched)
Assumptions : was sub_FFF05E74 (0xFFF05E74).
***********************************************************/
kal_uint32 brom_rcGet(kal_uint8 **data, kal_uint32 *index)
{
   kal_uint32 r = 0;

   if (0 == brom_rcValid())
   {
      r = g_brom_rc.status;
   }
   else
   {
      *index = g_brom_rc.index;
      *data  = (kal_uint8 *)&g_brom_rc.sec;
   }

   return r;
}
/**********************************************************
Description : Set up the RC record unless it already carries "RC_INIT":
              clear it and set the status BROM_RC_ERR_INIT.
Input       : None
Output      : None
Assumptions : was sub_FFF05E96 (0xFFF05E96).  The record survives a
              reset that keeps SRAM.
***********************************************************/
void brom_rcInit(void)
{
   brom_rcBuf();
   if ((BROM_RC_MAGIC0 != g_brom_rc.magic[0]) || (BROM_RC_MAGIC1 != g_brom_rc.magic[1]))
   {
      __rt_memclr_w(&g_brom_rc, sizeof(brom_rc_t));
      g_brom_rc.status   = BROM_RC_ERR_INIT;
      g_brom_rc.magic[0] = BROM_RC_MAGIC0;
      g_brom_rc.magic[1] = BROM_RC_MAGIC1;
   }
}
/**********************************************************
Description : Look up the SHA-1 of a 0x20C-byte block in the RC digest
              list; the entry found must not be below the kept index;
              with update, it becomes the new index.
Input       : data -- block address; update
Output      : the hash result, the last load status (record not valid),
              BROM_RC_ERR_HASH / _OLD_ENTRY / _NOT_LISTED
Assumptions : was sub_FFF05EC2 (0xFFF05EC2).  Called by brom_secWrapB.
***********************************************************/
kal_uint32 brom_rcCheck(kal_uint32 data, kal_uint32 update)
{
   kal_uint8        digest[32];
   kal_uint32       r;
   const kal_uint8 *e;
   kal_uint32       i;

   if (0 == brom_rcValid())
   {
      r = g_brom_rc.status;
   }
   else
   {
      r = brom_secWrapA(data, (kal_uint32)digest);

      if (!BROM_SF_OK(r))
      {
         r = BROM_RC_ERR_HASH;
      }
      else
      {
         e = g_brom_rc.list;

         for (i = 0; i < g_brom_rc.sec.count; i++, e += 32)
         {
            if (0 == memcmp(digest, e, brom_secTabAWord()))
            {
               if (g_brom_rc.index > i)
               {
                  r = BROM_RC_ERR_OLD_ENTRY;
               }
               else if (0 != update)
               {
                  g_brom_rc.index = i;
               }

               goto done;
            }
         }

         r = BROM_RC_ERR_NOT_LISTED;
      }
   }

done:
   return r;
}
/**********************************************************
Description : Key of an RC image: none unless brom_scOne(); then section
              11 must ask for key table A (flags bit 0), mode 2.
Input       : sec11, sec3 (not used), key, mode
Output      : 0 or BROM_RC_ERR_KEY_FLAG
Assumptions : was sub_FFF05F34 (0xFFF05F34).
***********************************************************/
kal_uint32 brom_rcKey(const kal_uint8 *sec11, const kal_uint8 *sec3, const void **key, kal_uint8 *mode)
{
   kal_uint32 r = 0;

   (void)sec3;
   *key = 0;
   if (0 != brom_scOne())
   {
      if (0 == (BROM_IMG_U32(sec11, 44) & 1))
      {
         r = BROM_RC_ERR_KEY_FLAG;
      }
      else
      {
         *mode = 2;
         *key  = brom_secKeyTabA();
      }
   }

   return r;
}
/**********************************************************
Description : Find the sections of an RC image: header (checked), section
              3 (required when brom_scOne() is 0), section 11, and check
              the layout.
Input       : img; hdr, sec3, sec11 -- receive the sections (0 first)
Output      : 0, the header checks' error, BROM_RC_ERR_NO_SEC3 /
              _NO_SEC11, or brom_rcCheckLayout's error
Assumptions : was sub_FFF05F64 (0xFFF05F64).
***********************************************************/
kal_uint32 brom_rcSections(const kal_uint8 *img, const kal_uint8 **hdr, const kal_uint8 **sec3,
                           const kal_uint8 **sec11)
{
   kal_uint32 r = 0;
   kal_uint32 s;

   *hdr   = 0;
   *sec3  = 0;
   *sec11 = 0;
   s = brom_imgFindFirst(img, 0, hdr);
   if (!BROM_SF_OK(s))
   {
      r = s;
      goto done;
   }

   s = brom_imgCheckLayout(*hdr);
   if (!BROM_SF_OK(s))
   {
      r = s;
      goto done;
   }

   if (!BROM_SF_OK(brom_imgFindFirst(img, BROM_SEC_TYPE_RC3, sec3)) && (0 == brom_scOne()))
   {
      r = BROM_RC_ERR_NO_SEC3;
      goto done;
   }

   if (!BROM_SF_OK(brom_imgFindFirst(img, BROM_SEC_TYPE_RC11, sec11)))
   {
      r = BROM_RC_ERR_NO_SEC11;
      goto done;
   }

   s = brom_rcCheckLayout(*hdr, *sec11);
   if (!BROM_SF_OK(s))
   {
      r = s;
   }

done:
   return r;
}
/**********************************************************
Description : Command 0xE5: load an RC image.  Checks the sections, kind
              10, signature type 2, the key, the signature (digest kept),
              the configuration field; against a loaded record the root
              must be the same and the version must not go down (same
              version: same digest, and the index is kept).  Then keeps
              digest, section 11, section 3 and the list, marks the record
              valid and sets or clears "locked".
Input       : buf -- image address; lock
Output      : 0 or BROM_RC_ERR_*; also kept as the record's status
Assumptions : was sub_FFF05FDC (0xFFF05FDC).  On failure the record is
              marked not valid and its pointers are cleared.
***********************************************************/
kal_uint32 brom_rcLoad(kal_uint32 buf, kal_uint32 lock)
{
   const kal_uint8 *img = (const kal_uint8 *)buf;
   brom_imgv_req_t  req;
   const kal_uint8 *hdr;
   const kal_uint8 *sec3;
   const kal_uint8 *sec11;
   kal_uint8        digest[32];
   kal_uint32       same = 0;
   kal_uint8        mode;
   kal_uint32       result = 0;
   kal_uint32       status;
   kal_uint32       field;

   brom_clearStatus(2);
   status = brom_rcSections(img, &hdr, &sec3, &sec11);
   if (!BROM_SF_OK(status))
   {
      result = BROM_RC_ERR_SECTIONS;
      goto done;
   }

   if (10 != BROM_HDR_KIND(hdr))
   {
      result = BROM_RC_ERR_KIND;
      goto done;
   }

   if (BROM_IMG_SIG_RSA != BROM_HDR_SIG_TYPE(hdr))
   {
      result = BROM_RC_ERR_TYPE;
      goto done;
   }

   brom_imgvReqInit(&req, img, BROM_IMGV_PK | BROM_IMGV_COPY_DIGEST);
   status = brom_rcKey(sec11, sec3, &req.key, &mode);
   if (!BROM_SF_OK(status))
   {
      result = BROM_RC_ERR_KEY;
      goto done;
   }

   if (2 == mode)
   {
      req.flags |= BROM_IMGV_MODE81;
   }

   bl_timeStampMark(BROM_TS_RC, 0);
   status = brom_imgVerify(BROM_SF_HANDLE, BROM_SEC_CTX_B2, &req, digest);
   bl_timeStampMark(BROM_TS_RC, 1);
   bl_timeStampSetInfo(BROM_TS_RC, 0, BROM_HDR_LEN(hdr), buf);
   if (!BROM_SF_OK(status))
   {
      result = BROM_RC_ERR_VERIFY;
      goto done;
   }

   field = (BROM_IMG_U32(sec11, 44) << 26) >> 27;
   if (brom_scField9() != field)
   {
      result = BROM_RC_ERR_FIELD;
      goto done;
   }

   if (0 != (g_brom_rc.flags & BROM_RC_LOADED))
   {
      if (0 != memcmp(sec11 + 8, g_brom_rc.sec.root, 32))
      {
         result = BROM_RC_ERR_ROOT;
         goto done;
      }

      if (BROM_IMG_U16(sec11, 40) == g_brom_rc.sec.version)
      {
         if (0 == memcmp(g_brom_rc.digest, digest, brom_secTabAWord()))
         {
            same = 1;
         }
         else
         {
            result = BROM_RC_ERR_DIGEST;
            goto done;
         }
      }
      else if (BROM_IMG_U16(sec11, 40) < g_brom_rc.sec.version)
      {
         result = BROM_RC_ERR_VERSION;
         goto done;
      }
   }

   __rt_memcpy_w(g_brom_rc.digest, digest, 32);
   __rt_memcpy_w(&g_brom_rc.sec, sec11, sizeof(brom_rc_sec_t));
   g_brom_rc.sec3 = sec3;
   g_brom_rc.list = img + BROM_HDR_LIST(hdr);
   if (0 == same)
   {
      g_brom_rc.index = 0;
   }

   g_brom_rc_img = buf;
   g_brom_rc_len = BROM_HDR_LEN(hdr);
   g_brom_rc.flags |= BROM_RC_LOADED | BROM_RC_VALID;
   if (0 != lock)
   {
      g_brom_rc.flags |= BROM_RC_LOCKED;
   }
   else
   {
      g_brom_rc.flags &= ~BROM_RC_LOCKED;
   }

done:
   g_brom_rc.status = result;
   g_brom_bdev_detail = status;
   if (!BROM_SF_OK(result))
   {
      g_brom_rc.flags &= ~BROM_RC_VALID;
      memset(&g_brom_rc.sec3, 0, 8);
      g_brom_rc_img  = 0;
      g_brom_rc_len  = 0;
   }

   return result;
}
/**********************************************************
Description : Check the loaded RC record (kind 10) with brom_rcLoad (not
              locked).  Without one: 0x7055 when the security
              configuration is active (brom_secCfgActive), else 0.
Input       : None
Output      : 0, 0x7055, 0x1024 (record not loaded) or brom_rcLoad's
              result
Assumptions : was sub_FFF061A8 (0xFFF061A8).  The record ends in state 4;
              time stamp 0x16 + 2 * record number.
***********************************************************/
kal_uint32 brom_rcRecCheck(void)
{
   kal_uint32       r = 0;
   kal_uint8        ts;
   brom_bdev_rec_t *rec;

   brom_clearStatus(2);
   rec = g_brom_bdev_state.rec_rc;

   if (0 == rec)
   {
      if (0 != brom_secCfgActive())
      {
         r = BROM_RC_ERR_MISSING;
      }
   }
   else if ((rec->state < BROM_REC_LOADED) || (rec->status >= 0xFF))
   {
      r = BROM_RC_ERR_NOT_LOADED;
   }
   else
   {
      brom_clockUp();
      ts = BROM_TS_IMG_VERIFY(rec->index);
      bl_timeStampMark(ts, 0);
      r = brom_rcLoad(rec->load_addr, 0);
      bl_timeStampMark(ts, 1);
      bl_timeStampSetInfo(ts, 0, rec->load_len, rec->load_addr);
      rec->state  = BROM_REC_CHECKED;
      rec->status = (kal_uint16)r;

      if (0 == rec->detail)
      {
         rec->detail = (kal_uint16)g_brom_bdev_detail;
      }
   }

   return r;
}
