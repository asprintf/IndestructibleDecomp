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
 *   ROM 0xFFF082C0 .. 0xFFF08777, one object of the ROM (its literal pool, ARM/Thumb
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
#include "drv_comm_bl.h"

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
Description : Number of retries done.
Input       : None
Output      : g_brom_retry.retries
Assumptions : was sub_FFF082CC (0xFFF082CC).
***********************************************************/
kal_uint8 brom_retryCount(void)
{
   return g_brom_retry.retries;
}
/**********************************************************
Description : Is a boot attempt marked ("BOOT" "RETY")?
Input       : None
Output      : KAL_TRUE / KAL_FALSE
Assumptions : was sub_FFF082D2 (0xFFF082D2).
***********************************************************/
kal_bool brom_retryArmed(void)
{
   if ((BROM_RETRY_SIG_BOOT == g_brom_retry.sig_boot) && (BROM_RETRY_SIG_RETY == g_brom_retry.sig_rety))
   {
      return KAL_TRUE;
   }

   return KAL_FALSE;
}
/**********************************************************
Description : Retry allowed and armed?
Input       : None
Output      : KAL_TRUE / KAL_FALSE
Assumptions : was sub_FFF082EC (0xFFF082EC).
***********************************************************/
kal_bool brom_retryActive(void)
{
   if ((0 != g_brom_retry_enable) && (KAL_FALSE != brom_retryArmed()))
   {
      return KAL_TRUE;
   }

   return KAL_FALSE;
}
/**********************************************************
Description : Count the retry and reset through the watchdog; without an
              active retry just stop.
Input       : None
Output      : does not return
Assumptions : was sub_FFF08306 (0xFFF08306).  The original reads the
              counter back (brom_retryCount) and ignores the value.
***********************************************************/
void brom_retryReset(void)
{
   if (KAL_FALSE != brom_retryActive())
   {
      g_brom_retry.retries++;
      (void)brom_retryCount();
      bl_watchdogSwReset();
   }

   while (1)
   {
      /* wait for the reset, or halt */
   }
}
/**********************************************************
Description : Is the delay before a retry still running?  Starts the timer
              on the first call.
Input       : None
Output      : KAL_TRUE while waiting; KAL_TRUE also when no retry is
              active (the caller then waits forever)
Assumptions : was sub_FFF08322 (0xFFF08322).
***********************************************************/
kal_bool brom_retryDelayRunning(void)
{
   volatile kal_uint32 *timer = g_brom_retry_timer;

   if (KAL_FALSE == brom_retryActive())
   {
      return KAL_TRUE;
   }

   if (0 == (timer[0] | timer[1]))
   {
      timer[0] = bl_getTick();
      timer[1] = bl_msToTicks(g_brom_retry.delay_ms);
   }

   if (KAL_FALSE == bl_isTimeout(timer[0], timer[1]))
   {
      return KAL_TRUE;
   }

   return KAL_FALSE;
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
   kal_uint32 tag = 0;
   kal_uint32 v   = usbdl_comModePin();

   brom_logTagged3(tag, g_brom_bootcfg, 0, v, 'U');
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
Description : Start of a boot attempt: arm the retry, or give up retrying
              when this start already is a retry.
Input       : None
Output      : None
Assumptions : was sub_FFF08422 (0xFFF08422).  Called when the image check
              fails, just before brom_bootFail.
***********************************************************/
void brom_retryInit(void)
{
   if (0 == g_brom_retry_enable)
   {
      return;
   }

   if (KAL_FALSE != brom_retryArmed())
   {
      if (g_brom_retry.retries >= 1)
      {
         g_brom_retry_enable = 0;
      }
      return;
   }

   g_brom_retry.sig_boot = BROM_RETRY_SIG_BOOT;
   g_brom_retry.sig_rety = BROM_RETRY_SIG_RETY;
   g_brom_retry.retries  = 0;

   if (0 != bl_watchdogWasReset())
   {
      g_brom_retry.wdt_reset = 1;
   }
   else
   {
      g_brom_retry.wdt_reset = 0;
   }

   if ((BROM_RETRY_SIG_RETY != g_brom_retry.delay_sig1) || (BROM_RETRY_SIG_DELY != g_brom_retry.delay_sig2))
   {
      g_brom_retry.delay_ms = BROM_RETRY_DEFAULT_MS;
   }
}
/**********************************************************
Description : The boot went through: clear the signature and tell the next
              stage (hand-over flag bit 2) that this was a retry.
Input       : None
Output      : None
Assumptions : was sub_FFF08472 (0xFFF08472).  If the watchdog caused this
              reset but not the previous one, the mode register is
              written back.
***********************************************************/
void brom_retryClear(void)
{
   if (KAL_FALSE == brom_retryArmed())
   {
      return;
   }

   if ((0 != bl_watchdogWasReset()) && (0 == g_brom_retry.wdt_reset))
   {
      bl_watchdogRewriteMode();
   }

   g_brom_handoff_flags |= BROM_HANDOFF_F_RETRY;
   g_brom_retry.sig_boot = 0;
   g_brom_retry.sig_rety = 0;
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

   brom_logError(g_brom_status & 0xFFFF, g_brom_bdev_detail & 0xFFFF);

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
      if ((0 == g_brom_status) && (0 != rec) && (0 != (BROM_REC_U32(rec, BROM_REC_FLAGS) & 1)))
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
      brom_logError((kal_uint16)v, 0);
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
   g_brom_status = brom_bootLoadImage();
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
   g_brom_io_drain();
   bl_timeStampMark(0, 1);
   bl_timeStampConvert();
   brom_reset_tail(entry, addr, size);

   while (1)
   {
      /* not reached */
   }
}
/**********************************************************
Description : Forbid retries.
Input       : None
Output      : None
Assumptions : was sub_FFF08768 (0xFFF08768).  Called from the command loop.
***********************************************************/
void brom_retryDisable(void)
{
   g_brom_retry_enable = 0;
}
