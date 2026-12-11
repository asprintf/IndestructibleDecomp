/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_hwcfg.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Readers of two configuration registers: 0xA01C0120 (bits 7 and 8) and
 *   the 4-bit boot configuration field at 0xA0110000.  What sets these bits
 *   (fuses, pins, ...) is not known.
 *
 * Source:
 * -------
 *   ROM 0xFFF0A9D0, 0xFFF0A9DA, 0xFFF0A9EC, 0xFFF0A940, 0xFFF0A94C, 0xFFF0A956,
 *       0xFFF06616, 0xFFF08890, 0xFFF088F4
 *   File name: ours
 *   Behaviour: [dump]; meaning of the bits: [guess]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_HWCFG_H__
#define __BROM_HWCFG_H__

#include "brom_types.h"

/* Return values of brom_getBootCfg.  [dump] mapping, meaning unknown. */
#define BROM_BOOTCFG_INVALID   (0xFF)   /* raw field not 1, 2, 3 or 7      */
#define BROM_BOOTCFG_7         (4)      /* raw field 7; the prelude halts  */

extern kal_uint32 brom_hwCfgBit7(void);                   /* sub_FFF0A9D0 */
extern kal_uint32 brom_hwCfgBit8(void);                   /* sub_FFF0A9DA */
extern kal_uint32 brom_getBootCfg(kal_uint32 *raw_ptr);   /* sub_FFF0A9EC */
extern void       brom_hwCfgRequest(void);                /* sub_FFF0A940 */
extern kal_uint32 brom_hwCfgReady(void);                  /* sub_FFF0A94C */
extern kal_uint32 brom_hwCfgBit5(void);                   /* sub_FFF0A956, 0xA01C0020 */
extern kal_uint32 brom_hwCfg130Bit10(void);               /* sub_FFF06616 */
extern kal_uint32 brom_waitHwReady(kal_uint32 us);        /* sub_FFF08890 */
extern kal_uint32 brom_getBootCfgChecked(kal_uint32 *raw_ptr); /* sub_FFF088F4 */

/* ARM time conversions in the ROM, not reconstructed yet.  [guess] names */
extern kal_uint32 bl_usToTicks(kal_uint32 us);            /* sub_FFF0AB4C, rounded up */
extern kal_uint32 bl_ticksToMs(kal_uint32 ticks);         /* sub_FFF0AB88 */

#endif /* __BROM_HWCFG_H__ */
