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
 *   Crypto engine set-up before the ME ID; secure-boot mode queries (SBC,
 *   SLA, DAA) and SBC off.  Security check flows behind
 *   the download commands, first part: key tables,
 *   wrappers and ME ID; security set-up at boot and hand-over; the certificate
 *   (SEND_CERT), the authentication record (SEND_AUTH) and the challenge/response
 *   (0xE3) that unlock SLA; DA block checks; the image of command 0x88 (AGBD)
 *   and the EPP image.  Signatures are checked with brom_imgVerify (RSA over
 *   SHA-1, src/br_secsvc.c) with the handle at 0x70005248.
 *
 * Source:
 * -------
 *   ROM 0xFFF04EBC .. 0xFFF05893, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_boot.h"
#include "br_log.h"
#include "usbdl_usb_drv.h"
#include "br_sec.h"
#include "br_secsvc.h"
#include "br_seccfg.h"
#include "br_des.h"
#include "br_secflow.h"
#include "br_cmd.h"
#include "bl_time_stamp_util.h"
#include "br_timer.h"
#include "br_range.h"
#include "br_bootimg.h"
#include "br_GFH.h"
#include "br_imgrange.h"
#include "br_dacmd.h"
#include "br_bootdev.h"

#define BROM_SEC_ARG_BUF         (0x700060B8)   /* = BROM_SEC_OUTBUF; the ROM loads it directly */

#define BROM_SF_OK(s)            ((s) < 0xFF)

#define BROM_SF_HANDLE           ((brom_sec_handle_t *)BROM_SEC_CTX_A)

#define BROM_TS_CERT             (4)

#define BROM_TS_AGBD             (5)

#define BROM_TS_CHAL             (6)

#define BROM_EPP_FILL            (0x45)

#define BROM_EPP_SETTLE_US       (1000)

/* Security state of this object, one .bss area at 0x70004214 (the ROM reaches every field
   from that base).  [dump] addresses */
kal_uint8        *g_brom_sec_param;           /* 0x70004214 */
kal_uint32        g_brom_cert_img;            /* 0x70004218 */
kal_uint32        g_brom_cert_len;            /* 0x7000421C */
kal_uint8        *g_brom_sec_auth;            /* 0x70004220 */
kal_uint32        g_brom_auth_img;            /* 0x70004224 */
kal_uint32        g_brom_auth_len;            /* 0x70004228 */
kal_uint32        g_brom_chal_idx;            /* 0x7000422C */
kal_uint32        BROM_ME_SRC[4];             /* 0x70004230 */
kal_uint8         g_brom_me_iv[16];           /* 0x70004240 */
kal_uint8         g_brom_me_key[32];          /* 0x70004250 */
kal_uint8         g_brom_me_efg[3][16];       /* 0x70004270 */
kal_uint8         BROM_CHAL_BUF[64];          /* 0x700042A0 */
kal_uint8         g_brom_chal_key[32];        /* 0x700042E0 */
kal_uint8         g_brom_chal_efg[3][16];     /* 0x70004300 */

typedef void       (*brom_agbd_entry_t)(void);

typedef kal_uint32 (*brom_epp_entry_t)(kal_uint32 arg, kal_uint32 arg_len, const kal_uint8 *param,
                                       const void *table);

/**********************************************************
Description : Set up the crypto engine before the ME ID is derived: the
              seed registers for boot configurations 1 and 3, then
              control bit 6.
Input       : None
Output      : None
Assumptions : was sub_FFF04EBC (0xFFF04EBC).  Meaning of the bits [guess].
***********************************************************/
void brom_secEngineSetup(void)
{
   kal_uint8 cfg = g_brom_bootcfg;

   if ((1 == cfg) || (3 == cfg))
   {
      brom_secSetSeed();
   }

   brom_secCtlBit6();
}
/**********************************************************
Description : Secure boot (SBC) enabled?
Input       : None
Output      : brom_scSbc(), or 0 when the parameter block clears it
Assumptions : was sub_FFF04ED4 (0xFFF04ED4).  Flag 0x8 of the parameter
              block switches it off.  Meaning from the public protocol
              [guess].
***********************************************************/
kal_uint32 brom_secSbc(void)
{
   kal_uint32 r = brom_scSbc();
   kal_uint8 *p = g_brom_sec_param;

   if ((0 != p) && (0 != (BROM_SEC_PARAM_FLAGS(p) & 8)))
   {
      r = 0;
   }

   return r;
}
/**********************************************************
Description : SLA (authentication of the host) required?
Input       : None
Output      : brom_scSla(), or 0
Assumptions : was sub_FFF04EEC (0xFFF04EEC).  Off when flag 0x1 of the
              parameter block or flag 0x1 of the authentication record
              is set.  [guess] meaning.
***********************************************************/
kal_uint32 brom_secSla(void)
{
   kal_uint32 r = brom_scSla();
   kal_uint8 *p = g_brom_sec_param;

   if ((0 != p) && (0 != (BROM_SEC_PARAM_FLAGS(p) & 1)))
   {
      r = 0;
   }

   p = g_brom_sec_auth;

   if ((0 != p) && (0 != (BROM_SEC_AUTH_FLAGS(p) & 1)))
   {
      r = 0;
   }

   return r;
}
/**********************************************************
Description : DAA (download agent authentication) required?
Input       : None
Output      : brom_scDaa(), or 0
Assumptions : was sub_FFF04F12 (0xFFF04F12).  Off with flag 0x2 of the
              parameter block.  [guess] meaning.
***********************************************************/
kal_uint32 brom_secDaa(void)
{
   kal_uint32 r = brom_scDaa();
   kal_uint8 *p = g_brom_sec_param;

   if ((0 != p) && (0 != (BROM_SEC_PARAM_FLAGS(p) & 2)))
   {
      r = 0;
   }

   return r;
}
/**********************************************************
Description : Does the parameter block switch secure boot off (flag 0x8)?
Input       : None
Output      : 1 or 0
Assumptions : was sub_FFF04F2A (0xFFF04F2A).  The same test as in
              brom_secSbc.
***********************************************************/
kal_uint32 brom_secSbcOff(void)
{
   kal_uint8 *p = g_brom_sec_param;

   if ((0 != p) && (0 != (BROM_SEC_PARAM_FLAGS(p) & 8)))
   {
      return 1;
   }

   return 0;
}
/**********************************************************
Description : Entry of ROM table A picked by brom_scKeyIdxA().
Input       : None
Output      : 0xFFF0B54C + 272 * index
Assumptions : was sub_FFF04F40 (0xFFF04F40).  Contents [unknown]
              (key material?).
***********************************************************/
const kal_uint8 *brom_secKeyTabA(void)
{
   return (const kal_uint8 *)(BROM_SEC_KEYTAB_A + BROM_SEC_ENTRY_SIZE * brom_scKeyIdxA());
}
/**********************************************************
Description : Entry of ROM table B picked by brom_scKeyIdxB().
Input       : None
Output      : 0xFFF0B98C + 272 * index
Assumptions : was sub_FFF04F52 (0xFFF04F52).
***********************************************************/
const kal_uint8 *brom_secKeyTabB(void)
{
   return (const kal_uint8 *)(BROM_SEC_KEYTAB_B + BROM_SEC_ENTRY_SIZE * brom_scKeyIdxB());
}
/**********************************************************
Description : Call brom_hashJob with an argument block {a, 0x20C, four
              words from brom_secTabA()}.
Input       : a, b
Output      : its result
Assumptions : was sub_FFF04F64 (0xFFF04F64).  Purpose [unknown].
***********************************************************/
kal_uint32 brom_secWrapA(kal_uint32 a, kal_uint32 b)
{
   brom_hash_job_t job;

   job.buf = a;
   job.len = 0x20C;
   job.ops = *(const brom_hash_desc_t *)brom_secTabA();
   return brom_hashJob((brom_sec_handle_t *)BROM_SEC_CTX_A, BROM_SEC_CTX_B, &job,
                       (kal_uint8 *)b, 0);
}
/**********************************************************
Description : brom_rcCheck(a, b) when brom_scBit6() is set.
Input       : a, b
Output      : its result, else 0
Assumptions : was sub_FFF04F94 (0xFFF04F94).
***********************************************************/
kal_uint32 brom_secWrapB(kal_uint32 a, kal_uint32 b)
{
   kal_uint32 r = 0;

   if (0 != brom_scBit6())
   {
      r = brom_rcCheck(a, b);
   }

   return r;
}
/**********************************************************
Description : Call brom_hwDecrypt with an argument block built from the
              seven arguments, with the 8 words of `d` loaded around it.
Input       : a .. g
Output      : its result
Assumptions : was sub_FFF04FB2 (0xFFF04FB2).  The first word of the small
              block at sp+4 is left unset, as in the ROM.  Purpose
              [unknown].
***********************************************************/
kal_uint32 brom_secWrapC(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_uint32 d,
                         kal_uint32 e, kal_uint32 f, kal_uint32 g)
{
   kal_uint32 blk[8];
   struct
   {
      kal_uint32 unset;
      kal_uint32 c;
      kal_uint32 zero;
      kal_uint8  one;
   } small;
   kal_uint32 r;

   __rt_memclr_w(blk, sizeof(blk));
   blk[0]     = a;
   blk[1]     = b;
   blk[2]     = (kal_uint32)&small;
   small.c    = c;
   small.zero = 0;
   small.one  = 1;
   blk[4]     = e;
   blk[5]     = f;
   blk[6]     = g;
   blk[7]     = 3;
   brom_secKeyLoad((const kal_uint32 *)d);
   r = brom_hwDecrypt((brom_sec_handle_t *)BROM_SEC_CTX_A, BROM_SEC_CTX_B2, (brom_hwc_req_t *)blk);
   ((void (*)(kal_uint32))brom_secKeyClear)(r);   /* the ROM passes r (unused) */
   return r;
}
/**********************************************************
Description : Empty function, called once by brom_secBootInit.
Input       : None
Output      : None
Assumptions : was nullsub_10 (0xFFF0500A).
***********************************************************/
void brom_secNull2(void)
{
}
/**********************************************************
Description : Sum of two SRAM addresses, 0x70002940 + 0x70002D40.
Input       : None
Output      : 0xE0005680
Assumptions : was sub_FFF0500C (0xFFF0500C).  brom_secBootInit passes the
              result in r0 to brom_rcInit, which takes no argument.
              [guess] the start and end of a 1 KB area, added by mistake.
***********************************************************/
kal_uint32 brom_secSramSum(void)
{
   return (kal_uint32)BROM_SEC_SUM_A + (kal_uint32)BROM_SEC_SUM_B;
}
/**********************************************************
Description : Derive the ME ID: decrypt the 16 bytes at 0x70004230 with
              the engine (key 0x70004250, IV 0x70004240, three more
              blocks at 0x70004270) into `id`.
Input       : id -- 16 bytes out (0x70004548)
Output      : brom_secWrapC's result, or 0x700C after a failure (the ID
              is then zeroed and the failure goes to the detail word)
Assumptions : was sub_FFF05014 (0xFFF05014).  The source blocks are
              filled from rand() by brom_secBootInit, so the result
              depends on the engine's own keys.  [guess]
***********************************************************/
typedef struct { kal_uint32 w[4]; } brom_me_id_t;

kal_uint32 brom_meIdDerive(kal_uint32 *id)
{
   kal_uint32 r;

   brom_clearStatus(2);
   *(brom_me_id_t *)id = *(brom_me_id_t *)BROM_ME_SRC;
   r = brom_secWrapC((kal_uint32)id, BROM_ME_ID_LEN, BROM_ME_IV, BROM_ME_KEY,
                     BROM_ME_E, BROM_ME_F, BROM_ME_G);

   if (r >= 0xFF)
   {
      memset(id, 0, 16);
      g_brom_bdev_detail = r;
      return BROM_SEC_ERR_ME_ID;
   }

   return r;
}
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
Description : Security set-up of the boot prelude: fill the eight
              buffers of the table at 0x70004020 from rand() (seed = the
              entry number), RC record, the public-key argument block,
              engine set-up and the ME ID.  A failure is logged.
Input       : None
Output      : None
Assumptions : was sub_FFF05080 (0xFFF05080).  The argument block gets
              bl_timeStampMark / bl_timeStampSetInfo as its callbacks.
***********************************************************/
void brom_secBootInit(void)
{
   kal_uint32 i;
   kal_uint32 r;

   for (i = 0; i < BROM_SEED_BUFS; i++)
   {
      brom_randFill(g_brom_seed_tab[i].buf, g_brom_seed_tab[i].len >> 2, i, 1);
   }

   (void)brom_secSramSum();
   brom_rcInit();
   brom_secNull2();
   (void)brom_secArgInit((brom_sec_arg_t *)BROM_SEC_CTX_A, BROM_SEC_ARG_BUF,
                         BROM_SEC_OUTBUF_LEN, (kal_uint32)bl_timeStampMark,
                         (kal_uint32)bl_timeStampSetInfo);
   brom_secEngineSetup();
   r = brom_meIdDerive((kal_uint32 *)g_brom_me_id);

   if (r >= 0xFF)
   {
      brom_logError((kal_uint16)r, (kal_uint16)g_brom_bdev_detail);
      brom_clearStatus(2);
   }
}
/**********************************************************
Description : Reset the security state before the command loop.
Input       : None
Output      : None
Assumptions : was sub_FFF050E6 (0xFFF050E6).  Clears the "authenticated"
              flag; the hook behind brom_secZero() never runs.
***********************************************************/
void brom_secInit(void)
{
   g_brom_auth_ok = 0;

   if (0 != brom_secZero())
   {
      brom_secNull();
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
Description : Length check of the certificate buffer: 1 .. its size.
Input       : len
Output      : 0, or BROM_CERT_ERR_LEN (0x400)
Assumptions : was sub_FFF05160 (0xFFF05160).  The size is the distance
              to the next buffer.
***********************************************************/
kal_uint32 brom_certLenCheck(kal_uint32 len)
{
   kal_uint32 max = (kal_uint32)(g_brom_auth_buf - g_brom_cert_buf);

   if ((0 == len) || (max < len))
   {
      return BROM_CERT_ERR_LEN;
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
   kal_uint32       status;
   const kal_uint8 *ctr;
   brom_imgv_req_t  req;
   const kal_uint8 *hdr;
   kal_uint32       result = 0;
   const kal_uint8 *sec;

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

   g_brom_sec_ok.cert[0] = BROM_CERT_OK0;
   g_brom_sec_ok.cert[1] = BROM_CERT_OK1;
   g_brom_sec_param  = (kal_uint8 *)sec;
   g_brom_cert_img   = buf;
   g_brom_cert_len   = BROM_HDR_LEN(hdr);

done:
   g_brom_bdev_detail = status;
   if (!BROM_SF_OK(result))
   {
      g_brom_sec_ok.cert[0] = 0;
      g_brom_sec_ok.cert[1] = 0;
      g_brom_sec_param  = 0;
      g_brom_cert_img   = 0;
      g_brom_cert_len   = 0;
   }

   return result;
}
/**********************************************************
Description : Length check of the authentication buffer: 1 .. its size.
Input       : len
Output      : 0, or BROM_AUTH_ERR_LEN (0x900)
Assumptions : was sub_FFF05304 (0xFFF05304).
***********************************************************/
kal_uint32 brom_authLenCheck(kal_uint32 len)
{
   kal_uint32 max = (kal_uint32)(g_brom_e5_buf - g_brom_auth_buf);

   if ((0 == len) || (max < len))
   {
      return BROM_AUTH_ERR_LEN;
   }

   return 0;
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
   kal_uint32       status;
   brom_imgv_req_t  req;
   const kal_uint8 *hdr;
   const kal_uint8 *sec;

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
   kal_uint32 r = 0;
   kal_uint32 a, b, c, v;

   a = DRV_Reg16(BROM_HWSEED_A);
   b = DRV_Reg16(BROM_HWSEED_B);
   c = DRV_Reg16(BROM_HWSEED_C);
   v = a + (b << 6) + (c << 12);
   *out = v | (~v << 16);
   return r;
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
   kal_uint32  idx;
   kal_uint32  iv[4];
   kal_uint32  seed_status;
   kal_uint32  seed;
   kal_uint32  status;

   seed_status = brom_hwSeed(&seed);
   idx = seed & 3;
   g_brom_chal_idx = idx;
   srand(seed);
   iv[0] = (kal_uint32)rand();
   iv[2] = (kal_uint32)rand();
   iv[1] = (kal_uint32)rand();
   iv[3] = (kal_uint32)rand();
   status = brom_secWrapC((kal_uint32)(BROM_CHAL_BUF + 16 * idx), 16, (kal_uint32)iv, BROM_CHAL_KEY, BROM_CHAL_E, BROM_CHAL_F,
                          BROM_CHAL_G);
   *chal = BROM_CHAL_BUF + 16 * idx;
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
   kal_uint32        klen;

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
         g_brom_bdev_detail = status;
         status = BROM_CHAL_ERR_PK;
      }
      else
      {
         key = g_brom_sec_auth + BROM_AUTH_CHAL_KEY_OFS;
         klen = 2 * BROM_IMG_U16(key, 10);
         if (0 != memcmp(BROM_CHAL_BUF + 16 * idx,
                         BROM_SEC_OUTBUF + klen - 16, 16))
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
   brom_cipher_req_t req;
   kal_uint8         digest[32];
   brom_hash_job_t   job;
   kal_uint32        sig = addr + len - sig_len;
   kal_uint32        idx = index;
   kal_uint32        status;

   if (0 == g_brom_sec_auth)
   {
      status = BROM_AUTH_ERR_NONE;
      goto done;
   }

   job.buf = addr;
   job.len = len - sig_len;
   job.ops = *(const brom_hash_desc_t *)brom_secTabA();
   if (!BROM_SF_OK(brom_hashJob(BROM_SF_HANDLE, BROM_SEC_CTX_B, &job, digest, 0)))
   {
      status = BROM_DA_ERR_HASH;
      goto done;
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
      status = BROM_DA_ERR_PK;
      goto done;
   }

   if (0 != memcmp(digest, BROM_SEC_OUTBUF, brom_secTabAWord()))
   {
      status = BROM_DA_ERR_MISMATCH;
      goto done;
   }

   if (0 != (BROM_SEC_AUTH_FLAGS(g_brom_sec_auth) & 1))
   {
      if (BROM_SEC_AUTH_BLOCKS(g_brom_sec_auth) <= idx)
      {
         status = BROM_DA_ERR_INDEX;
         goto done;
      }

      if (0 != memcmp(digest, g_brom_sec_auth + BROM_AUTH_DIGESTS_OFS + 32 * idx, brom_secTabAWord()))
      {
         status = BROM_DA_ERR_LIST;
         goto done;
      }
   }


done:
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
      if (BROM_RANGE_FREE != r)
      {
         return BROM_AGBD_ERR_RANGE;
      }

      return 0;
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
   brom_imgv_req_t  req;
   const kal_uint8 *hdr;
   const kal_uint8 *sec;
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

   g_brom_sec_ok.agbd[0] = BROM_AGBD_OK0;
   g_brom_sec_ok.agbd[1] = BROM_AGBD_OK1;
   g_brom_sec_ok.agbd[2] = addr;
   ((brom_agbd_entry_t)(addr + BROM_HDR_ENTRY(hdr)))();

done:
   g_brom_bdev_detail = status;
   if (!BROM_SF_OK(result))
   {
      g_brom_sec_ok.agbd[0] = 0;
      g_brom_sec_ok.agbd[1] = 0;
      g_brom_sec_ok.agbd[2] = 0;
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
   kal_uint32 mask = BROM_RANGE_MASK_LOAD;
   kal_uint32 r;

   if (0 < len)
   {
      r = brom_rangeCheckAll(addr, len, mask);
      if (!BROM_SF_OK(r))
      {
         return r;
      }

      if (BROM_RANGE_FREE != r)
      {
         return BROM_EPP_ERR_RANGE;
      }
   }
   else
   {
      return BROM_EPP_ERR_EMPTY;
   }

   if (0 < arg_len)
   {
      r = brom_rangeCheckAll(arg, arg_len, mask);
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
   kal_uint32 addr_ = addr;
   brom_imgv_req_t  req;
   const kal_uint8 *hdr;
   const kal_uint8 *param;
   const kal_uint8 *img = (const kal_uint8 *)addr_;
   kal_uint32       result = 0;
   kal_uint32       status;
   brom_epp_entry_t entry;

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

   entry = (brom_epp_entry_t)(addr_ + BROM_HDR_ENTRY(hdr));
   *out = entry(arg, arg_len, param, BROM_EPP_ARG_TABLE);
   bl_delayUs(BROM_EPP_SETTLE_US);

done:
   g_brom_bdev_detail = status;
   if (0 < len)
   {
      __rt_memset((void *)addr_, BROM_EPP_FILL, len);
   }

   if (0 < arg_len)
   {
      __rt_memset((void *)arg, BROM_EPP_FILL, arg_len);
   }

   return result;
}
