/*****************************************************************************
 *
 * Filename:
 * ---------
 *   drv_comm_bl.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Watchdog helpers (0xA0030000).
 *
 * Source:
 * -------
 *   ROM 0xFFF089B8 .. 0xFFF08A02
 *   File name: [guess]
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __DRV_COMM_BL_H__
#define __DRV_COMM_BL_H__

#include "br_sw_types.h"

extern void       bl_watchdogEnable(kal_int32 enable);   /* sub_FFF089B8 */
extern void       bl_watchdogSwReset(void);              /* sub_FFF089D4 */
extern void       bl_watchdogKick(void);                 /* sub_FFF089DC */
extern kal_uint32 bl_watchdogWasReset(void);             /* sub_FFF089E4 */
extern void       bl_watchdogRewriteMode(void);          /* sub_FFF089F6 */

#endif /* __DRV_COMM_BL_H__ */
