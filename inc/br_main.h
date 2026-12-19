/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_main.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Entry of the BROM C code and the protection-enabled check done first.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_MAIN_H__
#define __BR_MAIN_H__

#include "br_sw_types.h"

extern kal_bool brom_mpuCheck(void);
extern void     brom_haltIfMpuEnabled(void);
extern void     brom_main(void);

/* External ROM symbols*/
/* brom_selectTransport: see br_io.h */

#endif /* __BR_MAIN_H__ */
