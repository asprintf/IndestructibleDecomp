/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_secflow.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Security check flows behind the download commands: certificate
 *   (SEND_CERT), authentication record (SEND_AUTH), challenge/response
 *   (0xE3), DA block signatures (SEND_DA), the image of command 0x88, the
 *   EPP image (SEND_EPP), the counter block at 0xA0710200 (0xE4), the
 *   "RC" record (0xE5/0xE6), and the security set-up before the jump.
 *
 * Source:
 * -------
 *   ROM 0xFFF0505C .. 0xFFF05A8F, 0xFFF05DBC .. 0xFFF061A7
 *   File name: [guess]
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_SECFLOW_H__
#define __BR_SECFLOW_H__

#include "br_sw_types.h"

/* Image header section (type 0) fields.  [dump] */
#define BROM_HDR_KIND(h)         BROM_IMG_U16((h), 24)   /* 6: image of command 0x88, 7: EPP, 10: RC */
#define BROM_HDR_SIG_TYPE(h)     BROM_IMG_U8((h), 27)
#define BROM_HDR_LEN(h)          BROM_IMG_U32((h), 0x20)
#define BROM_HDR_LIST(h)         BROM_IMG_U32((h), 0x28)  /* RC: offset of the digest list */
#define BROM_HDR_SIG_LEN(h)      BROM_IMG_U32((h), 0x2C)
#define BROM_HDR_ENTRY(h)        BROM_IMG_U32((h), 0x30)  /* offset of the code to call */

/* Sections used here.  [dump] offsets */
#define BROM_SEC_TYPE_CERT       (4)        /* ME ID at +0x30, key at +0x44 */
#define BROM_SEC_TYPE_AUTH       (5)        /* flags +0x28, blocks +0x2C, digests +0x34, keys +0x174/+0x380/+0x58C */
#define BROM_SEC_TYPE_AGBD       (6)        /* ME ID at +0x10 */
#define BROM_SEC_TYPE_RC3        (3)
#define BROM_SEC_TYPE_RC11       (11)       /* brom_rc_sec_t */
#define BROM_SEC_TYPE_COUNTER    (12)       /* id at +8, start value (u16) at +12 */
#define BROM_CERT_KEY_OFS        (0x44)
#define BROM_CERT_MEID_OFS       (0x30)
#define BROM_AUTH_KEY_OFS        (0x174)
#define BROM_AUTH_CHAL_KEY_OFS   (0x380)    /* key of the challenge response; u16 limbs - 1 at +10 */
#define BROM_AUTH_DA_KEY_OFS     (0x58C)
#define BROM_AUTH_DIGESTS_OFS    (0x34)     /* 32 bytes per DA block */
#define BROM_AGBD_MEID_OFS       (0x10)

/* Patch image (kind 9): descriptor section (type 10) and mark list
 * (type 15, one byte per function-table entry, 'P' = replace).  [dump]
 * layout, "patch" [guess] */
typedef kal_uint32 (*brom_patch_get_t)(kal_uint32 idx, kal_uint32 *fn);
typedef struct
{
   kal_uint8        hdr[8];                  /* section header */
   kal_uint32       flags;                   /* +0x08 bit 0: log only failures */
   kal_uint32       count;                   /* +0x0C bytes in the mark list, 1..255 */
   brom_patch_get_t get;                     /* +0x10 in the image's code */
} brom_patch_desc_t;

#define BROM_PATCH_ENTRIES       (8)
#define BROM_PATCH_WARN_ENTRY    (0xF2)     /* mark past the last table entry (a warning) */
#define BROM_PATCH_ERR_NOT_LOADED (0x1020)
#define BROM_PATCH_ERR_LAYOUT    (0x704B)
#define BROM_PATCH_ERR_SECTIONS  (0x704C)
#define BROM_PATCH_ERR_KIND      (0x704D)
#define BROM_PATCH_ERR_TYPE      (0x704E)
#define BROM_PATCH_ERR_VERIFY    (0x704F)
#define BROM_PATCH_ERR_GET_RANGE (0x7050)
#define BROM_PATCH_ERR_NO_FN     (0x7051)
#define BROM_PATCH_ERR_FN_RANGE  (0x7052)
#define BROM_PATCH_ERR_APPLY     (0x7053)
#define BROM_PATCH_ERR_DESC      (0x8114)
#define BROM_PATCH_ERR_COUNT     (0x8115)
#define BROM_PATCH_ERR_GET       (0x8116)
#define BROM_PATCH_ERR_MARKS     (0x8117)
#define BROM_PATCH_ERR_SIZE      (0x8118)

/* RC record and section-2 decryption checks.  [dump] values, names [guess] */
#define BROM_RC_ERR_NOT_LOADED   (0x1024)
#define BROM_RC_ERR_MISSING      (0x7055)
#define BROM_DEC_ERR_SIGNED      (0x7000)
#define BROM_DEC_ERR_ENCRYPTED   (0x7001)
#define BROM_DEC_ERR_DECRYPT     (0x7002)
#define BROM_DEC_ERR_NOT_ALLOWED (0x7008)

/* Security state in SRAM.  [dump] addresses, names [guess] */
extern kal_uint32 g_brom_cert_img;             /* 0x70004218 */
extern kal_uint32 g_brom_cert_len;             /* 0x7000421C */
extern kal_uint32 g_brom_auth_img;             /* 0x70004224 */
extern kal_uint32 g_brom_auth_len;             /* 0x70004228 */
extern kal_uint32 g_brom_chal_idx;             /* 0x7000422C */
extern kal_uint8 BROM_CHAL_BUF[];                       /* 0x700042A0: 4 x 16 bytes */
extern kal_uint8 g_brom_chal_key[];                 /* 0x700042E0: 32 bytes, loaded into the key registers */
#define BROM_CHAL_KEY            ((kal_uint32)g_brom_chal_key)
extern kal_uint8 g_brom_chal_efg[3][16];            /* 0x70004300: three 16-byte blocks */
#define BROM_CHAL_E              ((kal_uint32)g_brom_chal_efg[0])
#define BROM_CHAL_F              ((kal_uint32)g_brom_chal_efg[1])
#define BROM_CHAL_G              ((kal_uint32)g_brom_chal_efg[2])
extern kal_uint32 g_brom_rnd_pool[];           /* 0x70004330: 32 words */
extern kal_uint32 g_brom_rc_img;               /* 0x700043B0 */
extern kal_uint32 g_brom_rc_len;               /* 0x700043B4 */
/* The five words one by one: br_bootdev.c loads each address separately.  [dump] */
extern kal_uint32 g_brom_cert_ok0;             /* 0x700051C8: magic BROM_CERT_OK0 */
extern kal_uint32 g_brom_cert_ok1;             /* 0x700051CC: magic BROM_CERT_OK1 */
extern kal_uint32 g_brom_agbd_ok0;             /* 0x700051D0: magic BROM_AGBD_OK0 */
extern kal_uint32 g_brom_agbd_ok1;             /* 0x700051D4: magic BROM_AGBD_OK1 */
extern kal_uint32 g_brom_agbd_img;             /* 0x700051D8: image for brom_agbdRun */

/* The same five words as one object: br_secflow.c reaches the AGBD words from the
   certificate words' address.  [dump] */
typedef struct
{
   kal_uint32 cert[2];                          /* g_brom_cert_ok0, g_brom_cert_ok1 */
   kal_uint32 agbd[3];                          /* g_brom_agbd_ok0, g_brom_agbd_ok1, g_brom_agbd_img */
} brom_sec_ok_t;

extern brom_sec_ok_t g_brom_sec_ok;            /* 0x700051C8 */
#define BROM_CERT_OK0            (0x3B6C243C)
#define BROM_CERT_OK1            (0x0F843E0A)
#define BROM_AGBD_OK0            (0x51E85825)
#define BROM_AGBD_OK1            (0x97588CC0)

/* Buffer for public-key results, a ROM word (0x700060B8).  [dump] */
extern kal_uint8 *const BROM_SEC_OUTBUF;                /* 0xFFF0B4E4 */
#define BROM_SEC_OUTBUF_LEN      (256)
/* Passed to the EPP code as its fourth argument.  [dump] address, contents [unknown] */
extern const kal_uint32 BROM_EPP_ARG_TABLE[];                /* 0xFFF0BD94 */
#define BROM_RANGE_MASK_LOAD     (0x19F)

/* Counter block.  [dump] registers (16 bit), meaning [guess] */
#define BROM_CTR_CTL             (0xA0710200)   /* |= 7 before the jump */
#define BROM_CTR_SEED            (0xA0710204)
#define BROM_CTR_ID_HI           (0xA0710210)
#define BROM_CTR_ID_LO           (0xA0710214)
#define BROM_CTR_VALUE           (0xA0710218)
#define BROM_CTR_START_VALUE     (2)            /* brom_a0710Start arguments */
#define BROM_CTR_START_ID        (1)
#define BROM_HWSEED_A            (0xA0710014)
#define BROM_HWSEED_B            (0xA0710018)
#define BROM_HWSEED_C            (0xA071001C)

/* RC section 11, 48 bytes (kept in the RC record).  [dump] */
typedef struct
{
   kal_uint32 w0;
   kal_uint32 w1;
   kal_uint8  root[32];       /* 0x08 must stay the same once a record is loaded */
   kal_uint16 version;        /* 0x28 must not go down */
   kal_uint16 count;          /* 0x2A digests in the list, 1..4 */
   kal_uint32 flags;          /* 0x2C bit 0: key table A; bits 1..5: compared with brom_scField9 */
} brom_rc_sec_t;

/* RC record ("RC_INIT"), 0x6C bytes at 0x700051DC.  [dump] */
typedef struct
{
   kal_uint32       magic[2];         /* 0x00 "RC_INIT" */
   kal_uint32       flags;            /* 0x08 bit 0 loaded, 1 valid, 2 locked */
   kal_uint32       status;           /* 0x0C result of the last load */
   kal_uint32       index;            /* 0x10 lowest list entry still accepted */
   kal_uint8        digest[32];       /* 0x14 digest of the loaded image */
   brom_rc_sec_t    sec;              /* 0x34 copy of section 11 */
   const kal_uint8 *sec3;             /* 0x64 */
   const kal_uint8 *list;             /* 0x68 32-byte digests */
} brom_rc_t;

#define BROM_RC_ADDR             (0x700051DC)
extern brom_rc_t g_brom_rc;                             /* BROM_RC_ADDR */
#define BROM_RC_MAGIC0           (0x495F4352)   /* "RC_I" */
#define BROM_RC_MAGIC1           (0x0054494E)   /* "NIT" */
#define BROM_RC_LOADED           (1)
#define BROM_RC_VALID            (2)
#define BROM_RC_LOCKED           (4)

/* Status codes.  [dump] values, meaning [guess] from where they are returned */
#define BROM_SF_ERR_MEID         (0x700B)
#define BROM_CERT_ERR_VERIFY     (0x700E)
#define BROM_CERT_ERR_LEN        (0x700F)
#define BROM_CERT_ERR_KEY        (0x7010)
#define BROM_CERT_ERR_MEID       (0x7011)
#define BROM_CERT_ERR_HEADER     (0x7012)
#define BROM_CERT_ERR_LAYOUT     (0x7013)
#define BROM_CERT_ERR_CHECK      (0x7014)
#define BROM_AUTH_ERR_VERIFY     (0x7015)
#define BROM_AUTH_ERR_LEN        (0x7016)
#define BROM_AUTH_ERR_NONE       (0x7017)   /* no authentication record */
#define BROM_AGBD_ERR_VERIFY     (0x7018)
#define BROM_AGBD_ERR_MEID       (0x7019)
#define BROM_AGBD_ERR_RANGE      (0x701A)
#define BROM_AGBD_ERR_HEADER     (0x701B)
#define BROM_AGBD_ERR_LAYOUT     (0x701C)
#define BROM_AGBD_ERR_CHECK      (0x701D)
#define BROM_AGBD_ERR_ENTRY      (0x701E)
#define BROM_CHAL_ERR_PK         (0x701F)
#define BROM_CHAL_ERR_MISMATCH   (0x7020)
#define BROM_DA_ERR_HASH         (0x7022)
#define BROM_DA_ERR_PK           (0x7023)
#define BROM_DA_ERR_MISMATCH     (0x7024)
#define BROM_DA_ERR_INDEX        (0x7025)
#define BROM_DA_ERR_LIST         (0x7026)
#define BROM_EPP_ERR_HEADER      (0x7028)
#define BROM_EPP_ERR_LAYOUT      (0x7029)
#define BROM_EPP_ERR_RANGE       (0x702A)
#define BROM_EPP_ERR_LEN         (0x702B)
#define BROM_EPP_ERR_VERIFY      (0x702C)
#define BROM_EPP_ERR_ENTRY       (0x702D)
#define BROM_CTR_ERR_KEYS        (0x703B)
#define BROM_CTR_ERR_ID          (0x703C)
#define BROM_CTR_ERR_ZERO        (0x703D)
#define BROM_CTR_ERR_LOCK        (0x703E)
#define BROM_CTR_ERR_UNLOCK      (0x703F)
#define BROM_CTR_ERR_ID_START    (0x7040)
#define BROM_CTR_ERR_ID_READ     (0x7041)
#define BROM_CTR_ERR_VAL_START   (0x7042)
#define BROM_CTR_ERR_VAL_READ    (0x7043)
#define BROM_EPP_ERR_KIND        (0x7047)
#define BROM_EPP_ERR_RANGE2      (0x7048)
#define BROM_EPP_ERR_EMPTY       (0x704A)
#define BROM_RC_ERR_INIT         (0x7055)
#define BROM_RC_ERR_LEN          (0x7056)
#define BROM_RC_ERR_SECTIONS     (0x7057)
#define BROM_RC_ERR_KIND         (0x7058)
#define BROM_RC_ERR_TYPE         (0x7059)
#define BROM_RC_ERR_KEY          (0x705A)
#define BROM_RC_ERR_VERIFY       (0x705B)
#define BROM_RC_ERR_HASH         (0x705C)
#define BROM_RC_ERR_OLD_ENTRY    (0x705D)
#define BROM_RC_ERR_NOT_LISTED   (0x705E)
#define BROM_RC_ERR_ROOT         (0x705F)
#define BROM_RC_ERR_DIGEST       (0x7060)
#define BROM_RC_ERR_VERSION      (0x7061)
#define BROM_RC_ERR_KEY_FLAG     (0x7062)
#define BROM_AGBD_ERR_KIND       (0x7064)
#define BROM_CERT_ERR_TYPE       (0x7065)
#define BROM_AUTH_ERR_TYPE       (0x7066)
#define BROM_AGBD_ERR_TYPE       (0x7067)
#define BROM_EPP_ERR_TYPE        (0x7068)
#define BROM_CERT_ERR_COUNTER    (0x7069)
#define BROM_RC_ERR_FIELD        (0x706C)
#define BROM_RC_ERR_NO_SEC3      (0x8102)
#define BROM_CTR_ERR_NO_SEC      (0x8113)
#define BROM_RC_ERR_NO_SEC11     (0x8119)
#define BROM_RC_ERR_COUNT        (0x811A)
#define BROM_RC_ERR_SPACE        (0x811B)

extern kal_uint32 brom_patchCheckSecs(const brom_patch_desc_t *desc, const kal_uint8 *marks);    /* sub_FFF05AAC */
extern kal_uint32 brom_patchApply(const kal_uint8 *fi, const brom_patch_desc_t *desc,
                                  const kal_uint8 *marks);                                         /* sub_FFF05AF0 */
extern kal_uint32 brom_patchSections(const kal_uint8 *img, const kal_uint8 **fi, const kal_uint8 **s14,
                                     const brom_patch_desc_t **desc, const kal_uint8 **marks);     /* sub_FFF05BB0 */
extern kal_uint32 brom_patchCheck(const kal_uint8 *img);                                           /* sub_FFF05C30 */
extern kal_uint32 brom_patchRecCheck(void);                                                        /* sub_FFF05D34 */
extern kal_uint32 brom_rcRecCheck(void);                                                           /* sub_FFF061A8 */
extern kal_uint32 brom_imgDecryptCheck(kal_uint32 idx, const kal_uint8 *fi, const kal_uint8 *s2);  /* sub_FFF06234 */
extern void       brom_randFill(kal_uint32 *buf, kal_uint32 n, kal_uint32 seed, kal_uint32 reseed); /* sub_FFF0505C */
extern void       brom_secHandoff(kal_uint32 mode);                                  /* sub_FFF050FC */
extern kal_uint32 brom_checkMeId(const kal_uint8 *id);                               /* sub_FFF05146 */
extern kal_uint32 brom_certLenCheck(kal_uint32 len);                                 /* sub_FFF05160 */
extern kal_uint32 brom_certCheck(kal_uint32 buf);                                    /* sub_FFF05178 */
extern kal_uint32 brom_authLenCheck(kal_uint32 len);                                 /* sub_FFF05304 */
extern kal_uint32 brom_authCheck(kal_uint32 buf);                                    /* sub_FFF0531A */
extern kal_uint32 brom_hwSeed(kal_uint32 *out);                                      /* sub_FFF053B8 */
extern kal_uint32 brom_authChallenge(kal_uint8 **chal, kal_uint32 *len);             /* sub_FFF053D8 */
extern kal_uint32 brom_authResponse(const kal_uint8 *sig, kal_uint32 len);           /* sub_FFF05448 */
extern kal_uint32 brom_daBlockCheck(kal_uint32 index, kal_uint32 addr, kal_uint32 len,
                                    kal_uint32 sig_len);                             /* sub_FFF054EC */
extern kal_uint32 brom_agbdRangeCheck(kal_uint32 addr, kal_uint32 len);              /* sub_FFF055CA */
extern kal_uint32 brom_agbdRun(kal_uint32 addr);                                     /* sub_FFF055E6 */
extern kal_uint32 brom_eppRangeCheck(kal_uint32 addr, kal_uint32 len, kal_uint32 arg,
                                     kal_uint32 arg_len);                            /* sub_FFF05736 */
extern kal_uint32 brom_eppRun(kal_uint32 addr, kal_uint32 len, kal_uint32 arg, kal_uint32 arg_len,
                              kal_uint32 *out);                                      /* sub_FFF0577E */
extern kal_uint32 brom_counterId(void);                                              /* sub_FFF05894 */
extern kal_uint32 brom_counterSetId(kal_uint32 id);                                  /* sub_FFF058A0 */
extern kal_uint32 brom_counterGet(void);                                             /* sub_FFF058D8 */
extern kal_uint32 brom_counterSet(kal_uint32 value);                                 /* sub_FFF058DE */
extern kal_uint32 brom_counterInit(kal_uint32 *value);                               /* sub_FFF05914 */
extern kal_uint32 brom_counterCheck(const kal_uint8 *sec);                           /* sub_FFF05A04 */
extern void       brom_counterEnable(void);                                          /* sub_FFF05A82 */
extern kal_uint32 brom_rcCheckLayout(const kal_uint8 *hdr, const kal_uint8 *sec11);  /* sub_FFF05DBC */
extern kal_uint8 *brom_rcBuf(void);                                                  /* sub_FFF05E04 */
extern kal_uint32 brom_rcValid(void);                                                /* sub_FFF05E08 */
extern kal_uint32 brom_rcLocked(void);                                               /* sub_FFF05E1C */
extern kal_uint32 brom_secCfgActive(void);                                           /* sub_FFF05E34 */
extern kal_uint32 brom_rcLenCheck(kal_uint32 len);                                   /* sub_FFF05E5E */
extern kal_uint32 brom_rcGet(kal_uint8 **data, kal_uint32 *index);                   /* sub_FFF05E74 */
extern void       brom_rcInit(void);                                                 /* sub_FFF05E96 */
extern kal_uint32 brom_rcCheck(kal_uint32 data, kal_uint32 update);                  /* sub_FFF05EC2 */
extern kal_uint32 brom_rcKey(const kal_uint8 *sec11, const kal_uint8 *sec3, const void **key,
                             kal_uint8 *mode);                                       /* sub_FFF05F34 */
extern kal_uint32 brom_rcSections(const kal_uint8 *img, const kal_uint8 **hdr, const kal_uint8 **sec3,
                                  const kal_uint8 **sec11);                          /* sub_FFF05F64 */
extern kal_uint32 brom_rcLoad(kal_uint32 buf, kal_uint32 lock);                      /* sub_FFF05FDC */

#endif /* __BR_SECFLOW_H__ */
