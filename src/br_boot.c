/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_boot.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Boot logic: prelude (boot configuration, SRAM set-up, protection on),
 *   image load, the choice between the command loop (UART or USB host
 *   present) and jumping to the bootloader, and the failure path.
 *
 * Source:
 * -------
 *   ROM 0xFFF08208, 0xFFF082C0, 0xFFF0835C, 0xFFF08376, 0xFFF0839C,
 *       0xFFF083B8, 0xFFF083C8, 0xFFF083D0, 0xFFF084A8, 0xFFF08526,
 *       0xFFF08528, 0xFFF085A0, 0xFFF0863E, 0xFFF08734, 0xFFF0AA20, 0xFFF0AA24, 0xFFF0AA30
 *   File name: [guess] (no original name known)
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
Description : SRAM set-up before the boot: clear the "RESV" area unless
              it is already marked, clear the scratch words and install
              the fixed memory range table.
Input       : None
Output      : None
Assumptions : was sub_FFF08208 (0xFFF08208).
***********************************************************/
void brom_sramInit(void)
{
   volatile kal_uint32 *resv = (volatile kal_uint32 *)BROM_RESV_ADDR;

   if (BROM_RESV_SIG != *resv)
   {
      __rt_memclr_w((void *)BROM_RESV_ADDR, BROM_RESV_SIZE);
      *resv = BROM_RESV_SIG;
   }

   __rt_memclr_w((void *)BROM_SCRATCH_ADDR, BROM_SCRATCH_SIZE);
   brom_rangeGetRomTable((const brom_range_group_t **)0x700044FC, (kal_uint32 *)0x70004500);
}

/**********************************************************
Description : Jump through entry 1 of the function table (brom_jump by
              default; the table is in SRAM and can be replaced).
Input       : entry, arg
Output      : None
Assumptions : was sub_FFF082C0 (0xFFF082C0).
***********************************************************/
void brom_jumpViaTable(kal_uint32 entry, kal_uint32 arg)
{
   g_brom_func_table->jump(entry, arg);
}

/**********************************************************
Description : Log the time since start in ms: "T0: hhhh llll".
Input       : None
Output      : None
Assumptions : was sub_FFF0835C (0xFFF0835C).
***********************************************************/
void brom_logTime(void)
{
   kal_uint32 ms = bl_ticksToMs(bl_getTick());

   brom_logTagged(ms >> 16, ms & 0xFFFF, 0, 'T');
}

/**********************************************************
Description : Log fields of the type 7 image record: "G0: ffff 00bb [00dd]".
Input       : None
Output      : None
Assumptions : was sub_FFF08376 (0xFFF08376).  Nothing without the record.
***********************************************************/
void brom_logImageInfo(void)
{
   void *rec = brom_bootImgRecord(7);

   if (0 != rec)
   {
      brom_logTagged3(BROM_REC_U32(rec, BROM_REC_FLAGS) & 0xFFFF, BROM_REC_U8(rec, 0x52), 0,
                      BROM_REC_U8(rec, 0x51), 'G');
   }
}

/**********************************************************
Description : Log the boot configuration and a USB value:
              "U0: 0000 00cc [vvvv]".
Input       : None
Output      : None
Assumptions : was sub_FFF0839C (0xFFF0839C).
***********************************************************/
void brom_logUsbInfo(void)
{
   kal_uint32 v = usbdl_comModePin();

   brom_logTagged3(0, g_brom_bootcfg, 0, v, 'U');
}

/**********************************************************
Description : The three summary records U, G, T.
Input       : None
Output      : None
Assumptions : was sub_FFF083B8 (0xFFF083B8).
***********************************************************/
void brom_logSummary(void)
{
   brom_logUsbInfo();
   brom_logImageInfo();
   brom_logTime();
}

/**********************************************************
Description : Switch the memory protection off.
Input       : None
Output      : None
Assumptions : was sub_FFF083C8 (0xFFF083C8).
***********************************************************/
void brom_protectionOff(void)
{
   brom_mpuStop();
}

/**********************************************************
Description : Boot failed: log, wait for the retry delay (serving USB
              meanwhile) and reset through the watchdog, or halt.
Input       : print -- nonzero: print "Boot failed, reset ..." (retry
              active) or "System halt!" and flush the log
Output      : does not return
Assumptions : was sub_FFF083D0 (0xFFF083D0).
***********************************************************/
void brom_bootFail(kal_int32 print)
{
   brom_protectionOff();
   brom_logSummary();

   if (0 != print)
   {
      if (KAL_FALSE != brom_retryActive())
      {
         brom_logPuts("Boot failed, reset ...\n\r\n\r");
      }
      else
      {
         brom_logPuts("System halt!\n\r\n\r");
      }
      brom_logFlush();
   }

   bl_timeStampMark(0, 0);
   bl_timeStampConvert();

   while (KAL_FALSE != brom_retryDelayRunning())
   {
      if (1 == brom_getTransport())
      {
         usbdl_poll();
      }
   }

   brom_retryReset();
}

/**********************************************************
Description : Check the loaded image and get its entry; fail the boot when
              it is not usable.  Print "Jump to BL" unless the image asks
              for a quiet hand-over.
Input       : entry_ptr -- receives the entry address
Output      : None
Assumptions : was sub_FFF084A8 (0xFFF084A8).  Quiet means: no "UART" "1_EN"
              signature, status 0 and bit 0 of the type 7 record flags.
***********************************************************/
void brom_bootCheck(kal_uint32 *entry_ptr)
{
   kal_bool announce = KAL_TRUE;
   void    *rec;

   brom_logError(g_brom_log.status & 0xFFFF, g_brom_log.status_detail & 0xFFFF);

   if ((brom_bootImgStatus2() >= 0xFF) || (brom_bootImgEntry(entry_ptr) >= 0xFF))
   {
      brom_retryInit();
      brom_bootFail(1);
      return;
   }

   brom_retryClear();
   rec = brom_bootImgRecord(7);
   brom_logSummary();

   if ((BROM_SIG_UART != g_brom_uart1_sig[0]) || (BROM_SIG_1_EN != g_brom_uart1_sig[1]))
   {
      if ((0 == g_brom_log.status) && (0 != rec) && (0 != (BROM_REC_U32(rec, BROM_REC_FLAGS) & 1)))
      {
         announce = KAL_FALSE;
      }
   }

   if (KAL_FALSE != announce)
   {
      brom_logPuts("Jump to BL\n\r\n\r");
      brom_logFlush();
   }
}

/**********************************************************
Description : Empty hook at the start of the prelude.
Input       : None
Output      : None
Assumptions : was sub_FFF08526 (0xFFF08526).
***********************************************************/
void brom_nullsub_8526(void)
{
}

/**********************************************************
Description : Prelude of the boot: read the boot configuration (halt when
              it is 7, or invalid without bit 10 of 0xA01C0130), set up
              SRAM and switch the memory protection on.
Input       : None
Output      : None
Assumptions : was sub_FFF08528 (0xFFF08528).
***********************************************************/
void brom_bootPrelude(void)
{
   kal_uint32 raw;
   kal_uint32 v;

   brom_nullsub_8526();
   brom_logPuts("\n\r");
   brom_clearStatus(0);

   v = brom_getBootCfgChecked(&raw);
   g_brom_bootcfg = (kal_uint8)v;

   if ((BROM_BOOTCFG_INVALID == v) || (BROM_BOOTCFG_7 == v))
   {
      brom_logError(BROM_ERR_BOOTCFG, raw & 0xFFFF);

      if (BROM_BOOTCFG_7 == g_brom_bootcfg)
      {
         brom_bootFail(1);
      }

      if ((0 == brom_hwCfg130Bit10()) && (BROM_BOOTCFG_INVALID == g_brom_bootcfg))
      {
         brom_bootFail(1);
      }
   }

   v = brom_a0710WaitLong();
   if (v >= 0xFF)
   {
      brom_logError(v & 0xFFFF, 0);
   }

   brom_nullsub_AA20();
   brom_secBootInit();
   brom_sramInit();
   brom_bdevInit();
   brom_mpuStart();
}

/**********************************************************
Description : Boot logic.  Loads the image, then enters the command loop
              when a host is found on the UART (bl_uartWaitHost) or sends the
              USB start command; otherwise checks the image and jumps to it.
Input       : None
Output      : does not return
Assumptions : was sub_FFF085A0 (0xFFF085A0).  brom_bootModeFromImage != 0 skips both
              host checks; bits 0/1 of g_brom_boot_mode skip one each.
***********************************************************/
void brom_bootMain(void)
{
   kal_uint32 entry;
   kal_uint32 usb;
   kal_bool   host = KAL_FALSE;

   brom_bootPrelude();

   bl_timeStampMark(9, 0);
   g_brom_log.status = brom_bootLoadImage();
   bl_timeStampMark(9, 1);

   if (0 == brom_bootModeFromImage())
   {
      if ((0 == (g_brom_boot_mode & 1)) && (0 != bl_uartWaitHost()))
      {
         host = KAL_TRUE;
      }
      else if (0 == (g_brom_boot_mode & 2))
      {
         usb = usbdl_detect();

         if (1 == usb)
         {
            if (0 != usbdl_waitStartCmd())
            {
               g_brom_handoff_flags |= BROM_HANDOFF_F_USBDL;
               host = KAL_TRUE;
            }
            else
            {
               g_brom_handoff_flags |= BROM_HANDOFF_F_NO_START;
               brom_logError(BROM_ERR_START_CMD, usb);
            }
         }
         else if (2 == usb)
         {
            g_brom_handoff_flags |= BROM_HANDOFF_F_NO_START;
            brom_logError(BROM_ERR_START_CMD, usb);
         }
      }
   }

   if (KAL_FALSE != host)
   {
      brom_commandLoop();
      while (1)
      {
         /* not reached */
      }
   }

   brom_bootCheck(&entry);
   brom_jumpViaTable(entry, 1);

   while (1)
   {
      /* not reached */
   }
}

/**********************************************************
Description : Fill the hand-over block for the next stage.
Input       : addr_ptr, size_ptr -- receive address and size of the block
Output      : None
Assumptions : was sub_FFF0863E (0xFFF0863E).  Source words at 0x70004218..
              0x700043B4 and 0x70004548 are not identified yet.
***********************************************************/
void brom_prepareHandoff(kal_uint32 *addr_ptr, kal_uint32 *size_ptr)
{
   volatile kal_uint32 *words = (volatile kal_uint32 *)(BROM_HANDOFF_ADDR + BROM_HANDOFF_WORDS_OFS);
   volatile kal_uint32 *copy  = (volatile kal_uint32 *)(BROM_HANDOFF_ADDR + BROM_HANDOFF_COPY_OFS);
   volatile kal_uint32 *src   = (volatile kal_uint32 *)0x70004548;
   kal_uint32 i;

   words[0] = *(volatile kal_uint32 *)0x70004218;
   words[1] = *(volatile kal_uint32 *)0x7000421C;
   words[2] = *(volatile kal_uint32 *)0x70004224;
   words[3] = *(volatile kal_uint32 *)0x70004228;
   words[4] = *(volatile kal_uint32 *)0x700043B0;
   words[5] = *(volatile kal_uint32 *)0x700043B4;

   for (i = 0; i < 4; i++)
   {
      copy[i] = src[i];
   }

   brom_handoffTables();

   *addr_ptr = BROM_HANDOFF_ADDR;
   *size_ptr = BROM_HANDOFF_SIZE;
}

/**********************************************************
Description : Leave the BROM: protection off, hand-over block, drain the
              transport, then jump to entry with r4 = block address and
              r5 = block size (brom_reset_tail).
Input       : entry, arg (passed to brom_secHandoff)
Output      : does not return
Assumptions : was sub_FFF08734 (0xFFF08734).  Entry 1 of the function table.
***********************************************************/
void brom_jump(kal_uint32 entry, kal_uint32 arg)
{
   kal_uint32 addr;
   kal_uint32 size;

   brom_secHandoff(arg);
   brom_protectionOff();
   brom_prepareHandoff(&addr, &size);
   g_brom_io.drain();
   bl_timeStampMark(0, 1);
   bl_timeStampConvert();
   brom_reset_tail(entry, addr, size);

   while (1)
   {
      /* not reached */
   }
}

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

