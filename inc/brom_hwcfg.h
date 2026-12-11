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
 *   ROM 0xFFF0A9D0, 0xFFF0A9DA, 0xFFF0A9EC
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

#endif /* __BROM_HWCFG_H__ */
