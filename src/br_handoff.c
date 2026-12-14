/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_handoff.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Hand-over tables for the next stage and the device context.
 *
 * Source:
 * -------
 *   ROM 0xFFF0AA20 .. 0xFFF0AA93, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "bl_time_stamp_util.h"
#include "bl_UART_SW.h"
#include "usbdl_usb.h"
#include "br_io.h"
#include "br_log.h"
#include "br_hwcfg.h"
#include "br_mpu.h"
#include "br_range.h"
#include "br_bootimg.h"
#include "br_retry.h"
#include "br_boot.h"
#include "br_shared_flash_drv.h"
#include "br_cmd.h"
#include "br_clib.h"
#include "br_secflow.h"
#include "br_bl_param.h"
#include "br_bootdev.h"

/**********************************************************
Description : Empty.
Input       : None
Output      : None
Assumptions : was nullsub_16 (0xFFF0AA20).  Called by the boot prelude.
***********************************************************/
void brom_nullsub_AA20(void)
{
}
/**********************************************************
Description : Store the active boot device context in the hand-over block
              (+0x8D4, 0x70002914).
Input       : ctx
Output      : None
Assumptions : was sub_FFF0AA24 (0xFFF0AA24).  The SPI-NAND driver passes
              its device context.
***********************************************************/
void brom_bdevSetCtx(void *ctx)
{
   g_brom_bl_param.tables[5] = (kal_uint32)ctx;
}

/* Hand-over slot of the active boot device context (0x70002914, set by
 * brom_bdevSetCtx).  The ROM keeps its address in this constant (0xFFF0BE58),
 * which the device drivers load by name.  [dump] */
void **const g_brom_bdev_slot = (void **)0x70002914;
/**********************************************************
Description : Put the addresses of three ROM tables into the hand-over
              block, and the index of the boot device's entry.
Input       : None
Output      : None
Assumptions : was sub_FFF0AA30 (0xFFF0AA30).  Block +0x8DC = 0xFFF0BBCC,
              +0x8E0 = 0xFFF0BD94, +0x8F0 = 0xFFF0BE34 (pairs, ended by
              a first word of 10).  For the pair whose first word is the
              first byte of *0x700064D4, +0x8EC gets the index of its
              second word in the list at 0xFFF0BE4C (0-terminated).
              The pairs map a boot device type to its operations table:
              8 (SPI-NAND) -> 0xFFF0B440 (src/br_sd_flash_spi_nand.c), 9 -> 0xFFF0B460
              (SD, g_msdc_ops in src/br_sd_flash_msdc.c); 0xFFF0BE4C lists the two tables.
***********************************************************/
void brom_handoffTables(void)
{
   volatile kal_uint32 *blk = (volatile kal_uint32 *)(BROM_HANDOFF_ADDR + BROM_HANDOFF_TABLES_OFS);
   const kal_uint32 *pairs = (const kal_uint32 *)0xFFF0BE34;
   const kal_uint32 *list  = (const kal_uint32 *)0xFFF0BE4C;
   const kal_uint8 *dev    = *(const kal_uint8 *volatile *)0x700064D4;
   kal_uint32 i;
   kal_uint32 j;

   blk[7]  = 0xFFF0BBCC;
   blk[8]  = 0xFFF0BD94;
   blk[12] = 0xFFF0BE34;

   for (i = 0; 10 != pairs[2 * i]; i++)
   {
      if (pairs[2 * i] == *dev)
      {
         for (j = 0; 0 != list[j]; j++)
         {
            if (pairs[2 * i + 1] == list[j])
            {
               blk[11] = j;
            }
         }
      }
   }
}
