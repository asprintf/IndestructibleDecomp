/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_timer.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Free-running counter control prototypes.
 *
 * Source:
 * -------
 *   ROM 0xFFF0AA94 .. 0xFFF0AACC
 *   File name: ours
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_TIMER_H__
#define __BROM_TIMER_H__

#include "brom_types.h"

extern void bl_timerInit(kal_int32 enable);                  /* sub_FFF0AACC */
extern void bl_timerStart(kal_int32 mode);                   /* sub_FFF0AA98 */
extern void bl_timerStop(void);                              /* sub_FFF0AABC */
extern void brom_nullsub_AA94(kal_int32 arg);                /* sub_FFF0AA94, ROM */
extern kal_uint32 bl_ticksToUs(kal_uint32 ticks);            /* sub_FFF0AB40 */
extern kal_uint32 bl_usToTicks(kal_uint32 us);               /* sub_FFF0AB4C */
extern kal_uint32 bl_ticksToMs(kal_uint32 ticks);            /* sub_FFF0AB88 */
extern void       bl_delayUs(kal_uint32 us);                 /* sub_FFF0ABD8 */
extern void       bl_delayMs(kal_uint32 ms);                 /* sub_FFF0AC04 */
extern kal_uint32 brom_udiv(kal_uint32 divisor, kal_uint32 dividend); /* 0xFFF0B054, ARM library */

#endif /* __BROM_TIMER_H__ */
