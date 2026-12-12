/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_sec.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Security-side glue: configuration checks behind GET_TARGET_CONFIG and
 *   the download commands, the 0xA0710000 block helpers, and thin wrappers
 *   around the crypto code (0xFFF05xxx .. 0xFFF07xxx, still in ROM).
 *
 * Source:
 * -------
 *   ROM 0xFFF04E24 .. 0xFFF0500B, 0xFFF050E6, 0xFFF065E0, 0xFFF06510,
 *       0xFFF0806E .. 0xFFF08129
 *   File name: ours
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_SEC_H__
#define __BROM_SEC_H__

#include "brom_types.h"

/* Security state in SRAM.  [dump] addresses, names [guess] */
#define g_brom_sec_param         (*(kal_uint8 *volatile *)0x70004214)   /* parameter block, flags word at +0x40 */
#define g_brom_sec_auth          (*(kal_uint8 *volatile *)0x70004220)   /* authentication record, flags at +0x28 */
#define g_brom_auth_ok           (*(volatile kal_uint8 *)0x70004545)    /* set by command 0xE3 on success */

#define BROM_SEC_PARAM_FLAGS(p)  (*(volatile kal_uint32 *)((p) + 0x40))
#define BROM_SEC_AUTH_FLAGS(p)   (*(volatile kal_uint32 *)((p) + 0x28))
#define BROM_SEC_AUTH_BLOCKS(p)  (*(volatile kal_uint32 *)((p) + 0x2C))  /* expected DA block count */
#define BROM_SEC_AUTH_KEYLEN(p)  (*(volatile kal_uint32 *)((p) + 0x384)) /* key length in half-words? [guess] */

/* Crypto context pointers, held in ROM words.  [dump] */
#define BROM_SEC_CTX_A           (*(void *const *)0xFFF0BBC0)            /* 0x70005248 */
#define BROM_SEC_CTX_B           (*(void *const *)0xFFF0BBC8)            /* 0x70005258 */
#define BROM_SEC_CTX_B2          (*(void *const *)0xFFF0BBC4)            /* 0x70005258 */
#define BROM_SEC_KEYTAB_A        (0xFFF0B54C)                            /* entries of 272 bytes */
#define BROM_SEC_KEYTAB_B        (0xFFF0B98C)
#define BROM_SEC_ENTRY_SIZE      (272)

/* Status codes.  [dump] values */
#define BROM_SEC_ERR_A0710_UNLOCK1  (0x7036)
#define BROM_SEC_ERR_A0710_UNLOCK2  (0x7037)
#define BROM_SEC_ERR_A0710_LOCK     (0x7038)
#define BROM_SEC_ERR_A0710_TIMEOUT  (0x7039)
#define BROM_SEC_ERR_A0710_WAIT     (0x7035)

extern kal_uint32 brom_a0710Start(kal_uint32 n);             /* sub_FFF04E24 */
extern kal_uint32 brom_a0710WaitLong(void);                  /* sub_FFF04E44 */
extern kal_uint32 brom_a0710Unlock(void);                    /* sub_FFF04E5C */
extern kal_uint32 brom_a0710Lock(void);                      /* sub_FFF04E8A */
extern kal_uint32 brom_secSbc(void);                         /* sub_FFF04ED4 */
extern kal_uint32 brom_secSla(void);                         /* sub_FFF04EEC */
extern kal_uint32 brom_secDaa(void);                         /* sub_FFF04F12 */
extern const kal_uint8 *brom_secKeyTabA(void);               /* sub_FFF04F40 */
extern const kal_uint8 *brom_secKeyTabB(void);               /* sub_FFF04F52 */
extern kal_uint32 brom_secWrapA(kal_uint32 a, kal_uint32 b); /* sub_FFF04F64 */
extern kal_uint32 brom_secWrapB(kal_uint32 a, kal_uint32 b); /* sub_FFF04F94 */
extern kal_uint32 brom_secWrapC(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_uint32 d,
                                kal_uint32 e, kal_uint32 f, kal_uint32 g);   /* sub_FFF04FB2 */
extern void       brom_secInit(void);                        /* sub_FFF050E6 */
extern kal_uint32 brom_secZero(void);                        /* sub_FFF065E0 */
extern void       brom_secNull(void);                        /* nullsub_11 (0xFFF06510) */
extern kal_uint32 brom_secCleanup(kal_uint32 a, kal_uint8 *ctx, const kal_uint8 *cfg); /* sub_FFF0806E */
extern kal_uint32 brom_secCallEnc(kal_uint32 a, kal_uint32 b, kal_uint32 c, const kal_uint32 *d); /* sub_FFF080B4 */
extern kal_uint32 brom_secCallDec(kal_uint32 a, kal_uint32 b, kal_uint32 c, const kal_uint32 *d); /* sub_FFF080C6 */
extern void       brom_keyParts(const kal_uint8 *key, kal_uint32 len, const kal_uint8 **out); /* sub_FFF080E0 */
extern void       brom_keyCopy3(const kal_uint8 *key, kal_uint32 len, kal_uint8 *dst);       /* sub_FFF08104 */

/* Crypto code still in ROM (batch 6/7). */
extern kal_uint32 sub_FFF065EE(void);
extern kal_uint32 sub_FFF065F8(void);
extern kal_uint32 sub_FFF06602(void);
extern kal_uint32 sub_FFF06622(void);
extern kal_uint32 sub_FFF0662E(void);
extern kal_uint32 sub_FFF0663E(void);
extern const kal_uint32 *sub_FFF0678A(void);
extern kal_uint32 sub_FFF06BD6(void *ctx_a, void *ctx_b, void *arg, kal_uint32 d, kal_uint32 e);
extern kal_uint32 sub_FFF05EC2(kal_uint32 a, kal_uint32 b);
extern void       sub_FFF06512(kal_uint32 src);
extern void       sub_FFF06528(kal_uint32 arg);
extern kal_uint32 sub_FFF06E50(void *ctx_a, void *ctx_b, void *arg);
extern void       sub_FFF07E7E(kal_uint32 which);
extern kal_uint32 sub_FFF067A2(kal_uint32 on);
extern kal_uint32 sub_FFF07EBA(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_uint32 d, kal_uint32 e);

#endif /* __BROM_SEC_H__ */
