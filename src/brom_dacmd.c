/*****************************************************************************
 *
 * Filename:
 * ---------
 *   brom_dacmd.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Download-agent and security commands of the command loop: SEND_DA,
 *   JUMP_DA, JUMP_BL, SEND_CERT, SEND_AUTH, SEND_EPP, 0x88, 0xDA and
 *   0xE3..0xE6, with the checks of the download-agent block list.  The
 *   checks they call are in src/brom_secflow.c.
 *
 * Source:
 * -------
 *   ROM 0xFFF08E54 .. 0xFFF0930D, 0xFFF093B6 .. 0xFFF0963F
 *   File name: ours
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "brom_types.h"
#include "brom_clib.h"
#include "brom_io.h"
#include "brom_log.h"
#include "brom_mpu.h"
#include "brom_range.h"
#include "brom_boot.h"
#include "brom_bootimg.h"
#include "brom_sec.h"
#include "brom_imghdr.h"
#include "brom_cmd.h"
#include "brom_dacmd.h"
#include "brom_secflow.h"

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
   kal_uint32 status = 0;
   kal_uint32 flags;
   kal_uint32 off;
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
      buf  = (kal_uint8 *)BROM_RESV_BUF_A;
      size = BROM_RESV_BUF_A_SIZE;
   }
   else
   {
      buf  = (kal_uint8 *)BROM_RESV_BUF_B;
      size = BROM_RESV_BUF_B_SIZE;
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
   kal_uint8 *auth;

   brom_sendWord16((kal_uint16)g_brom_log.status, 1);
   auth = g_brom_sec_auth;

   if ((0 != brom_secSla()) && (0 == g_brom_auth_ok) && (0 != g_brom_cmd_wrote))
   {
      status = BROM_ERR_NOT_AUTHED;
   }
   else if ((0 != auth) && (0 != (BROM_SEC_AUTH_FLAGS(auth) & 2)))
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
      if ((g_brom_da_blocks[i].addr <= addr) && (g_brom_da_blocks[i].code_end - 1 >= addr))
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
   kal_uint32 n = g_brom_block_count;
   kal_uint32 end = addr + len;
   volatile brom_da_block_t *b;
   volatile kal_uint32 *range;

   if (n >= BROM_BLOCK_MAX)
   {
      return BROM_ERR_DA_FULL;
   }

   b = &g_brom_da_blocks[n];
   b->addr     = addr;
   b->len      = len;
   b->code_end = end - sig_len;
   b->sig_len  = sig_len;
   range = (volatile kal_uint32 *)g_brom_block_ranges + 2 * n;
   range[0] = addr;
   range[1] = end;
   g_brom_block_count = g_brom_block_count + 1;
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

   g_brom_log.status = brom_imgScrub();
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
         brom_ioReadBuf((kal_uint8 *)BROM_CERT_BUF, len, 1);
         status = brom_certCheck(BROM_CERT_BUF);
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
         brom_ioReadBuf((kal_uint8 *)BROM_AUTH_BUF, len, 1);
         status = brom_authCheck(BROM_AUTH_BUF);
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
   kal_uint8  sig[256];
   kal_uint32 chal_len;
   kal_uint8 *chal;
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
         brom_ioReadBuf((kal_uint8 *)BROM_E5_BUF, len, 1);
         status = brom_rcLoad(BROM_E5_BUF, 1);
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
   kal_uint32 word;
   kal_uint8 *data;
   kal_uint32 status;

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
         g_brom_log.status = brom_imgScrub();
         brom_sendWord16((kal_uint16)status, 1);
         brom_ioReadBuf((kal_uint8 *)addr, len, 1);
         brom_mpuModeBIfOn_1E2();
         g_brom_io.drain();
         status = brom_eppRun(addr, len, arg3, arg4, &out);

         if (status < 0xFF)
         {
            brom_sendWord16((kal_uint16)status, 1);
            brom_sendWord32(out, 1);
            return status;
         }
      }
   }

   brom_sendWord16((kal_uint16)status, 1);
   return status;
}
