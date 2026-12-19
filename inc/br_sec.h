/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sec.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Security-side glue: configuration checks behind GET_TARGET_CONFIG and
 *   the download commands, the BROM_A0710_BASE block helpers, and thin wrappers
 *   around the crypto code.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_SEC_H__
#define __BR_SEC_H__

#include "br_sw_types.h"

/* Security state in SRAM. */
extern kal_uint8 *g_brom_sec_param;            /* parameter block, flags word at +0x40 */
extern kal_uint8 *g_brom_sec_auth;             /* authentication record, flags at +0x28 */
extern kal_uint8 g_brom_auth_ok;               /* set by command 0xE3 on success */

#define BROM_SEC_PARAM_FLAGS(p)  (*(volatile kal_uint32 *)((p) + 0x40))
#define BROM_SEC_AUTH_FLAGS(p)   (*(volatile kal_uint32 *)((p) + 0x28))
#define BROM_SEC_AUTH_BLOCKS(p)  (*(volatile kal_uint32 *)((p) + 0x2C))  /* expected DA block count */
#define BROM_SEC_AUTH_KEYLEN(p)  (*(volatile kal_uint32 *)((p) + 0x384)) /* key length in half-words? */

/* Crypto context pointers (constants). */
extern void *const BROM_SEC_CTX_A;
extern void *const BROM_SEC_CTX_B;
extern void *const BROM_SEC_CTX_B2;
extern const kal_uint8 g_brom_sec_keytab_a[];                          /* entries of 272 bytes */
extern const kal_uint8 g_brom_sec_keytab_b[];
#define BROM_SEC_ENTRY_SIZE      (272)

/* ME ID derivation (brom_meIdDerive): the source blocks, filled from rand()
 * by brom_secBootInit through g_brom_seed_tab. */
extern kal_uint32 BROM_ME_SRC[];               /* 16 bytes */
extern kal_uint8 g_brom_me_iv[];                    /* 16 bytes */
#define BROM_ME_IV               ((kal_uint32)g_brom_me_iv)
extern kal_uint8 g_brom_me_key[];                   /* 32 bytes */
#define BROM_ME_KEY              ((kal_uint32)g_brom_me_key)
extern kal_uint8 g_brom_me_efg[3][16];              /* three 16-byte blocks */
#define BROM_ME_E                ((kal_uint32)g_brom_me_efg[0])
#define BROM_ME_F                ((kal_uint32)g_brom_me_efg[1])
#define BROM_ME_G                ((kal_uint32)g_brom_me_efg[2])
extern kal_uint8 g_brom_sec_sum_a[];               /* same address as g_brom_cert_buf, own symbol */
extern kal_uint8 g_brom_sec_sum_b[];               /* same address as g_brom_auth_buf, own symbol */
#define BROM_SEC_SUM_A           (g_brom_sec_sum_a)
#define BROM_SEC_SUM_B           (g_brom_sec_sum_b)

/* Buffers filled from rand() at boot, a table in .data. */
typedef struct
{
   kal_uint32 *buf;
   kal_uint8   len;                /* bytes; only the low byte is read */
   kal_uint8   pad[3];
} brom_seed_buf_t;

#define BROM_SEED_BUFS           (8)
extern brom_seed_buf_t g_brom_seed_tab[];

/* Status codes. */
#define BROM_SEC_ERR_ME_ID          (0x700C)
#define BROM_SEC_ERR_A0710_UNLOCK1  (0x7036)
#define BROM_SEC_ERR_A0710_UNLOCK2  (0x7037)
#define BROM_SEC_ERR_A0710_LOCK     (0x7038)
#define BROM_SEC_ERR_A0710_TIMEOUT  (0x7039)
#define BROM_SEC_ERR_A0710_WAIT     (0x7035)

extern kal_uint32 brom_a0710Start(kal_uint32 n);
extern kal_uint32 brom_a0710WaitLong(void);
extern kal_uint32 brom_a0710Unlock(void);
extern kal_uint32 brom_a0710Lock(void);
extern void       brom_secEngineSetup(void);
extern kal_uint32 brom_secSbc(void);
extern kal_uint32 brom_secSla(void);
extern kal_uint32 brom_secDaa(void);
extern kal_uint32 brom_secSbcOff(void);
extern const kal_uint8 *brom_secKeyTabA(void);
extern const kal_uint8 *brom_secKeyTabB(void);
extern kal_uint32 brom_secWrapA(kal_uint32 a, kal_uint32 b);
extern kal_uint32 brom_secWrapB(kal_uint32 a, kal_uint32 b);
extern kal_uint32 brom_secWrapC(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_uint32 d,
                                kal_uint32 e, kal_uint32 f, kal_uint32 g);
extern void       brom_secNull2(void);
extern kal_uint32 brom_secSramSum(void);
extern kal_uint32 brom_meIdDerive(kal_uint32 *id);
extern void       brom_secBootInit(void);
extern void       brom_secInit(void);
extern kal_uint32 brom_secZero(void);
extern void       brom_secNull(void);
extern kal_uint32 brom_secCleanup(kal_uint32 a, kal_uint8 *ctx, const kal_uint8 *cfg);
extern kal_uint32 brom_secCallEnc(kal_uint32 a, kal_uint32 b, kal_uint32 c, const kal_uint32 *d);
extern kal_uint32 brom_secCallDec(kal_uint32 a, kal_uint32 b, kal_uint32 c, const kal_uint32 *d);
extern void       brom_keyParts(const kal_uint8 *key, kal_uint32 len, const kal_uint8 **out);
extern void       brom_keyCopy3(const kal_uint8 *key, kal_uint32 len, kal_uint8 *dst);

#endif /* __BR_SEC_H__ */
