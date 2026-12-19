/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_cmd.c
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
 *   ROM 0xFFF08BE8 .. 0xFFF0985F, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_regs.h"
#include "br_io.h"
#include "br_log.h"
#include "br_mpu.h"
#include "br_range.h"
#include "br_retry.h"
#include "br_boot.h"
#include "bl_UART_SW.h"
#include "br_sec.h"
#include "br_GFH.h"
#include "br_imgrange.h"
#include "br_dacmd.h"
#include "br_cmd.h"
#include "br_clib.h"
#include "br_secflow.h"
#include "br_sw_types.h"
#include "br_bootimg.h"

/* This object's data, at 0x7000456C in SRAM (tools/build.py places it; the
 * code reaches every item from one base address).  [dump] addresses */
kal_uint8         g_brom_cmd_wrote;                /* 0x7000456C */
kal_uint8         g_brom_cert_done;                /* 0x7000456D */
kal_uint8         g_brom_auth_done;                /* 0x7000456E */
kal_uint8         g_brom_cmd88_done;               /* 0x7000456F */
kal_uint8         g_brom_e3_done;                  /* 0x70004570 */
kal_uint8         g_brom_e5_done;                  /* 0x70004571 */
kal_uint8         g_brom_epp_done;                 /* 0x70004572 */
brom_cmd_state_t  g_brom_cmd_state;                /* 0x70004574 */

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
      if (is_read)
      {
         return BROM_ERR_READ_DENIED;
      }

      return BROM_ERR_WRITE_DENIED;
   }

   result = brom_imgCheckRange(addr, len);
   if (BROM_STATUS_IS_ERROR(result))
   {
      if (is_read)
      {
         return BROM_ERR_READ_CHECK;
      }

      return BROM_ERR_WRITE_CHECK;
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
   kal_uint32 addr;
   kal_uint32 count;
   kal_uint32 len;
   kal_uint32 status;
   kal_uint32 value;
   kal_uint32 i;
   kal_int32 byte_only = 0;
   kal_uint16 v16;
   volatile kal_uint16 *p16;
   volatile kal_uint32 *p32;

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

      if (is16)
      {
         status = BROM_ERR_WRITE_TOO_LONG;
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
         status = BROM_ERR_WRITE_TOO_LONG;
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
            v16 = brom_recvWord16();
            if (echo)
            {
               brom_sendWord16(v16, 1);
            }
            p16 = &((volatile kal_uint16 *)addr)[i];
            if (byte_only)
            {
               v16 &= 0xFF;
            }
            *p16 = v16;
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
            p32 = &((volatile kal_uint32 *)addr)[i];
            if (byte_only)
            {
               value &= 0x00FF00FF;
            }
            *p32 = value;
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
              flushing; g_brom_io_drain (no NULL check) follows them.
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
      g_brom_io_drain();
   } while (0);

   if (!legacy)
   {
      brom_sendWord16((kal_uint16)status, 1);
   }
   return status;
}
/**********************************************************
Description : Command 0xDA: read or write one of two small buffers in
              the reserved area at 0x70002000.
Input       : None (host sends flags, offset, length)
Output      : status (also sent)
Assumptions : was sub_FFF08E54 (0xFFF08E54).  Flag bit 0: the host
              writes (and the "wrote" flag is set), else the buffer is
              sent; bit 1: the 44-byte buffer at 0x70002004, else the
              16 bytes at 0x70002030.  A zero status is sent before the
              data and once more at the end.
***********************************************************/
kal_uint32 brom_cmdResvBuf(void)
{
   kal_uint32 flags;
   kal_uint32 off;
   kal_uint32 status = 0;
   kal_uint32 len;
   kal_uint32 size;
   kal_uint8 *buf;
   kal_int32  to_host = 1;

   flags = brom_recvWord32();
   brom_sendWord32(flags, 1);
   off = brom_recvWord32();
   brom_sendWord32(off, 1);
   len = brom_recvWord32();
   brom_sendWord32(len, 1);

   if (0 != (flags & 1))
   {
      to_host = 0;
      g_brom_cmd_wrote = 1;
   }

   if (0 != (flags & 2))
   {
      buf  = (kal_uint8 *)&g_brom_resv[1];          /* after the signature */
      size = g_brom_scratch - (kal_uint8 *)g_brom_resv - 4;
   }
   else
   {
      buf  = g_brom_scratch;
      size = g_brom_scratch_end - g_brom_scratch;
   }

   if (size <= off)
   {
      status = BROM_ERR_RESV_OFFSET;
   }
   else if ((0 == len) || (size < len))
   {
      status = BROM_ERR_RESV_LENGTH;
   }
   else if (off + len > size)
   {
      status = BROM_ERR_RESV_END;
   }
   else
   {
      brom_sendWord16(0, 1);

      if (0 != to_host)
      {
         brom_ioWriteBuf(buf + off, len, 0);
      }
      else
      {
         brom_ioReadBuf(buf + off, len, 0);
      }
   }

   brom_sendWord16((kal_uint16)status, 1);
   return status;
}
/**********************************************************
Description : JUMP_BL: start the boot image found earlier.
Input       : None
Output      : None (does not return: the boot fails if the jump comes back)
Assumptions : was sub_FFF08F02 (0xFFF08F02).  Sends the boot status
              first.  Refused (0x1D0D) when SLA is on, the host is not
              authenticated and something was written; refused (0x1D0B)
              when the authentication record forbids it (flag 0x2).
***********************************************************/
void brom_cmdJumpBl(void)
{
   kal_uint32 status;
   kal_uint32 entry;

   brom_sendWord16((kal_uint16)g_brom_status, 1);
   if ((0 != brom_secSla()) && (0 == g_brom_auth_ok) && (0 != g_brom_cmd_wrote))
   {
      status = BROM_ERR_NOT_AUTHED;
   }
   else if ((0 != g_brom_sec_auth) && (0 != (BROM_SEC_AUTH_FLAGS(g_brom_sec_auth) & 2)))
   {
      status = BROM_ERR_JUMP_BL_DENIED;
   }
   else
   {
      status = brom_bootImgEntry(&entry);

      if (status < 0xFF)
      {
         brom_sendWord16((kal_uint16)status, 1);
         brom_jumpViaTable(entry, 1);
      }
   }

   brom_sendWord16((kal_uint16)status, 1);
   brom_bootFail(0);
}
/**********************************************************
Description : Is `addr` inside one of the downloaded agent blocks (not
              counting their signatures)?
Input       : addr
Output      : 0, 0x1D16 (nothing downloaded), 0x1D17 (block count not
              the one the authentication record asks for), 0x1D0F (not
              inside)
Assumptions : was sub_FFF08FA0 (0xFFF08FA0).
***********************************************************/
kal_uint32 brom_daCheckJump(kal_uint32 addr)
{
   kal_uint32 n = g_brom_block_count;
   kal_uint32 i;
   kal_uint32 start;
   kal_uint32 last;
   kal_uint8 *auth;

   if (0 == n)
   {
      return BROM_ERR_DA_NONE;
   }

   auth = g_brom_sec_auth;

   if ((0 != auth) && (0 != (BROM_SEC_AUTH_FLAGS(auth) & 1)) && (BROM_SEC_AUTH_BLOCKS(auth) != n))
   {
      return BROM_ERR_DA_COUNT;
   }

   for (i = 0; i < n; i++)
   {
      start = g_brom_da_blocks[i].addr;
      last  = g_brom_da_blocks[i].code_end - 1;

      if ((start <= addr) && (last >= addr))
      {
         return 0;
      }
   }

   return BROM_ERR_DA_JUMP;
}
/**********************************************************
Description : JUMP_DA: jump into a downloaded agent.
Input       : None (host sends the address)
Output      : None (does not return)
Assumptions : was sub_FFF08FEE (0xFFF08FEE).
***********************************************************/
void brom_cmdJumpDa(void)
{
   kal_uint32 addr;
   kal_uint32 status;

   addr = brom_recvWord32();
   brom_sendWord32(addr, 1);

   if ((0 != brom_secSla()) && (0 == g_brom_auth_ok))
   {
      status = BROM_ERR_NOT_AUTHED;
   }
   else
   {
      status = brom_daCheckJump(addr);

      if (status < 0xFF)
      {
         brom_sendWord16((kal_uint16)status, 1);
         brom_jumpViaTable(addr, 0);
      }
   }

   brom_sendWord16((kal_uint16)status, 1);
   brom_bootFail(0);
}
/**********************************************************
Description : Check the arguments of SEND_DA.
Input       : addr, len, sig_len
Output      : the brom_rangeCheckAll result (1) when fine, else 0x1D11
              (odd address), 0x1D13 (no data), 0x1D14 (not longer than
              the signature), 0x1D15 (no signature while DAA is on),
              0x1D12 (outside the allowed memory) or a range error
Assumptions : was sub_FFF09044 (0xFFF09044).
***********************************************************/
kal_uint32 brom_daCheckArgs(kal_uint32 addr, kal_uint32 len, kal_uint32 sig_len)
{
   kal_uint32 r;

   if (0 != (addr & 1))
   {
      return BROM_ERR_DA_ALIGN;
   }

   if (0 == len)
   {
      return BROM_ERR_DA_EMPTY;
   }

   if (len <= sig_len)
   {
      return BROM_ERR_DA_SHORT;
   }

   if ((0 == sig_len) && (0 != brom_secDaa()))
   {
      return BROM_ERR_DA_UNSIGNED;
   }

   r = brom_rangeCheckAll(addr, len, BROM_RANGE_MASK_ACCESS);

   if ((r >= 0xFF) || (1 == r))
   {
      return r;
   }

   return BROM_ERR_DA_RANGE;
}
/**********************************************************
Description : Record a downloaded agent block.
Input       : addr, len, sig_len
Output      : 0, or 0x1D10 when 10 blocks are already recorded
Assumptions : was sub_FFF09094 (0xFFF09094).  Also appends [addr,
              addr + len) to the block list the memory commands check.
***********************************************************/
kal_uint32 brom_daAddBlock(kal_uint32 addr, kal_uint32 len, kal_uint32 sig_len)
{
   kal_uint32 code_end = addr + len - sig_len;
   kal_uint32 n = g_brom_cmd_state.block_count;

   if (n >= BROM_BLOCK_MAX)
   {
      return BROM_ERR_DA_FULL;
   }

   g_brom_cmd_state.da_blocks[n].addr     = addr;
   g_brom_cmd_state.da_blocks[n].len      = len;
   g_brom_cmd_state.da_blocks[n].code_end = code_end;
   g_brom_cmd_state.da_blocks[n].sig_len  = sig_len;
   g_brom_cmd_state.block_ranges[n].start = addr;
   g_brom_cmd_state.block_ranges[n].end   = addr + len;
   g_brom_cmd_state.block_count = g_brom_cmd_state.block_count + 1;

   return 0;
}
/**********************************************************
Description : SEND_DA: receive a download agent block.
Input       : None (host sends address, length, signature length)
Output      : None; when a check after the download fails the data is
              overwritten with 0x44, and any failure ends in brom_bootFail
Assumptions : was sub_FFF090C8 (0xFFF090C8).  Loaded images are scrubbed
              first (brom_imgScrub, result to the boot status).  With DAA
              on, brom_daBlockCheck checks the block (0x7017 without an
              authentication record).
***********************************************************/
void brom_cmdSendDa(void)
{
   kal_uint32 addr;
   kal_uint32 len;
   kal_uint32 sig_len;
   kal_uint32 status;

   addr = brom_recvWord32();
   brom_sendWord32(addr, 1);
   len = brom_recvWord32();
   brom_sendWord32(len, 1);
   sig_len = brom_recvWord32();
   brom_sendWord32(sig_len, 1);

   if ((0 != brom_secSla()) && (0 == g_brom_auth_ok))
   {
      status = BROM_ERR_NOT_AUTHED;
      goto fail;
   }

   status = brom_daCheckArgs(addr, len, sig_len);

   if (status >= 0xFF)
   {
      goto fail;
   }

   status = brom_checkBlockList(addr, len);

   if (status >= 0xFF)
   {
      goto fail;
   }

   g_brom_status = brom_imgScrub();
   brom_sendWord16((kal_uint16)status, 1);
   brom_ioReadBuf((kal_uint8 *)addr, len, 1);
   brom_mpuModeBIfOn_1E2();

   if (0 != brom_secDaa())
   {
      if (0 == g_brom_sec_auth)
      {
         status = BROM_ERR_NO_AUTH_RECORD;
         goto wipe;
      }

      status = brom_daBlockCheck(g_brom_block_count, addr, len, sig_len);

      if (status >= 0xFF)
      {
         goto wipe;
      }
   }

   status = brom_daAddBlock(addr, len, sig_len);

   if (status >= 0xFF)
   {
      goto wipe;
   }

   brom_sendWord16((kal_uint16)status, 1);
   return;

wipe:
   __rt_memset((void *)addr, 0x44, len);
fail:
   brom_sendWord16((kal_uint16)status, 1);
   brom_bootFail(0);
}
/**********************************************************
Description : SEND_CERT: receive a certificate (once).
Input       : None (host sends the length, at most 0x400)
Output      : status (also sent)
Assumptions : was sub_FFF091A8 (0xFFF091A8).  Stored at 0x70002940 and
              checked by brom_certCheck.  Status word 2 is cleared at the
              end.
***********************************************************/
kal_uint32 brom_cmdSendCert(void)
{
   kal_uint32 len;
   kal_uint32 status;

   len = brom_recvWord32();
   brom_sendWord32(len, 1);

   if (0 != g_brom_cert_done)
   {
      status = BROM_ERR_ALREADY;
   }
   else
   {
      g_brom_cert_done = 1;
      status = brom_certLenCheck(len);

      if (status < 0xFF)
      {
         brom_sendWord16((kal_uint16)status, 1);
         brom_ioReadBuf(g_brom_cert_buf, len, 1);
         status = brom_certCheck((kal_uint32)g_brom_cert_buf);
      }
   }

   brom_sendWord16((kal_uint16)status, 1);
   brom_clearStatus(2);
   return status;
}
/**********************************************************
Description : SEND_AUTH: receive an authentication file (once).
Input       : None (host sends the length, at most 0x900)
Output      : status (also sent)
Assumptions : was sub_FFF0920A (0xFFF0920A).  Stored at 0x70002D40 and
              checked by brom_authCheck.
***********************************************************/
kal_uint32 brom_cmdSendAuth(void)
{
   kal_uint32 len;
   kal_uint32 status;

   len = brom_recvWord32();
   brom_sendWord32(len, 1);

   if (0 != g_brom_auth_done)
   {
      status = BROM_ERR_ALREADY;
   }
   else
   {
      g_brom_auth_done = 1;
      status = brom_authLenCheck(len);

      if (status < 0xFF)
      {
         brom_sendWord16((kal_uint16)status, 1);
         brom_ioReadBuf(g_brom_auth_buf, len, 1);
         status = brom_authCheck((kal_uint32)g_brom_auth_buf);
      }
   }

   brom_sendWord16((kal_uint16)status, 1);
   brom_clearStatus(2);
   return status;
}
/**********************************************************
Description : Command 0x88: after a 4-byte magic (c4 08 11 a9, each byte
              echoed), receive an image and have it checked (once).
Input       : None
Output      : None
Assumptions : was sub_FFF0926C (0xFFF0926C).  Sets the "wrote" flag even
              when refused.  A wrong magic byte ends the command silently.
              Checks: brom_agbdRangeCheck (range), brom_agbdRun (content); a
              failure ends in brom_bootFail.
***********************************************************/
void brom_cmd88(void)
{
   kal_uint8  magic[4];
   kal_uint32 i;
   kal_uint8  b;
   kal_uint32 addr;
   kal_uint32 len;
   kal_uint32 status;

   __rt_memcpy(magic, (const void *)BROM_CMD88_MAGIC, 4);
   g_brom_cmd_wrote = 1;

   if (0 != g_brom_cmd88_done)
   {
      return;
   }

   g_brom_cmd88_done = 1;

   for (i = 0; i < 4; i++)
   {
      b = brom_recvByte();
      brom_sendByte(b, 1);

      if (magic[i] != b)
      {
         return;
      }
   }

   addr = brom_recvWord32();
   brom_sendWord32(addr, 1);
   len = brom_recvWord32();
   brom_sendWord32(len, 1);
   status = brom_agbdRangeCheck(addr, len);

   if (status < 0xFF)
   {
      brom_sendWord16((kal_uint16)status, 1);
      brom_ioReadBuf((kal_uint8 *)addr, len, 1);
      brom_mpuModeBIfOn_1E2();
      status = brom_agbdRun(addr);

      if (status < 0xFF)
      {
         brom_sendWord16((kal_uint16)status, 1);
         return;
      }
   }

   brom_sendWord16((kal_uint16)status, 1);
   brom_bootFail(0);
}
/**********************************************************
Description : GET_ME_ID command: length (u32), 16 ID bytes, status (u16).
Input       : None
Output      : 0
Assumptions : was sub_FFF0930E (0xFFF0930E).
***********************************************************/
kal_uint32 brom_cmdGetMeId(void)
{
   kal_uint32 status = 0;

   brom_sendWord32(BROM_ME_ID_LEN, 1);
   brom_ioWriteBuf(g_brom_me_id, BROM_ME_ID_LEN, 0);
   brom_sendWord16(0, 1);
   return status;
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
   kal_uint32 cfg    = 0;
   kal_uint32 status = 0;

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
   return status;
}
/**********************************************************
Description : Command 0xE3: authenticate the host (once): send a
              challenge, receive a signature of the key length (128 or
              256 bytes) and check it.
Input       : None
Output      : status (also sent); success sets the authenticated flag
Assumptions : was sub_FFF093B6 (0xFFF093B6).  Only while SLA is on and
              the host is not yet authenticated (else 0x1D0D).  0x1D0C:
              already tried; 0x7017: no authentication record; 0x7044:
              key length not 128/256; 0x7045/0x7046: signature length
              differs.  Challenge from brom_authChallenge, check by
              brom_authResponse.  [guess] meaning.
***********************************************************/
kal_uint32 brom_cmdE3(void)
{
   kal_uint8 *chal;
   kal_uint32 chal_len;
   kal_uint8  sig[256];
   kal_uint32 keylen;
   kal_uint32 n;
   kal_uint32 status;
   kal_uint8 *auth;

   if ((0 == brom_secSla()) || (0 != g_brom_auth_ok))
   {
      status = BROM_ERR_NOT_AUTHED;
   }
   else if (0 != g_brom_e3_done)
   {
      status = BROM_ERR_ALREADY;
   }
   else
   {
      g_brom_e3_done = 1;
      auth = g_brom_sec_auth;

      if (0 == auth)
      {
         status = BROM_ERR_NO_AUTH_RECORD;
      }
      else
      {
         keylen = 2 * BROM_SEC_AUTH_KEYLEN(auth);

         if ((128 != keylen) && (256 != keylen))
         {
            status = BROM_ERR_E3_KEYLEN;
         }
         else
         {
            brom_sendWord16(0, 1);
            status = brom_authChallenge(&chal, &chal_len);
            brom_sendWord32(chal_len, 1);
            brom_ioWriteBuf(chal, chal_len, 0);
            n = brom_recvWord32();
            brom_sendWord32(n, 1);

            if (keylen != n)
            {
               if (128 == keylen)
               {
                  status = BROM_ERR_E3_SIG128;
               }
               else if (256 == keylen)
               {
                  status = BROM_ERR_E3_SIG256;
               }
            }
            else
            {
               brom_sendWord16((kal_uint16)status, 1);
               brom_ioReadBuf(sig, n, 0);
               status = brom_authResponse(sig, n);

               if (status < 0xFF)
               {
                  g_brom_auth_ok = 1;
               }
            }
         }
      }
   }

   brom_sendWord16((kal_uint16)status, 1);
   return status;
}
/**********************************************************
Description : Command 0xE4: send a 4-byte value from brom_counterInit.
Input       : None
Output      : status (also sent)
Assumptions : was sub_FFF0948A (0xFFF0948A).  Sends status, length 4,
              the value.  [unknown] meaning.
***********************************************************/
kal_uint32 brom_cmdE4(void)
{
   kal_uint32 value;
   kal_uint32 status;

   status = brom_counterInit(&value);

   if (status < 0xFF)
   {
      brom_sendWord16((kal_uint16)status, 1);
      brom_sendWord32(4, 1);
      brom_ioWriteBuf((const kal_uint8 *)&value, 4, 0);
   }
   else
   {
      brom_sendWord16((kal_uint16)status, 1);
   }

   brom_clearStatus(2);
   return status;
}
/**********************************************************
Description : Command 0xE5: receive a block (once, at most 0x420 bytes)
              to 0x70003640 and have brom_rcLoad check it.
Input       : None
Output      : status (also sent)
Assumptions : was sub_FFF094CA (0xFFF094CA).  [unknown] meaning.
***********************************************************/
kal_uint32 brom_cmdE5(void)
{
   kal_uint32 len;
   kal_uint32 status;

   len = brom_recvWord32();
   brom_sendWord32(len, 1);

   if (0 != g_brom_e5_done)
   {
      status = BROM_ERR_ALREADY;
   }
   else
   {
      g_brom_e5_done = 1;
      status = brom_rcLenCheck(len);

      if (status < 0xFF)
      {
         brom_sendWord16((kal_uint16)status, 1);
         brom_ioReadBuf(g_brom_e5_buf, len, 1);
         status = brom_rcLoad((kal_uint32)g_brom_e5_buf, 1);
      }
   }

   brom_sendWord16((kal_uint16)status, 1);
   brom_clearStatus(2);
   return status;
}
/**********************************************************
Description : Command 0xE6: send 48 bytes and a word from brom_rcGet.
Input       : None
Output      : status
Assumptions : was sub_FFF0952C (0xFFF0952C).  On success the status is
              sent twice: first the callee's, then 0 after the data.
***********************************************************/
kal_uint32 brom_cmdE6(void)
{
   kal_uint32 status;
   kal_uint8 *data;
   kal_uint32 word;

   status = brom_rcGet(&data, &word);

   if (status < 0xFF)
   {
      brom_sendWord16((kal_uint16)status, 1);
      status = 0;
      brom_sendWord32(48, 1);
      brom_ioWriteBuf(data, 48, 0);
      brom_sendWord32(word, 1);
   }

   brom_sendWord16((kal_uint16)status, 1);
   return status;
}
/**********************************************************
Description : SEND_EPP: receive an EPP image (once) and have it run or
              checked by brom_eppRun.
Input       : None (host sends address, length, two more words)
Output      : status (also sent); on success a result word follows
Assumptions : was sub_FFF09570 (0xFFF09570).  Loaded images are scrubbed
              first; the transport is drained before the check.
***********************************************************/
kal_uint32 brom_cmdSendEpp(void)
{
   kal_uint32 addr;
   kal_uint32 len;
   kal_uint32 arg3;
   kal_uint32 arg4;
   kal_uint32 out;
   kal_uint32 status;

   addr = brom_recvWord32();
   brom_sendWord32(addr, 1);
   len = brom_recvWord32();
   brom_sendWord32(len, 1);
   arg3 = brom_recvWord32();
   brom_sendWord32(arg3, 1);
   arg4 = brom_recvWord32();
   brom_sendWord32(arg4, 1);

   if ((0 != brom_secSla()) && (0 == g_brom_auth_ok))
   {
      status = BROM_ERR_NOT_AUTHED;
   }
   else if (0 != g_brom_epp_done)
   {
      status = BROM_ERR_ALREADY;
   }
   else
   {
      g_brom_epp_done = 1;
      status = brom_eppRangeCheck(addr, len, arg3, arg4);

      if (status < 0xFF)
      {
         g_brom_status = brom_imgScrub();
         brom_sendWord16((kal_uint16)status, 1);
         brom_ioReadBuf((kal_uint8 *)addr, len, 1);
         brom_mpuModeBIfOn_1E2();
         g_brom_io_drain();
         status = brom_eppRun(addr, len, arg3, arg4, &out);

         if (status < 0xFF)
         {
            brom_sendWord16((kal_uint16)status, 1);
            brom_sendWord32(out, 1);
            goto done;
         }
      }
   }

   brom_sendWord16((kal_uint16)status, 1);
done:
   return status;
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
   kal_uint32 status = 0;

   g_brom_uart1_sig[0] = BROM_SIG_UART;
   g_brom_uart1_sig[1] = BROM_SIG_1_EN;
   brom_sendWord16(0, 1);
   return status;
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
   kal_uint32 status = 0;

   baud = brom_recvWord32();
   brom_sendWord32(baud, 1);

   if ((baud < BROM_BAUD_MIN) || (baud > BROM_BAUD_MAX))
   {
      brom_sendWord16(status = BROM_ERR_BAUD, 1);
done:
      return status;
   }

   brom_sendWord16(0, 1);
   bl_uartWaitTxEmpty();
   bl_uartSetBaud(brom_uartClock(), baud);
   DRV_WriteReg8(BROM_UART_FCR, 0x93);
   DRV_WriteReg8(BROM_UART_FCR, 0x95);
   goto done;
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
   __rt_memclr_w(&g_brom_cmd_state, sizeof(g_brom_cmd_state));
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

      /* Case order: ADS lays the case bodies out in source order, and the ROM's layout gives
       * this order; the GET_VERSION case (answered above) adds 0xFF to the case set, which
       * moves ADS's binary-search pivots to the ROM's.  [dump] */
      switch (cmd)
      {
         case BROM_CMD_GET_VERSION:
            break;
         case BROM_CMD_READ16:            brom_cmdRead(1, 0);         break;
         case BROM_CMD_WRITE16_NO_ECHO:   brom_cmdWrite(1, 0);        break;
         case BROM_CMD_UNK_E4:            brom_cmdE4();               break;
         case BROM_CMD_UNK_E6:            brom_cmdE6();               break;
         case BROM_CMD_WRITE16:           brom_cmdWrite(1, 1);        break;
         case BROM_CMD_LEGACY_READ:       brom_cmdRead(1, 1);         break;
         case BROM_CMD_WRITE32:           brom_cmdWrite(0, 1);        break;
         case BROM_CMD_READ32:            brom_cmdRead(0, 0);         break;
         case BROM_CMD_GET_TARGET_CONFIG: brom_cmdGetTargetConfig();  break;
         case BROM_CMD_GET_ME_ID:         brom_cmdGetMeId();          break;
         case BROM_CMD_SEND_CERT:
            brom_cmdSendCert();
            brom_mpuModeBIfOn_1B2();
            break;
         case BROM_CMD_UNK_88:
            brom_cmd88();
            brom_mpuModeBIfOn_1B2();
            break;
         case BROM_CMD_UNK_DA:
            brom_cmdResvBuf();
            brom_mpuModeBIfOn_1B2();
            break;
         case BROM_CMD_UNK_E5:
            brom_cmdE5();
            brom_mpuModeBIfOn_1B2();
            break;
         case BROM_CMD_UART1_LOG_EN:
            brom_cmdUart1LogEn();
            brom_mpuModeBIfOn_1B2();
            break;
         case BROM_CMD_SET_BAUD:          brom_cmdSetBaud();          break;
         case BROM_CMD_GET_BROM_LOG:      brom_cmdGetBromLog();       break;
         case BROM_CMD_SEND_AUTH:         brom_cmdSendAuth();         break;
         case BROM_CMD_UNK_E3:            brom_cmdE3();               break;
         case BROM_CMD_JUMP_BL:           brom_cmdJumpBl();           break;
         case BROM_CMD_JUMP_DA:           brom_cmdJumpDa();           break;
         case BROM_CMD_SEND_DA:           brom_cmdSendDa();           break;
         case BROM_CMD_SEND_EPP:          brom_cmdSendEpp();          break;
         default:
            break;
      }
   }
}
