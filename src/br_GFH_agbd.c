/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_agbd.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   GFH: AGBD image check.
 *
 * Source:
 * -------
 *   ROM 0xFFF09C48 .. 0xFFF09C83, one object of the ROM (its literal pool, ARM/Thumb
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
Description : Check the "AGBD" "_KTM" signature of a section.
Input       : img, sec
Output      : 0, 0x8005, 0x810B (no section), 0x810C (bad signature)
Assumptions : was sub_FFF09C48 (0xFFF09C48).
***********************************************************/
kal_uint32 brom_imgCheckAgbd(const kal_uint8 *img, const kal_uint8 *sec)
{
   kal_uint32 r = 0;

   if (0 == img)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == sec)
   {
      return BROM_IMG_ERR_AGBD_NULL;
   }

   if ((0x44424741 != BROM_IMG_U32(sec, 8)) || (0x4D544B5F != BROM_IMG_U32(sec, 12)))
   {
      return BROM_IMG_ERR_AGBD_SIG;
   }

   return r;
}
