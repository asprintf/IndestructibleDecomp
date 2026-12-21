/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_secctl.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Bits 8, 9 and 16 of the security control word BROM_SECCTL.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_regs.h"
#include "br_seccfg.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Read bit 16 of BROM_SECCTL (JTAG disabled status).
Input       : None
Output      : 1 when JTAG is disabled, else 0
***********************************************************/
kal_uint32 brom_secJtagDis(void)
{
   return (DRV_Reg32(BROM_SECCTL) & 0x10000) ? 1 : 0;
}
/**********************************************************
Description : Read bit 8 of BROM_SECCTL (JTAG SW control enable).
Input       : None
Output      : the bit
***********************************************************/
kal_uint32 brom_secJtagSwConGet(void)
{
   return (DRV_Reg32(BROM_SECCTL) & 0x100) ? 1 : 0;
}
/**********************************************************
Description : Set bit 8 of BROM_SECCTL (JTAG SW control enable: on != 0)
              or clear it.
Input       : on
Output      : None
***********************************************************/
void brom_secJtagSwCon(kal_uint32 on)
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
***********************************************************/
void brom_secCtlBit9(void)
{
   DRV_SetBits32(BROM_SECCTL, 0x200);
}
