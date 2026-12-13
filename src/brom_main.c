/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_main.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Start of the BROM C code: halt if the memory protection is already on,
 *   time-stamp hand-over, log transport, then the boot logic.  Also the
 *   switch of the serial flash window at address 0 (src/sfnor.c).
 *
 * Source:
 * -------
 *   ROM 0xFFF00140, 0xFFF00266, 0xFFF0812C .. 0xFFF08147, 0xFFF08148
 *   File name: ours (no original name known)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_regs.h"
#include "bl_time_stamp_util.h"
#include "brom_mpu.h"
#include "brom_boot.h"
#include "brom_main.h"
#include "sfnor.h"

/* Bit 1: serial flash readable at address 0.  [dump] address, meaning [guess] */
#define BROM_FLASH_MAP           (0xA0510000)
#define BROM_FLASH_MAP_ON        (0x2)

/**********************************************************
Description : Wrapper of brom_mpuIsEnabled.
Input       : None
Output      : same as brom_mpuIsEnabled
Assumptions : was sub_FFF00266 (0xFFF00266).
***********************************************************/
kal_bool brom_mpuCheck(void)
{
   return brom_mpuIsEnabled();
}

/**********************************************************
Description : Stop here forever when the protection is already enabled.
Input       : None
Output      : None (does not return when gated)
Assumptions : was sub_FFF00140 (0xFFF00140).
***********************************************************/
void brom_haltIfMpuEnabled(void)
{
   if (KAL_FALSE != brom_mpuCheck())
   {
      while (1)
      {
         /* hang */
      }
   }
}

/**********************************************************
Description : Open the serial flash window at address 0.
Input       : None
Output      : None
Assumptions : was sub_FFF0812C (0xFFF0812C).
***********************************************************/
void brom_flashMapOn(void)
{
   DRV_WriteReg32(BROM_FLASH_MAP, DRV_Reg32(BROM_FLASH_MAP) | BROM_FLASH_MAP_ON);
}

/**********************************************************
Description : Close the serial flash window.
Input       : None
Output      : None
Assumptions : was sub_FFF08138 (0xFFF08138).
***********************************************************/
void brom_flashMapOff(void)
{
   DRV_WriteReg32(BROM_FLASH_MAP, DRV_Reg32(BROM_FLASH_MAP) & ~BROM_FLASH_MAP_ON);
}

/**********************************************************
Description : C entry point called from the reset code.
Input       : None
Output      : None; in practice never returns
Assumptions : was sub_FFF08148 (0xFFF08148).  Sequence: gate, time-stamp
              hand-over, select the UART as transport (mode 0), run the
              boot logic.
***********************************************************/
void brom_main(void)
{
   brom_haltIfMpuEnabled();
   bl_timeStampInit();
   brom_selectTransport(0);
   brom_bootMain();
}
