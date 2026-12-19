/*****************************************************************************
 *
 * Filename:
 * ---------
 *   drv_comm_bl.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Watchdog helpers (BROM_WDT_BASE).
 *
 *============================================================================
 ****************************************************************************/
#ifndef __DRV_COMM_BL_H__
#define __DRV_COMM_BL_H__

#include "br_sw_types.h"

extern void       bl_watchdogEnable(kal_int32 enable);
extern void       bl_watchdogSwReset(void);
extern void       bl_watchdogKick(void);
extern kal_uint32 bl_watchdogWasReset(void);
extern void       bl_watchdogRewriteMode(void);

#endif /* __DRV_COMM_BL_H__ */
