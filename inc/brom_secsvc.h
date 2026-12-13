/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_secsvc.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Security services: the drivers behind the service table at 0xFFF0BBCC
 *   (handed to the next stage at hand-over block +0x8DC): signature
 *   verification (hash + public-key op), cipher jobs with an optional
 *   three-step key ladder, a plain hash job, image verification driven by
 *   the image header, and the cipher with hardware keys.
 *
 * Source:
 * -------
 *   ROM 0xFFF067E8 .. 0xFFF06E63
 *   File name: ours
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_SECSVC_H__
#define __BROM_SECSVC_H__

#include "brom_types.h"
#include "brom_rsa.h"
#include "brom_des.h"

/* Status codes.  [dump] values, meaning [guess] from where they are returned */
#define BROM_SVC_ERR_ARG         (0x6000)   /* missing job or op */
#define BROM_SVC_ERR_MISMATCH    (0x6006)   /* digest differs from the signature */
#define BROM_SVC_ERR_IMG_NO_SIG  (0x6017)   /* image signature type 0 */
#define BROM_SVC_ERR_IMG_TYPE    (0x6018)   /* image signature type above 3 */
#define BROM_SVC_ERR_NO_PART     (0x6019)   /* key ladder input missing */
#define BROM_SVC_ERR_DIGEST_LEN  (0x601D)   /* digest longer than the signature */
#define BROM_SVC_ERR_OUT_SMALL   (0x6021)   /* handle buffer smaller than the signature */
#define BROM_SVC_ERR_IMG_MARKER  (0x6024)   /* type 3 signature block does not start with 1 */
#define BROM_SVC_ERR_BUF_E60_C   (0x6028)   /* work area below 0xE60 (image verification) */
#define BROM_SVC_ERR_NO_DIGEST   (0x602B)   /* digest copy asked for without a buffer */
#define BROM_SVC_ERR_IMG_ALIGN   (0x6034)   /* type 3 signature not word aligned */

/* Steps reported to the handle callbacks.  [dump] */
#define BROM_SVC_STEP_HASH       (7)
#define BROM_SVC_STEP_PK         (8)

/* Signature job flags.  [dump] */
#define BROM_SIG_PK              (0x01)     /* run the public-key op on the signature */
#define BROM_SIG_COPY_DIGEST     (0x02)     /* copy the digest to the caller's buffer */
#define BROM_SIG_PK_MODE81       (0x04)     /* public-key op flags 0x81 instead of 1 */

/* Image verification request flags.  [dump] */
#define BROM_IMGV_PK             (0x01)     /* type 3: the signature is an RSA block */
#define BROM_IMGV_COPY_DIGEST    (0x02)
#define BROM_IMGV_NO_PK          (0x04)     /* types 2/3: skip the public-key op */
#define BROM_IMGV_MODE81         (0x08)

/* Image signature types (byte 27 of the header section).  [dump] */
#define BROM_IMG_SIG_NONE        (0)
#define BROM_IMG_SIG_HASH        (1)        /* the signature is the plain digest */
#define BROM_IMG_SIG_RSA         (2)        /* RSA block of at least 256 bytes */
#define BROM_IMG_SIG_BLOCK       (3)        /* {1, ...}: digest at +4 or RSA block at +36 */
#define BROM_IMG_SIG_4           (4)        /* tested once after the switch, never reached */

/* Every op of a descriptor gets (handle, work area, argument block, opt). */
struct brom_sec_handle_s;
typedef kal_uint32 (*brom_sec_op_t)(struct brom_sec_handle_s *h, void *work, void *arg, kal_uint8 *opt);
typedef kal_uint32 (*brom_sec_op5_t)(struct brom_sec_handle_s *h, void *work, void *arg, kal_uint8 *out,
                                     kal_uint8 *opt);

/* Caller's handle (0x70005248 for the BROM's own calls).  [dump] layout, names [guess] */
typedef struct brom_sec_handle_s
{
   kal_uint8  *out;                                   /* 0x00 buffer for the public-key result, or 0 */
   kal_uint32  out_len;                               /* 0x04 */
   void      (*progress)(kal_uint32 step, kal_uint32 done);                      /* 0x08 */
   void      (*release)(kal_uint32 step, kal_uint32 zero, kal_uint32 len,
                        kal_uint32 buf);              /* 0x0C */
} brom_sec_handle_t;

/* Algorithm descriptors, as in ROM at 0xFFF0BC34 / 0xFFF0BC1C / 0xFFF0BC44.  [dump] */
typedef struct
{
   kal_uint32     digest_len;                         /* 0x00 */
   brom_sec_op_t  start;                              /* 0x04 */
   brom_sec_op_t  finish;                             /* 0x08 */
   brom_sec_op5_t run;                                /* 0x0C */
} brom_hash_desc_t;

typedef struct
{
   kal_uint32     size;                               /* 0x00 */
   brom_sec_op_t  start;                              /* 0x04 */
   brom_sec_op_t  finish;                             /* 0x08 */
   brom_sec_op_t  update;                             /* 0x0C not used here (RSA: 0x6004) */
   brom_sec_op_t  run;                                /* 0x10 */
} brom_pk_desc_t;

typedef struct
{
   kal_uint32     block;                              /* 0x00 */
   brom_sec_op_t  start;                              /* 0x04 */
   brom_sec_op_t  finish;                             /* 0x08 */
   brom_sec_op_t  encrypt;                            /* 0x0C */
   brom_sec_op_t  decrypt;                            /* 0x10 */
} brom_cipher_desc_t;

/* Data block handed to the hash ops. */
typedef struct
{
   kal_uint32 buf;
   kal_uint32 len;
} brom_sec_buf_t;

/* Signature job, 0x40 bytes.  [dump] */
typedef struct
{
   const void      *key;                              /* 0x00 public key */
   brom_pk_desc_t   pk;                               /* 0x04 */
   brom_hash_desc_t hash;                             /* 0x18 */
   kal_uint32       data;                             /* 0x28 */
   kal_uint32       data_len;                         /* 0x2C */
   kal_uint8       *sig;                              /* 0x30 */
   kal_uint32       sig_len;                          /* 0x34 */
   kal_uint32       flags;                            /* 0x38 BROM_SIG_* */
   kal_uint32       digest_len;                       /* 0x3C bytes compared */
} brom_sig_job_t;

/* Cipher request without the ladder, 0x2C bytes (what brom_cipherPlain copies).  The
   public-key descriptor fits the same slots (start, finish, -, run as decrypt).  [dump] */
typedef struct
{
   brom_des_arg_t      arg;                           /* 0x00 */
   brom_cipher_desc_t  ops;                           /* 0x18 */
} brom_cipher_req_t;

/* Cipher job, 0x40 bytes.  [dump] */
typedef struct
{
   brom_des_arg_t      arg;                           /* 0x00 */
   brom_cipher_desc_t  ops;                           /* 0x18 */
   kal_uint8           ladder_on;                     /* 0x2C decrypt the ladder inputs first */
   kal_uint32          rsv30;                         /* 0x30 */
   const kal_uint32   *ladder[3];                     /* 0x34 16-byte inputs */
} brom_cipher_job_t;

/* Hash job (brom_secWrapA's block).  [dump] */
typedef struct
{
   kal_uint32        buf;                             /* 0x00 */
   kal_uint32        len;                             /* 0x04 */
   brom_hash_desc_t  ops;                             /* 0x08 */
} brom_hash_job_t;

/* Image verification request (built by brom_imgvReqInit).  [dump] */
typedef struct
{
   const kal_uint8  *img;                             /* 0x00 */
   kal_uint32        flags;                           /* 0x04 BROM_IMGV_* */
   kal_uint8         rsv08;                           /* 0x08 cleared, not read */
   const void       *key;                             /* 0x0C */
} brom_imgv_req_t;

/* Cipher request with hardware keys (brom_secWrapC's block).  [dump] */
typedef struct
{
   kal_uint32            buf;                         /* 0x00 en/decrypted in place */
   kal_uint32            len;                         /* 0x04 */
   const brom_des_key_t *key;                         /* 0x08 */
   kal_uint32            rsv0c;                       /* 0x0C */
   const kal_uint32     *ladder[3];                   /* 0x10 */
   kal_uint32            opt;                         /* 0x1C passed to the ops by address */
} brom_hwc_req_t;

extern kal_uint32 brom_sigVerifyEx(brom_sec_handle_t *h, void *work, const brom_sig_job_t *job,
                                   kal_uint32 hash_only, kal_uint8 *opt);                  /* sub_FFF067E8 */
extern kal_uint32 brom_sigVerify(brom_sec_handle_t *h, void *work, const brom_sig_job_t *job,
                                 kal_uint8 *opt);                                          /* sub_FFF069D6 */
extern kal_uint32 brom_cipherJob(brom_sec_handle_t *h, void *work, brom_cipher_job_t *job,
                                 kal_uint32 encrypt, kal_uint8 *opt);                      /* sub_FFF069E8 */
extern kal_uint32 brom_cipherDecrypt(brom_sec_handle_t *h, void *work, brom_cipher_job_t *job,
                                     kal_uint8 *opt);                                      /* sub_FFF06B42 */
extern kal_uint32 brom_cipherEncrypt(brom_sec_handle_t *h, void *work, brom_cipher_job_t *job,
                                     kal_uint8 *opt);                                      /* sub_FFF06B54 */
extern kal_uint32 brom_cipherPlain(brom_sec_handle_t *h, void *work, const brom_cipher_req_t *req,
                                   kal_uint32 encrypt, kal_uint8 *opt);                    /* sub_FFF06B6C */
extern kal_uint32 brom_cipherPlainDec(brom_sec_handle_t *h, void *work, const brom_cipher_req_t *req,
                                      kal_uint8 *opt);                                     /* sub_FFF06BB2 */
extern kal_uint32 brom_cipherPlainEnc(brom_sec_handle_t *h, void *work, const brom_cipher_req_t *req,
                                      kal_uint8 *opt);                                     /* sub_FFF06BC4 */
extern kal_uint32 brom_hashJob(brom_sec_handle_t *h, void *work, brom_hash_job_t *job,
                               kal_uint8 *digest, kal_uint8 *opt);                         /* sub_FFF06BD6 */
extern kal_uint32 brom_secNeedWorkC(kal_uint32 n, kal_uint32 *need);                       /* sub_FFF06C1C */
extern void       brom_imgvReqInit(brom_imgv_req_t *req, const kal_uint8 *img, kal_uint32 flags); /* sub_FFF06C34 */
extern void       brom_imgvReqInit1(brom_imgv_req_t *req, const kal_uint8 *img);           /* sub_FFF06C40 */
extern kal_uint32 brom_imgVerify(brom_sec_handle_t *h, void *work, const brom_imgv_req_t *req,
                                 kal_uint8 *opt);                                          /* sub_FFF06C44 */
extern kal_uint32 brom_hwCipher(brom_sec_handle_t *h, void *work, brom_hwc_req_t *req,
                                kal_uint32 encrypt);                                       /* sub_FFF06DC6 */
extern kal_uint32 brom_hwDecrypt(brom_sec_handle_t *h, void *work, brom_hwc_req_t *req);   /* sub_FFF06E50 */
extern kal_uint32 brom_hwEncrypt(brom_sec_handle_t *h, void *work, brom_hwc_req_t *req);   /* sub_FFF06E54 */

#endif /* __BROM_SECSVC_H__ */
