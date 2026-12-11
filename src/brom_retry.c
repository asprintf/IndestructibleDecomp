/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_retry.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Boot retry through a watchdog reset (see brom_retry.h).
 *
 * Source:
 * -------
 *   ROM 0xFFF082CC, 0xFFF082D2, 0xFFF082EC, 0xFFF08306, 0xFFF08322,
 *       0xFFF08422, 0xFFF08472, 0xFFF08768
 *   File name: ours (no original name known)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "bl_time_stamp_util.h"
#include "drv_comm_bl.h"
#include "brom_boot.h"
#include "brom_retry.h"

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
Description : Forbid retries.
Input       : None
Output      : None
Assumptions : was sub_FFF08768 (0xFFF08768).  Called from the command loop.
***********************************************************/
void brom_retryDisable(void)
{
   g_brom_retry_enable = 0;
}
