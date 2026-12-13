/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_seccfg.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Security configuration bits, key registers, reboot path, buffer-size
 *   checks (src/br_seccfg.c).
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_SECCFG_H__
#define __BR_SECCFG_H__

#include "br_sw_types.h"

/* Security configuration words, read only here.  Bit meanings [guess] from
 * their users; values [dump]. */
#define BROM_SECCFG_A            (0xA01C0060)   /* bit 1 SBC, 2 DAA, 3 SLA, 5, 6, 9..13 */
#define BROM_SECCFG_B            (0xA01C0130)   /* bits 0-1, 5, 7, 9: key table indices */

/* Control word shared with the boot configuration field (bits 0-3, see
 * brom_getBootCfg) and eight key words.  [dump] */
#define BROM_SECCTL              (0xA0110000)
#define BROM_SECKEY              (0xA0110060)   /* 8 words */
#define BROM_SECKEY_WORDS        (8)

#define g_brom_reboot_flag       (*(volatile kal_uint8 *)0x700043B8)

/* Size checks of the crypto engines.  [dump] */
#define BROM_SEC_ERR_ARG_LEN     (0x6021)
#define BROM_SEC_ERR_ARG_ZERO    (0x6022)
#define BROM_SEC_ERR_ARG_ALIGN   (0x6023)
#define BROM_SEC_ERR_ARG_NULL    (0x6026)
#define BROM_SEC_ERR_BUF16       (0x6027)
#define BROM_SEC_ERR_BUF_E60_A   (0x6029)
#define BROM_SEC_ERR_BUF_E60_B   (0x602A)
#define BROM_SEC_WORK_SIZE       (0xE60)

typedef struct
{
   kal_uint32 buf;
   kal_uint32 len;
   kal_uint32 a3;
   kal_uint32 a4;
} brom_sec_arg_t;

extern kal_uint32 brom_scBit5(void);                  /* sub_FFF065E4 */
extern kal_uint32 brom_scSbc(void);                   /* sub_FFF065EE */
extern kal_uint32 brom_scDaa(void);                   /* sub_FFF065F8 */
extern kal_uint32 brom_scSla(void);                   /* sub_FFF06602 */
extern kal_uint32 brom_scKeyIdxA(void);               /* sub_FFF06622 */
extern kal_uint32 brom_scKeyIdxB(void);               /* sub_FFF0662E */
extern kal_uint32 brom_scOne(void);                   /* sub_FFF0663A */
extern kal_uint32 brom_scBit6(void);                  /* sub_FFF0663E */
extern kal_uint32 brom_scField9(void);                /* sub_FFF06656 */
extern kal_uint32 brom_scB5(void);                    /* sub_FFF0666A */
extern kal_uint32 brom_scB9(void);                    /* sub_FFF0668A */
extern kal_uint32 brom_scBit8(void);                  /* sub_FFF0660C */
extern kal_uint32 brom_scBit0(void);                  /* sub_FFF06660 */
extern kal_uint32 brom_scB6Clear(void);               /* sub_FFF06676 */
extern void       brom_secKeyLoad(const kal_uint32 *key);  /* sub_FFF06512 */
extern void       brom_secKeyClear(void);             /* sub_FFF06528 */
extern void       brom_secCtlBit4(void);              /* sub_FFF0653C */
extern void       brom_secCtlBit8(kal_uint32 on);     /* sub_FFF065A4, ARM */
extern void       brom_secCtlBit9(void);              /* sub_FFF065C8, ARM */
extern void       brom_secCtlBit9b(void);             /* sub_FFF064C8, ARM */
extern void       brom_secCtlBit9c(void);             /* sub_FFF063B4 */
extern void       brom_secCtlBit8Off(void);           /* sub_FFF064C0, ARM */
extern void       brom_secCtlBit6(void);              /* sub_FFF0654A */
extern kal_uint32 brom_secCtlBit16(void);             /* sub_FFF0657C, ARM */
extern kal_uint32 brom_secCtlBit8Get(void);           /* sub_FFF06590, ARM */
extern void       brom_secSetSeed(void);              /* sub_FFF06558 */
extern void       brom_nullsub_64CC(void);            /* 0xFFF064CC, ARM, empty */
extern void       brom_rebootWait(void);              /* sub_FFF06490, ARM */
extern void       brom_reboot(kal_uint32 unused);     /* sub_FFF06398 */
extern void       brom_ftRebootCheck(const kal_uint8 *rec, const kal_uint8 *dev, const kal_uint8 *cfg); /* sub_FFF063C2, entry 7 */
extern void       brom_rebootCancel(void);            /* sub_FFF063A6 */
extern kal_uint32 brom_rebootFlag(void);              /* sub_FFF063BC */
extern void       brom_ftabCall7(const kal_uint8 *rec, const kal_uint8 *dev, const kal_uint8 *cfg); /* sub_FFF06476 */
extern kal_uint32 brom_secNeed16(kal_uint32 n, kal_uint32 *need);       /* sub_FFF0669C */
extern kal_uint32 brom_secNeedAll(kal_uint32 *need);                    /* sub_FFF06754 */
extern kal_uint32 brom_secArgInit(brom_sec_arg_t *arg, kal_uint32 buf, kal_uint32 len,
                                  kal_uint32 a3, kal_uint32 a4);        /* sub_FFF066B0 */
extern kal_uint32 brom_secNeedWorkB(kal_uint32 n, kal_uint32 *need);    /* sub_FFF06704 */
extern kal_uint32 brom_secNeedWorkA(kal_uint32 n, kal_uint32 *need);    /* sub_FFF067D0 */
extern void       brom_xorWords(kal_uint32 *dst, kal_uint32 len, const kal_uint32 *src,
                                const kal_uint32 *key, kal_uint32 key_len); /* sub_FFF0671C */
extern const kal_uint32 *brom_secTabA(void);          /* sub_FFF0678A */
extern kal_uint32 brom_secTabAWord(void);             /* sub_FFF0678E */
extern const kal_uint32 *brom_secTabB(void);          /* sub_FFF06794 */
extern const kal_uint32 *brom_secTabC(void);          /* sub_FFF06798 */
extern kal_uint32 brom_secTabCWord(void);             /* sub_FFF0679C */
extern kal_uint32 brom_secEngineKick(kal_uint32 which);  /* sub_FFF067A2 */
extern kal_uint32 brom_secZero2(void);                /* sub_FFF067BA */

#endif /* __BR_SECCFG_H__ */
