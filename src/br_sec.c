/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sec.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Security-side glue: the SBC/SLA/DAA checks used by GET_TARGET_CONFIG
 *   and the download commands, helpers for the block at 0xA0710000, and
 *   thin wrappers around the crypto code that is still in ROM.
 *
 * Source:
 * -------
 *   ROM 0xFFF04EBC .. 0xFFF04EEB, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_boot.h"
#include "br_log.h"
#include "usbdl_usb_drv.h"
#include "br_sec.h"
#include "br_secsvc.h"
#include "br_seccfg.h"
#include "br_des.h"
#include "br_secflow.h"
#include "br_cmd.h"
#include "bl_time_stamp_util.h"

/**********************************************************
Description : Set up the crypto engine before the ME ID is derived: the
              seed registers for boot configurations 1 and 3, then
              control bit 6.
Input       : None
Output      : None
Assumptions : was sub_FFF04EBC (0xFFF04EBC).  Meaning of the bits [guess].
***********************************************************/
void brom_secEngineSetup(void)
{
   kal_uint8 cfg = g_brom_bootcfg;

   if ((1 == cfg) || (3 == cfg))
   {
      brom_secSetSeed();
   }

   brom_secCtlBit6();
}
/**********************************************************
Description : Secure boot (SBC) enabled?
Input       : None
Output      : brom_scSbc(), or 0 when the parameter block clears it
Assumptions : was sub_FFF04ED4 (0xFFF04ED4).  Flag 0x8 of the parameter
              block switches it off.  Meaning from the public protocol
              [guess].
***********************************************************/
kal_uint32 brom_secSbc(void)
{
   kal_uint32 r = brom_scSbc();
   kal_uint8 *p = g_brom_sec_param;

   if ((0 != p) && (0 != (BROM_SEC_PARAM_FLAGS(p) & 8)))
   {
      r = 0;
   }

   return r;
}
