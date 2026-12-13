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
 *   ROM 0xFFF03340 .. 0xFFF0380F, 0xFFF0462C .. 0xFFF048F5
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *   ROM tables (start command, device data) are referenced at their ROM
 *   addresses.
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

extern void  bl_watchdogKick(void);

/* Interface names handed to usbd_addInterface.  [dump] strings */
static const kal_char g_usbdl_name_comm[] = "ACM COMMU.";
static const kal_char g_usbdl_name_data[] = "ACM DATA";
static const kal_char g_usbdl_name_vcom[] = "ACM VIRTUALCOM";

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
         __rt_memcpy_w(buf, param->msg, 64);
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
Assumptions : was sub_FFF047BA (0xFFF047BA).  Wrapper of usbhw_isr;
              called while brom_bootFail waits.
***********************************************************/
void usbdl_poll(void)
{
   usbhw_isr();
}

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
   if (0 == g_usbdl_state.session_active)
   {
      return 0;
   }

   usbdl_usbStop();
   brom_uartReinit(0);
   g_usbdl_state.session_active = 0;
   return 0;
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
   kal_uint32 idx = 0;
   kal_int32  ok  = 0;
   kal_uint32 start;
   kal_uint32 duration;
   kal_uint32 kick_stamp;
   kal_uint32 kick_period;
   kal_uint8  byte;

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
   volatile usbdl_state_t *st = &g_usbdl_state;

   __rt_memclr_w((void *)st, 0x2C);
   param = (usbdl_param_t *)brom_bootImgRecord(7);
   st->mode = 7;

   if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_MODE)))
   {
      st->mode = (kal_uint8)(param->mode | 2);
   }
   else if (0 != brom_hwCfg20Bit2Clear())
   {
      st->mode &= ~4;
   }

   st->log_period      = bl_msToTicks(60000);
   st->timeout_enabled = 1;
   st->timeout_c4      = 40000;
   st->timeout_c8      = 40000;
   st->timeout_cc      = 40000;

   if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_TIMEOUT_C4)))
   {
      st->timeout_c4 = param->timeout_c4;
   }

   secs = DRV_Reg32(0xA0030814) & 0xFF;

   if (0 != secs)
   {
      if (secs >= 0xFF)
      {
         st->timeout_c8 = 0xFFFFFFFF;
      }
      else
      {
         st->timeout_c8 = secs * 1000;
      }
   }
   else if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_TIMEOUT_C8)))
   {
      st->timeout_c8 = param->timeout_c8;
   }

   if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_TIMEOUT_CC)))
   {
      st->timeout_cc = param->timeout_cc;
   }

   if (3 == g_brom_bootcfg)
   {
      st->flag_b8 = 1;
   }

   st->param      = param;
   st->log_stamp  = bl_getTick();
   st->wait_start = st->log_stamp;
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
         usbdl_linkDown();
         return g_usbdl_state.status;
      }

      usbdl_linkUp();
   }
   else
   {
      return g_usbdl_state.status;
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
      brom_selectTransport(1);
      g_usbdl_state.status = 1;
      return g_usbdl_state.status;
   }

   g_usbdl_state.status = 2;
   usbdl_linkDown();
   return g_usbdl_state.status;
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
kal_uint32 usbdl_getComMode(void)
{
   kal_uint32 mode = 0;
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
   kal_uint16 a;
   kal_uint16 b;
   usbdl_param_t *param = g_usbdl_state.param;

   if ((0 != param) && (0 != (param->flags & USBDL_PARAM_F_IDS)))
   {
      a = param->id_60;
      b = param->id_62;
   }
   else
   {
      a = (kal_uint16)brom_hwCfg38Lo16();
      b = (kal_uint16)brom_hwCfg30Lo16();

      if ((0 == a) || (0 == b))
      {
         return 0;
      }
   }

   *vid = a;
   *pid = b;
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
   kal_uint8 *log = g_usbdl_evt_log;
   kal_uint16 idx;
   kal_uint32 slot;

   if (0 == log)
   {
      return;
   }

   idx  = *(kal_uint16 *)(log + 768);
   slot = 12 * (idx & 0x3F);
   log[slot] = (kal_uint8)code;
   *(kal_uint32 *)(g_usbdl_evt_log + slot + 4) = usbdl_evtSeq();
   *(kal_uint32 *)(g_usbdl_evt_log + slot + 8) = arg;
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
   volatile kal_uint32 *sig = (volatile kal_uint32 *)USBDL_EVT_SIG_ADDR;
   kal_uint8 *buf = (kal_uint8 *)sig[2];

   if ((0 != buf) && (USBDL_EVT_SIG0 == sig[0]) && (USBDL_EVT_SIG1 == sig[1]))
   {
      g_usbdl_evt_log = buf;
      __rt_memclr_w(buf, USBDL_EVT_LOG_SIZE);
   }
}

/**********************************************************
Description : ROM device data (vendor id, ...).
Input       : None
Output      : 0xFFF0B484
Assumptions : was sub_FFF037FC (0xFFF037FC).  Entry 0 of the table at
              0xFFF0B47C.
***********************************************************/
const void *usbdl_getDevInfo(void)
{
   return (const void *)USBDL_DEV_INFO;
}

/**********************************************************
Description : ROM string table (product id, string descriptors).
Input       : None
Output      : 0xFFF0B498
Assumptions : was sub_FFF03800 (0xFFF03800).  Entry 1 of the table at
              0xFFF0B47C.
***********************************************************/
const void *usbdl_getStrTable(void)
{
   return (const void *)(USBDL_DEV_INFO + 20);
}

/**********************************************************
Description : p + 20.
Input       : p
Output      : p + 20
Assumptions : was sub_FFF03802 (0xFFF03802).  The last two instructions
              of usbdl_getStrTable, listed as a function of its own.
***********************************************************/
const void *usbdl_addr20(const kal_uint8 *p)
{
   return p + 20;
}

/**********************************************************
Description : The table of the two ROM data getters.
Input       : None
Output      : 0xFFF0B47C
Assumptions : was sub_FFF03806 (0xFFF03806).
***********************************************************/
const usbdl_info_fn *usbdl_getInfoFns(void)
{
   return (const usbdl_info_fn *)USBDL_INFO_FNS;
}

/**********************************************************
Description : Hook before powering up (empty).
Input       : None
Output      : None
Assumptions : was nullsub_6 (0xFFF0380C).
***********************************************************/
void usbdl_hookUp(void)
{
}

/**********************************************************
Description : Hook after powering down (empty).
Input       : None
Output      : None
Assumptions : was nullsub_7 (0xFFF0380E).
***********************************************************/
void usbdl_hookDown(void)
{
}

/**********************************************************
Description : Still waiting for the host?  Also refreshes the
              "configured" flag.
Input       : None
Output      : 1 while waiting, 0 on time-out
Assumptions : was sub_FFF0462C (0xFFF0462C).
***********************************************************/
kal_uint32 usbdl_hostAlive(void)
{
   if (1 == usbdl_hostWait())
   {
      g_usbacm.configured = (kal_uint8)((USBD_STATE_CONFIGURED == g_usbd.state) ? 1 : 0);
      return 1;
   }

   g_usbacm.configured = 0;
   return 0;
}

/**********************************************************
Description : Event log, hook, controller power on.
Input       : None
Output      : None
Assumptions : was sub_FFF04654 (0xFFF04654).
***********************************************************/
void usbdl_powerUp(void)
{
   usbdl_evtLogInit();
   usbdl_hookUp();
   usbhw_powerViaTable(1);
}

/**********************************************************
Description : Register the CDC-ACM interfaces and start the core.
Input       : attach -- 1: register and attach; else only start the core
Output      : None
Assumptions : was sub_FFF04666 (0xFFF04666).  Mode 1 registers three
              interfaces (communication, data, vendor bulk), mode 0 two
              (data first).  The fourth argument of usbd_addInterface
              is not stored by it.
***********************************************************/
void usbdl_registerAcm(kal_uint32 attach)
{
   kal_uint8 mode = g_usbacm.mode;

   g_usbd.dev_info  = (const kal_uint16 *)usbdl_getInfoFns()[0]();
   g_usbacm.str_tab = (const kal_uint32 *)usbdl_getInfoFns()[1]();

   if (1 != attach)
   {
      usbd_init(1, 1, 0);
      return;
   }

   if (1 == mode)
   {
      usbd_addInterface(g_usbdl_name_comm, usbacm_commInit, usbacm_commEnable, usbacm_commHook);
      usbd_addInterface(g_usbdl_name_data, usbacm_dataInit, usbacm_dataEnable, usbacm_dataHook);
      usbd_addInterface(g_usbdl_name_vcom, usbacm_vcomInit, usbacm_vcomEnable, usbacm_vcomHook);
   }
   else
   {
      usbd_addInterface(g_usbdl_name_data, usbacm_dataInit, usbacm_dataEnable, usbacm_dataHook);
      usbd_addInterface(g_usbdl_name_comm, usbacm_commInit, usbacm_commEnable, usbacm_commHook);
   }

   usbd_setDevClass(2, 0, 0, *(const kal_uint16 *)g_usbacm.str_tab);
   usbd_init(1, 1, 1);
}

/**********************************************************
Description : Start the USB device and wait until the host has
              configured it (or the wait times out).
Input       : None
Output      : 1 when configured, 0 otherwise
Assumptions : was sub_FFF046FE (0xFFF046FE).  Kicks the watchdog every
              5000 polls.  On success the line coding is 115200 8N1 and
              the data endpoints are enabled.
***********************************************************/
kal_uint32 usbdl_usbStart(void)
{
   kal_uint32 polls = 0;

   g_usbacm.mode       = (kal_uint8)usbdl_getComMode();
   g_usbd.tx_count     = 0;
   g_usbd.rx_count     = 0;
   g_usbd.state        = USBD_STATE_DEFAULT;
   g_usbacm.configured = 0;
   bl_watchdogKick();
   usbdl_registerAcm(1);

   while ((1 == usbdl_hostAlive()) && (USBD_STATE_CONFIGURED != g_usbd.state))
   {
      polls++;
      usbhw_isr();

      if (5000 == polls)
      {
         bl_watchdogKick();
         polls = 0;
      }
   }

   bl_watchdogKick();

   if (USBD_STATE_CONFIGURED != g_usbd.state)
   {
      return 0;
   }

   g_usbacm.lc_rate   = 115200;
   g_usbacm.lc_format = 0;
   g_usbacm.lc_parity = 0;
   g_usbacm.lc_bits   = 8;
   g_usbacm.opened    = 1;
   usbhw_txEpEnable(*g_usbacm.tx_ep, 1, 0);
   usbhw_rxEpEnable(*g_usbacm.rx_ep, 1, 0);
   return 1;
}

/**********************************************************
Description : Stop the USB device and power the controller down.
Input       : None
Output      : None
Assumptions : was sub_FFF0478E (0xFFF0478E).
***********************************************************/
void usbdl_usbStop(void)
{
   usbdl_evtLog(12, 0);
   usbacm_clearPtrs2();
   usbd_clearInterfaces();
   usbd_clearDevClass();
   usbhw_powerViaTable(0);
   usbdl_hookDown();
   g_usbacm.configured = 0;
}

/**********************************************************
Description : Drop whatever waits in the bulk OUT endpoint.
Input       : None
Output      : None
Assumptions : was sub_FFF047C2 (0xFFF047C2).
***********************************************************/
void usbdl_rxReset(void)
{
   kal_uint32 n = usbhw_rxCount(*g_usbacm.rx_ep);

   if (0 != n)
   {
      usbhw_readFifo(*g_usbacm.rx_ep, (kal_uint16)n, g_usbd.rx_buf);
      usbhw_rxClear(*g_usbacm.rx_ep);
   }

   g_usbd.rx_count = 0;
}

/**********************************************************
Description : Queue a byte for the host; a full 64-byte packet is sent
              at once and waited for.
Input       : value
Output      : None
Assumptions : was sub_FFF047F4 (0xFFF047F4).  Nothing happens unless the
              device is configured.  Event 9 logs the queue length.
***********************************************************/
void usbdl_sendByte(kal_uint32 value)
{
   kal_uint8 ep;

   if (USBD_STATE_CONFIGURED != g_usbd.state)
   {
      return;
   }

   g_usbd.tx_buf[g_usbd.tx_count] = (kal_uint8)value;
   g_usbd.tx_count++;
   usbdl_evtLog(9, g_usbd.tx_count);

   if (64 == g_usbd.tx_count)
   {
      ep = *g_usbacm.tx_ep;
      g_usbacm.tx_done = 0;
      usbhw_writeFifo(ep, 64, g_usbd.tx_buf);
      usbhw_txReady(ep);

      while (0 == g_usbacm.tx_done)
      {
         usbhw_isr();
      }

      g_usbd.tx_count = 0;
   }
}

/**********************************************************
Description : Send the queued bytes and wait until they are gone.
Input       : None
Output      : the device state when not configured, 3 when nothing was
              queued, else the tx-done flag
Assumptions : was sub_FFF04844 (0xFFF04844).  Installed as flush and
              drain of the USB transport.  Event 10 logs the length.
***********************************************************/
kal_int32 usbdl_flush(void)
{
   kal_uint8 ep;
   kal_uint8 done;

   if (USBD_STATE_CONFIGURED != g_usbd.state)
   {
      return g_usbd.state;
   }

   if (0 == g_usbd.tx_count)
   {
      return USBD_STATE_CONFIGURED;
   }

   usbdl_evtLog(10, g_usbd.tx_count);
   ep = *g_usbacm.tx_ep;
   g_usbacm.tx_done = 0;
   usbhw_writeFifo(ep, (kal_uint16)g_usbd.tx_count, g_usbd.tx_buf);
   usbhw_txReady(ep);

   while (0 == (done = g_usbacm.tx_done))
   {
      usbhw_isr();
   }

   g_usbd.tx_count = 0;
   return done;
}

/**********************************************************
Description : Take the next received byte from the buffer.
Input       : out -- receives the byte
Output      : 1 when a byte was taken, 0 when the buffer is empty
Assumptions : was sub_FFF0488C (0xFFF0488C).
***********************************************************/
kal_uint32 usbdl_rxPop(kal_uint8 *out)
{
   kal_uint32 i;

   if (0 == g_usbd.rx_count)
   {
      return 0;
   }

   i = g_usbacm.rx_index++;
   *out = g_usbd.rx_buf[i];

   if (g_usbd.rx_count == i + 1)
   {
      g_usbd.rx_count   = 0;
      g_usbacm.rx_index = 0;
   }

   return 1;
}

/**********************************************************
Description : Wait for a byte from the host.
Input       : None
Output      : the byte
Assumptions : was sub_FFF048BA (0xFFF048BA).  Event 11 logs the
              buffered count.
***********************************************************/
kal_int32 usbdl_recvByteBlocking(void)
{
   kal_uint8 byte = 0;

   while (0 == g_usbd.rx_count)
   {
      usbhw_isr();
   }

   usbdl_evtLog(11, g_usbd.rx_count);
   usbdl_rxPop(&byte);
   return byte;
}

/**********************************************************
Description : Poll once, then take a byte if one is there.
Input       : out
Output      : 1 when a byte was taken, else 0
Assumptions : was sub_FFF048E6 (0xFFF048E6).
***********************************************************/
kal_uint32 usbdl_recvBytePoll(kal_uint8 *out)
{
   usbhw_isr();
   return usbdl_rxPop(out);
}
