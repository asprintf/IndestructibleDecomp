/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_hwcfg_a0700_wrap.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   0/1 wrappers for the PMU CHR_CON0 helpers (br_hwcfg_a0700.c).
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_hwcfg.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Wrapper of brom_pmuChrDet, normalised to 0/1.
Input       : None
Output      : 0 or 1
***********************************************************/
kal_uint32 brom_pmuIsChrDet(void)
{
   return (0 != brom_pmuChrDet()) ? 1 : 0;
}
/**********************************************************
Description : 1 when brom_one() returns 0, i.e. always 0.
Input       : None
Output      : 0
Assumptions : Probably a stubbed-out
              check; usbdl_detect gives up when it returns non-zero.
***********************************************************/
kal_uint32 brom_pmuNotOne(void)
{
   return (0 == brom_one()) ? 1 : 0;
}
