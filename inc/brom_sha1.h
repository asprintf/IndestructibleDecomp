/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_sha1.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   SHA-1 (with a SHA-0 switch) used through the hash descriptor at
 *   0xFFF0BC34 (src/brom_sha1.c).
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_SHA1_H__
#define __BROM_SHA1_H__

#include "brom_types.h"
#include "brom_seccfg.h"

#define BROM_SHA1_ERR_ALIGN      (0x6007)       /* data pointer not word aligned [dump] */
#define BROM_SHA1_ERR_EMPTY      (0x600A)       /* zero length [dump] */
#define BROM_SHA1_DIGEST_LEN     (20)

/* Hash state, 0x6C bytes.  [dump] */
typedef struct
{
   kal_uint32 block[16];      /* 0x00 message words, big endian, filled byte by byte */
   kal_uint32 len_lo;         /* 0x40 bytes hashed, modulo 2^29 */
   kal_uint32 len_hi;         /* 0x44 carries out of len_lo (= high word of the bit count) */
   kal_uint32 h[5];           /* 0x48 chaining value */
   kal_uint32 sha1;           /* 0x5C 1: SHA-1 (rotate W by one), 0: SHA-0 */
   kal_int32  word_idx;       /* 0x60 next word of block[] */
   kal_int32  byte_idx;       /* 0x64 bytes already in that word */
   kal_uint32 pad68;          /* 0x68 cleared, not used here */
} brom_sha1_ctx_t;

/* Message schedule, shared scratch in SRAM.  [dump] */
#define g_brom_sha1_w            ((kal_uint32 *)0x700043BC)   /* 80 words */

extern kal_uint32 brom_sha1Start(kal_uint32 unused, brom_sha1_ctx_t *ctx, const brom_sec_arg_t *in);   /* sub_FFF07A68 */
extern kal_uint32 brom_sha1Nop(void);                                                                /* sub_FFF07A96 */
extern kal_uint32 brom_sha1Run(kal_uint32 unused, brom_sha1_ctx_t *ctx, const brom_sec_arg_t *in,
                               kal_uint8 *digest);                                                  /* sub_FFF07A9A */
extern void       brom_sha1Init(brom_sha1_ctx_t *ctx);                                              /* sub_FFF07ABC */
extern void       brom_sha1Update(brom_sha1_ctx_t *ctx, const kal_uint8 *data, kal_int32 len);      /* sub_FFF07AF0 */
extern void       brom_sha1Pad(brom_sha1_ctx_t *ctx);                                               /* sub_FFF07B54 */
extern void       brom_sha1Output(const brom_sha1_ctx_t *ctx, kal_uint8 *digest);                   /* sub_FFF07BBE */
extern void       brom_sha1Final(brom_sha1_ctx_t *ctx, kal_uint8 *digest);                          /* sub_FFF07BF0 */
extern void       brom_sha1Block(brom_sha1_ctx_t *ctx);                                             /* sub_FFF07C4C, ARM */

#endif /* __BROM_SHA1_H__ */
