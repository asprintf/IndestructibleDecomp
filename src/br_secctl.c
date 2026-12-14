/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_secctl.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Bits 8, 9 and 16 of the security control word BROM_SECCTL.
 *
 * Source:
 * -------
 *   ROM 0xFFF0657C .. 0xFFF065DF, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_regs.h"
#include "br_seccfg.h"

/**********************************************************
Description : Read bit 16 of BROM_SECCTL.
Input       : None
Output      : the bit
Assumptions : was sub_FFF0657C (0xFFF0657C).  ARM code in the ROM.
***********************************************************/
kal_uint32 brom_secCtlBit16(void)
{
   return (DRV_Reg32(BROM_SECCTL) & 0x10000) ? 1 : 0;
}
/**********************************************************
Description : Read bit 8 of BROM_SECCTL.
Input       : None
Output      : the bit
Assumptions : was sub_FFF06590 (0xFFF06590).  ARM code in the ROM; not called.
***********************************************************/
kal_uint32 brom_secCtlBit8Get(void)
{
   return (DRV_Reg32(BROM_SECCTL) & 0x100) ? 1 : 0;
}
/**********************************************************
Description : Set bit 8 of BROM_SECCTL (on != 0) or clear it.
Input       : on
Output      : None
Assumptions : was sub_FFF065A4 (0xFFF065A4).  ARM code in the ROM.  Bit 8
              precedes the reboot wait; meaning [unknown].
***********************************************************/
void brom_secCtlBit8(kal_uint32 on)
{
   kal_uint32 v = DRV_Reg32(BROM_SECCTL);

   if (0 != on)
   {
      v |= 0x100;
   }
   else
   {
      v &= ~0x100;
   }
   DRV_WriteReg32(BROM_SECCTL, v);
}
/**********************************************************
Description : Set bit 9 of BROM_SECCTL.
Input       : None
Output      : None
Assumptions : was sub_FFF065C8 (0xFFF065C8).  ARM code in the ROM.  Meaning
              [unknown].
***********************************************************/
void brom_secCtlBit9(void)
{
   DRV_SetBits32(BROM_SECCTL, 0x200);
}
