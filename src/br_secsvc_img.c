/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_secsvc_img.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Image verification and hardware cipher services (split from br_secsvc.c
 *   at the ROM object alignment boundary 0xFFF06C1A..0xFFF06C1B).
 *
 *============================================================================
 ****************************************************************************/
#include "br_clib.h"
#include "br_regs.h"
#include "br_mpu.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"
#include "br_sec.h"
#include "br_seccfg.h"
#include "br_secsvc.h"
#include "br_boot.h"
#include "br_GFH.h"
#include "br_imgrange.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define BROM_SVC_DONE(s)         ((s) < 0xFF)   /* op results below 0xFF are success */

#define BROM_SVC_LADDER_FLAGS    (0x5B)         /* cipher flags for the ladder steps */

#define BROM_SVC_HWC_FLAGS       (0x33)         /* cipher flags with hardware keys */

#define BROM_SVC_PK_FLAGS        (0x01)

#define BROM_SVC_PK_FLAGS81      (0x81)

/*****************************************************************************
 * Global variables
 *****************************************************************************/

/* The empty public-key descriptor used for hash-only signatures (0xFFF0BBAC). */
static const brom_pk_desc_t brom_noPk = { 0, 0, 0, 0, 0 };

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Size check: is n at least 0xE60?
Input       : n; need -- receives 0xE60 when n is too small (may be NULL)
Output      : 0 or 0x6028
Assumptions : Service table entry 2.
***********************************************************/
kal_uint32 brom_secNeedWorkC(kal_uint32 n, kal_uint32 *need)
{
   if (n < BROM_SEC_WORK_SIZE)
   {
      if (0 != need)
      {
         *need = BROM_SEC_WORK_SIZE;
      }

      return BROM_SVC_ERR_BUF_E60_C;
   }

   return 0;
}
/**********************************************************
Description : Build an image verification request {img, flags, 0, no
              key}; brom_imgvReqInit1 with flags BROM_IMGV_PK.
Input       : req, img, flags
Output      : None
Assumptions : Checks image signature and key.
              (0xFFF06C40).  The callers fill in the key afterwards.
***********************************************************/
void brom_imgvReqInit(brom_imgv_req_t *req, const kal_uint8 *img, kal_uint32 flags)
{
   req->img   = img;
   req->flags = flags;
   req->rsv08 = 0;
   req->key   = 0;
}

void brom_imgvReqInit1(brom_imgv_req_t *req, const kal_uint8 *img)
{
   brom_imgvReqInit(req, img, BROM_IMGV_PK);
}
/**********************************************************
Description : Verify an image: find its header section (type 0), check
              the layout, build a signature job from the header (data =
              image start .. length - signature length, signature after
              it, SHA-1) and run brom_sigVerify.
Input       : h, work, req, opt
Output      : status of the header checks, BROM_SVC_ERR_*,
              BROM_IMG_ERR_LAYOUT (signature too short), or the result of
              brom_sigVerify
Assumptions : Service table entry 3.
              Header fields: m_sig_type, m_file_len,
              m_sig_len.
***********************************************************/
kal_uint32 brom_imgVerify(brom_sec_handle_t *h, void *work, const brom_imgv_req_t *req, kal_uint8 *opt)
{
   void *work_ = work;
   const kal_uint8  *hdr;
   brom_sig_job_t    job;
   kal_uint32        type;
   const kal_uint8  *img;
   kal_uint32        data_len;
   kal_uint8        *sig;
   kal_uint32        sig_len;
   kal_uint32        status;

   if (0 == req)
   {
      status = BROM_SVC_ERR_ARG;
      goto done;
   }

   status = brom_imgFindFirst(req->img, 0, &hdr);
   if (!BROM_SVC_DONE(status))
   {
      goto done;
   }

   status = brom_imgCheckLayout(hdr);
   if (!BROM_SVC_DONE(status))
   {
      goto done;
   }

   type     = BROM_GFH_FI(hdr)->m_sig_type;
   sig_len  = BROM_GFH_FI(hdr)->m_sig_len;
   data_len = BROM_GFH_FI(hdr)->m_file_len - sig_len;
   img      = req->img;
   sig      = (kal_uint8 *)img + data_len;
   memset(&job, 0, sizeof(job));
   job.hash       = *(const brom_hash_desc_t *)brom_secTabA();
   job.data       = (kal_uint32)img;
   job.data_len   = data_len;
   job.sig        = sig;
   job.sig_len    = sig_len;
   job.digest_len = brom_secTabAWord();

   switch (type)
   {
      case BROM_IMG_SIG_NONE:
         status = BROM_SVC_ERR_IMG_NO_SIG;
         goto done;

      case BROM_IMG_SIG_HASH:
         if (brom_secTabAWord() > sig_len)
         {
            status = BROM_IMG_ERR_LAYOUT;
            goto done;
         }
         job.pk    = brom_noPk;
         job.flags = 0;
         break;

      case BROM_IMG_SIG_RSA:
         if (sig_len < 256)
         {
            status = BROM_IMG_ERR_LAYOUT;
            goto done;
         }
         job.key   = req->key;
         job.pk    = *(const brom_pk_desc_t *)brom_secTabB();
         job.flags = 0;
         if (0 == (req->flags & BROM_IMGV_NO_PK))
         {
            job.flags = BROM_SIG_PK;
         }
         break;

      case BROM_IMG_SIG_BLOCK:
         if (0 != ((kal_uint32)sig & 3))
         {
            status = BROM_SVC_ERR_IMG_ALIGN;
            goto done;
         }
         if (1 != *(const kal_uint32 *)sig)
         {
            goto bad_marker;
         }
         if (sig_len < 0x124)
         {
            status = BROM_IMG_ERR_LAYOUT;
            goto done;
         }
         img = sig;
         if (0 != (req->flags & BROM_IMGV_PK))
         {
            job.key     = req->key;
            job.pk      = *(const brom_pk_desc_t *)brom_secTabB();
            job.sig     = (kal_uint8 *)img + 36;
            job.sig_len = 256;
            job.flags   = 0;
            if (0 == (req->flags & BROM_IMGV_NO_PK))
            {
               job.flags = BROM_SIG_PK;
            }
         }
         else
         {
            job.pk      = brom_noPk;
            job.sig     = (kal_uint8 *)img + 4;
            job.sig_len = 32;
            job.flags   = 0;
         }
         break;

      default:
         goto bad_type;
   }

   if (BROM_IMG_SIG_4 == type)
   {
      goto done;
   }

   if (0 != (req->flags & BROM_IMGV_COPY_DIGEST))
   {
      job.flags |= BROM_SIG_COPY_DIGEST;
   }

   if (0 != (req->flags & BROM_IMGV_MODE81))
   {
      job.flags |= BROM_SIG_PK_MODE81;
   }

   status = brom_sigVerify(h, work_, &job, opt);
   /* FAKE MATCH: the check and the jump after it both go to done.  It
      gives the ROM's dead `mov r0, r4` after the call. */
   if (!BROM_SVC_DONE(status))
   {
      goto done;
   }
   goto done;

bad_marker:
   status = BROM_SVC_ERR_IMG_MARKER;
   goto done;

bad_type:
   status = BROM_SVC_ERR_IMG_TYPE;

done:
   return status;
}
/**********************************************************
Description : En/decrypt a buffer in place with the block cipher and
              hardware keys (flags 0x33), after the key ladder.
Input       : h, work, req; encrypt
Output      : see brom_cipherJob, or BROM_SVC_ERR_ARG without req
Assumptions : Reached only by the tail
              branches of brom_hwDecrypt / brom_hwEncrypt.  The ops get
              the address of req->opt.
***********************************************************/
kal_uint32 brom_hwCipher(brom_sec_handle_t *h, void *work, brom_hwc_req_t *req, kal_uint32 encrypt)
{
   void *w = work;
   brom_cipher_job_t job;
   brom_des_arg_t    arg;

   if (0 == req)
   {
      return BROM_SVC_ERR_ARG;
   }

   memset(&arg, 0, sizeof(arg));
   memset(&job, 0, sizeof(job));
   arg.in        = (const kal_uint32 *)req->buf;
   arg.len       = req->len;
   arg.out       = (kal_uint32 *)req->buf;
   arg.out_len   = req->len;
   arg.key       = req->key;
   arg.flags     = BROM_SVC_HWC_FLAGS;
   job.arg       = arg;
   job.ops       = *(const brom_cipher_desc_t *)brom_secTabC();
   job.ladder_on = 1;
   job.ladder[0] = req->ladder[0];
   job.ladder[1] = req->ladder[1];
   job.ladder[2] = req->ladder[2];
   if (0 != encrypt)
   {
      return brom_cipherEncrypt(h, w, &job, (kal_uint8 *)&req->opt);
   }

   return brom_cipherDecrypt(h, w, &job, (kal_uint8 *)&req->opt);
}
/**********************************************************
Description : brom_hwCipher, decrypt / encrypt.
Input       : h, work, req
Output      : see brom_hwCipher
Assumptions : Checks image certificate/signature.
              (0xFFF06E54).  Service table entries 4 and 5.
***********************************************************/
kal_uint32 brom_hwDecrypt(brom_sec_handle_t *h, void *work, brom_hwc_req_t *req)
{
   return brom_hwCipher(h, work, req, 0);
}

kal_uint32 brom_hwEncrypt(brom_sec_handle_t *h, void *work, brom_hwc_req_t *req)
{
   return brom_hwCipher(h, work, req, 1);
}
