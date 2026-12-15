/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_rsa.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   RSA engine behind the descriptor at 0xFFF0BC1C ({0x100, start, nop,
 *   unsupported, run}): 16-bit-limb big numbers, long division, Montgomery
 *   multiplication and modular exponentiation (src/br_rsa.c).
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_RSA_H__
#define __BR_RSA_H__

#include "br_sw_types.h"

/* Error codes of the descriptor ops.  [dump] */
#define BROM_RSA_ERR_NO_KEY      (0x6001)
#define BROM_RSA_ERR_UNSUPPORTED (0x6004)
#define BROM_RSA_ERR_ALIGN       (0x6007)
#define BROM_RSA_ERR_ODD_LEN     (0x6009)
#define BROM_RSA_ERR_ZERO_LEN    (0x600A)
#define BROM_RSA_ERR_MOD_LEN     (0x600E)
#define BROM_RSA_ERR_ENGINE      (0x6010)
#define BROM_RSA_ERR_OUT_SMALL   (0x6012)
#define BROM_RSA_ERR_FLAG3       (0x601A)
#define BROM_RSA_ERR_BLK_1024    (0x602C)
#define BROM_RSA_ERR_BLK_2048    (0x602D)
#define BROM_RSA_ERR_IN_1024     (0x602E)
#define BROM_RSA_ERR_IN_2048     (0x602F)

/* Return codes of brom_rsaExp.  [dump] */
#define BROM_RSA_EXP_OK          (0)
#define BROM_RSA_EXP_TOO_LONG    (2)     /* block longer than the modulus */
#define BROM_RSA_EXP_OUT_SMALL   (3)
#define BROM_RSA_EXP_BUSY        (4)
#define BROM_RSA_EXP_BAD_ARG     (5)

/* Multiples of the modulus kept for the quotient-digit search: only 1 (the
 * modulus itself); the loops over the table never run.  [dump] */
#define BROM_RSA_MULT_CACHE      (1)

/* Big number: len limbs of 16 bits, most significant first.  [dump] */
typedef struct
{
   kal_int32   len;
   kal_uint16 *d;
} brom_bn_t;

/* Engine work area, 0xE34 bytes (+0x2C of the context gives the 0xE60 of
 * BROM_SEC_WORK_SIZE).  [dump] */
/* Montgomery multiplication state.  [dump] */
typedef struct
{
   kal_int32   depth;            /* +0x00 */
   kal_uint16  n0inv;            /* +0x04 -N^-1 mod 2^16 */
   kal_uint16  prod[0x101];      /* +0x06 Montgomery product, 2n+1 limbs */
} brom_rsa_mul_t;

/* Exponentiation job state.  [dump] */
typedef struct
{
   kal_int32   busy;             /* +0x00 */
   kal_uint16  blk[0x80];        /* +0x04 one block, padded or result */
} brom_rsa_exp_t;

/* Reduction (division by the modulus) state.  [dump] */
typedef struct
{
   kal_int32   depth;            /* +0x000 */
   kal_int32   mod_len;          /* +0x004 significant limbs of the modulus */
   brom_bn_t   rem;              /* +0x008 window of the dividend */
   brom_bn_t  *mod;              /* +0x010 */
   kal_uint16  rem_buf[0x80];    /* +0x014 */
   kal_uint16  mult[2][0x81];    /* +0x114 k * modulus, leading zero limb */
} brom_rsa_red_t;

/* Quotient-digit trial state.  [dump] */
typedef struct
{
   kal_int32   depth;            /* +0x000 */
   kal_uint16  prod[0x81];       /* +0x004 modulus * trial digit */
   kal_uint16  diff[0x81];       /* +0x106 window - product */
} brom_rsa_qd_t;

/* Modular exponentiation buffers.  [dump] */
typedef struct
{
   kal_uint16  quot[0x100];      /* +0x000 quotient of the reductions */
   kal_uint16  base[0x80];       /* +0x200 base, Montgomery form */
   kal_uint16  acc[0x80];        /* +0x300 accumulator, Montgomery form */
   kal_uint16  tmp[0x100];       /* +0x400 */
} brom_rsa_mx_t;

/* Engine work area, 0xE34 bytes (+0x2C of the context gives the 0xE60 of
 * BROM_SEC_WORK_SIZE).  It is made of one block per routine, each starting
 * with its own nesting or busy counter (the ROM addresses them through a
 * pointer to the block).  [dump] */
typedef struct brom_rsa_eng_s
{
   kal_int32      div_max;       /* 0x000 most quotient-digit trials seen */
   kal_int32      div_iter;      /* 0x004 trials of the last digit */
   brom_rsa_mul_t mul;           /* 0x008 */
   brom_rsa_exp_t exp;           /* 0x210 */
   brom_rsa_red_t red;           /* 0x314 */
   brom_rsa_qd_t  qd;            /* 0x62C */
   brom_rsa_mx_t  mx;            /* 0x834 */
} brom_rsa_eng_t;

/* Key as the caller lays it out.  [dump] */
typedef struct
{
   kal_int32   exp_len;          /* 0x00 limbs */
   kal_int32   mod_len;          /* 0x04 limbs, 64 or 128 */
   kal_uint16  n0inv;            /* 0x08 */
   kal_uint16  blk_len;          /* 0x0A mod_len - 1 */
   kal_uint16  exp[2];           /* 0x0C exponent; the modulus follows at 0x10
                                    (flag bit 7) or at 0x10C */
} brom_rsa_key_t;

/* Argument block of the start op.  [dump] */
typedef struct
{
   kal_uint32  in;               /* 0x00 word aligned */
   kal_uint32  in_len;           /* 0x04 bytes, even, not 0 */
   kal_uint32  out;              /* 0x08 word aligned */
   kal_uint32  out_len;          /* 0x0C bytes, even, not 0 */
   kal_uint32  flags;            /* 0x10 bit 7: short exponent; bit 3 refused */
   const brom_rsa_key_t *key;    /* 0x14 */
} brom_rsa_arg_t;

/* Context: job description, then the engine.  [dump] */
typedef struct
{
   kal_uint8   mode;             /* 0x00 0: one block per modulus-sized input */
   kal_int32   blk_len;          /* 0x04 */
   kal_int32   in_len;           /* 0x08 limbs */
   kal_uint16  n0inv;            /* 0x0C */
   kal_uint16 *in;               /* 0x10 */
   brom_bn_t   mod;              /* 0x14 */
   brom_bn_t   exp;              /* 0x1C */
   brom_bn_t   out;              /* 0x24 */
   brom_rsa_eng_t eng;           /* 0x2C */
} brom_rsa_ctx_t;

extern kal_uint32 brom_rsaStart(kal_uint32 unused, brom_rsa_ctx_t *ctx, const brom_rsa_arg_t *arg);  /* sub_FFF06E64 */
extern kal_uint32 brom_rsaNop(void);                                     /* sub_FFF06F4A */
extern kal_uint32 brom_rsaUnsupported(void);                             /* sub_FFF06F4E */
extern kal_uint32 brom_rsaRun(kal_uint32 unused, brom_rsa_ctx_t *ctx);   /* sub_FFF06F54 */
extern void       brom_bnCopy(kal_uint16 *dst, const kal_uint16 *src, kal_uint32 n);           /* sub_FFF06FB8 */
extern kal_uint32 brom_bnBit(const brom_bn_t *a, kal_int32 bit);                               /* sub_FFF06FC8 */
extern kal_int32  brom_bnBitLen(const brom_bn_t *a);                                           /* sub_FFF06FF4 */
extern void       brom_bnFill(kal_uint16 *dst, kal_uint16 v, kal_uint32 n);                    /* sub_FFF07042 */
extern kal_int32  brom_bnCmpN(const kal_uint16 *a, const kal_uint16 *b, kal_int32 n);          /* sub_FFF0704E */
extern void       brom_bnSubN(const kal_uint16 *a, kal_int32 n, const kal_uint16 *b, kal_uint16 *out); /* sub_FFF07076 */
extern void       brom_bnMulLimb(const kal_uint16 *a, kal_int32 n, kal_uint32 q, kal_uint16 *out);     /* sub_FFF070B6 */
extern void       brom_bnAddN(const kal_uint16 *a, kal_int32 n, const kal_uint16 *b, kal_uint16 *out); /* sub_FFF070D6 */
extern void       brom_rsaQuotDigit(brom_rsa_eng_t *eng, kal_uint16 *win, kal_uint16 *q);       /* sub_FFF070F4 */
extern kal_int32  brom_bnSigLen(const brom_bn_t *a);                                           /* sub_FFF07296 */
extern kal_int32  brom_bnCmp(const brom_bn_t *a, const brom_bn_t *b);                          /* sub_FFF072AE */
extern void       brom_rsaDivMod(brom_rsa_eng_t *eng, const brom_bn_t *x, brom_bn_t *quot, brom_bn_t *rem); /* sub_FFF07308 */
extern void       brom_rsaModExp(brom_rsa_eng_t *eng, const brom_bn_t *x, const brom_bn_t *e, brom_bn_t *out); /* sub_FFF07430 */
extern void       brom_rsaSetMod(brom_rsa_eng_t *eng, brom_bn_t *mod, kal_uint32 n0inv);       /* sub_FFF0752E */
extern kal_int32  brom_rsaExp(brom_rsa_eng_t *eng, brom_rsa_ctx_t *job, brom_bn_t *out);        /* sub_FFF075BE */
extern void       brom_rsaEngInit(brom_rsa_eng_t *eng);                                         /* sub_FFF07770 */
extern void       brom_bnMul(const brom_bn_t *a, const brom_bn_t *b, brom_bn_t *out);          /* sub_FFF077B0, ARM */
extern void       brom_rsaMontMul(brom_rsa_eng_t *eng, const brom_bn_t *a, const brom_bn_t *b, brom_bn_t *out); /* sub_FFF0786C, ARM */

#endif /* __BR_RSA_H__ */
