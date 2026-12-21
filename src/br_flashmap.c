/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_flashmap.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Flash window at address 0 on/off (BROM_FLASH_MAP bit 1).
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_mpu.h"
#include "br_boot.h"
#include "br_main.h"
#include "sfnor.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

/* Flash remapping control (bit 1 maps serial flash at address 0). */
#define BROM_FLASH_MAP           (0xA0510000)

#define BROM_FLASH_MAP_ON        (0x2)

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Open the serial flash window at address 0.
Input       : None
Output      : None
***********************************************************/
void brom_flashMapOn(void)
{
   DRV_WriteReg32(BROM_FLASH_MAP, DRV_Reg32(BROM_FLASH_MAP) | BROM_FLASH_MAP_ON);
}
/**********************************************************
Description : Close the serial flash window.
Input       : None
Output      : None
***********************************************************/
void brom_flashMapOff(void)
{
   DRV_WriteReg32(BROM_FLASH_MAP, DRV_Reg32(BROM_FLASH_MAP) & ~BROM_FLASH_MAP_ON);
}
