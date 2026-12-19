/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_retry.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Boot retry.  A block at 0x700061B8 (outside .data/.bss, so it survives a
 *   reset) holds the signature "BOOT" "RETY" while a boot attempt is under
 *   way, and a retry counter.  When a boot fails, the BROM waits for a delay
 *   (1000 ms, or the value given with the signature "RETY" "DELY") and resets
 *   the chip through the watchdog; the next start then gives up after one retry.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_RETRY_H__
#define __BR_RETRY_H__

#include "br_sw_types.h"

#define BROM_RETRY_SIG_BOOT     (0x544F4F42)   /* "BOOT" */
#define BROM_RETRY_SIG_RETY     (0x59544552)   /* "RETY" */
#define BROM_RETRY_SIG_DELY     (0x594C4544)   /* "DELY" */
#define BROM_RETRY_DEFAULT_MS   (1000)

/* Fixed in SRAM at 0x700061B8. */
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
extern brom_retry_t g_brom_retry;              /* BROM_RETRY_ADDR */

/* Retry allowed (.data, initial value 1). */
extern kal_uint8 g_brom_retry_enable;   /* 0x7000408C */

/* Delay timer: start tick and duration, 0/0 = not started. */
extern kal_uint32 g_brom_retry_timer[];        /* 0x7000450C */

extern kal_uint8  brom_retryCount(void);
extern kal_bool   brom_retryArmed(void);
extern kal_bool   brom_retryActive(void);
extern void       brom_retryReset(void);
extern kal_bool   brom_retryDelayRunning(void);
extern void       brom_retryInit(void);
extern void       brom_retryClear(void);
extern void       brom_retryDisable(void);

#endif /* __BR_RETRY_H__ */
