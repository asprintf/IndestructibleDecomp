/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sec_key3.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Split of a key into three DES parts.
 *
 * Source:
 * -------
 *   ROM 0xFFF080E0 .. 0xFFF0812B, one object of the ROM (its literal pool, ARM/Thumb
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
Description : Split a key of 7, 14 or 21 bytes into three 7-byte parts
              (a short key is repeated).
Input       : key, len, out -- receives three pointers
Output      : None
Assumptions : was sub_FFF080E0 (0xFFF080E0).  Any other length is
              treated like 7.  [guess: triple-DES style key parts]
***********************************************************/
void brom_keyParts(const kal_uint8 *key, kal_uint32 len, const kal_uint8 **out)
{
   const kal_uint8 *k2;
   const kal_uint8 *k3;

   switch (len)
   {
      case 14:
         k2 = key + 7;
         k3 = key;
         break;

      case 21:
         k2 = key + 7;
         k3 = key + 14;
         break;

      case 7:
      default:
         k2 = k3 = key;
         break;
   }

   out[0] = key;
   out[1] = k2;
   out[2] = k3;
}
/**********************************************************
Description : Copy the three key parts to dst (7 bytes each).
Input       : key, len, dst
Output      : None
Assumptions : was sub_FFF08104 (0xFFF08104).
***********************************************************/
void brom_keyCopy3(const kal_uint8 *key, kal_uint32 len, kal_uint8 *dst)
{
   const kal_uint8 *part[3];
   kal_uint32 i;

   brom_keyParts(key, len, part);

   for (i = 0; i < 3; i++)
   {
      __rt_memcpy(dst + 7 * i, part[i], 7);
   }
}
