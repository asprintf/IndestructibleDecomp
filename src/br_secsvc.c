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
