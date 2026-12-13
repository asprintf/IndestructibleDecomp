/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_cmd.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Download-protocol command loop and the memory, configuration and UART
 *   command handlers.  Every command byte is echoed before it is handled,
 *   except GET_VERSION (0xFF), which is answered with the BROM version.
 *   Handlers echo their parameters and send 16-bit status words; values of
 *   0xFF and above are errors.
 *
 * Source:
 * -------
 *   ROM 0xFFF08BE8 .. 0xFFF08E53, 0xFFF0930E .. 0xFFF093B5,
 *       0xFFF09640 .. 0xFFF0985F
 *   File name: ours
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_regs.h"
#include "brom_io.h"
#include "brom_log.h"
#include "brom_mpu.h"
#include "brom_range.h"
#include "brom_retry.h"
#include "brom_boot.h"
#include "bl_UART_SW.h"
#include "brom_sec.h"
#include "brom_imghdr.h"
#include "brom_dacmd.h"
#include "brom_cmd.h"
#include "brom_clib.h"
#include "brom_secflow.h"

/**********************************************************
Description : Check [addr, addr + len) against the run-time block list.
Input       : addr, len
Output      : 0 when it touches no blocked range, BROM_ERR_BLOCKED when
              it does, BROM_ERR_BLOCK_TABLE when the list is corrupt, or a
              brom_rangeCheck error (empty / wrapping range)
Assumptions : was sub_FFF08BE8 (0xFFF08BE8).
***********************************************************/
kal_uint32 brom_checkBlockList(kal_uint32 addr, kal_uint32 len)
{
   kal_uint32 count = g_brom_block_count;
   kal_uint32 result;

   if (count >= BROM_BLOCK_MAX)
   {
      return BROM_ERR_BLOCK_TABLE;
   }

   result = brom_rangeCheck(addr, len, g_brom_block_ranges, count);
   if (BROM_STATUS_IS_ERROR(result))
   {
      return result;
   }
   if (BROM_RANGE_FREE != result)
   {
      return BROM_ERR_BLOCKED;
   }

   return 0;
}

/**********************************************************
Description : May the host read or write [addr, addr + len)?
Input       : addr, len, is_read -- nonzero for a read
Output      : a value below 0xFF when allowed, otherwise an error
Assumptions : was sub_FFF08C0E (0xFFF08C0E).  Order of checks: the ROM
              range table (mask 0x19F) must report no overlap, then
              brom_imgCheckRange, then (writes only) the block list.  A block
              list error is reported as BROM_ERR_WRITE_BLOCKED.
***********************************************************/
kal_uint32 brom_checkAccess(kal_uint32 addr, kal_uint32 len, kal_int32 is_read)
{
   kal_uint32 result;

   result = brom_rangeCheckAll(addr, len, BROM_RANGE_MASK_ACCESS);
   if (BROM_STATUS_IS_ERROR(result))
   {
      return result;
   }
   if (BROM_RANGE_FREE != result)
   {
      return is_read ? BROM_ERR_READ_DENIED : BROM_ERR_WRITE_DENIED;
   }

   result = brom_imgCheckRange(addr, len);
   if (BROM_STATUS_IS_ERROR(result))
   {
      return is_read ? BROM_ERR_READ_CHECK : BROM_ERR_WRITE_CHECK;
   }
   if (is_read)
   {
      return result;
   }

   result = brom_checkBlockList(addr, len);
   if (BROM_STATUS_IS_ERROR(result))
   {
      return BROM_ERR_WRITE_BLOCKED;
   }

   return result;
}

/**********************************************************
Description : WRITE16 / WRITE16_NO_ECHO / WRITE32 command.
              Protocol: addr (u32, echoed), count (u32, echoed), status
              (u16) when the checks pass, then count values (each echoed
              when `echo`), then the final status (u16).
Input       : is16 -- nonzero for halfwords, echo -- echo every value
Output      : the status
Assumptions : was sub_FFF08C6C (0xFFF08C6C).  Writes into regions of
              mask 0x60 keep only the low byte of each halfword.  A failed
              check sends the status once; a completed write sends it twice.
***********************************************************/
kal_uint32 brom_cmdWrite(kal_int32 is16, kal_int32 echo)
{
   kal_int32 byte_only = 0;
   kal_uint32 addr;
   kal_uint32 count;
   kal_uint32 len;
   kal_uint32 status;
   kal_uint32 value;
   kal_uint32 i;

   g_brom_cmd_wrote = 1;
   addr = brom_recvWord32();
   brom_sendWord32(addr, 1);
   count = brom_recvWord32();
   brom_sendWord32(count, 1);

   do
   {
      if (0 == count)
      {
         status = BROM_ERR_WRITE_EMPTY;
         break;
      }

      status = BROM_ERR_WRITE_TOO_LONG;
      if (is16)
      {
         if (0 != (addr & 1))
         {
            status = BROM_ERR_WRITE16_ALIGN;
            break;
         }
         if (count >= 0x80000000)
         {
            break;
         }
         len = count << 1;
      }
      else
      {
         if (0 != (addr & 3))
         {
            status = BROM_ERR_WRITE32_ALIGN;
            break;
         }
         if (count >= 0x40000000)
         {
            break;
         }
         len = count << 2;
      }

      status = brom_checkAccess(addr, len, 0);
      if (BROM_STATUS_IS_ERROR(status))
      {
         break;
      }
      status = brom_rangeCheckAll(addr, len, BROM_RANGE_MASK_BYTEONLY);
      if (BROM_STATUS_IS_ERROR(status))
      {
         break;
      }
      if (BROM_RANGE_FREE != status)
      {
         byte_only = 1;
      }
      brom_sendWord16((kal_uint16)status, 1);

      if (is16)
      {
         for (i = 0; i < count; i++)
         {
            value = brom_recvWord16();
            if (echo)
            {
               brom_sendWord16((kal_uint16)value, 1);
            }
            if (byte_only)
            {
               value &= 0xFF;
            }
            ((volatile kal_uint16 *)addr)[i] = (kal_uint16)value;
         }
      }
      else
      {
         for (i = 0; i < count; i++)
         {
            value = brom_recvWord32();
            if (echo)
            {
               brom_sendWord32(value, 1);
            }
            if (byte_only)
            {
               value &= 0x00FF00FF;
            }
            ((volatile kal_uint32 *)addr)[i] = value;
         }
      }
   } while (0);

   brom_sendWord16((kal_uint16)status, 1);
   return status;
}

/**********************************************************
Description : READ16 / READ32 / LEGACY_READ command.
              Protocol: addr (u32, echoed), count (u32, echoed), status
              (u16), count values, status (u16).  The legacy form sends no
              status words.
Input       : is16 -- nonzero for halfwords, legacy -- no status words
Output      : the status
Assumptions : was sub_FFF08D90 (0xFFF08D90).  The values are sent without
              flushing; g_brom_io.drain (no NULL check) follows them.
***********************************************************/
kal_uint32 brom_cmdRead(kal_int32 is16, kal_int32 legacy)
{
   kal_uint32 addr;
   kal_uint32 count;
   kal_uint32 len;
   kal_uint32 status;
   kal_uint32 i;

   addr = brom_recvWord32();
   brom_sendWord32(addr, 1);
   count = brom_recvWord32();
   brom_sendWord32(count, 1);

   do
   {
      if (0 == count)
      {
         status = BROM_ERR_READ_EMPTY;
         break;
      }

      status = BROM_ERR_READ_TOO_LONG;
      if (is16)
      {
         if (0 != (addr & 1))
         {
            status = BROM_ERR_READ16_ALIGN;
            break;
         }
         if (count >= 0x80000000)
         {
            break;
         }
         len = count << 1;
      }
      else
      {
         if (0 != (addr & 3))
         {
            status = BROM_ERR_READ32_ALIGN;
            break;
         }
         if (count >= 0x40000000)
         {
            break;
         }
         len = count << 2;
      }

      status = brom_checkAccess(addr, len, 1);
      if (BROM_STATUS_IS_ERROR(status))
      {
         break;
      }
      if (!legacy)
      {
         brom_sendWord16((kal_uint16)status, 1);
      }

      if (is16)
      {
         for (i = 0; i < count; i++)
         {
            brom_sendWord16(((const volatile kal_uint16 *)addr)[i], 0);
         }
      }
      else
      {
         for (i = 0; i < count; i++)
         {
            brom_sendWord32(((const volatile kal_uint32 *)addr)[i], 0);
         }
      }
      g_brom_io.drain();
   } while (0);

   if (!legacy)
   {
      brom_sendWord16((kal_uint16)status, 1);
   }
   return status;
}

/**********************************************************
Description : GET_ME_ID command: length (u32), 16 ID bytes, status (u16).
Input       : None
Output      : 0
Assumptions : was sub_FFF0930E (0xFFF0930E).
***********************************************************/
kal_uint32 brom_cmdGetMeId(void)
{
   brom_sendWord32(BROM_ME_ID_LEN, 1);
   brom_ioWriteBuf(g_brom_me_id, BROM_ME_ID_LEN, 0);
   brom_sendWord16(0, 1);
   return 0;
}

/**********************************************************
Description : GET_TARGET_CONFIG command: configuration bits (u32), status (u16).
Input       : None
Output      : 0
Assumptions : was sub_FFF09358 (0xFFF09358).  Bit 4 needs brom_secCfgActive
              true and brom_rcValid false.  The callees are evaluated in
              this order.
***********************************************************/
kal_uint32 brom_cmdGetTargetConfig(void)
{
   kal_uint32 cfg = 0;

   if (0 != brom_secSbc())
   {
      cfg = BROM_CFG_SBC;
   }
   if (0 != brom_secSla())
   {
      cfg |= BROM_CFG_SLA;
   }
   if (0 != brom_secDaa())
   {
      cfg |= BROM_CFG_DAA;
   }
   if ((0 != brom_secCfgActive()) && (0 == brom_rcValid()))
   {
      cfg |= BROM_CFG_BIT4;
   }
   if (0 != brom_eppParamPresent(0))
   {
      cfg |= BROM_CFG_BIT3;
   }

   brom_sendWord32(cfg, 1);
   brom_sendWord16(0, 1);
   return 0;
}

/**********************************************************
Description : UART1_LOG_EN command: store the "UART1_EN" signature (checked
              by the boot code), status (u16).
Input       : None
Output      : 0
Assumptions : was sub_FFF09640 (0xFFF09640).
***********************************************************/
kal_uint32 brom_cmdUart1LogEn(void)
{
   g_brom_uart1_sig[0] = BROM_SIG_UART;
   g_brom_uart1_sig[1] = BROM_SIG_1_EN;
   brom_sendWord16(0, 1);
   return 0;
}

/**********************************************************
Description : SET_BAUD command: baud (u32, echoed), status (u16); when
              valid the UART is reprogrammed after the status has left.
Input       : None
Output      : 0, or BROM_ERR_BAUD outside 110 .. 921600
Assumptions : was sub_FFF0965A (0xFFF0965A).  The FIFO control register
              is written twice afterwards (0x93, then 0x95).
***********************************************************/
kal_uint32 brom_cmdSetBaud(void)
{
   kal_uint32 baud;

   baud = brom_recvWord32();
   brom_sendWord32(baud, 1);

   if ((baud < BROM_BAUD_MIN) || (baud > BROM_BAUD_MAX))
   {
      brom_sendWord16(BROM_ERR_BAUD, 1);
      return BROM_ERR_BAUD;
   }

   brom_sendWord16(0, 1);
   bl_uartWaitTxEmpty();
   bl_uartSetBaud(brom_uartClock(), baud);
   DRV_WriteReg8(BROM_UART_FCR, 0x93);
   DRV_WriteReg8(BROM_UART_FCR, 0x95);
   return 0;
}

/**********************************************************
Description : Command 0xDD: log length (u32), then the log buffer itself.
Input       : None
Output      : 0
Assumptions : was sub_FFF096AA (0xFFF096AA).  Name [guess].
***********************************************************/
kal_uint32 brom_cmdGetBromLog(void)
{
   brom_sendWord32(g_brom_log_len, 1);
   brom_logFlush();
   return 0;
}

/**********************************************************
Description : Reset the command state before the loop starts.
Input       : None
Output      : None
Assumptions : was sub_FFF096BE (0xFFF096BE).
***********************************************************/
void brom_cmdInit(void)
{
   __rt_memclr_w((void *)BROM_CMD_STATE_ADDR, BROM_CMD_STATE_SIZE);
   brom_mpuRestartOpenAddr0();
   brom_secInit();
   brom_retryDisable();
}

/**********************************************************
Description : The download command loop.  Never returns.
Input       : None
Output      : None
Assumptions : was sub_FFF096D8 (0xFFF096D8).  Unknown command bytes are
              echoed and otherwise ignored (0xDE and 0xDF included).
              After the commands that can change the security state the
              protection is re-armed (brom_mpuModeBIfOn_1B2).
***********************************************************/
void brom_commandLoop(void)
{
   kal_uint8 cmd;

   brom_cmdInit();

   for (;;)
   {
      cmd = brom_recvByte();
      if (BROM_CMD_GET_VERSION == cmd)
      {
         brom_sendByte(BROM_VERSION, 1);
         continue;
      }
      brom_sendByte(cmd, 1);

      switch (cmd)
      {
         case BROM_CMD_READ16:            brom_cmdRead(1, 0);         break;
         case BROM_CMD_LEGACY_READ:       brom_cmdRead(1, 1);         break;
         case BROM_CMD_READ32:            brom_cmdRead(0, 0);         break;
         case BROM_CMD_WRITE16:           brom_cmdWrite(1, 1);        break;
         case BROM_CMD_WRITE16_NO_ECHO:   brom_cmdWrite(1, 0);        break;
         case BROM_CMD_WRITE32:           brom_cmdWrite(0, 1);        break;
         case BROM_CMD_JUMP_DA:           brom_cmdJumpDa();           break;
         case BROM_CMD_JUMP_BL:           brom_cmdJumpBl();           break;
         case BROM_CMD_SEND_DA:           brom_cmdSendDa();           break;
         case BROM_CMD_GET_TARGET_CONFIG: brom_cmdGetTargetConfig();  break;
         case BROM_CMD_SEND_EPP:          brom_cmdSendEpp();          break;
         case BROM_CMD_SET_BAUD:          brom_cmdSetBaud();          break;
         case BROM_CMD_GET_BROM_LOG:      brom_cmdGetBromLog();       break;
         case BROM_CMD_GET_ME_ID:         brom_cmdGetMeId();          break;
         case BROM_CMD_SEND_AUTH:         brom_cmdSendAuth();         break;
         case BROM_CMD_UNK_E3:            brom_cmdE3();               break;
         case BROM_CMD_UNK_E4:            brom_cmdE4();               break;
         case BROM_CMD_UNK_E6:            brom_cmdE6();               break;
         case BROM_CMD_UNK_DA:
            brom_cmdResvBuf();
            brom_mpuModeBIfOn_1B2();
            break;
         case BROM_CMD_UNK_88:
            brom_cmd88();
            brom_mpuModeBIfOn_1B2();
            break;
         case BROM_CMD_UART1_LOG_EN:
            brom_cmdUart1LogEn();
            brom_mpuModeBIfOn_1B2();
            break;
         case BROM_CMD_SEND_CERT:
            brom_cmdSendCert();
            brom_mpuModeBIfOn_1B2();
            break;
         case BROM_CMD_UNK_E5:
            brom_cmdE5();
            brom_mpuModeBIfOn_1B2();
            break;
         default:
            break;
      }
   }
}
