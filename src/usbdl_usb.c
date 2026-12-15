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
 *   USB download: detection, start handshake, link up/down, event log,
 *   and the byte layer on top of the CDC-ACM bulk endpoints.
 *
 * Source:
 * -------
 *   ROM 0xFFF03340 .. 0xFFF037FB, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "bl_UART_SW.h"
#include "bl_time_stamp_util.h"
#include "br_log.h"
#include "br_boot.h"
#include "br_bootimg.h"
#include "br_io.h"
#include "usbdl_usb_drv.h"
#include "usbdl_usb_resource.h"
#include "usbdl_usb.h"

/* This object's data, at 0x700040E0 in SRAM (tools/build.py places it; the
 * code reaches both items from one base address).  [dump] addresses */
kal_uint32  g_usbdl_evt_seq;                   /* 0x700040E0 */
kal_uint8  *g_usbdl_evt_log;                   /* 0x700040E4 */

extern void  bl_watchdogKick(void);

/**********************************************************
Description : Bring the USB link up once: UART back to 115200, power the
              controller.
Input       : None
Output      : session flag (the ROM returns whatever was in r0)
Assumptions : was sub_FFF03340 (0xFFF03340).  A reinit result >= 0xFF is
              logged as an error record.
***********************************************************/
kal_uint32 usbdl_linkUp(void)
{
   kal_uint32 r;

   if (0 != g_usbdl_state.session_active)
   {
      return g_usbdl_state.session_active;
   }

   r = brom_uartReinit(1);

   if (r >= 0xFF)
   {
      brom_logError((kal_uint16)r, 0);
   }

   usbdl_powerUp();
   g_usbdl_state.session_active = 1;
   return 1;
}
/**********************************************************
Description : Take the USB link down again.
Input       : None
Output      : 0 (or the flag when it was already down)
Assumptions : was sub_FFF03368 (0xFFF03368).
***********************************************************/
kal_uint32 usbdl_linkDown(void)
{
   kal_uint8 active = g_usbdl_state.session_active;

   if (0 != active)
   {
      usbdl_usbStop();
      brom_uartReinit(0);
      active = 0;
      g_usbdl_state.session_active = active;
   }

   return active;
}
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
   usbdl_msg_t buf;
   usbdl_param_t *param = g_usbdl_state.param;

   if (0 != param)
   {
      if (0 != (param->flags & USBDL_PARAM_F_QUIET))
      {
         return;
      }

      if ((0 != (param->flags & USBDL_PARAM_F_LOG_MSG)) && (0 != param->msg.text[0]))
      {
         buf = param->msg;
         buf.text[63] = 0;
         text = buf.text;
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
Description : Wait for the start command A0 0A 50 05.  Each matching byte
              is answered with its complement, a wrong one with byte+1
              (and the match starts over).
Input       : None
Output      : 1 when the command was received, 0 on time-out
Assumptions : was sub_FFF033D2 (0xFFF033D2).  Kicks the watchdog every
              10 s and logs a reminder once per log period.  On time-out
              the link is taken down and the UART selected.  Time stamp
              20 brackets the wait.
***********************************************************/
kal_int32 usbdl_waitStartCmd(void)
{
   kal_uint8  byte;
   kal_uint32 idx = 0;
   kal_int32  ok  = 0;
   kal_uint32 start;
   kal_uint32 duration;
   kal_uint32 kick_stamp;
   kal_uint32 kick_period;

   bl_timeStampMark(20, 0);
   start       = g_usbdl_state.wait_start;
   duration    = g_usbdl_state.wait_duration;
   kick_stamp  = bl_getTick();
   kick_period = bl_msToTicks(10000);
   usbdl_rxReset();

   while ((0 == g_usbdl_state.timeout_enabled) || (KAL_FALSE == bl_isTimeout(start, duration)))
   {
      if (1 == usbdl_recvBytePoll(&byte))
      {
         if (USBDL_START_CMD[idx] == byte)
         {
            usbdl_sendByte((kal_uint8)~byte);
            usbdl_flush();
            idx = (kal_uint8)(idx + 1);

            if (4 == idx)
            {
               ok = 1;
               goto done;
            }
         }
         else
         {
            usbdl_sendByte((kal_uint8)(byte + 1));
            usbdl_flush();
            idx = 0;
         }
      }

      if (bl_isTimeout(kick_stamp, kick_period))
      {
         bl_watchdogKick();
         kick_stamp = bl_getTick();
      }

      if (bl_isTimeout(g_usbdl_state.log_stamp, g_usbdl_state.log_period))
      {
         usbdl_log_print("[USBDL] Waiting for start cmd over 1 min ...");
         g_usbdl_state.log_stamp = bl_getTick();
      }
   }

   usbdl_linkDown();
   brom_selectTransport(0);

done:
   bl_timeStampMark(20, 1);
   bl_timeStampSetInfo(20, ok, g_usbdl_state.timeout_sel, 0);
   return ok;
}
/**********************************************************
Description : Initialise the download state: which detection methods
              are allowed, the time-outs, the log period.
Input       : None
Output      : None
Assumptions : was sub_FFF034AC (0xFFF034AC).  Sources: image record 7
              (parameter block), the low byte of 0xA0030814 (seconds,
              0xFF = forever) and the boot configuration (3 sets flag_b8).
***********************************************************/
void usbdl_initState(void)
{
   usbdl_param_t *param;
   kal_uint32 secs;

   __rt_memclr_w((void *)&g_usbdl_state, 0x2C);
   param = (usbdl_param_t *)brom_bootImgRecord(7);
   g_usbdl_state.mode = 7;

   if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_MODE)))
   {
      g_usbdl_state.mode = (kal_uint8)(param->mode | 2);
   }
   else if (0 != brom_hwCfg20Bit2Clear())
   {
      g_usbdl_state.mode &= ~4;
   }

   g_usbdl_state.log_period      = bl_msToTicks(60000);
   g_usbdl_state.timeout_enabled = 1;
   g_usbdl_state.timeout_c4      = 40000;
   g_usbdl_state.timeout_c8      = 40000;
   g_usbdl_state.timeout_cc      = 40000;

   if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_TIMEOUT_C4)))
   {
      g_usbdl_state.timeout_c4 = param->timeout_c4;
   }

   secs = DRV_Reg32(0xA0030814) & 0xFF;

   if (0 != secs)
   {
      if (secs >= 0xFF)
      {
         g_usbdl_state.timeout_c8 = 0xFFFFFFFF;
      }
      else
      {
         g_usbdl_state.timeout_c8 = secs * 1000;
      }
   }
   else if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_TIMEOUT_C8)))
   {
      g_usbdl_state.timeout_c8 = param->timeout_c8;
   }

   if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_TIMEOUT_CC)))
   {
      g_usbdl_state.timeout_cc = param->timeout_cc;
   }

   if (3 == g_brom_bootcfg)
   {
      g_usbdl_state.flag_b8 = 1;
   }

   g_usbdl_state.param      = param;
   g_usbdl_state.log_stamp  = bl_getTick();
   g_usbdl_state.wait_start = g_usbdl_state.log_stamp;
}
/**********************************************************
Description : Detection source "cable" (bit 2 of the mode).
Input       : None
Output      : brom_a0700Bit5Set()
Assumptions : was sub_FFF0355E (0xFFF0355E).  Meaning of the bit [guess].
***********************************************************/
kal_uint32 usbdl_cableIn(void)
{
   return brom_a0700Bit5Set();
}
/**********************************************************
Description : Detection source of bit 1 of the mode: 0xA0030800 has
              bit 2 set and bit 1 clear.
Input       : None
Output      : 1 or 0
Assumptions : was sub_FFF03566 (0xFFF03566).  The register sits in the
              watchdog block; its meaning is unknown.
***********************************************************/
kal_uint32 usbdl_wdtFlag(void)
{
   kal_uint32 v = DRV_Reg32(0xA0030800);

   if ((0 != (v & 4)) && (0 == (v & 2)))
   {
      return 1;
   }

   return 0;
}
/**********************************************************
Description : Decide whether to try USB download and, if so, bring the
              link up and wait until the host configures the device.
Input       : None
Output      : status: 0 = not tried, 1 = connected (USB transport
              selected), 2 = no host
Assumptions : was sub_FFF0357A (0xFFF0357A).  The first allowed source
              picks the time-out (-1 = wait forever).
***********************************************************/
kal_uint32 usbdl_detect(void)
{
   kal_uint32 r;

   usbdl_initState();

   if ((0 != (g_usbdl_state.mode & 1)) && (0 != g_usbdl_state.flag_b8))
   {
      usbdl_linkUp();
      g_usbdl_state.timeout_sel = g_usbdl_state.timeout_c4;
   }
   else if ((0 != (g_usbdl_state.mode & 2)) && (0 != usbdl_wdtFlag()))
   {
      usbdl_linkUp();
      g_usbdl_state.timeout_sel = g_usbdl_state.timeout_c8;
   }
   else if (0 != (g_usbdl_state.mode & 4))
   {
      g_usbdl_state.timeout_sel = g_usbdl_state.timeout_cc;

      if ((0 == usbdl_cableIn()) || (0 != brom_a0700NotOne()))
      {
         goto down;
      }

      usbdl_linkUp();
   }
   else
   {
      goto done;
   }

   if (0xFFFFFFFF == g_usbdl_state.timeout_sel)
   {
      g_usbdl_state.timeout_enabled = 0;
   }

   g_usbdl_state.wait_duration = bl_msToTicks(g_usbdl_state.timeout_sel);
   r = usbdl_usbStart();
   g_usbdl_state.link_ok = (kal_uint8)r;

   if (0 != r)                                   /* [dump] the whole word is tested, not the stored byte */
   {
      /* FAKE MATCH: the ROM places the success path after the shared
         return and branches back to it */
      goto linked;
   }

   g_usbdl_state.status = 2;
down:
   usbdl_linkDown();
done:
   return g_usbdl_state.status;

linked:
   brom_selectTransport(1);
   g_usbdl_state.status = 1;
   goto done;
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

   if (0 == g_usbdl_state.timeout_enabled)
   {
      return KAL_TRUE;
   }

   if (KAL_FALSE == bl_isTimeout(g_usbdl_state.wait_start, g_usbdl_state.wait_duration))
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
Description : Bit 6 of the half-word at 0xA0010224, inverted when bit 3
              of 0xA01C0020 is set.
Input       : None
Output      : 1 or 0
Assumptions : was sub_FFF0366C (0xFFF0366C).  Selects the COM mode
              (usbdl_getComMode) [guess].
***********************************************************/
kal_uint32 usbdl_comModePin(void)
{
   kal_uint32 v = (DRV_Reg16(0xA0010224) >> 6) & 1;

   if (0 != brom_hwCfg20Bit3())
   {
      v = (0 == v) ? 1 : 0;
   }

   return v;
}
/**********************************************************
Description : COM mode: from the parameter block (flag 0x20) or
              usbdl_comModePin.
Input       : None
Output      : 0 or 1 (values >= 2 become 0)
Assumptions : was sub_FFF0368C (0xFFF0368C).
***********************************************************/
kal_uint8 usbdl_getComMode(void)
{
   kal_uint8 mode = 0;
   usbdl_param_t *param = g_usbdl_state.param;

   if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_FLAG81)))
   {
      mode = param->byte_51;
   }
   else if (0 != usbdl_comModePin())
   {
      mode = 1;
   }

   if ((0 != mode) && (1 != mode))
   {
      mode = 0;
   }

   return mode;
}
/**********************************************************
Description : Device ids for the device descriptor, if any are given.
Input       : vid, pid -- receive the two half-words
Output      : 1 when set, 0 when none is configured
Assumptions : was sub_FFF036BC (0xFFF036BC).  From the parameter block
              (flag 0x40, half-words at +0x60/+0x62), else from the low
              half-words of 0xA01C0038 / 0xA01C0030 (both must be
              non-zero).
***********************************************************/
kal_uint32 usbdl_getDeviceIds(kal_uint16 *vid, kal_uint16 *pid)
{
   kal_uint32 a;
   kal_uint32 b;
   usbdl_param_t *param = g_usbdl_state.param;

   if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_IDS)))
   {
      a = param->id_60;
      b = param->id_62;
   }
   else
   {
      a = brom_hwCfg38Lo16();
      b = brom_hwCfg30Lo16();

      if ((0 == a) || (0 == b))
      {
         return 0;
      }
   }

   *vid = (kal_uint16)a;
   *pid = (kal_uint16)b;
   return 1;
}
/**********************************************************
Description : Next event sequence number.
Input       : None
Output      : the number before incrementing
Assumptions : was sub_FFF0377C (0xFFF0377C).
***********************************************************/
kal_uint32 usbdl_evtSeq(void)
{
   return g_usbdl_evt_seq++;
}
/**********************************************************
Description : Append a record to the event log (if one is set up).
Input       : code, arg
Output      : None
Assumptions : was sub_FFF03786 (0xFFF03786).  Record: code byte,
              sequence number, argument; 64 records, index wraps.
***********************************************************/
void usbdl_evtLog(kal_uint32 code, kal_uint32 arg)
{
   kal_uint16 idx;

   if (0 == g_usbdl_evt_log)
   {
      return;
   }

   idx  = *(kal_uint16 *)(g_usbdl_evt_log + 768);
   g_usbdl_evt_log[12 * (idx & 0x3F)] = (kal_uint8)code;
   *(kal_uint32 *)(g_usbdl_evt_log + 12 * (idx & 0x3F) + 4) = usbdl_evtSeq();
   *(kal_uint32 *)(g_usbdl_evt_log + 12 * (idx & 0x3F) + 8) = arg;
   idx = (kal_uint16)(idx + 1);

   if (64 == idx)
   {
      idx = 0;
   }

   *(kal_uint16 *)(g_usbdl_evt_log + 768) = idx;
}
/**********************************************************
Description : Adopt the event log buffer named at 0x70004F48 when the
              signature "USBD" "LDBG" is present, and clear it.
Input       : None
Output      : None
Assumptions : was sub_FFF037C4 (0xFFF037C4).
***********************************************************/
void usbdl_evtLogInit(void)
{
   const kal_uint32 *sig = (const kal_uint32 *)USBDL_EVT_SIG_ADDR;
   kal_uint8 *buf = (kal_uint8 *)sig[2];

   if ((0 != buf) && (sig[0] == USBDL_EVT_SIG0) && (sig[1] == USBDL_EVT_SIG1))
   {
      g_usbdl_evt_log = buf;
      __rt_memclr_w(buf, USBDL_EVT_LOG_SIZE);
   }
}
