/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_hwcfg_a0700_wrap.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   0/1 wrappers of the 0xA0700A00 helpers (br_hwcfg_a0700.c).
 *
 * Source:
 * -------
 *   ROM 0xFFF064D4 .. 0xFFF064F7, one object of the ROM (no literal pool: the
 *       calls into the next object mark its end, push {r7, lr} the call to another file)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_hwcfg.h"

/**********************************************************
Description : Wrapper of brom_a0700Bit5, normalised to 0/1.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF064D4 (0xFFF064D4).
***********************************************************/
kal_uint32 brom_a0700Bit5Set(void)
{
   return (0 != brom_a0700Bit5()) ? 1 : 0;
}
/**********************************************************
Description : 1 when brom_one() returns 0, i.e. always 0.
Input       : None
Output      : 0
Assumptions : was sub_FFF064E6 (0xFFF064E6).  Probably a stubbed-out
              check; usbdl_detect gives up when it returns non-zero.
***********************************************************/
kal_uint32 brom_a0700NotOne(void)
{
   return (0 == brom_one()) ? 1 : 0;
}
