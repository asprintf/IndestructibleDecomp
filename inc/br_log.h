/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_log.h
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Boot log: text and short hexadecimal records are collected in an SRAM
 *   buffer (0x300 bytes) and sent over the selected transport
 *   by brom_logFlush.  Also the two status words
 *   g_brom_status and g_brom_bdev_detail.
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_LOG_H__
#define __BR_LOG_H__

#include "br_sw_types.h"

#define BROM_LOG_BUF_SIZE      (0x300)
#define BROM_LOG_LINE_SIZE     (24)

/* g_brom_log_kind */
#define BROM_LOG_KIND_SEQ      (0x1)   /* line starts with a 2-digit sequence number */
#define BROM_LOG_KIND_EXTRA    (0x2)   /* line carries a third value in brackets     */

/* Log state.  Separate globals of br_log.c, not one
 * struct: the code reaches the line through its own address constant (the shared
 * literal plus 16), apart from the other fields. */
extern kal_char   g_brom_log_tag;                        /* first character of a record */
extern kal_uint32 g_brom_log_len;                        /* bytes in the buffer                    */
extern kal_uint32 g_brom_log_seq;                        /* error record counter                   */
extern kal_uint32 g_brom_log_kind;                       /* BROM_LOG_KIND_*                        */
extern kal_char   g_brom_log_line[BROM_LOG_LINE_SIZE];   /* record being formatted                 */
extern kal_char g_brom_log_buf[];

/* Boot status / error code right after the log record; its detail word
 * is g_brom_bdev_detail (boot-device detail code). */
extern kal_uint32 g_brom_status;
extern kal_uint32 g_brom_bdev_detail;

/* Error codes seen with brom_logError. values, meaning */
#define BROM_ERR_BOOTCFG_WAIT  (0x1014)   /* ready bit not seen within 1000 us       */
#define BROM_ERR_BOOTCFG       (0x1015)   /* boot configuration invalid or 7         */
#define BROM_ERR_READY_POLL    (0x101B)   /* logged every 100 us while waiting       */
#define BROM_ERR_START_CMD     (0x1029)   /* start handshake failed (arg = reason)   */

extern void      brom_logWrite(const kal_char *data, kal_uint32 len);
extern void      brom_logWriteLine(void);
extern kal_uint8 brom_hexDigit(kal_uint32 nibble);
extern void      brom_hexFormat(kal_uint32 value, kal_char *out, kal_uint32 digits);
extern void      brom_logFormat(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_uint32 d);
extern void      brom_logError(kal_uint32 code, kal_uint32 arg);
extern void      brom_logFlush(void);
extern void      brom_logPuts(const kal_char *text);
extern void      brom_logF(kal_uint32 a, kal_uint32 b, kal_uint32 c);
extern void      brom_logTagged3(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_uint32 d, kal_char tag);
extern void      brom_logTagged(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_char tag);
extern void      brom_clearStatus(kal_uint32 which);

/* ARM C library copy routine. */

#endif /* __BR_LOG_H__ */
