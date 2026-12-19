/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_spi_nand_pins.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   SPI-NAND pin set-up and the empty platform hooks around power on/off.
 *
 * Source:
 * -------
 *   ROM 0xFFF00E54 .. 0xFFF00ED3, one object of the ROM (the literal pool of
 *       br_sd_flash_spi_nand.c before it, its own pool at 0xFFF00EC0 after it)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_regs.h"
#include "br_shared_flash_drv.h"
#include "br_sd_flash_spi_nand.h"

/* Pin set-up.  [dump] addresses, names [guess] */
#define GPIO_DIR1                (0xA0010230)

#define GPIO_DOUT1               (0xA0010308)

#define GPIO_DOUT1_SET           (0xA0010318)

#define GPIO_MODE_A              (0xA0020C80)

#define GPIO_MODE_B              (0xA0020C90)

#define SNAND_MODE_A_KEEP        (0x77)

#define SNAND_MODE_A_SET         (0x11111000)

#define SNAND_MODE_B_KEEP        (0x77777770)

#define SNAND_MODE_B_SET         (0x1)

#define SNAND_DEV                (*(snand_dev_t **)g_brom_bdev_slot)

/**********************************************************
Description : Empty platform hook (called around power on/off).
Input       : None
Output      : None
Assumptions : was sub_FFF00E54 (0xFFF00E54).
***********************************************************/
void snand_hook(void)
{
}
/**********************************************************
Description : Pins for the flash: on saves the GPIO registers and selects
              mode 1 on the flash pins; off restores them.
Input       : on (1) / off
Output      : None
Assumptions : was sub_FFF00E56 (0xFFF00E56).  The off path ends with a
              read of 0xA0010318 that is not used.
***********************************************************/
void snand_pinmux(kal_uint32 on)
{
   snand_dev_t *dev = SNAND_DEV;

   if (1 == on)
   {
      dev->saved_dout = DRV_Reg16(GPIO_DOUT1);
      dev->saved_dir  = DRV_Reg16(GPIO_DIR1);
      DRV_WriteReg16(GPIO_DIR1, dev->saved_dir & ~on);
      dev->saved_mode0 = DRV_Reg32(GPIO_MODE_A);
      dev->saved_mode1 = DRV_Reg32(GPIO_MODE_B);
      DRV_WriteReg32(GPIO_MODE_A, (dev->saved_mode0 & SNAND_MODE_A_KEEP) + SNAND_MODE_A_SET);
      DRV_WriteReg32(GPIO_MODE_B, (dev->saved_mode1 & SNAND_MODE_B_KEEP) + SNAND_MODE_B_SET);
   }
   else
   {
      DRV_WriteReg32(GPIO_MODE_A, dev->saved_mode0);
      DRV_WriteReg32(GPIO_MODE_B, dev->saved_mode1);
      DRV_WriteReg16(GPIO_DIR1, dev->saved_dir);
      (void)DRV_Reg16(GPIO_DOUT1_SET);
   }
}
/**********************************************************
Description : Returns 1.  Not referenced.
Input       : None
Output      : 1
Assumptions : was sub_FFF00EBA (0xFFF00EBA).  Not in IDA's function list.
***********************************************************/
kal_uint32 snand_true(void)
{
   return 1;
}
/**********************************************************
Description : Empty platform hook (power on: 1, off: 0).
Input       : on
Output      : None
Assumptions : was sub_FFF00EBE (0xFFF00EBE).
***********************************************************/
void snand_hookOn(kal_uint32 on)
{
   (void)on;
}
