/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_retry.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Boot retry.  A block at 0x700061B8 (outside .data/.bss, so it survives a
 *   reset) holds the signature "BOOT" "RETY" while a boot attempt is under
 *   way, and a retry counter.  When a boot fails, the BROM waits for a delay
 *   (1000 ms, or the value given with the signature "RETY" "DELY") and resets
 *   the chip through the watchdog; the next start then gives up after one retry.
 *
 * Source:
 * -------
 *   ROM 0xFFF082CC .. 0xFFF0835A, 0xFFF08422 .. 0xFFF084A6, 0xFFF08768
 *   File name: ours
 *   Layout: [dump]; interpretation [guess]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BROM_RETRY_H__
#define __BROM_RETRY_H__

#include "brom_types.h"

#define BROM_RETRY_SIG_BOOT     (0x544F4F42)   /* "BOOT" */
#define BROM_RETRY_SIG_RETY     (0x59544552)   /* "RETY" */
#define BROM_RETRY_SIG_DELY     (0x594C4544)   /* "DELY" */
#define BROM_RETRY_DEFAULT_MS   (1000)

/* Fixed in SRAM at 0x700061B8.  [dump] */
typedef struct
{
   kal_uint8  wdt_reset;            /* 0x700061B8 last reset came from the watchdog */
   kal_uint8  retries;              /* 0x700061B9                                   */
   kal_uint16 delay_ms;             /* 0x700061BA delay before the retry reset      */
   kal_uint32 sig_boot;             /* 0x700061BC "BOOT"                            */
   kal_uint32 sig_rety;             /* 0x700061C0 "RETY"                            */
   kal_uint32 delay_sig1;           /* 0x700061C4 "RETY": delay_ms is valid         */
   kal_uint32 delay_sig2;           /* 0x700061C8 "DELY"                            */
} brom_retry_t;

#define BROM_RETRY_ADDR         (0x700061B8)
#define g_brom_retry            (*(volatile brom_retry_t *)BROM_RETRY_ADDR)

/* Retry allowed (.data, initial value 1).  [dump] */
#define g_brom_retry_enable     (*(volatile kal_uint8 *)0x7000408C)

/* Delay timer: start tick and duration, 0/0 = not started.  [dump] */
#define g_brom_retry_timer      ((volatile kal_uint32 *)0x7000450C)

extern kal_uint8  brom_retryCount(void);          /* sub_FFF082CC */
extern kal_bool   brom_retryArmed(void);          /* sub_FFF082D2 */
extern kal_bool   brom_retryActive(void);         /* sub_FFF082EC */
extern void       brom_retryReset(void);          /* sub_FFF08306, does not return */
extern kal_bool   brom_retryDelayRunning(void);   /* sub_FFF08322 */
extern void       brom_retryInit(void);           /* sub_FFF08422 */
extern void       brom_retryClear(void);          /* sub_FFF08472 */
extern void       brom_retryDisable(void);        /* sub_FFF08768 */

#endif /* __BROM_RETRY_H__ */
