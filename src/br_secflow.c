/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_secflow.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Security check flows behind the download commands.  Each image is a
 *   section list (src/br_GFH_parser.c): the header section gives the kind,
 *   the signature type and the lengths, further sections carry keys, ME ID
 *   and lists.  Signatures are checked with brom_imgVerify (RSA over
 *   SHA-1, src/br_secsvc.c) with the handle at 0x70005248.
 *
 *   Certificate (SEND_CERT), authentication record (SEND_AUTH) and the
 *   challenge/response (0xE3) unlock SLA; DA blocks are checked against the
 *   authentication record; the image of command 0x88 and the EPP image are
 *   run after their checks; 0xE4 programs the counter block at 0xA0710200;
 *   0xE5/0xE6 load and read the "RC" record.
 *
 *   After loading from a boot device: the kind-9 image ("patch", [guess])
 *   may replace entries of the function table, the kind-10 record is
 *   checked as RC data, and section 2 of each image is checked and
 *   decrypted.
 *
 * Source:
 * -------
 *   ROM 0xFFF0505C .. 0xFFF0507F, 0xFFF050FC .. 0xFFF05A8F,
 *       0xFFF05AAC .. 0xFFF06397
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
#define BROM_TS_CERT             (4)
#define BROM_TS_AGBD             (5)
#define BROM_TS_CHAL             (6)
#define BROM_TS_PATCH            (2)
#define BROM_BOOTCFG_ROMKEY      (2)        /* g_brom_bootcfg: images signed with the ROM key */
#define BROM_TS_DECRYPT          (15)
#define BROM_PATCH_FTAB          ((volatile kal_uint32 *)0x70004060)   /* the function table */
#define BROM_DEC_KEY             ((const kal_uint32 *)0xFFF0B4EC)      /* 8 words  [dump] */
#define BROM_DEC_IV              ((const kal_uint32 *)0xFFF0B50C)
#define BROM_DEC_LADDER          ((const kal_uint32 *)0xFFF0B51C)      /* 3 x 16 bytes */
#define BROM_RC_BUF_END          (0x70003A60)
#define BROM_CTR_WAIT_MS         (10000)
#define BROM_EPP_FILL            (0x45)
#define BROM_EPP_SETTLE_US       (1000)

typedef void       (*brom_agbd_entry_t)(void);
typedef kal_uint32 (*brom_epp_entry_t)(kal_uint32 arg, kal_uint32 arg_len, const kal_uint8 *param,
                                       const void *table);

/**********************************************************
Description : Fill buf with n numbers from rand(), after srand(seed) when
              reseed is 1.
Input       : buf, n, seed, reseed
Output      : None
Assumptions : was sub_FFF0505C (0xFFF0505C).
***********************************************************/
void brom_randFill(kal_uint32 *buf, kal_uint32 n, kal_uint32 seed, kal_uint32 reseed)
{
   kal_uint32 i;

   if (1 == reseed)
   {
      srand(seed);
   }

   for (i = 0; i < n; i++)
   {
      buf[i] = (kal_uint32)rand();
   }
}

/**********************************************************
Description : Security set-up before leaving the BROM: enable the counter
              block; mode 1 loads the key of boot image record 8 (or
              clears the keys), sets control bit 4 and, unless
              configuration bit B5 is set, bit 9 (third variant); mode 0
              only sets bit 9.
Input       : mode
Output      : None
Assumptions : was sub_FFF050FC (0xFFF050FC).  Called by brom_jump.
***********************************************************/
void brom_secHandoff(kal_uint32 mode)
{
   kal_uint8 *rec;

   brom_counterEnable();
   if (1 == mode)
   {
      if (0 != brom_secZero())
      {
         brom_secNull();
      }

      rec = (kal_uint8 *)brom_bootImgRecord(8);
      if (0 != rec)
      {
         brom_secKeyLoad((const kal_uint32 *)(rec + 12));
      }
      else
      {
         brom_secKeyClear();
      }

      brom_secCtlBit4();
      if (0 == brom_scB5())
      {
         brom_secCtlBit9c();
      }
   }
   else if (0 == mode)
   {
      brom_secCtlBit9c();
   }
}

/**********************************************************
Description : Compare 16 bytes with the chip's ME ID.
Input       : id
Output      : 0, or BROM_SF_ERR_MEID
Assumptions : was sub_FFF05146 (0xFFF05146).
***********************************************************/
kal_uint32 brom_checkMeId(const kal_uint8 *id)
{
   kal_uint32 r = 0;

   if (0 != memcmp(g_brom_me_id, id, 16))
   {
      r = BROM_SF_ERR_MEID;
   }

   return r;
}

/**********************************************************
Description : Length checks of the receive buffers: 1 .. buffer size.
Input       : len
Output      : 0, or BROM_CERT_ERR_LEN (0x400), BROM_AUTH_ERR_LEN (0x900),
              BROM_RC_ERR_LEN (0x420)
Assumptions : was sub_FFF05160 (0xFFF05160), was sub_FFF05304
              (0xFFF05304), was sub_FFF05E5E (0xFFF05E5E).  The sizes
              are the distances between the buffers.
***********************************************************/
kal_uint32 brom_certLenCheck(kal_uint32 len)
{
   if ((0 == len) || (len > (BROM_AUTH_BUF - BROM_CERT_BUF)))
   {
      return BROM_CERT_ERR_LEN;
   }

   return 0;
}

kal_uint32 brom_authLenCheck(kal_uint32 len)
{
   if ((0 == len) || (len > (BROM_E5_BUF - BROM_AUTH_BUF)))
   {
      return BROM_AUTH_ERR_LEN;
   }

   return 0;
}

kal_uint32 brom_rcLenCheck(kal_uint32 len)
{
   if ((0 == len) || (len > (BROM_RC_BUF_END - BROM_E5_BUF)))
   {
      return BROM_RC_ERR_LEN;
   }

   return 0;
}

/**********************************************************
Description : Check a certificate image (SEND_CERT): header, layout,
              signature type 2, certificate section (type 4), its key,
              the RSA signature with that key, the ME ID, and the counter
              when a counter section (type 12) is present.  On success
              remember the section, the image and its length and set the
              two "certificate ok" words; on failure clear them.
Input       : buf -- image address
Output      : 0, or BROM_CERT_ERR_* / BROM_IMG_ERR_CERT_NULL /
              BROM_CERT_ERR_COUNTER
Assumptions : was sub_FFF05178 (0xFFF05178).  A wrong signature type
              returns at once (no status word, nothing cleared).  The
              result of the last check goes to the status detail word.
***********************************************************/
kal_uint32 brom_certCheck(kal_uint32 buf)
{
   const kal_uint8 *img = (const kal_uint8 *)buf;
   const kal_uint8 *sec;
   const kal_uint8 *hdr;
   brom_imgv_req_t  req;
   const kal_uint8 *ctr;
   kal_uint32       result = 0;
   kal_uint32       status;

   brom_clearStatus(2);
   status = brom_imgFindFirst(img, 0, &hdr);
   if (!BROM_SF_OK(status))
   {
      result = BROM_CERT_ERR_HEADER;
      goto done;
   }

   status = brom_imgCheckLayout(hdr);
   if (!BROM_SF_OK(status))
   {
      result = BROM_CERT_ERR_LAYOUT;
      goto done;
   }

   if (BROM_IMG_SIG_RSA != BROM_HDR_SIG_TYPE(hdr))
   {
      return BROM_CERT_ERR_TYPE;
   }

   status = brom_imgFindFirst(img, BROM_SEC_TYPE_CERT, &sec);
   if (!BROM_SF_OK(status))
   {
      result = BROM_IMG_ERR_CERT_NULL;
      goto done;
   }

   status = brom_imgCheckCert(hdr, sec);
   if (!BROM_SF_OK(status))
   {
      result = BROM_CERT_ERR_CHECK;
      goto done;
   }

   status = brom_secWrapB((kal_uint32)(sec + BROM_CERT_KEY_OFS), 0);
   if (!BROM_SF_OK(status))
   {
      result = BROM_CERT_ERR_KEY;
      goto done;
   }

   brom_imgvReqInit1(&req, img);
   req.key = sec + BROM_CERT_KEY_OFS;
   bl_timeStampMark(BROM_TS_CERT, 0);
   status = brom_imgVerify(BROM_SF_HANDLE, BROM_SEC_CTX_B2, &req, 0);
   bl_timeStampMark(BROM_TS_CERT, 1);
   bl_timeStampSetInfo(BROM_TS_CERT, 0, BROM_HDR_LEN(hdr), buf);
   if (!BROM_SF_OK(status))
   {
      result = BROM_CERT_ERR_VERIFY;
      goto done;
   }

   status = brom_checkMeId(sec + BROM_CERT_MEID_OFS);
   if (!BROM_SF_OK(status))
   {
      result = BROM_CERT_ERR_MEID;
      goto done;
   }

   if ((0 == brom_imgFindFirst(img, BROM_SEC_TYPE_COUNTER, &ctr)) && (0 != ctr))
   {
      status = brom_counterCheck(ctr);
      if (!BROM_SF_OK(status))
      {
         result = BROM_CERT_ERR_COUNTER;
         goto done;
      }
   }

   g_brom_cert_ok[0] = BROM_CERT_OK0;
   g_brom_cert_ok[1] = BROM_CERT_OK1;
   g_brom_sec_param  = (kal_uint8 *)sec;
   g_brom_cert_img   = buf;
   g_brom_cert_len   = BROM_HDR_LEN(hdr);

done:
   g_brom_log.status_detail = status;
   if (!BROM_SF_OK(result))
   {
      g_brom_cert_ok[0] = 0;
      g_brom_cert_ok[1] = 0;
      g_brom_sec_param  = 0;
      g_brom_cert_img   = 0;
      g_brom_cert_len   = 0;
   }

   return result;
}

/**********************************************************
Description : Check an authentication image (SEND_AUTH): header, layout,
              signature type 2, authentication section (type 5), its
              block list, its key, and the RSA signature with that key.
              On success remember the section, image and length, on
              failure clear them.
Input       : buf -- image address
Output      : the result of the last check, BROM_AUTH_ERR_TYPE, or
              BROM_AUTH_ERR_VERIFY
Assumptions : was sub_FFF0531A (0xFFF0531A).  A wrong signature type
              returns at once.
***********************************************************/
kal_uint32 brom_authCheck(kal_uint32 buf)
{
   const kal_uint8 *img = (const kal_uint8 *)buf;
   const kal_uint8 *sec;
   const kal_uint8 *hdr;
   brom_imgv_req_t  req;
   kal_uint32       status;

   status = brom_imgFindFirst(img, 0, &hdr);
   if (BROM_SF_OK(status))
   {
      status = brom_imgCheckLayout(hdr);
      if (BROM_SF_OK(status))
      {
         if (BROM_IMG_SIG_RSA != BROM_HDR_SIG_TYPE(hdr))
         {
            return BROM_AUTH_ERR_TYPE;
         }

         status = brom_imgFindFirst(img, BROM_SEC_TYPE_AUTH, &sec);
         if (BROM_SF_OK(status))
         {
            status = brom_imgCheckBlocks(hdr, sec);
            if (BROM_SF_OK(status))
            {
               status = brom_secWrapB((kal_uint32)(sec + BROM_AUTH_KEY_OFS), 0);
               if (BROM_SF_OK(status))
               {
                  brom_imgvReqInit1(&req, img);
                  req.key = sec + BROM_AUTH_KEY_OFS;
                  status = brom_imgVerify(BROM_SF_HANDLE, BROM_SEC_CTX_B2, &req, 0);
                  if (!BROM_SF_OK(status))
                  {
                     status = BROM_AUTH_ERR_VERIFY;
                  }
                  else
                  {
                     g_brom_sec_auth = (kal_uint8 *)sec;
                     g_brom_auth_img = buf;
                     g_brom_auth_len = BROM_HDR_LEN(hdr);
                  }
               }
            }
         }
      }
   }

   if (!BROM_SF_OK(status))
   {
      g_brom_sec_auth = 0;
      g_brom_auth_img = 0;
      g_brom_auth_len = 0;
   }

   return status;
}

/**********************************************************
Description : 32-bit seed from three 16-bit registers: v = A + (B << 6)
              + (C << 12), returned as v | (~v << 16).
Input       : out
Output      : 0
Assumptions : was sub_FFF053B8 (0xFFF053B8).  [guess] hardware entropy.
***********************************************************/
kal_uint32 brom_hwSeed(kal_uint32 *out)
{
   kal_uint32 v;

   v = DRV_Reg16(BROM_HWSEED_A) + (DRV_Reg16(BROM_HWSEED_B) << 6) + (DRV_Reg16(BROM_HWSEED_C) << 12);
   *out = v | (~v << 16);
   return 0;
}

/**********************************************************
Description : Make a challenge (command 0xE3): seed the generator from
              the hardware, pick one of four 16-byte slots by the seed's
              low bits and fill it through brom_secWrapC with four
              random words as IV.
Input       : chal -- receives the slot; len -- receives 16
Output      : the result of brom_secWrapC (or of the seed read)
Assumptions : was sub_FFF053D8 (0xFFF053D8).  The random words are
              stored in the order 0, 2, 1, 3, as in the ROM.
***********************************************************/
kal_uint32 brom_authChallenge(kal_uint8 **chal, kal_uint32 *len)
{
   kal_uint32  seed;
   kal_uint32  iv[4];
   kal_uint32  seed_status;
   kal_uint32  idx;
   kal_uint8  *slot;
   kal_uint32  status;

   seed_status = brom_hwSeed(&seed);
   idx = seed & 3;
   g_brom_chal_idx = idx;
   srand(seed);
   iv[0] = (kal_uint32)rand();
   iv[2] = (kal_uint32)rand();
   iv[1] = (kal_uint32)rand();
   iv[3] = (kal_uint32)rand();
   slot = BROM_CHAL_BUF + 16 * idx;
   status = brom_secWrapC((kal_uint32)slot, 16, (kal_uint32)iv, BROM_CHAL_KEY, BROM_CHAL_E, BROM_CHAL_F,
                          BROM_CHAL_G);
   *chal = slot;
   *len  = 16;
   if (BROM_SF_OK(status) && !BROM_SF_OK(seed_status))
   {
      status = seed_status;
   }

   return status;
}

/**********************************************************
Description : Check the response to the challenge: RSA public op on the
              signature with the authentication record's challenge key,
              then compare the last 16 bytes of the result block with
              the challenge slot.
Input       : sig, len
Output      : the public-key op's result, BROM_AUTH_ERR_NONE,
              BROM_CHAL_ERR_PK or BROM_CHAL_ERR_MISMATCH
Assumptions : was sub_FFF05448 (0xFFF05448).  A failing op also goes to
              the status detail word.
***********************************************************/
kal_uint32 brom_authResponse(const kal_uint8 *sig, kal_uint32 len)
{
   brom_cipher_req_t req;
   kal_uint32        idx = g_brom_chal_idx;
   kal_uint32        status;
   const kal_uint8  *key;

   bl_timeStampMark(BROM_TS_CHAL, 0);
   brom_clearStatus(2);
   if (0 == g_brom_sec_auth)
   {
      status = BROM_AUTH_ERR_NONE;
   }
   else
   {
      req.arg.in      = (const kal_uint32 *)sig;
      req.arg.len     = len;
      req.arg.out     = (kal_uint32 *)BROM_SEC_OUTBUF;
      req.arg.out_len = BROM_SEC_OUTBUF_LEN;
      req.arg.key     = (const brom_des_key_t *)(g_brom_sec_auth + BROM_AUTH_CHAL_KEY_OFS);
      req.arg.flags   = 0;
      req.ops         = *(const brom_cipher_desc_t *)brom_secTabB();
      status = brom_cipherPlainDec(BROM_SF_HANDLE, BROM_SEC_CTX_B, &req, 0);
      if (!BROM_SF_OK(status))
      {
         g_brom_log.status_detail = status;
         status = BROM_CHAL_ERR_PK;
      }
      else
      {
         key = g_brom_sec_auth + BROM_AUTH_CHAL_KEY_OFS;
         if (0 != memcmp(BROM_CHAL_BUF + 16 * idx,
                         BROM_SEC_OUTBUF + 2 * BROM_IMG_U16(key, 10) - 16, 16))
         {
            status = BROM_CHAL_ERR_MISMATCH;
         }
      }
   }

   bl_timeStampMark(BROM_TS_CHAL, 1);
   return status;
}

/**********************************************************
Description : Check a DA block (SEND_DA with DAA): SHA-1 of the data, RSA
              public op on the trailing signature with the record's DA
              key, compare; when the record lists digests (flags bit 0)
              the digest must also equal entry `index`.
Input       : index, addr, len (with the signature), sig_len
Output      : the public-key op's result, or BROM_AUTH_ERR_NONE /
              BROM_DA_ERR_*
Assumptions : was sub_FFF054EC (0xFFF054EC).
***********************************************************/
kal_uint32 brom_daBlockCheck(kal_uint32 index, kal_uint32 addr, kal_uint32 len, kal_uint32 sig_len)
{
   brom_hash_job_t   job;
   kal_uint8         digest[32];
   brom_cipher_req_t req;
   kal_uint32        sig = addr + len - sig_len;
   kal_uint32        status;

   if (0 == g_brom_sec_auth)
   {
      return BROM_AUTH_ERR_NONE;
   }

   job.buf = addr;
   job.len = len - sig_len;
   job.ops = *(const brom_hash_desc_t *)brom_secTabA();
   if (!BROM_SF_OK(brom_hashJob(BROM_SF_HANDLE, BROM_SEC_CTX_B, &job, digest, 0)))
   {
      return BROM_DA_ERR_HASH;
   }

   req.arg.in      = (const kal_uint32 *)sig;
   req.arg.len     = sig_len;
   req.arg.out     = (kal_uint32 *)BROM_SEC_OUTBUF;
   req.arg.out_len = BROM_SEC_OUTBUF_LEN;
   req.arg.key     = (const brom_des_key_t *)(g_brom_sec_auth + BROM_AUTH_DA_KEY_OFS);
   req.arg.flags   = 0;
   req.ops         = *(const brom_cipher_desc_t *)brom_secTabB();
   status = brom_cipherPlainDec(BROM_SF_HANDLE, BROM_SEC_CTX_B, &req, 0);
   if (!BROM_SF_OK(status))
   {
      return BROM_DA_ERR_PK;
   }

   if (0 != memcmp(digest, BROM_SEC_OUTBUF, brom_secTabAWord()))
   {
      return BROM_DA_ERR_MISMATCH;
   }

   if (0 != (BROM_SEC_AUTH_FLAGS(g_brom_sec_auth) & 1))
   {
      if (BROM_SEC_AUTH_BLOCKS(g_brom_sec_auth) <= index)
      {
         return BROM_DA_ERR_INDEX;
      }

      if (0 != memcmp(digest, g_brom_sec_auth + BROM_AUTH_DIGESTS_OFS + 32 * index, brom_secTabAWord()))
      {
         return BROM_DA_ERR_LIST;
      }
   }

   return status;
}

/**********************************************************
Description : Range check of the image of command 0x88: it must not
              touch any protected range (groups 0x19F).
Input       : addr, len
Output      : 0, BROM_AGBD_ERR_RANGE, or the range check's error
Assumptions : was sub_FFF055CA (0xFFF055CA).
***********************************************************/
kal_uint32 brom_agbdRangeCheck(kal_uint32 addr, kal_uint32 len)
{
   kal_uint32 r = brom_rangeCheckAll(addr, len, BROM_RANGE_MASK_LOAD);

   if (BROM_SF_OK(r))
   {
      if (BROM_RANGE_FREE == r)
      {
         return 0;
      }

      return BROM_AGBD_ERR_RANGE;
   }

   return r;
}

/**********************************************************
Description : Check the image of command 0x88 (kind 6, entry offset set,
              signature type 2, section type 6, key table B, ME ID) and
              call its code.  Sets the two "image ok" words and the image
              address before the call; on failure clears them.
Input       : addr -- image address
Output      : 0 when the image's code returns, or BROM_AGBD_ERR_* /
              BROM_IMG_ERR_AGBD_NULL
Assumptions : was sub_FFF055E6 (0xFFF055E6).  A wrong signature type
              returns at once.  [guess] "AGBD" after brom_imgCheckAgbd.
***********************************************************/
kal_uint32 brom_agbdRun(kal_uint32 addr)
{
   const kal_uint8 *img = (const kal_uint8 *)addr;
   const kal_uint8 *sec;
   const kal_uint8 *hdr;
   brom_imgv_req_t  req;
   kal_uint32       result = 0;
   kal_uint32       status;

   brom_clearStatus(2);
   status = brom_imgFindFirst(img, 0, &hdr);
   if (!BROM_SF_OK(status))
   {
      result = BROM_AGBD_ERR_HEADER;
      goto done;
   }

   status = brom_imgCheckLayout(hdr);
   if (!BROM_SF_OK(status))
   {
      result = BROM_AGBD_ERR_LAYOUT;
      goto done;
   }

   if (6 != BROM_HDR_KIND(hdr))
   {
      result = BROM_AGBD_ERR_KIND;
      goto done;
   }

   if (0 == BROM_HDR_ENTRY(hdr))
   {
      result = BROM_AGBD_ERR_ENTRY;
      goto done;
   }

   if (BROM_IMG_SIG_RSA != BROM_HDR_SIG_TYPE(hdr))
   {
      return BROM_AGBD_ERR_TYPE;
   }

   status = brom_imgFindFirst(img, BROM_SEC_TYPE_AGBD, &sec);
   if (!BROM_SF_OK(status))
   {
      result = BROM_IMG_ERR_AGBD_NULL;
      goto done;
   }

   status = brom_imgCheckAgbd(hdr, sec);
   if (!BROM_SF_OK(status))
   {
      result = BROM_AGBD_ERR_CHECK;
      goto done;
   }

   brom_imgvReqInit1(&req, img);
   req.flags |= BROM_IMGV_MODE81;
   req.key = brom_secKeyTabB();
   bl_timeStampMark(BROM_TS_AGBD, 0);
   status = brom_imgVerify(BROM_SF_HANDLE, BROM_SEC_CTX_B2, &req, 0);
   bl_timeStampMark(BROM_TS_AGBD, 1);
   bl_timeStampSetInfo(BROM_TS_AGBD, 0, BROM_HDR_LEN(hdr), addr);
   if (!BROM_SF_OK(status))
   {
      result = BROM_AGBD_ERR_VERIFY;
      goto done;
   }

   status = brom_checkMeId(sec + BROM_AGBD_MEID_OFS);
   if (!BROM_SF_OK(status))
   {
      result = BROM_AGBD_ERR_MEID;
      goto done;
   }

   g_brom_agbd_ok[0] = BROM_AGBD_OK0;
   g_brom_agbd_ok[1] = BROM_AGBD_OK1;
   g_brom_agbd_ok[2] = addr;
   ((brom_agbd_entry_t)(addr + BROM_HDR_ENTRY(hdr)))();

done:
   g_brom_log.status_detail = status;
   if (!BROM_SF_OK(result))
   {
      g_brom_agbd_ok[0] = 0;
      g_brom_agbd_ok[1] = 0;
      g_brom_agbd_ok[2] = 0;
   }

   return result;
}

/**********************************************************
Description : Range checks of an EPP image and its argument block (the
              latter only when arg_len is not 0).
Input       : addr, len, arg, arg_len
Output      : 0, BROM_EPP_ERR_EMPTY / _RANGE / _RANGE2, or the range
              check's error
Assumptions : was sub_FFF05736 (0xFFF05736).
***********************************************************/
kal_uint32 brom_eppRangeCheck(kal_uint32 addr, kal_uint32 len, kal_uint32 arg, kal_uint32 arg_len)
{
   kal_uint32 r;

   if (0 == len)
   {
      return BROM_EPP_ERR_EMPTY;
   }

   r = brom_rangeCheckAll(addr, len, BROM_RANGE_MASK_LOAD);
   if (!BROM_SF_OK(r))
   {
      return r;
   }

   if (BROM_RANGE_FREE != r)
   {
      return BROM_EPP_ERR_RANGE;
   }

   if (0 != arg_len)
   {
      r = brom_rangeCheckAll(arg, arg_len, BROM_RANGE_MASK_LOAD);
      if (!BROM_SF_OK(r))
      {
         return r;
      }

      if (BROM_RANGE_FREE != r)
      {
         return BROM_EPP_ERR_RANGE2;
      }
   }

   return 0;
}

/**********************************************************
Description : Check an EPP image (kind 7, signature type 2, length as
              announced, entry offset set; the signature with key table
              A only when configuration bit B9 is set) and call its code
              with (arg, arg_len, EPP parameter block or 0, 0xFFF0BD94).
              Afterwards (also after a failure) the image and the
              argument block are filled with 0x45.
Input       : addr, len, arg, arg_len; out -- receives the code's result
              (0 when it was not called)
Output      : 0 or BROM_EPP_ERR_*
Assumptions : was sub_FFF0577E (0xFFF0577E).  1000 us pause after the
              call.
***********************************************************/
kal_uint32 brom_eppRun(kal_uint32 addr, kal_uint32 len, kal_uint32 arg, kal_uint32 arg_len, kal_uint32 *out)
{
   const kal_uint8 *img = (const kal_uint8 *)addr;
   const kal_uint8 *param;
   const kal_uint8 *hdr;
   brom_imgv_req_t  req;
   kal_uint32       result = 0;
   kal_uint32       status;

   brom_clearStatus(2);
   *out  = 0;
   param = 0;
   status = brom_imgFindFirst(img, 0, &hdr);
   if (!BROM_SF_OK(status))
   {
      result = BROM_EPP_ERR_HEADER;
      goto done;
   }

   status = brom_imgCheckLayout(hdr);
   if (!BROM_SF_OK(status))
   {
      result = BROM_EPP_ERR_LAYOUT;
      goto done;
   }

   if (7 != BROM_HDR_KIND(hdr))
   {
      result = BROM_EPP_ERR_KIND;
      goto done;
   }

   if (BROM_IMG_SIG_RSA != BROM_HDR_SIG_TYPE(hdr))
   {
      result = BROM_EPP_ERR_TYPE;
      goto done;
   }

   if (BROM_HDR_LEN(hdr) != len)
   {
      result = BROM_EPP_ERR_LEN;
      goto done;
   }

   if (0 == BROM_HDR_ENTRY(hdr))
   {
      result = BROM_EPP_ERR_ENTRY;
      goto done;
   }

   brom_eppParamPresent(&param);
   if (0 != brom_scB9())
   {
      brom_imgvReqInit1(&req, img);
      req.flags |= BROM_IMGV_MODE81;
      req.key = brom_secKeyTabA();
      status = brom_imgVerify(BROM_SF_HANDLE, BROM_SEC_CTX_B2, &req, 0);
      if (!BROM_SF_OK(status))
      {
         result = BROM_EPP_ERR_VERIFY;
         goto done;
      }
   }

   *out = ((brom_epp_entry_t)(addr + BROM_HDR_ENTRY(hdr)))(arg, arg_len, param, BROM_EPP_ARG_TABLE);
   bl_delayUs(BROM_EPP_SETTLE_US);

done:
   g_brom_log.status_detail = status;
   if (0 != len)
   {
      __rt_memset((void *)addr, BROM_EPP_FILL, len);
   }

   if (0 != arg_len)
   {
      __rt_memset((void *)arg, BROM_EPP_FILL, arg_len);
   }

   return result;
}

/**********************************************************
Description : Counter block: 32-bit id (two half-word registers) and a
              16-bit value.
Input       : None
Output      : the id / the value
Assumptions : was sub_FFF05894 (0xFFF05894), was sub_FFF058D8
              (0xFFF058D8).  [guess] anti-rollback counter.
***********************************************************/
kal_uint32 brom_counterId(void)
{
   return DRV_Reg16(BROM_CTR_ID_LO) | (DRV_Reg16(BROM_CTR_ID_HI) << 16);
}

kal_uint32 brom_counterGet(void)
{
   return DRV_Reg16(BROM_CTR_VALUE);
}

/**********************************************************
Description : Write the id / the value, start the block (brom_a0710Start
              with 2 / 1) and read it back.
Input       : id / value
Output      : 0, or BROM_CTR_ERR_ID_START / _ID_READ / _VAL_START /
              _VAL_READ
Assumptions : was sub_FFF058A0 (0xFFF058A0), was sub_FFF058DE
              (0xFFF058DE).  The start result goes to the status detail
              word when that is still 0.
***********************************************************/
kal_uint32 brom_counterSetId(kal_uint32 id)
{
   kal_uint32 r = 0;
   kal_uint32 status;

   DRV_WriteReg16(BROM_CTR_ID_HI, id >> 16);
   DRV_WriteReg16(BROM_CTR_ID_LO, id);
   status = brom_a0710Start(BROM_CTR_START_VALUE);
   if (!BROM_SF_OK(status))
   {
      r = BROM_CTR_ERR_ID_START;
   }
   else if (brom_counterId() != id)
   {
      r = BROM_CTR_ERR_ID_READ;
   }

   if (0 == g_brom_log.status_detail)
   {
      g_brom_log.status_detail = status;
   }

   return r;
}

kal_uint32 brom_counterSet(kal_uint32 value)
{
   kal_uint32 r = 0;
   kal_uint32 status;

   DRV_WriteReg16(BROM_CTR_VALUE, value);
   status = brom_a0710Start(BROM_CTR_START_ID);
   if (!BROM_SF_OK(status))
   {
      r = BROM_CTR_ERR_VAL_START;
   }
   else if (brom_counterGet() != value)
   {
      r = BROM_CTR_ERR_VAL_READ;
   }

   if (0 == g_brom_log.status_detail)
   {
      g_brom_log.status_detail = status;
   }

   return r;
}

/**********************************************************
Description : Command 0xE4: program a fresh counter id.  Waits 10 s when
              the value is still 0xFFFF; seeds the generator from the
              seed register (or the random pool), makes four key blocks,
              runs them through brom_secWrapC, and writes the sum of the
              first block's words as id and 0xFFFF as value (unlocked).
Input       : value -- receives the id
Output      : 0 or BROM_CTR_ERR_*
Assumptions : was sub_FFF05914 (0xFFF05914).  The last block result goes
              to the status detail word when that is still 0.
***********************************************************/
kal_uint32 brom_counterInit(kal_uint32 *value)
{
   kal_uint32 e[12];
   kal_uint32 d[8];
   kal_uint32 c[4];
   kal_uint32 k[4];
   kal_uint32 seed;
   kal_uint32 status;
   kal_uint32 r;
   kal_uint32 i;

   brom_clearStatus(2);
   if (0xFFFF == brom_counterGet())
   {
      bl_delayMs(BROM_CTR_WAIT_MS);
   }

   seed = DRV_Reg16(BROM_CTR_SEED);
   if (0 == seed)
   {
      seed = g_brom_rnd_pool[~bl_getTick() & 0x1F];
   }

   seed = (seed << 17) + g_brom_rnd_pool[bl_getTick() & 0x1F];
   brom_randFill(k, 4, seed, 1);
   brom_randFill(c, 4, seed, 0);
   brom_randFill(d, 8, seed, 0);
   brom_randFill(e, 12, seed, 0);
   status = brom_secWrapC((kal_uint32)k, 16, (kal_uint32)c, (kal_uint32)d, (kal_uint32)e, (kal_uint32)&e[4],
                          (kal_uint32)&e[8]);
   if (!BROM_SF_OK(status))
   {
      r = BROM_CTR_ERR_KEYS;
   }
   else
   {
      *value = 0;
      for (i = 0; i < 4; i++)
      {
         *value += k[i];
      }

      status = brom_a0710Unlock();
      if (!BROM_SF_OK(status))
      {
         r = BROM_CTR_ERR_UNLOCK;
      }
      else
      {
         r = brom_counterSetId(*value);
         if (BROM_SF_OK(r))
         {
            r = brom_counterSet(0xFFFF);
         }

         status = brom_a0710Lock();
         if (!BROM_SF_OK(status) && (0 == r))
         {
            r = BROM_CTR_ERR_LOCK;
         }
      }
   }

   if (0 == g_brom_log.status_detail)
   {
      g_brom_log.status_detail = status;
   }

   return r;
}

/**********************************************************
Description : Counter section check (certificate): the section's id must
              equal the block's id; the value (or, while it is 0xFFFF,
              the section's start value, at most 0xFFFE) must not be 0
              and is counted down by one.
Input       : sec -- counter section (type 12)
Output      : 0 or BROM_CTR_ERR_*
Assumptions : was sub_FFF05A04 (0xFFF05A04).
***********************************************************/
kal_uint32 brom_counterCheck(const kal_uint8 *sec)
{
   kal_uint32 status = 0;
   kal_uint32 r;
   kal_uint32 v;

   brom_clearStatus(2);
   if (0 == sec)
   {
      r = BROM_CTR_ERR_NO_SEC;
   }
   else if (BROM_IMG_U32(sec, 8) != brom_counterId())
   {
      r = BROM_CTR_ERR_ID;
   }
   else
   {
      v = brom_counterGet();
      if (0xFFFF == v)
      {
         v = BROM_IMG_U16(sec, 12);
         if (v >= 0xFFFF)
         {
            v = 0xFFFE;
         }
      }

      if (0 == v)
      {
         r = BROM_CTR_ERR_ZERO;
      }
      else
      {
         status = brom_a0710Unlock();
         if (!BROM_SF_OK(status))
         {
            r = BROM_CTR_ERR_UNLOCK;
         }
         else
         {
            r = brom_counterSet((kal_uint16)(v - 1));
            status = brom_a0710Lock();
            if (!BROM_SF_OK(status) && (0 == r))
            {
               r = BROM_CTR_ERR_LOCK;
            }
         }
      }
   }

   if (0 == g_brom_log.status_detail)
   {
      g_brom_log.status_detail = status;
   }

   return r;
}

/**********************************************************
Description : Set bits 0-2 of the counter block's control register.
Input       : None
Output      : None
Assumptions : was sub_FFF05A82 (0xFFF05A82).
***********************************************************/
void brom_counterEnable(void)
{
   DRV_WriteReg16(BROM_CTR_CTL, DRV_Reg16(BROM_CTR_CTL) | 7);
}

/**********************************************************
Description : Patch image sections: the descriptor (type 10) must give
              1..255 entries and a getter, and the mark list (type 15)
              must hold exactly that many bytes.
Input       : desc, marks
Output      : 0, or BROM_PATCH_ERR_DESC .. BROM_PATCH_ERR_SIZE
Assumptions : was sub_FFF05AAC (0xFFF05AAC).
***********************************************************/
kal_uint32 brom_patchCheckSecs(const brom_patch_desc_t *desc, const kal_uint8 *marks)
{
   kal_uint32 r = 0;
   kal_uint32 n;

   if (0 == desc)
   {
      r = BROM_PATCH_ERR_DESC;
   }
   else
   {
      n = desc->count;

      if ((0 == n) || (n > 0xFF))
      {
         r = BROM_PATCH_ERR_COUNT;
      }
      else if (0 == desc->get)
      {
         r = BROM_PATCH_ERR_GET;
      }
      else if (0 == marks)
      {
         r = BROM_PATCH_ERR_MARKS;
      }
      else if (n != (kal_uint32)(BROM_IMG_U16(marks, 4) - 8))
      {
         r = BROM_PATCH_ERR_SIZE;
      }
   }

   return r;
}

/**********************************************************
Description : Install the patches: for each entry i marked 'P' in the
              mark list, ask the image's getter for a function address
              and put it into entry i of the function table.  The getter
              and every address must lie in the image's code (load
              address + list offset .. load address + length - signature
              length).  Each entry is logged (tag 'R', 25) unless the
              descriptor's flag 0x1 hides warnings.
Input       : fi -- FILE_INFO; desc; marks
Output      : 0, 0x7050 (getter outside the image), or the last failure
              (0x7051 no address, 0x7052 address outside, or the
              getter's own status); a mark past entry 7 only warns (0xF2)
Assumptions : was sub_FFF05AF0 (0xFFF05AF0).  The function table is the
              one at 0x70004060 (entries 0..7).  [guess] that the kind-9
              image is a ROM patch.
***********************************************************/
kal_uint32 brom_patchApply(const kal_uint8 *fi, const brom_patch_desc_t *desc, const kal_uint8 *marks)
{
   kal_uint32       result = 0;
   kal_uint32       lo;
   kal_uint32       hi;
   kal_uint32       n;
   kal_uint32       fn;
   kal_uint32       r;
   kal_uint8        i;
   brom_patch_get_t get;

   lo  = BROM_IMG_U32(fi, 0x1C) + BROM_IMG_U32(fi, 0x28);
   hi  = lo + (BROM_HDR_LEN(fi) - BROM_IMG_U32(fi, 0x28) - BROM_HDR_SIG_LEN(fi));
   get = desc->get;

   if ((lo > (kal_uint32)get) || (hi <= (kal_uint32)get))
   {
      result = BROM_PATCH_ERR_GET_RANGE;
   }
   else
   {
      n = desc->count;

      for (i = 0; i < n; i++)
      {
         if ('P' != marks[8 + i])
         {
            continue;
         }

         if (i >= BROM_PATCH_ENTRIES)
         {
            r = BROM_PATCH_WARN_ENTRY;
         }
         else
         {
            fn = 0;
            r = get(i, &fn);

            if (0 == r)
            {
               if (0 == fn)
               {
                  r = BROM_PATCH_ERR_NO_FN;
               }
               else if ((lo > fn) || (hi <= fn))
               {
                  r = BROM_PATCH_ERR_FN_RANGE;
               }
               else
               {
                  BROM_PATCH_FTAB[i] = fn;
               }
            }
         }

         if ((0 == r) || (r >= 0xFF) || (0 == (desc->flags & 1)))
         {
            brom_logTagged((kal_uint16)r, i, 25, 'R');
         }

         if (r >= 0xFF)
         {
            result = r;
         }
      }
   }

   if ((0 != result) && (result < 0xFF))
   {
      result = 0;
   }

   return result;
}

/**********************************************************
Description : Sections of a patch image: FILE_INFO (type 0, layout
              checked), type 14 (optional), the descriptor (type 10) and
              the mark list (type 15).
Input       : img; fi, s14, desc, marks -- outputs, cleared first
Output      : 0, the FILE_INFO lookup / layout status, 0x8114 (no type
              10), 0x8117 (no type 15) or brom_patchCheckSecs's status
Assumptions : was sub_FFF05BB0 (0xFFF05BB0).
***********************************************************/
kal_uint32 brom_patchSections(const kal_uint8 *img, const kal_uint8 **fi, const kal_uint8 **s14,
                              const brom_patch_desc_t **desc, const kal_uint8 **marks)
{
   kal_uint32 r;

   *fi    = 0;
   *s14   = 0;
   *desc  = 0;
   *marks = 0;

   r = brom_imgFindFirst(img, 0, fi);

   if (r >= 0xFF)
   {
      return r;
   }

   r = brom_imgCheckLayout(*fi);

   if (r >= 0xFF)
   {
      return r;
   }

   (void)brom_imgFindFirst(img, 14, s14);

   if (brom_imgFindFirst(img, 10, (const kal_uint8 **)desc) >= 0xFF)
   {
      return BROM_PATCH_ERR_DESC;
   }

   if (brom_imgFindFirst(img, 15, marks) >= 0xFF)
   {
      return BROM_PATCH_ERR_MARKS;
   }

   r = brom_patchCheckSecs(*desc, *marks);

   if (r >= 0xFF)
   {
      return r;
   }

   return 0;
}

/**********************************************************
Description : Check a patch image (kind 9): sections, kind 9, signature
              type 2, list and signature inside the image, the signature
              with the key of ROM table B (flag 8), then install the
              patches.  The four section pointers are kept at 0x70006584
              (cleared on failure).
Input       : img
Output      : 0 or 0x704B .. 0x7053; the status of the failing step goes
              to the detail word
Assumptions : was sub_FFF05C30 (0xFFF05C30).  Time stamp 2.
***********************************************************/
kal_uint32 brom_patchCheck(const kal_uint8 *img)
{
   kal_uint32               result = 0;
   kal_uint32               status;
   const brom_patch_desc_t *desc;
   const kal_uint8         *fi;
   const kal_uint8         *s14;
   const kal_uint8         *marks;
   brom_imgv_req_t          req;

   brom_clearStatus(2);
   status = brom_patchSections(img, &fi, &s14, &desc, &marks);

   if (!BROM_SF_OK(status))
   {
      result = BROM_PATCH_ERR_SECTIONS;
   }
   else if (BROM_PART_KIND9 != BROM_HDR_KIND(fi))
   {
      result = BROM_PATCH_ERR_KIND;
   }
   else if (BROM_IMG_SIG_RSA != BROM_HDR_SIG_TYPE(fi))
   {
      result = BROM_PATCH_ERR_TYPE;
   }
   else if ((BROM_HDR_LIST(fi) + BROM_HDR_SIG_LEN(fi)) >= BROM_HDR_LEN(fi))
   {
      result = BROM_PATCH_ERR_LAYOUT;
   }
   else
   {
      brom_imgvReqInit1(&req, img);
      req.flags |= BROM_IMGV_MODE81;
      req.key = brom_secKeyTabB();
      bl_timeStampMark(BROM_TS_PATCH, 0);
      status = brom_imgVerify(BROM_SF_HANDLE, BROM_SEC_CTX_B2, &req, 0);
      bl_timeStampMark(BROM_TS_PATCH, 1);
      bl_timeStampSetInfo(BROM_TS_PATCH, 0, BROM_HDR_LEN(fi), (kal_uint32)img);

      if (!BROM_SF_OK(status))
      {
         result = BROM_PATCH_ERR_VERIFY;
      }
      else
      {
         status = brom_patchApply(fi, desc, marks);

         if (!BROM_SF_OK(status))
         {
            result = BROM_PATCH_ERR_APPLY;
         }
         else
         {
            g_brom_bdev_state.patch_fi    = fi;
            g_brom_bdev_state.patch_s14   = s14;
            g_brom_bdev_state.patch_desc  = desc;
            g_brom_bdev_state.patch_marks = marks;
         }
      }
   }

   g_brom_log.status_detail = status;

   if (!BROM_SF_OK(result))
   {
      g_brom_bdev_state.patch_fi    = 0;
      g_brom_bdev_state.patch_s14   = 0;
      g_brom_bdev_state.patch_desc  = 0;
      g_brom_bdev_state.patch_marks = 0;
   }

   return result;
}

/**********************************************************
Description : Check the loaded kind-9 record (the patch image), if
              there is one: raise the clock when its partition asks
              (flag 0x2), brom_patchCheck, add the image to the extra
              range on success.  The record ends in state 4.
Input       : None
Output      : 0, 0x1020 (record not loaded) or brom_patchCheck's result
Assumptions : was sub_FFF05D34 (0xFFF05D34).  Time stamp 0x16 + 2 *
              record number.  Called first by brom_imgVerifyAll.
***********************************************************/
kal_uint32 brom_patchRecCheck(void)
{
   kal_uint32       r = 0;
   kal_uint8        ts;
   brom_bdev_rec_t *rec;

   brom_clearStatus(2);
   rec = g_brom_bdev_state.rec_kind9;

   if (0 != rec)
   {
      if ((rec->state < BROM_REC_LOADED) || (rec->status >= 0xFF))
      {
         return BROM_PATCH_ERR_NOT_LOADED;
      }

      if (0 != (rec->part->flags & 2))
      {
         brom_clockUp();
      }

      ts = BROM_TS_IMG_VERIFY(rec->index);
      bl_timeStampMark(ts, 0);
      r = brom_patchCheck((const kal_uint8 *)rec->load_addr);
      bl_timeStampMark(ts, 1);
      bl_timeStampSetInfo(ts, 0, rec->load_len, rec->load_addr);

      if (BROM_SF_OK(r))
      {
         brom_rangeAddExtra(rec->load_addr, rec->load_len);
      }

      rec->state  = BROM_REC_CHECKED;
      rec->status = (kal_uint16)r;

      if (0 == rec->detail)
      {
         rec->detail = (kal_uint16)g_brom_log.status_detail;
      }
   }

   return r;
}

/**********************************************************
Description : RC layout check: section 11 lists 1..4 digests, and the
              image leaves room for them after the list offset and the
              signature.
Input       : hdr, sec11
Output      : 0, BROM_IMG_ERR_HEADER, BROM_RC_ERR_NO_SEC11 / _COUNT /
              _SPACE
Assumptions : was sub_FFF05DBC (0xFFF05DBC).
***********************************************************/
kal_uint32 brom_rcCheckLayout(const kal_uint8 *hdr, const kal_uint8 *sec11)
{
   kal_uint32 n;

   if (0 == hdr)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == sec11)
   {
      return BROM_RC_ERR_NO_SEC11;
   }

   n = BROM_IMG_U16(sec11, 42);
   if ((0 == n) || (n > 4))
   {
      return BROM_RC_ERR_COUNT;
   }

   if (BROM_HDR_LEN(hdr) - BROM_HDR_LIST(hdr) - BROM_HDR_SIG_LEN(hdr) < 32 * n)
   {
      return BROM_RC_ERR_SPACE;
   }

   return 0;
}

/**********************************************************
Description : Address of the RC receive buffer (0x70003640).
Input       : None
Output      : the buffer
Assumptions : was sub_FFF05E04 (0xFFF05E04).
***********************************************************/
kal_uint8 *brom_rcBuf(void)
{
   return (kal_uint8 *)BROM_E5_BUF;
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
   kal_uint32       status;
   const kal_uint8 *e;
   kal_uint32       i;

   if (0 == brom_rcValid())
   {
      return g_brom_rc.status;
   }

   status = brom_secWrapA(data, (kal_uint32)digest);
   if (!BROM_SF_OK(status))
   {
      return BROM_RC_ERR_HASH;
   }

   e = g_brom_rc.list;
   for (i = 0; i < g_brom_rc.sec.count; i++)
   {
      if (0 == memcmp(digest, e, brom_secTabAWord()))
      {
         if (g_brom_rc.index > i)
         {
            return BROM_RC_ERR_OLD_ENTRY;
         }

         if (0 != update)
         {
            g_brom_rc.index = i;
         }

         return status;
      }

      e += 32;
   }

   return BROM_RC_ERR_NOT_LISTED;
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
      return s;
   }

   s = brom_imgCheckLayout(*hdr);
   if (!BROM_SF_OK(s))
   {
      return s;
   }

   if (!BROM_SF_OK(brom_imgFindFirst(img, BROM_SEC_TYPE_RC3, sec3)) && (0 == brom_scOne()))
   {
      return BROM_RC_ERR_NO_SEC3;
   }

   if (!BROM_SF_OK(brom_imgFindFirst(img, BROM_SEC_TYPE_RC11, sec11)))
   {
      return BROM_RC_ERR_NO_SEC11;
   }

   s = brom_rcCheckLayout(*hdr, *sec11);
   if (!BROM_SF_OK(s))
   {
      return s;
   }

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
   kal_uint8        mode;
   kal_uint32       same = 0;
   kal_uint8        digest[32];
   const kal_uint8 *sec11;
   const kal_uint8 *sec3;
   const kal_uint8 *hdr;
   brom_imgv_req_t  req;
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
         if (0 != memcmp(g_brom_rc.digest, digest, brom_secTabAWord()))
         {
            result = BROM_RC_ERR_DIGEST;
            goto done;
         }

         same = 1;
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
   g_brom_log.status_detail = status;
   if (!BROM_SF_OK(result))
   {
      g_brom_rc.flags &= ~BROM_RC_VALID;
      g_brom_rc.sec3 = 0;
      g_brom_rc.list = 0;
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
         rec->detail = (kal_uint16)g_brom_log.status_detail;
      }
   }

   return r;
}

/**********************************************************
Description : Section 2 of a boot-device image (bytes +8 "signed",
              +9 "encrypted", +12 offset, +16 length): check it against
              the configuration and decrypt the area with the engine.
              When secure boot is off through the parameter block, or the
              boot configuration is 2, neither flag may be set.
              Otherwise brom_secZero() must equal "signed", bit 5 of the
              configuration needs "encrypted", and without a section 2
              a boot image (kind 1) is refused when either is on.  The
              area (load address + list offset + offset, length) is
              checked and, when encrypted, decrypted in place with the ROM
              key 0xFFF0B4EC loaded.
Input       : idx -- record number (time-stamp info); fi -- FILE_INFO;
              s2 -- section 2 or NULL
Output      : 0, 0x7008, 0x8101, 0x7000, 0x7001, brom_imgCheckArea's
              status, or 0x7002 when the decryption fails (its status
              goes to the detail word)
Assumptions : was sub_FFF06234 (0xFFF06234).  Time stamp 15.  The first
              word of the key block is left unset, as in brom_secWrapC.
              [guess] meaning of the two flags.
***********************************************************/
kal_uint32 brom_imgDecryptCheck(kal_uint32 idx, const kal_uint8 *fi, const kal_uint8 *s2)
{
   kal_uint32      mode = 0;
   kal_uint32      r = 0;
   kal_uint32      off = 0;
   kal_uint32      zero;
   kal_uint32      bit5;
   brom_des_key_t  key;
   brom_hwc_req_t  req;

   if (0 != brom_secSbcOff())
   {
      off = 1;
   }

   if (BROM_BOOTCFG_ROMKEY == g_brom_bootcfg)
   {
      off = 1;
   }

   if (0 != off)
   {
      if ((0 != s2) && ((0 != BROM_IMG_U8(s2, 9)) || (0 != BROM_IMG_U8(s2, 8))))
      {
         r = BROM_DEC_ERR_NOT_ALLOWED;
      }

      return r;
   }

   zero = brom_secZero();
   bit5 = brom_scBit5();

   if (0 == s2)
   {
      if ((0 != (bit5 | zero)) && (BROM_PART_BOOT == BROM_HDR_KIND(fi)))
      {
         r = BROM_IMG_ERR_SEC_NULL;
      }

      return r;
   }

   if (((0 != zero) && (0 == BROM_IMG_U8(s2, 8))) || ((0 == zero) && (0 != BROM_IMG_U8(s2, 8))))
   {
      return BROM_DEC_ERR_SIGNED;
   }

   if ((0 != bit5) && (0 == BROM_IMG_U8(s2, 9)))
   {
      return BROM_DEC_ERR_ENCRYPTED;
   }

   if (0 != BROM_IMG_U8(s2, 8))
   {
      mode = 1;
   }

   if (0 != BROM_IMG_U8(s2, 9))
   {
      mode |= 2;
   }

   if (0 == mode)
   {
      return r;
   }

   r = brom_imgCheckArea(fi, s2);

   if (!BROM_SF_OK(r))
   {
      return r;
   }

   __rt_memclr_w(&req, sizeof(req));
   req.buf       = BROM_IMG_U32(fi, 0x1C) + BROM_HDR_LIST(fi) + BROM_IMG_U32(s2, 12);
   req.len       = BROM_IMG_U32(s2, 16);
   req.key       = &key;
   key.iv        = BROM_DEC_IV;
   key.key_len   = 0;
   key.chained   = 1;
   req.ladder[0] = BROM_DEC_LADDER;
   req.ladder[1] = BROM_DEC_LADDER + 4;
   req.ladder[2] = BROM_DEC_LADDER + 8;

   if (0 != (mode & 2))
   {
      brom_secKeyLoad(BROM_DEC_KEY);
      req.opt = 3;
      bl_timeStampMark(BROM_TS_DECRYPT, 0);
      r = brom_hwDecrypt(BROM_SF_HANDLE, BROM_SEC_CTX_B2, &req);
      bl_timeStampMark(BROM_TS_DECRYPT, 1);
      bl_timeStampSetInfo(BROM_TS_DECRYPT, idx, req.len, req.buf);
      brom_secKeyClear();

      if (!BROM_SF_OK(r))
      {
         g_brom_log.status_detail = r;
         r = BROM_DEC_ERR_DECRYPT;
      }
   }

   return r;
}
