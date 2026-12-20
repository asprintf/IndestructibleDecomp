/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_hwcfg.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Readers of two configuration registers: BROM_HWCFG_120 (bits 7 and 8) and
 *   the 4-bit boot configuration field in BROM_BOOTCFG.  What sets these bits
 *   (fuses, pins, ...) is not known.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_HWCFG_H__
#define __BR_HWCFG_H__

#include "br_sw_types.h"

/* Return values of brom_getBootCfg. mapping, meaning unknown. */
#define BROM_BOOTCFG_INVALID   (0xFF)   /* raw field not 1, 2, 3 or 7      */
#define BROM_BOOTCFG_7         (4)      /* raw field 7; the prelude halts  */

extern kal_uint32 brom_efuseDisCache(void);
extern kal_uint32 brom_efuseDisBootLevel(void);
extern kal_uint32 brom_getBootCfg(kal_uint32 *raw_ptr);
extern void       brom_efuseReqLoad(void);
extern kal_uint32 brom_efuseIsReady(void);
extern kal_uint32 brom_efuseDisNorBoot(void);
extern kal_uint32 brom_efuseSdOpCondMode(void);
extern kal_uint32 brom_efuseAllowBadBootCfg(void);
extern kal_uint32 brom_waitHwReady(kal_uint32 us);
extern kal_uint32 brom_getBootCfgChecked(kal_uint32 *raw_ptr);
extern kal_uint32 brom_efuseNoUsbdlCable(void);
extern kal_uint32 brom_efuseComModeInv(void);
extern kal_uint32 brom_efuseGetUsbPid(void);
extern kal_uint32 brom_efuseGetUsbVid(void);
extern kal_uint32 brom_efuseDisSdBoot(void);
extern kal_uint32 brom_efuseDisSpiNandBoot(void);
extern kal_uint32 brom_efuse120Bit0(void);
extern void       brom_efuseRead140(kal_uint32 *out);
extern kal_uint32 brom_pmuChrDet(void);
extern kal_uint32 brom_pmuIsChrDet(void);
extern kal_uint32 brom_one(void);
extern kal_uint32 brom_pmuNotOne(void);

/* ARM time conversions. */
/* Time conversions and busy waits: src/br_timer.c */
extern kal_uint32 bl_usToTicks(kal_uint32 us);
extern kal_uint32 bl_ticksToMs(kal_uint32 ticks);

#endif /* __BR_HWCFG_H__ */
