/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_log.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Boot log buffer.  Records look like "F3: 1234 ABCD\n\r" (tag, one hex
 *   digit, two 4-digit values) or "07: 1015 0002\n\r" for numbered error
 *   records; an optional third value is printed as " [xxxx]".
 *
 * Source:
 * -------
 *   ROM 0xFFF08778 .. 0xFFF08993, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_io.h"
#include "br_log.h"
#include "br_clib.h"
#include "br_regs.h"
#include "bl_time_stamp_util.h"
#include "br_hwcfg.h"

/* This object's data, at 0x70004514 in SRAM (tools/build.py places it; the
 * code reaches every item from one base address).  [dump] addresses */
kal_char   g_brom_log_tag;                        /* 0x70004514 */
kal_uint32 g_brom_log_len;                        /* 0x70004518 */
kal_uint32 g_brom_log_seq;                        /* 0x7000451C */
kal_uint32 g_brom_log_kind;                       /* 0x70004520 */
kal_char   g_brom_log_line[BROM_LOG_LINE_SIZE];   /* 0x70004524 */

/**********************************************************
Description : Append bytes to the log buffer; whatever does not fit in
              the 0x300 bytes is dropped.
Input       : data, len
Output      : None
Assumptions : was sub_FFF08778 (0xFFF08778).
***********************************************************/
void brom_logWrite(const kal_char *data, kal_uint32 len)
{
   kal_uint32 n = len;
   kal_uint32 used = g_brom_log_len;

   if ((used + len) > BROM_LOG_BUF_SIZE)
   {
      n = BROM_LOG_BUF_SIZE - used;
   }

   if (0 < n)
   {
      __rt_memcpy(g_brom_log_buf + used, data, n);
      g_brom_log_len += n;
   }
}
/**********************************************************
Description : Append the formatted record line to the log buffer.
Input       : None
Output      : None
Assumptions : was sub_FFF087A6 (0xFFF087A6).
***********************************************************/
void brom_logWriteLine(void)
{
   const kal_char *line = g_brom_log_line;
   const kal_char *end  = line;

   while (0 != *end)
   {
      end++;
   }

   brom_logWrite(line, (kal_uint32)(end - line));
}
/**********************************************************
Description : One hexadecimal digit, upper case.
Input       : nibble -- 0..15 (larger values are not masked)
Output      : '0'..'9', 'A'..'F'
Assumptions : was sub_FFF087BA (0xFFF087BA).
***********************************************************/
kal_uint8 brom_hexDigit(kal_uint32 nibble)
{
   if (nibble >= 10)
   {
      nibble += 'A' - 10;
   }
   else
   {
      nibble += '0';
   }

   return (kal_uint8)nibble;
}
/**********************************************************
Description : Write the low `digits` hex digits of value, most significant
              first, without a terminator.
Input       : value, out, digits (at most 8)
Output      : None
Assumptions : was sub_FFF087CA (0xFFF087CA).
***********************************************************/
void brom_hexFormat(kal_uint32 value, kal_char *out, kal_uint32 digits)
{
   kal_uint32 i;

   if (digits > 8)
   {
      digits = 8;
   }

   i = 0;

   while (0 != digits)
   {
      out[i] = (kal_char)brom_hexDigit((value >> (4 * digits - 4)) & 0xF);
      digits--;
      i++;
   }
}
/**********************************************************
Description : Format a record into g_brom_log_line.
Input       : a, b -- printed as 4 hex digits each
              c    -- one hex digit after the tag (not with KIND_SEQ)
              d    -- printed in brackets with KIND_EXTRA
Output      : None
Assumptions : was sub_FFF087F4 (0xFFF087F4).  With KIND_SEQ the line starts
              with the 2-digit counter, which is then incremented.
***********************************************************/
void brom_logFormat(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_uint32 d)
{
   if (0 != (g_brom_log_kind & BROM_LOG_KIND_SEQ))
   {
      brom_hexFormat(g_brom_log_seq, g_brom_log_line, 2);
      g_brom_log_seq++;
   }
   else
   {
      g_brom_log_line[0] = g_brom_log_tag;
      g_brom_log_line[1] = (kal_char)brom_hexDigit(c);
   }

   g_brom_log_line[2] = ':';
   g_brom_log_line[3] = ' ';
   brom_hexFormat(a, &g_brom_log_line[4], 4);
   g_brom_log_line[8] = ' ';
   brom_hexFormat(b, &g_brom_log_line[9], 4);

   if (0 != (g_brom_log_kind & BROM_LOG_KIND_EXTRA))
   {
      g_brom_log_line[13] = ' ';
      g_brom_log_line[14] = '[';
      brom_hexFormat(d, &g_brom_log_line[15], 4);
      g_brom_log_line[19] = ']';
      g_brom_log_line[20] = '\n';
      g_brom_log_line[21] = '\r';
      g_brom_log_line[22] = 0;
   }
   else
   {
      g_brom_log_line[13] = '\n';
      g_brom_log_line[14] = '\r';
      g_brom_log_line[15] = 0;
   }
}
/**********************************************************
Description : Log a numbered error record "NN: code arg".
Input       : code, arg
Output      : None
Assumptions : was sub_FFF0887A (0xFFF0887A).
***********************************************************/
void brom_logError(kal_uint32 code, kal_uint32 arg)
{
   g_brom_log_kind = BROM_LOG_KIND_SEQ;
   brom_logFormat(code, arg, 0, 0);
   brom_logWriteLine();
}
/**********************************************************
Description : Wait for the ready bit of 0xA01C0000.  Every 100 us without
              it, set the request bit again and log the register.
Input       : us -- time limit in microseconds
Output      : 1 when ready, 0 on timeout
Assumptions : was sub_FFF08890 (0xFFF08890).
***********************************************************/
kal_uint32 brom_waitHwReady(kal_uint32 us)
{
   kal_uint32 start;
   kal_uint32 limit;
   kal_uint32 period;
   kal_uint32 last_retry;

   limit      = bl_usToTicks(us);
   start      = bl_getTick();
   period     = bl_usToTicks(100);
   last_retry = bl_getTick();

   while ((0 == brom_hwCfgReady()) && (KAL_FALSE == bl_isTimeout(start, limit)))
   {
      if (KAL_FALSE != bl_isTimeout(last_retry, period))
      {
         brom_hwCfgRequest();
         brom_logError(BROM_ERR_READY_POLL, DRV_Reg32(BROM_HWCFG_BASE) & 0xFFFF);
         last_retry = bl_getTick();
      }
   }

   if (0 == brom_hwCfgReady())
   {
      return 0;
   }

   return 1;
}
/**********************************************************
Description : Read the boot configuration after waiting up to 1000 us for
              the ready bit (logs BROM_ERR_BOOTCFG_WAIT if it never came).
Input       : raw_ptr -- receives the raw field
Output      : as brom_getBootCfg
Assumptions : was sub_FFF088F4 (0xFFF088F4).
***********************************************************/
kal_uint32 brom_getBootCfgChecked(kal_uint32 *raw_ptr)
{
   if (0 == brom_waitHwReady(1000))
   {
      brom_logError(BROM_ERR_BOOTCFG_WAIT, 0);
   }

   return brom_getBootCfg(raw_ptr);
}

/* Unreferenced in ROM (0xFFF08916..0xFFF08917).  [dump] */
void brom_logHang(void)
{
   for (;;)
   {
   }
}
/**********************************************************
Description : Send the collected log over the transport and empty it.
Input       : None
Output      : None
Assumptions : was sub_FFF08918 (0xFFF08918).
***********************************************************/
void brom_logFlush(void)
{
   if (0 < g_brom_log_len)
   {
      brom_ioWriteBuf((const kal_uint8 *)g_brom_log_buf, g_brom_log_len, 0);
      g_brom_log_len = 0;
   }
}
/**********************************************************
Description : Append a zero-terminated string to the log.
Input       : text
Output      : None
Assumptions : was sub_FFF08930 (0xFFF08930).
***********************************************************/
void brom_logPuts(const kal_char *text)
{
   const kal_char *end = text;

   while (0 != *end)
   {
      end++;
   }

   brom_logWrite(text, (kal_uint32)(end - text));
}
/**********************************************************
Description : Log a record with tag 'F'.
Input       : a, b, c
Output      : None
Assumptions : was sub_FFF08940 (0xFFF08940).
***********************************************************/
void brom_logF(kal_uint32 a, kal_uint32 b, kal_uint32 c)
{
   g_brom_log_kind = 0;
   g_brom_log_tag  = 'F';
   brom_logFormat(a, b, c, 0);
   brom_logWriteLine();
}
/**********************************************************
Description : Log a tagged record with a third value in brackets.
Input       : a, b, c, d, tag
Output      : None
Assumptions : was sub_FFF08956 (0xFFF08956).
***********************************************************/
void brom_logTagged3(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_uint32 d, kal_char tag)
{
   g_brom_log_kind = BROM_LOG_KIND_EXTRA;
   g_brom_log_tag  = tag;
   brom_logFormat(a, b, c, d);
   brom_logWriteLine();
}
/**********************************************************
Description : Log a tagged record.
Input       : a, b, c, tag
Output      : None
Assumptions : was sub_FFF0896C (0xFFF0896C).
***********************************************************/
void brom_logTagged(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_char tag)
{
   g_brom_log_kind = 0;
   g_brom_log_tag  = tag;
   brom_logFormat(a, b, c, 0);
   brom_logWriteLine();
}
