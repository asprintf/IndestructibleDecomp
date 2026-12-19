/*****************************************************************************
 *
 * Filename:
 * ---------
 *   sfnor_pins.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Serial NOR boot device: flash window on/off and pin save/restore.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"
#include "br_GFH.h"
#include "br_imgrange.h"
#include "br_shared_flash_drv.h"
#include "sfnor.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

/* Pin set-up. addresses, names */
#define GPIO_DIR1                (0xA0010230)

#define GPIO_DOUT1               (0xA0010308)

#define GPIO_DOUT1_SET           (0xA0010318)

#define GPIO_DOUT1_CLR           (0xA0010328)

#define GPIO_MODE_A              (0xA0020C80)

#define GPIO_MODE_B              (0xA0020C90)

#define SFNOR_PIN_CS             (0x800)      /* bit 11 */

#define SFNOR_MODE_A_KEEP        (0x77)

#define SFNOR_MODE_A_SET         (0x11111000)

#define SFNOR_MODE_B_KEEP        (0x77777770)

#define SFNOR_MODE_B_SET         (0x1)

/* Plain (non-volatile) GPIO reads: the ROM's code schedules and hoists these loads,
   which ADS does only for non-volatile accesses. */
#define GPIO_Read16(addr)        (*(kal_uint16 *)(addr))
#define GPIO_Read32(addr)        (*(kal_uint32 *)(addr))

/*****************************************************************************
 * Global variables
 *****************************************************************************/

sfnor_pins_t     g_sfnor_pins;
sfnor_pin_mode_t g_sfnor_pin_mode;

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Open the flash window.
Input       : None
Output      : None
***********************************************************/
void sfnor_mapOn(void)
{
   brom_flashMapOn();
}
/**********************************************************
Description : Close the flash window.
Input       : None
Output      : None
***********************************************************/
void sfnor_mapOff(void)
{
   brom_flashMapOff();
}
/**********************************************************
Description : Save the pin registers and select the flash pins (mode 1),
              set the direction bit 0 and bit 11 of 0xA0010328.
Input       : None
Output      : None
Assumptions : Both branches of the bit 11
              test write the same register.
***********************************************************/
void sfnor_pinSave(void)
{
   g_sfnor_pins.dout = GPIO_Read16(GPIO_DOUT1);
   if (0 != (g_sfnor_pins.dout & SFNOR_PIN_CS))
   {
      DRV_WriteReg16(GPIO_DOUT1_CLR, GPIO_Read16(GPIO_DOUT1_CLR) | SFNOR_PIN_CS);
   }
   else
   {
      DRV_WriteReg16(GPIO_DOUT1_CLR, GPIO_Read16(GPIO_DOUT1_CLR) | SFNOR_PIN_CS);
   }
   g_sfnor_pins.dir = GPIO_Read16(GPIO_DIR1);
   DRV_WriteReg16(GPIO_DIR1, g_sfnor_pins.dir | 1);
   g_sfnor_pin_mode.mode0 = GPIO_Read32(GPIO_MODE_A);
   g_sfnor_pin_mode.mode1 = GPIO_Read32(GPIO_MODE_B);
   DRV_WriteReg32(GPIO_MODE_A, (g_sfnor_pin_mode.mode0 & SFNOR_MODE_A_KEEP) + SFNOR_MODE_A_SET);
   DRV_WriteReg32(GPIO_MODE_B, (g_sfnor_pin_mode.mode1 & SFNOR_MODE_B_KEEP) + SFNOR_MODE_B_SET);
}
/**********************************************************
Description : Restore the pin registers; bit 11 goes back through the set
              or clear register.
Input       : None
Output      : None
***********************************************************/
void sfnor_pinRestore(void)
{
   DRV_WriteReg32(GPIO_MODE_A, g_sfnor_pin_mode.mode0);
   DRV_WriteReg32(GPIO_MODE_B, g_sfnor_pin_mode.mode1);
   DRV_WriteReg16(GPIO_DIR1, g_sfnor_pins.dir);
   if (0 != (g_sfnor_pins.dout & SFNOR_PIN_CS))
   {
      DRV_WriteReg16(GPIO_DOUT1_SET, GPIO_Read16(GPIO_DOUT1_SET) | SFNOR_PIN_CS);
   }
   else
   {
      DRV_WriteReg16(GPIO_DOUT1_CLR, GPIO_Read16(GPIO_DOUT1_CLR) | SFNOR_PIN_CS);
   }
}
