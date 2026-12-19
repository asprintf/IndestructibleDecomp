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
 *   Readers of two configuration registers: 0xA01C0120 (bits 7 and 8) and
 *   the 4-bit boot configuration field at 0xA0110000.  What sets these bits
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

extern kal_uint32 brom_hwCfgBit7(void);
extern kal_uint32 brom_hwCfgBit8(void);
extern kal_uint32 brom_getBootCfg(kal_uint32 *raw_ptr);
extern void       brom_hwCfgRequest(void);
extern kal_uint32 brom_hwCfgReady(void);
extern kal_uint32 brom_hwCfgBit5(void);
extern kal_uint32 brom_hwCfgBit9(void);
extern kal_uint32 brom_hwCfg130Bit10(void);
extern kal_uint32 brom_waitHwReady(kal_uint32 us);
extern kal_uint32 brom_getBootCfgChecked(kal_uint32 *raw_ptr);
extern kal_uint32 brom_hwCfg20Bit2Clear(void);
extern kal_uint32 brom_hwCfg20Bit3(void);
extern kal_uint32 brom_hwCfg30Lo16(void);
extern kal_uint32 brom_hwCfg38Lo16(void);
extern kal_uint32 brom_hwCfg20Bit8(void);
extern kal_uint32 brom_hwCfg20Bit6(void);
extern kal_uint32 brom_hwCfg120Bit0(void);
extern void       brom_hwCfgRead140(kal_uint32 *out);
extern kal_uint32 brom_a0700Bit5(void);
extern kal_uint32 brom_a0700Bit5Set(void);
extern kal_uint32 brom_one(void);
extern kal_uint32 brom_a0700NotOne(void);

/* ARM time conversions in the ROM,. names */
/* Time conversions and busy waits: src/br_timer.c */
extern kal_uint32 bl_usToTicks(kal_uint32 us);
extern kal_uint32 bl_ticksToMs(kal_uint32 ticks);

#endif /* __BR_HWCFG_H__ */
