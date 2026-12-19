/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_regioninit.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Constants and prototypes for the reset-time RAM initialisation.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BL_REGIONINIT_H__
#define __BL_REGIONINIT_H__

#include "br_sw_types.h"

/* region-init constants */
#define BROM_DATA_SIZE        (0x130)
#define BROM_BSS_SIZE         (0x6D4)        /* ends below the time-stamp block */

extern void bl_regionInit(void);
extern void bl_copyWords(const kal_uint32 *src, kal_uint32 *dst, kal_uint32 *end);
extern void bl_zeroWords(kal_uint32 *start, kal_uint32 *end);

#endif /* __BL_REGIONINIT_H__ */
