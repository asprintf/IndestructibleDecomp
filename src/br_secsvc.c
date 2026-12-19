/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_secsvc.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Security services behind the service table at 0xFFF0BBCC, which the
 *   BROM hands to the next stage (hand-over block +0x8DC).  The drivers run
 *   the algorithm descriptors of src/br_sha1.c, src/br_rsa.c and the
 *   block cipher through function pointers: signature verification (hash,
 *   optional public-key op, compare), cipher jobs with an optional key
 *   ladder, a plain hash job, image verification driven by the image
 *   header, and the cipher with hardware keys.
 *
 * Source:
 * -------
 *   ROM 0xFFF067D0 .. 0xFFF06E63, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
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

#define BROM_SVC_DONE(s)         ((s) < 0xFF)   /* op results below 0xFF are success  [dump] */

#define BROM_SVC_LADDER_FLAGS    (0x5B)         /* cipher flags for the ladder steps  [dump] */

#define BROM_SVC_HWC_FLAGS       (0x33)         /* cipher flags with hardware keys  [dump] */

#define BROM_SVC_PK_FLAGS        (0x01)

#define BROM_SVC_PK_FLAGS81      (0x81)

/* The empty public-key descriptor used for hash-only signatures (0xFFF0BBAC). */
static const brom_pk_desc_t brom_noPk = { 0, 0, 0, 0, 0 };

/**********************************************************
Description : Size check: is n at least 0xE60 (work area A)?
Input       : n; need (may be NULL)
Output      : 0, or 0x6029
Assumptions : was sub_FFF067D0 (0xFFF067D0).
***********************************************************/
kal_uint32 brom_secNeedWorkA(kal_uint32 n, kal_uint32 *need)
{
   if (n < BROM_SEC_WORK_SIZE)
   {
      if (0 != need)
      {
         *need = BROM_SEC_WORK_SIZE;
      }

      return BROM_SEC_ERR_BUF_E60_A;
   }

   return 0;
}
/**********************************************************
Description : Verify a signature: hash the data with the job's hash
              descriptor, optionally run the public-key op on the
              signature (into the handle's buffer, or in place), and
              compare digest_len bytes.
Input       : h -- handle (callbacks may be 0); work -- engine work area;
              job; hash_only -- non-zero: stop after the hash (no op, no
              compare); opt -- passed to every op, and the digest
              destination when BROM_SIG_COPY_DIGEST is set
Output      : status: the last op's result (below 0xFF) on success, an op
              error, or BROM_SVC_ERR_*
Assumptions : was sub_FFF067E8 (0xFFF067E8).  The release callback is
              called for both steps on every exit, also before the
              argument blocks it receives were filled (they then hold
              stack garbage, as in the ROM).
***********************************************************/
kal_uint32 brom_sigVerifyEx(brom_sec_handle_t *h, void *work, const brom_sig_job_t *job,
                            kal_uint32 hash_only, kal_uint8 *opt)
{
   void           *w = work;
   brom_rsa_arg_t  pin;
   brom_sec_buf_t  hin;
   kal_uint8       digest[32];
   kal_uint8      *expect = 0;
   kal_uint32      status;

   if ((0 == job) || (0 == job->hash.start) || (0 == job->hash.finish) || (0 == job->hash.run)
       || (0 == job->digest_len))
   {
      status = BROM_SVC_ERR_ARG;
      goto done;
   }

   if (0 != (job->flags & BROM_SIG_PK))
   {
      if ((0 == job->key) || (0 == job->pk.start) || (0 == job->pk.finish)
          || ((0 == hash_only) && (0 == job->pk.run)))
      {
         status = BROM_SVC_ERR_ARG;
         goto done;
      }

      if ((0 != h->out) && (0 == hash_only))
      {
         if ((0 == h->out_len) || (h->out_len < job->sig_len))
         {
            status = BROM_SVC_ERR_OUT_SMALL;
            goto done;
         }

         expect = h->out;
      }
      else
      {
         expect = job->sig;
      }
   }

   if (job->digest_len > job->sig_len)
   {
      status = BROM_SVC_ERR_DIGEST_LEN;
      goto done;
   }

   /* hash */
   hin.buf = job->data;
   hin.len = job->data_len;
   if (0 != h->progress)
   {
      h->progress(BROM_SVC_STEP_HASH, 0);
   }

   status = job->hash.start(h, w, &hin, opt);
   if (!BROM_SVC_DONE(status))
   {
      goto hash_failed;
   }

   status = job->hash.run(h, w, &hin, digest, opt);
   if (!BROM_SVC_DONE(status))
   {
      goto hash_run_failed;
   }

   status = job->hash.finish(h, w, &hin, opt);
   if (!BROM_SVC_DONE(status))
   {
      goto hash_failed;
   }

   if (0 != h->progress)
   {
      h->progress(BROM_SVC_STEP_HASH, 1);
   }

   if (0 != (job->flags & BROM_SIG_COPY_DIGEST))
   {
      if (0 == opt)
      {
         status = BROM_SVC_ERR_NO_DIGEST;
         goto done;
      }

      __rt_memcpy(opt, digest, brom_secTabAWord());
   }

   if (0 != hash_only)
   {
      goto done;
   }

   if (0 != (job->flags & BROM_SIG_PK))
   {
      /* public-key op on the signature */
      pin.in      = (kal_uint32)job->sig;
      pin.in_len  = job->sig_len;
      pin.out     = (kal_uint32)expect;
      pin.out_len = job->sig_len;
      pin.key     = (const brom_rsa_key_t *)job->key;
      pin.flags   = BROM_SVC_PK_FLAGS;
      if (0 != (job->flags & BROM_SIG_PK_MODE81))
      {
         pin.flags = BROM_SVC_PK_FLAGS81;
      }

      if (0 != h->progress)
      {
         h->progress(BROM_SVC_STEP_PK, 0);
      }

      status = job->pk.start(h, w, &pin, opt);
      if (!BROM_SVC_DONE(status))
      {
         goto pk_failed;
      }

      status = job->pk.run(h, w, &pin, opt);
      if (!BROM_SVC_DONE(status))
      {
         goto pk_run_failed;
      }

      status = job->pk.finish(h, w, &pin, opt);
      if (!BROM_SVC_DONE(status))
      {
         goto pk_failed;
      }

      if (0 != h->progress)
      {
         h->progress(BROM_SVC_STEP_PK, 1);
      }
   }
   else
   {
      expect = job->sig;
   }

   if (0 != memcmp(expect, digest, job->digest_len))
   {
      status = BROM_SVC_ERR_MISMATCH;
   }
   goto done;

hash_run_failed:
   job->hash.finish(h, w, &hin, opt);

hash_failed:
   if (0 != h->progress)
   {
      h->progress(BROM_SVC_STEP_HASH, 1);
   }
   goto done;

pk_run_failed:
   job->pk.finish(h, w, &pin, opt);

pk_failed:
   if (0 != h->progress)
   {
      h->progress(BROM_SVC_STEP_PK, 1);
   }

done:
   if (0 != h->release)
   {
      h->release(BROM_SVC_STEP_HASH, 0, hin.len, hin.buf);
   }

   if (0 != h->release)
   {
      h->release(BROM_SVC_STEP_PK, 0, pin.in_len, pin.in);
   }

   return status;
}
/**********************************************************
Description : Verify a signature (brom_sigVerifyEx with hash_only 0).
Input       : h, work, job, opt
Output      : see brom_sigVerifyEx
Assumptions : was sub_FFF069D6 (0xFFF069D6).  Service table entry 7.
***********************************************************/
kal_uint32 brom_sigVerify(brom_sec_handle_t *h, void *work, const brom_sig_job_t *job, kal_uint8 *opt)
{
   return brom_sigVerifyEx(h, work, job, 0, opt);
}
/**********************************************************
Description : Run a cipher job.  With ladder_on, first decrypt the three
              16-byte ladder inputs one after the other into a local
              block (cipher flags 0x5B, the job's key), then start the
              engine again with the job's flags (bit 2 set, bit 0
              cleared); the main pass itself gets the job as it is.
Input       : h, work, job; encrypt -- non-zero: the encrypt op, zero:
              decrypt; opt -- passed to every op
Output      : the finish op's result, or the first failing result, or
              BROM_SVC_ERR_ARG / BROM_SVC_ERR_NO_PART
Assumptions : was sub_FFF069E8 (0xFFF069E8).  The ladder output stays in
              a local buffer: its effect is whatever the engine keeps.
              [guess] key derivation in the cipher hardware.
***********************************************************/
kal_uint32 brom_cipherJob(brom_sec_handle_t *h, void *work, brom_cipher_job_t *job,
                          kal_uint32 encrypt, kal_uint8 *opt)
{
   void          *w = work;
   kal_uint32     status;
   kal_uint32     blk[4];
   brom_des_arg_t tmp;
   kal_uint32     i;

   if ((0 == job) || (0 == job->arg.key) || (0 == job->ops.start) || (0 == job->ops.finish)
       || ((0 != encrypt) && (0 == job->ops.encrypt)) || ((0 == encrypt) && (0 == job->ops.decrypt)))
   {
      status = BROM_SVC_ERR_ARG;
      goto done;
   }

   if (0 != job->ladder_on)
   {
      tmp         = job->arg;
      tmp.in      = job->ladder[0];
      tmp.len     = 16;
      tmp.out     = blk;
      tmp.out_len = 16;
      tmp.flags   = BROM_SVC_LADDER_FLAGS;
      status = job->ops.start(h, w, &tmp, opt);
      if (!BROM_SVC_DONE(status))
      {
         goto done;
      }

      for (i = 0; i < 3; i++)
      {
         if (0 == job->ladder[i])
         {
            status = BROM_SVC_ERR_NO_PART;
            goto fail_tmp;
         }

         tmp.in = job->ladder[i];
         status = job->ops.decrypt(h, w, &tmp, opt);
         if (!BROM_SVC_DONE(status))
         {
            goto fail_tmp;
         }
      }

      status = job->ops.finish(h, w, &tmp, opt);
      if (!BROM_SVC_DONE(status))
      {
         goto done;
      }

      tmp = job->arg;
      tmp.flags |= 4;
      tmp.flags = (tmp.flags >> 1) << 1;
      status = job->ops.start(h, w, &tmp, opt);
      if (!BROM_SVC_DONE(status))
      {
         goto done;
      }
   }
   else
   {
      status = job->ops.start(h, w, job, opt);
      if (!BROM_SVC_DONE(status))
      {
         goto done;
      }
   }

   if (0 == encrypt)
   {
      status = job->ops.decrypt(h, w, job, opt);
      if (!BROM_SVC_DONE(status))
      {
         goto fail_job;
      }
   }
   else
   {
      status = job->ops.encrypt(h, w, job, opt);
      if (!BROM_SVC_DONE(status))
      {
         goto fail_job;
      }
   }

   status = job->ops.finish(h, w, job, opt);
   /* FAKE MATCH: the check and the jump after it both go to done.  It
      gives the ROM's dead `mov r0, r5` after the call. */
   if (!BROM_SVC_DONE(status))
   {
      goto done;
   }
   goto done;

fail_tmp:
   job->ops.finish(h, w, &tmp, opt);
   goto done;

fail_job:
   job->ops.finish(h, w, job, opt);

done:
   return status;
}
/**********************************************************
Description : Cipher job, decrypt / encrypt.
Input       : h, work, job, opt
Output      : see brom_cipherJob
Assumptions : was sub_FFF06B42 (0xFFF06B42), was sub_FFF06B54
              (0xFFF06B54).  Service table entries 8 and 9.
***********************************************************/
kal_uint32 brom_cipherDecrypt(brom_sec_handle_t *h, void *work, brom_cipher_job_t *job, kal_uint8 *opt)
{
   return brom_cipherJob(h, work, job, 0, opt);
}

kal_uint32 brom_cipherEncrypt(brom_sec_handle_t *h, void *work, brom_cipher_job_t *job, kal_uint8 *opt)
{
   return brom_cipherJob(h, work, job, 1, opt);
}
/**********************************************************
Description : Cipher job without the ladder: copies the argument block
              and the descriptor, clears ladder_on; the ops get opt 0.
Input       : h, work, req; encrypt; opt -- not used (the wrappers pass
              their caller's)
Output      : see brom_cipherJob
Assumptions : was sub_FFF06B6C (0xFFF06B6C).  The rest of the local job
              is left unset (never read with ladder_on clear).
***********************************************************/
kal_uint32 brom_cipherPlain(brom_sec_handle_t *h, void *work, const brom_cipher_req_t *req, kal_uint32 encrypt,
                            kal_uint8 *opt)
{
   brom_cipher_job_t j;

   (void)opt;

   j.arg       = req->arg;
   j.ops       = req->ops;
   j.ladder_on = 0;
   if (0 == encrypt)
   {
      return brom_cipherDecrypt(h, work, &j, 0);
   }

   return brom_cipherEncrypt(h, work, &j, 0);
}
/**********************************************************
Description : brom_cipherPlain, decrypt / encrypt.
Input       : h, work, req, opt (not used)
Output      : see brom_cipherJob
Assumptions : was sub_FFF06BB2 (0xFFF06BB2), was sub_FFF06BC4
              (0xFFF06BC4).  Service table entries 10 and 11.
***********************************************************/
kal_uint32 brom_cipherPlainDec(brom_sec_handle_t *h, void *work, const brom_cipher_req_t *req, kal_uint8 *opt)
{
   return brom_cipherPlain(h, work, req, 0, opt);
}

kal_uint32 brom_cipherPlainEnc(brom_sec_handle_t *h, void *work, const brom_cipher_req_t *req, kal_uint8 *opt)
{
   return brom_cipherPlain(h, work, req, 1, opt);
}
/**********************************************************
Description : Hash a buffer: clear the 32-byte digest, then start, run
              and finish the job's hash descriptor.
Input       : h, work, job, digest, opt
Output      : the finish op's result, or the first failing result
Assumptions : was sub_FFF06BD6 (0xFFF06BD6).  Service table entry 12.
              Unlike brom_sigVerifyEx, a failing run is not finished.
***********************************************************/
kal_uint32 brom_hashJob(brom_sec_handle_t *h, void *work, brom_hash_job_t *job, kal_uint8 *digest, kal_uint8 *opt)
{
   /* FAKE MATCH: the copies of work only make ADS give it r5 (and opt r6) as in the ROM:
    * work and opt are used equally often and ADS breaks the tie the other way.  The real
    * source is unknown; plain `work` gives the same behaviour. */
   void      *w1;
   void      *w;
   kal_uint32 status;

   w1 = work;
   w  = w1;
   __rt_memclr_w(digest, 32);
   status = job->ops.start(h, w, job, opt);
   if (BROM_SVC_DONE(status))
   {
      status = job->ops.run(h, w, job, digest, opt);
      if (BROM_SVC_DONE(status))
      {
         status = job->ops.finish(h, w, job, opt);
      }
   }

   return status;
}
/**********************************************************
Description : Size check: is n at least 0xE60?
Input       : n; need -- receives 0xE60 when n is too small (may be NULL)
Output      : 0 or 0x6028
Assumptions : was sub_FFF06C1C (0xFFF06C1C).  Service table entry 2.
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
Assumptions : was sub_FFF06C34 (0xFFF06C34), was sub_FFF06C40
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
Assumptions : was sub_FFF06C44 (0xFFF06C44).  Service table entry 3.
              Header bytes: +27 signature type, +0x20 image length,
              +0x2C signature length.  [dump]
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

   type     = BROM_IMG_U8(hdr, 27);
   sig_len  = BROM_IMG_U32(hdr, 0x2C);
   data_len = BROM_IMG_U32(hdr, 0x20) - sig_len;
   img      = req->img;
   sig      = (kal_uint8 *)img + data_len;
   __rt_memclr_w(&job, sizeof(job));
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
Assumptions : was sub_FFF06DC6 (0xFFF06DC6).  Reached only by the tail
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

   __rt_memclr_w(&arg, sizeof(arg));
   __rt_memclr_w(&job, sizeof(job));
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
Assumptions : was sub_FFF06E50 (0xFFF06E50), was sub_FFF06E54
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
