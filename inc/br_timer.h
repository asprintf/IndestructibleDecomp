/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_timer.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Free-running counter control prototypes.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_TIMER_H__
#define __BR_TIMER_H__

#include "br_sw_types.h"

extern void bl_timerInit(kal_int32 enable);
extern void bl_timerStart(kal_int32 mode);
extern void bl_timerStop(void);
extern void brom_nullsub_AA94(kal_int32 arg);                /* 0xFFF0AA94, empty */
extern kal_uint32 bl_ticksToUs(kal_uint32 ticks);
extern kal_uint32 bl_usToTicks(kal_uint32 us);
extern kal_uint32 bl_ticksToMs(kal_uint32 ticks);
extern void       bl_delayUs(kal_uint32 us);
extern void       bl_delayMs(kal_uint32 ms);

#endif /* __BR_TIMER_H__ */
