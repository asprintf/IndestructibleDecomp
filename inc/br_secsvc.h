/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_secsvc.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Security services: the drivers behind the service table
 *   (passed to the next stage via the hand-over block): signature
 *   verification (hash + public-key op), cipher jobs with an optional
 *   three-step key ladder, a plain hash job, image verification driven by
 *   the image header, and the cipher with hardware keys.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_SECSVC_H__
#define __BR_SECSVC_H__

#include "br_sw_types.h"
#include "br_rsa.h"
#include "br_des.h"

/* Status codes returned by the security service drivers. */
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

/* Steps reported to the handle callbacks. */
#define BROM_SVC_STEP_HASH       (7)
#define BROM_SVC_STEP_PK         (8)

/* Signature job flags. */
#define BROM_SIG_PK              (0x01)     /* run the public-key op on the signature */
#define BROM_SIG_COPY_DIGEST     (0x02)     /* copy the digest to the caller's buffer */
#define BROM_SIG_PK_MODE81       (0x04)     /* public-key op flags 0x81 instead of 1 */

/* Image verification request flags. */
#define BROM_IMGV_PK             (0x01)     /* type 3: the signature is an RSA block */
#define BROM_IMGV_COPY_DIGEST    (0x02)
#define BROM_IMGV_NO_PK          (0x04)     /* types 2/3: skip the public-key op */
#define BROM_IMGV_MODE81         (0x08)

/* Image signature types (byte 27 of the header section). */
#define BROM_IMG_SIG_NONE        (0)
#define BROM_IMG_SIG_HASH        (1)        /* the signature is the plain digest */
#define BROM_IMG_SIG_RSA         (2)        /* RSA block of at least 256 bytes */
#define BROM_IMG_SIG_BLOCK       (3)        /* {1, ...}: 32-byte digest followed by 256-byte RSA block */
#define BROM_IMG_SIG_4           (4)        /* tested once after the switch, never reached */

/* Every op of a descriptor gets (handle, work area, argument block, opt). */
struct brom_sec_handle_s;
typedef kal_uint32 (*brom_sec_op_t)(struct brom_sec_handle_s *h, void *work, void *arg, kal_uint8 *opt);
typedef kal_uint32 (*brom_sec_op5_t)(struct brom_sec_handle_s *h, void *work, void *arg, kal_uint8 *out,
                                     kal_uint8 *opt);

/* Caller's handle (one fixed handle for the boot code's own calls). */
typedef struct brom_sec_handle_s
{
   kal_uint8  *out;                                   /* buffer for the public-key result, or 0 */
   kal_uint32  out_len;
   void      (*progress)(kal_uint32 step, kal_uint32 done);
   void      (*release)(kal_uint32 step, kal_uint32 zero, kal_uint32 len,
                        kal_uint32 buf);
} brom_sec_handle_t;

/* Service table and algorithm descriptors. */
extern const kal_uint32 BROM_SECSVC_TABLE[];
extern const kal_uint32 g_brom_sec_tab_a[];
extern const kal_uint32 g_brom_sec_tab_b[];
extern const kal_uint32 g_brom_sec_tab_c[];
typedef struct
{
   kal_uint32     digest_len;
   brom_sec_op_t  start;
   brom_sec_op_t  finish;
   brom_sec_op5_t run;
} brom_hash_desc_t;

typedef struct
{
   kal_uint32     size;
   brom_sec_op_t  start;
   brom_sec_op_t  finish;
   brom_sec_op_t  update;                             /* optional update hook */
   brom_sec_op_t  run;
} brom_pk_desc_t;

typedef struct
{
   kal_uint32     block;
   brom_sec_op_t  start;
   brom_sec_op_t  finish;
   brom_sec_op_t  encrypt;
   brom_sec_op_t  decrypt;
} brom_cipher_desc_t;

/* Data block handed to the hash ops. */
typedef struct
{
   kal_uint32 buf;
   kal_uint32 len;
} brom_sec_buf_t;

/* Signature job, 0x40 bytes. */
typedef struct
{
   const void      *key;                              /* public key */
   brom_pk_desc_t   pk;
   brom_hash_desc_t hash;
   kal_uint32       data;
   kal_uint32       data_len;
   kal_uint8       *sig;
   kal_uint32       sig_len;
   kal_uint32       flags;                            /* BROM_SIG_* */
   kal_uint32       digest_len;                       /* bytes compared */
} brom_sig_job_t;

/* Cipher request without the ladder, 0x2C bytes (what brom_cipherPlain copies).  The
   public-key descriptor fits the same slots (start, finish, -, run as decrypt). */
typedef struct
{
   brom_des_arg_t      arg;
   brom_cipher_desc_t  ops;
} brom_cipher_req_t;

/* Cipher job, 0x40 bytes. */
typedef struct
{
   brom_des_arg_t      arg;
   brom_cipher_desc_t  ops;
   kal_uint8           ladder_on;                     /* decrypt the ladder inputs first */
   kal_uint32          rsv30;
   const kal_uint32   *ladder[3];                     /* 16-byte inputs */
} brom_cipher_job_t;

/* Hash job (brom_hashKeyBlock's block). */
typedef struct
{
   kal_uint32        buf;
   kal_uint32        len;
   brom_hash_desc_t  ops;
} brom_hash_job_t;

/* Image verification request (built by brom_imgvReqInit). */
typedef struct
{
   const kal_uint8  *img;
   kal_uint32        flags;                           /* BROM_IMGV_* */
   kal_uint8         rsv08;                           /* cleared, not read */
   const void       *key;
} brom_imgv_req_t;

/* Cipher request with hardware keys (brom_hwDecryptLadder's block). */
typedef struct
{
   kal_uint32            buf;                         /* en/decrypted in place */
   kal_uint32            len;
   const brom_des_key_t *key;
   kal_uint32            rsv0c;
   const kal_uint32     *ladder[3];
   kal_uint32            opt;                         /* passed to the ops by address */
} brom_hwc_req_t;

extern kal_uint32 brom_sigVerifyEx(brom_sec_handle_t *h, void *work, const brom_sig_job_t *job,
                                   kal_uint32 hash_only, kal_uint8 *opt);
extern kal_uint32 brom_sigVerify(brom_sec_handle_t *h, void *work, const brom_sig_job_t *job,
                                 kal_uint8 *opt);
extern kal_uint32 brom_cipherJob(brom_sec_handle_t *h, void *work, brom_cipher_job_t *job,
                                 kal_uint32 encrypt, kal_uint8 *opt);
extern kal_uint32 brom_cipherDecrypt(brom_sec_handle_t *h, void *work, brom_cipher_job_t *job,
                                     kal_uint8 *opt);
extern kal_uint32 brom_cipherEncrypt(brom_sec_handle_t *h, void *work, brom_cipher_job_t *job,
                                     kal_uint8 *opt);
extern kal_uint32 brom_cipherPlain(brom_sec_handle_t *h, void *work, const brom_cipher_req_t *req,
                                   kal_uint32 encrypt, kal_uint8 *opt);
extern kal_uint32 brom_cipherPlainDec(brom_sec_handle_t *h, void *work, const brom_cipher_req_t *req,
                                      kal_uint8 *opt);
extern kal_uint32 brom_cipherPlainEnc(brom_sec_handle_t *h, void *work, const brom_cipher_req_t *req,
                                      kal_uint8 *opt);
extern kal_uint32 brom_hashJob(brom_sec_handle_t *h, void *work, brom_hash_job_t *job,
                               kal_uint32 *digest, kal_uint8 *opt);
extern kal_uint32 brom_imgvNeedWork(kal_uint32 n, kal_uint32 *need);
extern void       brom_imgvReqInit(brom_imgv_req_t *req, const kal_uint8 *img, kal_uint32 flags);
extern void       brom_imgvReqInit1(brom_imgv_req_t *req, const kal_uint8 *img);
extern kal_uint32 brom_imgVerify(brom_sec_handle_t *h, void *work, const brom_imgv_req_t *req,
                                 kal_uint8 *opt);
extern kal_uint32 brom_hwCipher(brom_sec_handle_t *h, void *work, brom_hwc_req_t *req,
                                kal_uint32 encrypt);
extern kal_uint32 brom_hwDecrypt(brom_sec_handle_t *h, void *work, brom_hwc_req_t *req);
extern kal_uint32 brom_hwEncrypt(brom_sec_handle_t *h, void *work, brom_hwc_req_t *req);

#endif /* __BR_SECSVC_H__ */
