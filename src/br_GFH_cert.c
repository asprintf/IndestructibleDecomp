/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_cert.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   GFH: certificate image check.
 *
 * Source:
 * -------
 *   ROM 0xFFF09C0C .. 0xFFF09C47, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_boot.h"
#include "br_bootimg.h"
#include "br_range.h"
#include "br_GFH.h"

/**********************************************************
Description : Check the "SCTL" "CERT" signature of a section.
Input       : img, cert
Output      : 0, 0x8005, 0x8104 (no section), 0x8105 (bad signature)
Assumptions : was sub_FFF09C0C (0xFFF09C0C).
***********************************************************/
kal_uint32 brom_imgCheckCert(const kal_uint8 *img, const kal_uint8 *cert)
{
   kal_uint32 r = 0;

   if (0 == img)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == cert)
   {
      return BROM_IMG_ERR_CERT_NULL;
   }

   if ((0x4C544353 != BROM_IMG_U32(cert, 8)) || (0x54524543 != BROM_IMG_U32(cert, 12)))
   {
      return BROM_IMG_ERR_CERT_SIG;
   }

   return r;
}
