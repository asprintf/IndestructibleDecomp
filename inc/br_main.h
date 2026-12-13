/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_main.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Entry of the BROM C code and the protection-enabled check done first.
 *
 * Source:
 * -------
 *   ROM 0xFFF00140, 0xFFF00266, 0xFFF08148
 *   File name: [guess]
 *   Behaviour: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_MAIN_H__
#define __BR_MAIN_H__

#include "br_sw_types.h"

extern kal_bool brom_mpuCheck(void);        /* sub_FFF00266 */
extern void     brom_haltIfMpuEnabled(void);      /* sub_FFF00140 */
extern void     brom_main(void);             /* sub_FFF08148 */

/* Not reconstructed yet: provided by the ROM itself (tests/run.sh). */
extern kal_int32 brom_selectTransport(kal_int32 mode);   /* sub_FFF08A16 */

#endif /* __BR_MAIN_H__ */
