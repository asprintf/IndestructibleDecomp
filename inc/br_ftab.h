/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_ftab.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Function table at 0x70004060: wrappers and entries.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_FTAB_H__
#define __BR_FTAB_H__

#include "br_sw_types.h"

/* Wrappers */
extern kal_uint32 brom_uartClock(void);
extern kal_uint32 brom_uartReinit(kal_uint32 arg);
extern kal_uint32 brom_ftabCall3(void);
extern void       brom_ftabCall5(kal_uint32 arg);

/* Entries */
extern void       brom_ftNull(void);                         /* nullsub_21 (0xFFF0A60E), entry 0 */
extern kal_uint32 brom_ftUartClock(void);
extern kal_uint32 brom_ftClockBit12(void);
extern kal_uint32 brom_ftClockSwitch(kal_uint32 on);
extern kal_uint32 brom_ftZero(kal_uint32 arg);

#endif /* __BR_FTAB_H__ */
