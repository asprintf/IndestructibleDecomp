/*****************************************************************************
 *
 * Filename:
 * ---------
 *   usbdl_usb.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   USB download: log output, wait/timeout helpers and byte loops.
 *
 * Source:
 * -------
 *   ROM 0xFFF03382, 0xFFF035FE, 0xFFF03638, 0xFFF03652
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *   Only small, fully understood routines are here so far.
 *
 *============================================================================
 ****************************************************************************/
#include "brom_types.h"
#include "bl_UART_SW.h"
#include "bl_time_stamp_util.h"
#include "usbdl_usb.h"

extern void *memcpy(void *dst, const void *src, unsigned int n);

/**********************************************************
Description : Print a log line on the UART, terminated with "\n\r".
Input       : text -- NUL terminated string
Output      : None
Assumptions : was sub_FFF03382 (0xFFF03382).  Flags in the parameter
              block change behaviour:
                 USBDL_PARAM_F_QUIET   : print nothing
                 USBDL_PARAM_F_LOG_MSG : if msg[0] != 0, print msg instead
              The original returns the last putchar result; no caller
              uses it, so this version returns void.
***********************************************************/
void usbdl_log_print(const kal_char *text)
{
   kal_char buf[64];
   usbdl_param_t *param = g_usbdl_state.param;

   if (0 != param)
   {
      if (0 != (param->flags & USBDL_PARAM_F_QUIET))
      {
         return;
      }

      if ((0 != (param->flags & USBDL_PARAM_F_LOG_MSG)) && (0 != param->msg[0]))
      {
         memcpy(buf, param->msg, 64);
         buf[63] = 0;
         text = buf;
      }
   }

   while (0 != *text)
   {
      bl_uartPutChar((kal_uint8)*text);
      text++;
   }

   bl_uartPutChar(10);
   bl_uartPutChar(13);
}

/**********************************************************
Description : Poll while waiting for the host; reminds on the UART
              once per log period.
Input       : None
Output      : KAL_TRUE while still waiting, KAL_FALSE once timed out
Assumptions : was sub_FFF035FE (0xFFF035FE).
***********************************************************/
kal_bool usbdl_hostWait(void)
{
   if (bl_isTimeout(g_usbdl_state.log_stamp, g_usbdl_state.log_period))
   {
      usbdl_log_print("[USBDL] Waiting for host's response over 1 min ...");
      g_usbdl_state.log_stamp = bl_getTick();
   }

   if ((0 == g_usbdl_state.timeout_enabled) ||
       (KAL_FALSE == bl_isTimeout(g_usbdl_state.wait_start, g_usbdl_state.wait_duration)))
   {
      return KAL_TRUE;
   }

   return KAL_FALSE;
}

/**********************************************************
Description : Read `count` bytes from the USB host (blocking).
Input       : buf, count, timeout -- ignored (always -1 from the callers)
Output      : 0
Assumptions : was sub_FFF03638 (0xFFF03638).  Installed as g_brom_io.read.
***********************************************************/
kal_int32 usbdl_readBytes(kal_uint8 *buf, kal_uint32 count, kal_int32 timeout)
{
   kal_uint32 i;

   (void)timeout;

   for (i = 0; i < count; i++)
   {
      buf[i] = (kal_uint8)usbdl_recvByteBlocking();
   }

   return 0;
}

/**********************************************************
Description : Send `count` bytes to the USB host.
Input       : buf, count, timeout -- ignored (always -1 from the callers)
Output      : 0
Assumptions : was sub_FFF03652 (0xFFF03652).  Bytes are queued; the
              caller flushes.  Installed as g_brom_io.write.
***********************************************************/
kal_int32 usbdl_writeBytes(const kal_uint8 *buf, kal_uint32 count, kal_int32 timeout)
{
   kal_uint32 i;

   (void)timeout;

   for (i = 0; i < count; i++)
   {
      usbdl_sendByte(buf[i]);
   }

   return 0;
}

/**********************************************************
Description : Serve USB events once.
Input       : None
Output      : None
Assumptions : was sub_FFF047BA (0xFFF047BA).  Wrapper of sub_FFF04314 (not
              reconstructed); called while brom_bootFail waits.
***********************************************************/
void usbdl_poll(void)
{
   sub_FFF04314();
}
