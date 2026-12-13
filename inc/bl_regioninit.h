/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_regioninit.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Constants and prototypes for the reset-time RAM initialisation.
 *
 * Source:
 * -------
 *   ROM 0xFFF0B3AC literal pool
 *   File name: [guess]
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BL_REGIONINIT_H__
#define __BL_REGIONINIT_H__

#include "br_sw_types.h"

/* [dump] constants from the literal pool of sub_FFF0B3AC */
#define BROM_DATA_ROM_ADDR    (0xFFF0BF88)   /* initialised data, in ROM     */
#define BROM_DATA_RAM_ADDR    (0x70003F60)   /* where it is copied (SRAM)    */
#define BROM_DATA_SIZE        (0x130)
#define BROM_BSS_ADDR         (0x70004090)   /* zeroed region                */
#define BROM_BSS_SIZE         (0x6D4)        /* ends at 0x70004764           */

extern void bl_regionInit(void);                                                     /* sub_FFF0B3AC */
extern void bl_copyWords(const kal_uint32 *src, kal_uint32 *dst, kal_uint32 *end);  /* sub_FFF0B3E4 */
extern void bl_zeroWords(kal_uint32 *start, kal_uint32 *end);                        /* sub_FFF0B3F8 */

#endif /* __BL_REGIONINIT_H__ */
