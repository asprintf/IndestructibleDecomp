/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sec_mode.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Secure-boot mode queries (SLA, DAA) and SBC off.
 *
 * Source:
 * -------
 *   ROM 0xFFF04EEC .. 0xFFF04F3F, one object of the ROM (its literal pool, ARM/Thumb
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
Description : SLA (authentication of the host) required?
Input       : None
Output      : brom_scSla(), or 0
Assumptions : was sub_FFF04EEC (0xFFF04EEC).  Off when flag 0x1 of the
              parameter block or flag 0x1 of the authentication record
              is set.  [guess] meaning.
***********************************************************/
kal_uint32 brom_secSla(void)
{
   kal_uint32 r = brom_scSla();
   kal_uint8 *p = g_brom_sec_param;

   if ((0 != p) && (0 != (BROM_SEC_PARAM_FLAGS(p) & 1)))
   {
      r = 0;
   }

   p = g_brom_sec_auth;

   if ((0 != p) && (0 != (BROM_SEC_AUTH_FLAGS(p) & 1)))
   {
      r = 0;
   }

   return r;
}
/**********************************************************
Description : DAA (download agent authentication) required?
Input       : None
Output      : brom_scDaa(), or 0
Assumptions : was sub_FFF04F12 (0xFFF04F12).  Off with flag 0x2 of the
              parameter block.  [guess] meaning.
***********************************************************/
kal_uint32 brom_secDaa(void)
{
   kal_uint32 r = brom_scDaa();
   kal_uint8 *p = g_brom_sec_param;

   if ((0 != p) && (0 != (BROM_SEC_PARAM_FLAGS(p) & 2)))
   {
      r = 0;
   }

   return r;
}
/**********************************************************
Description : Does the parameter block switch secure boot off (flag 0x8)?
Input       : None
Output      : 1 or 0
Assumptions : was sub_FFF04F2A (0xFFF04F2A).  The same test as in
              brom_secSbc.
***********************************************************/
kal_uint32 brom_secSbcOff(void)
{
   kal_uint8 *p = g_brom_sec_param;

   if ((0 != p) && (0 != (BROM_SEC_PARAM_FLAGS(p) & 8)))
   {
      return 1;
   }

   return 0;
}
