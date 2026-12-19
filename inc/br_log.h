/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_log.h
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Boot log: text and short hexadecimal records are collected in an SRAM
 *   buffer (0x300 bytes at 0x700061CC) and sent over the selected transport
 *   by brom_logFlush.  Also the two status words at 0x7000453C/0x70004540.
 *
 * Source:
 * -------
 *   ROM 0xFFF08778 .. 0xFFF089B2
 *   File name: [guess]
 *   Layout: [dump]
 *
 *============================================================================
 ****************************************************************************/
#ifndef __BR_LOG_H__
#define __BR_LOG_H__

#include "br_sw_types.h"

#define BROM_LOG_BUF_ADDR      (0x700061CC)
#define BROM_LOG_BUF_SIZE      (0x300)
#define BROM_LOG_LINE_SIZE     (24)

/* g_brom_log_kind */
#define BROM_LOG_KIND_SEQ      (0x1)   /* line starts with a 2-digit sequence number */
#define BROM_LOG_KIND_EXTRA    (0x2)   /* line carries a third value in brackets     */

/* Log state, fixed in SRAM from 0x70004514.  Separate globals of br_log.c, not one
 * struct: the code reaches the line through its own address constant (the shared
 * literal plus 16), apart from the other fields.  [dump] offsets from sub_FFF087F4 */
extern kal_char   g_brom_log_tag;                        /* 0x70004514 first character of a record */
extern kal_uint32 g_brom_log_len;                        /* 0x70004518 bytes in the buffer         */
extern kal_uint32 g_brom_log_seq;                        /* 0x7000451C error record counter        */
extern kal_uint32 g_brom_log_kind;                       /* 0x70004520 BROM_LOG_KIND_*             */
extern kal_char   g_brom_log_line[BROM_LOG_LINE_SIZE];   /* 0x70004524 record being formatted      */
extern kal_char g_brom_log_buf[];                       /* BROM_LOG_BUF_ADDR */

/* Boot status / error code right after the log record; its detail word
 * (0x70004540) is g_brom_bdev_detail (boot-device detail code).  Separate globals: the ROM loads each
 * address on its own.  [dump] */
extern kal_uint32 g_brom_status;               /* 0x7000453C */
extern kal_uint32 g_brom_bdev_detail;          /* 0x70004540 */

/* Error codes seen with brom_logError.  [dump] values, meaning [guess] */
#define BROM_ERR_BOOTCFG_WAIT  (0x1014)   /* ready bit not seen within 1000 us       */
#define BROM_ERR_BOOTCFG       (0x1015)   /* boot configuration invalid or 7         */
#define BROM_ERR_READY_POLL    (0x101B)   /* logged every 100 us while waiting       */
#define BROM_ERR_START_CMD     (0x1029)   /* start handshake failed (arg = reason)   */

extern void      brom_logWrite(const kal_char *data, kal_uint32 len);     /* sub_FFF08778 */
extern void      brom_logWriteLine(void);                                 /* sub_FFF087A6 */
extern kal_uint8 brom_hexDigit(kal_uint32 nibble);                        /* sub_FFF087BA */
extern void      brom_hexFormat(kal_uint32 value, kal_char *out, kal_uint32 digits); /* sub_FFF087CA */
extern void      brom_logFormat(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_uint32 d); /* sub_FFF087F4 */
extern void      brom_logError(kal_uint32 code, kal_uint32 arg);          /* sub_FFF0887A */
extern void      brom_logFlush(void);                                     /* sub_FFF08918 */
extern void      brom_logPuts(const kal_char *text);                      /* sub_FFF08930 */
extern void      brom_logF(kal_uint32 a, kal_uint32 b, kal_uint32 c);     /* sub_FFF08940 */
extern void      brom_logTagged3(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_uint32 d, kal_char tag); /* sub_FFF08956 */
extern void      brom_logTagged(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_char tag); /* sub_FFF0896C */
extern void      brom_clearStatus(kal_uint32 which);                      /* sub_FFF08994 */

/* ARM C library copy routine in the ROM (not reconstructed). [guess] name */

#endif /* __BR_LOG_H__ */
