/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_seccfg.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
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

/* Security configuration registers (read-only). */
#define BROM_SECCFG_A            (0xA01C0060)   /* bit 0 JTAG_DIS, 1 SBC, 2 DAA, 3 SLA, 5 IMG_ENC, 6 RC, 8 CMD_DIS, 9..13 */
#define BROM_SECCFG_B            (0xA01C0130)   /* bits 0-1, 5, 6 CLK_BOOST_EN, 7, 9 EPP_VERIFY */

/* Control word (SEJ_base) shared with the boot configuration field (bits 0-3, see
 * brom_getBootCfg) and eight key words. */
#define BROM_SECCTL              (0xA0110000)
#define BROM_SECKEY              (0xA0110060)   /* 8 words */
#define BROM_SECKEY_WORDS        (8)

extern kal_uint8 g_brom_reboot_flag;

/* Size checks of the crypto engines. */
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
   kal_uint32 mark_cb;     /* bl_timeStampMark    */
   kal_uint32 info_cb;     /* bl_timeStampSetInfo */
} brom_sec_arg_t;

extern kal_uint32 brom_scImgEnc(void);
extern kal_uint32 brom_scSbc(void);
extern kal_uint32 brom_scDaa(void);
extern kal_uint32 brom_scSla(void);
extern kal_uint32 brom_scKeyIdxA(void);
extern kal_uint32 brom_scKeyIdxB(void);
extern kal_uint32 brom_scOne(void);
extern kal_uint32 brom_scRootCert(void);
extern kal_uint32 brom_scField9(void);
extern kal_uint32 brom_scB5(void);
extern kal_uint32 brom_scEppVerify(void);
extern kal_uint32 brom_scBromCmdDis(void);
extern kal_uint32 brom_scJtagDis(void);
extern kal_uint32 brom_scClockBoostDis(void);
extern void       brom_secKeyLoad(const kal_uint32 *key);
extern void       brom_secKeyClear(void);
extern void       brom_secCtlBit4(void);
extern void       brom_secJtagSwCon(kal_uint32 on);
extern void       brom_secCtlBit9(void);
extern void       brom_secCtlBit9b(void);
extern void       brom_secCtlBit9c(void);
extern void       brom_secJtagSwConOff(void);
extern void       brom_secCtlBit6(void);
extern kal_uint32 brom_secJtagDis(void);
extern kal_uint32 brom_secJtagSwConGet(void);
extern void       brom_secSetSeed(void);
extern void       brom_earlyInitHook(void);            /* ARM, empty */
extern void       brom_rebootWait(kal_uint32 unused);
extern void       brom_reboot(kal_uint32 unused);
extern void       brom_ftRebootCheck(const kal_uint8 *rec, const kal_uint8 *dev, const kal_uint8 *cfg);
extern void       brom_rebootCancel(void);
extern kal_uint32 brom_rebootFlag(void);
extern void       brom_ftabCall7(const kal_uint8 *rec, const kal_uint8 *dev, const kal_uint8 *cfg);
extern kal_uint32 brom_secNeed16(kal_uint32 n, kal_uint32 *need);
extern kal_uint32 brom_secNeedAll(kal_uint32 *need);
extern kal_uint32 brom_secArgInit(brom_sec_arg_t *arg, kal_uint32 buf, kal_uint32 len,
                                  kal_uint32 mark_cb, kal_uint32 info_cb);
extern kal_uint32 brom_secNeedWork(kal_uint32 n, kal_uint32 *need);
extern kal_uint32 brom_sigNeedWork(kal_uint32 n, kal_uint32 *need);
extern void       brom_xorWords(kal_uint32 *dst, kal_uint32 len, const kal_uint32 *src,
                                const kal_uint32 *key, kal_uint32 key_len);
extern const kal_uint32 *brom_hashDesc(void);
extern kal_uint32 brom_hashDigestLen(void);
extern const kal_uint32 *brom_pkDesc(void);
extern const kal_uint32 *brom_cipherDesc(void);
extern kal_uint32 brom_cipherBlockLen(void);
extern kal_uint32 brom_sejPowerOn(kal_uint32 on);
extern kal_uint32 brom_secZero2(void);

#endif /* __BR_SECCFG_H__ */
