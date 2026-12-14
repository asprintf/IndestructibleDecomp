/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_flashmap.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Flash window at address 0 on/off (0xA0510000 bit 1).
 *
 * Source:
 * -------
 *   ROM 0xFFF0812C .. 0xFFF08147, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_mpu.h"
#include "br_boot.h"
#include "br_main.h"
#include "sfnor.h"

/* Bit 1: serial flash readable at address 0.  [dump] address, meaning [guess] */
#define BROM_FLASH_MAP           (0xA0510000)

#define BROM_FLASH_MAP_ON        (0x2)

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
