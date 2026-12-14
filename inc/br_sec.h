/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sec.h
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
 *   File name: [guess]
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_SEC_H__
#define __BR_SEC_H__

#include "br_sw_types.h"

/* Security state in SRAM.  [dump] addresses, names [guess] */
extern kal_uint8 *g_brom_sec_param;            /* 0x70004214: parameter block, flags word at +0x40 */
extern kal_uint8 *g_brom_sec_auth;             /* 0x70004220: authentication record, flags at +0x28 */
extern kal_uint8 g_brom_auth_ok;               /* 0x70004545: set by command 0xE3 on success */

#define BROM_SEC_PARAM_FLAGS(p)  (*(volatile kal_uint32 *)((p) + 0x40))
#define BROM_SEC_AUTH_FLAGS(p)   (*(volatile kal_uint32 *)((p) + 0x28))
#define BROM_SEC_AUTH_BLOCKS(p)  (*(volatile kal_uint32 *)((p) + 0x2C))  /* expected DA block count */
#define BROM_SEC_AUTH_KEYLEN(p)  (*(volatile kal_uint32 *)((p) + 0x384)) /* key length in half-words? [guess] */

/* Crypto context pointers, held in ROM words.  [dump] */
extern void *const BROM_SEC_CTX_A;                      /* 0xFFF0BBC0: 0x70005248 */
extern void *const BROM_SEC_CTX_B;                      /* 0xFFF0BBC8: 0x70005258 */
extern void *const BROM_SEC_CTX_B2;                     /* 0xFFF0BBC4: 0x70005258 */
#define BROM_SEC_KEYTAB_A        (0xFFF0B54C)                            /* entries of 272 bytes */
#define BROM_SEC_KEYTAB_B        (0xFFF0B98C)
#define BROM_SEC_ENTRY_SIZE      (272)

/* ME ID derivation (brom_meIdDerive): the source blocks, filled from rand()
 * by brom_secBootInit through the table at 0x70004020.  [dump] */
extern kal_uint32 BROM_ME_SRC[];               /* 0x70004230: 16 bytes */
extern kal_uint8 g_brom_me_iv[];                    /* 0x70004240: 16 bytes */
#define BROM_ME_IV               ((kal_uint32)g_brom_me_iv)
extern kal_uint8 g_brom_me_key[];                   /* 0x70004250: 32 bytes */
#define BROM_ME_KEY              ((kal_uint32)g_brom_me_key)
extern kal_uint8 g_brom_me_efg[3][16];              /* 0x70004270: three 16-byte blocks */
#define BROM_ME_E                ((kal_uint32)g_brom_me_efg[0])
#define BROM_ME_F                ((kal_uint32)g_brom_me_efg[1])
#define BROM_ME_G                ((kal_uint32)g_brom_me_efg[2])
extern kal_uint8 g_brom_sec_sum_a[];               /* 0x70002940: same address as g_brom_cert_buf, own symbol */
extern kal_uint8 g_brom_sec_sum_b[];               /* 0x70002D40: same address as g_brom_auth_buf, own symbol */
#define BROM_SEC_SUM_A           (g_brom_sec_sum_a)
#define BROM_SEC_SUM_B           (g_brom_sec_sum_b)

/* Buffers filled from rand() at boot, a table in .data (0x70004020).  [dump] */
typedef struct
{
   kal_uint32 *buf;
   kal_uint8   len;                /* bytes; only the low byte is read */
   kal_uint8   pad[3];
} brom_seed_buf_t;

#define BROM_SEED_BUFS           (8)
extern brom_seed_buf_t g_brom_seed_tab[];      /* 0x70004020 */

/* Status codes.  [dump] values */
#define BROM_SEC_ERR_ME_ID          (0x700C)
#define BROM_SEC_ERR_A0710_UNLOCK1  (0x7036)
#define BROM_SEC_ERR_A0710_UNLOCK2  (0x7037)
#define BROM_SEC_ERR_A0710_LOCK     (0x7038)
#define BROM_SEC_ERR_A0710_TIMEOUT  (0x7039)
#define BROM_SEC_ERR_A0710_WAIT     (0x7035)

extern kal_uint32 brom_a0710Start(kal_uint32 n);             /* sub_FFF04E24 */
extern kal_uint32 brom_a0710WaitLong(void);                  /* sub_FFF04E44 */
extern kal_uint32 brom_a0710Unlock(void);                    /* sub_FFF04E5C */
extern kal_uint32 brom_a0710Lock(void);                      /* sub_FFF04E8A */
extern void       brom_secEngineSetup(void);                 /* sub_FFF04EBC */
extern kal_uint32 brom_secSbc(void);                         /* sub_FFF04ED4 */
extern kal_uint32 brom_secSla(void);                         /* sub_FFF04EEC */
extern kal_uint32 brom_secDaa(void);                         /* sub_FFF04F12 */
extern kal_uint32 brom_secSbcOff(void);                      /* sub_FFF04F2A */
extern const kal_uint8 *brom_secKeyTabA(void);               /* sub_FFF04F40 */
extern const kal_uint8 *brom_secKeyTabB(void);               /* sub_FFF04F52 */
extern kal_uint32 brom_secWrapA(kal_uint32 a, kal_uint32 b); /* sub_FFF04F64 */
extern kal_uint32 brom_secWrapB(kal_uint32 a, kal_uint32 b); /* sub_FFF04F94 */
extern kal_uint32 brom_secWrapC(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_uint32 d,
                                kal_uint32 e, kal_uint32 f, kal_uint32 g);   /* sub_FFF04FB2 */
extern void       brom_secNull2(void);                       /* nullsub_10 (0xFFF0500A) */
extern kal_uint32 brom_secSramSum(void);                     /* sub_FFF0500C */
extern kal_uint32 brom_meIdDerive(kal_uint32 *id);           /* sub_FFF05014 */
extern void       brom_secBootInit(void);                    /* sub_FFF05080 */
extern void       brom_secInit(void);                        /* sub_FFF050E6 */
extern kal_uint32 brom_secZero(void);                        /* sub_FFF065E0 */
extern void       brom_secNull(void);                        /* nullsub_11 (0xFFF06510) */
extern kal_uint32 brom_secCleanup(kal_uint32 a, kal_uint8 *ctx, const kal_uint8 *cfg); /* sub_FFF0806E */
extern kal_uint32 brom_secCallEnc(kal_uint32 a, kal_uint32 b, kal_uint32 c, const kal_uint32 *d); /* sub_FFF080B4 */
extern kal_uint32 brom_secCallDec(kal_uint32 a, kal_uint32 b, kal_uint32 c, const kal_uint32 *d); /* sub_FFF080C6 */
extern void       brom_keyParts(const kal_uint8 *key, kal_uint32 len, const kal_uint8 **out); /* sub_FFF080E0 */
extern void       brom_keyCopy3(const kal_uint8 *key, kal_uint32 len, kal_uint8 *dst);       /* sub_FFF08104 */

#endif /* __BR_SEC_H__ */
