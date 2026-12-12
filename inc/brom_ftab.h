/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_ftab.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Function table at 0x70004060: wrappers and entries.
 *
 * Source:
 * -------
 *   ROM 0xFFF0047C .. 0xFFF00567, 0xFFF0A60E
 *   File name: ours
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_FTAB_H__
#define __BROM_FTAB_H__

#include "brom_types.h"

/* Wrappers */
extern kal_uint32 brom_uartClock(void);                      /* sub_FFF0047C, entry 2 */
extern kal_uint32 brom_uartReinit(kal_uint32 arg);           /* sub_FFF00488, entry 4 */
extern kal_uint32 brom_ftabCall3(void);                      /* sub_FFF004AC */
extern void       brom_ftabCall5(kal_uint32 arg);            /* sub_FFF004B8 */

/* Entries */
extern void       brom_ftNull(void);                         /* nullsub_21 (0xFFF0A60E), entry 0 */
extern kal_uint32 brom_ftUartClock(void);                    /* sub_FFF004C4, entry 2 */
extern kal_uint32 brom_ftClockBit12(void);                   /* sub_FFF00558, entry 3 */
extern kal_uint32 brom_ftClockSwitch(kal_uint32 on);         /* sub_FFF004E0, entry 4 */
extern kal_uint32 brom_ftZero(kal_uint32 arg);               /* sub_FFF00554, entry 5 */

#endif /* __BROM_FTAB_H__ */
