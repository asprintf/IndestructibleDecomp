/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sd_flash_spi_nand_pins.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   SPI-NAND pin set-up and the empty platform hooks around power on/off.
 *
 *============================================================================
 ****************************************************************************/
/*-----------------------------------------------------
 * Included Header Files
 *-----------------------------------------------------*/
#include "br_sw_types.h"
#include "br_regs.h"
#include "br_shared_flash_drv.h"
#include "br_sd_flash_spi_nand.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

/*-----------------------------------------------------
 * Global definitions
 *-----------------------------------------------------*/

/* pad macro switch registers (CONFIG_base) */
#define RW_CONFIG_HW_MISC2       (0xA0010230)    /* bit 0: 1 = SNOR (SFI), 0 = SPI-NAND */

/* clock gating registers (CONFIG_base) */
#define RW_CONFIG_PDN_COND2      (0xA0010308)
#define RW_CONFIG_PDN_SETD2      (0xA0010318)

/* GPIO pin-mux registers (GPIO_base) */
#define SPI_NAND_GPIO_MODE8      (0xA0020C80)
#define SPI_NAND_GPIO_MODE9      (0xA0020C90)

#define SPI_NAND_GPIO_MODE8_KEEP (0x00000077)    /* keep lower two pin-mux nibbles */
#define SPI_NAND_GPIO_MODE8_SET  (0x11111000)    /* GPIO67..71: SFSWP, SFSCS0, SFSCK, SFSIN, SFSOUT = mode 1 */
#define SPI_NAND_GPIO_MODE9_KEEP (0x77777770)    /* keep upper seven pin-mux nibbles */
#define SPI_NAND_GPIO_MODE9_SET  (0x00000001)    /* GPIO72: SFSHOLD = mode 1 */

#define SNAND_DEV                (*(snand_dev_t **)g_brom_bdev_slot)

/*****************************************************************************
 * Code
 *****************************************************************************/

/*-----------------------------------------------------
 * API bodies
 *-----------------------------------------------------*/

/**
 * @brief Empty platform hook called around power on/off.
 */
void snand_hook(void)
{
}

/**
 * @brief Switch pad macro and GPIO pin-mux for SPI-NAND: on (1) saves
 *        RW_CONFIG_PDN_COND2, RW_CONFIG_HW_MISC2 and GPIO_MODE8/9 and
 *        selects mode 1 on GPIO67..72; off restores them.
 * @note  Off path ends with an unused read of RW_CONFIG_PDN_SETD2.
 */
void snand_pinmux(kal_uint32 on)
{
   snand_dev_t *dev = SNAND_DEV;

   if (1 == on)
   {
      dev->saved_dout = DRV_Reg16(RW_CONFIG_PDN_COND2);
      dev->saved_dir  = DRV_Reg16(RW_CONFIG_HW_MISC2);
      DRV_WriteReg16(RW_CONFIG_HW_MISC2, dev->saved_dir & ~on);
      dev->saved_mode0 = DRV_Reg32(SPI_NAND_GPIO_MODE8);
      dev->saved_mode1 = DRV_Reg32(SPI_NAND_GPIO_MODE9);
      DRV_WriteReg32(SPI_NAND_GPIO_MODE8, (dev->saved_mode0 & SPI_NAND_GPIO_MODE8_KEEP) + SPI_NAND_GPIO_MODE8_SET);
      DRV_WriteReg32(SPI_NAND_GPIO_MODE9, (dev->saved_mode1 & SPI_NAND_GPIO_MODE9_KEEP) + SPI_NAND_GPIO_MODE9_SET);
   }
   else
   {
      DRV_WriteReg32(SPI_NAND_GPIO_MODE8, dev->saved_mode0);
      DRV_WriteReg32(SPI_NAND_GPIO_MODE9, dev->saved_mode1);
      DRV_WriteReg16(RW_CONFIG_HW_MISC2, dev->saved_dir);
      (void)DRV_Reg16(RW_CONFIG_PDN_SETD2);
   }
}

/**********************************************************
Description : Stub returning 1.
Input       : None
Output      : 1
***********************************************************/
kal_uint32 snand_true(void)
{
   return 1;
}
/**********************************************************
Description : Empty platform hook (power on: 1, off: 0).
Input       : on
Output      : None
***********************************************************/
void snand_hookOn(kal_uint32 on)
{
   (void)on;
}
