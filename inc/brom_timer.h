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

#endif /* __BROM_TIMER_H__ */
