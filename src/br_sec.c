/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sec.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Security-side glue: the SBC/SLA/DAA checks used by GET_TARGET_CONFIG
 *   and the download commands, helpers for the block at 0xA0710000, and
 *   thin wrappers around the crypto code that is still in ROM.
 *
 * Source:
 * -------
 *   ROM 0xFFF04E24 .. 0xFFF0505B, 0xFFF05080 .. 0xFFF050FB, 0xFFF065E0, 0xFFF06510,
 *       0xFFF0806E .. 0xFFF08129
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_boot.h"
#include "br_log.h"
#include "usbdl_usb_drv.h"
#include "br_sec.h"
#include "br_secsvc.h"
#include "br_seccfg.h"
#include "br_des.h"
#include "br_secflow.h"
#include "br_cmd.h"
#include "bl_time_stamp_util.h"

#define BROM_A0710_BASE          (0xA0710000)
#define BROM_A0710_KEY           (BROM_A0710_BASE + 0x68)   /* half-word */
#define BROM_A0710_START         (BROM_A0710_BASE + 0x74)   /* half-word */
#define BROM_A0710_UNLOCK1       (0x586A)
#define BROM_A0710_UNLOCK2       (0x9136)
#define BROM_A01100C0          (0xA01100C0)
#define BROM_SEC_ARG_BUF         (0x700060B8)   /* = BROM_SEC_OUTBUF; the ROM loads it directly */

/**********************************************************
Description : Start an operation of the 0xA0710000 block and wait for
              it to finish.
Input       : n -- the time-out is 30 * n + 90 microseconds
Output      : 0, or 0x7039 on time-out
Assumptions : was sub_FFF04E24 (0xFFF04E24).  What the block is, is
              unknown.
***********************************************************/
kal_uint32 brom_a0710Start(kal_uint32 n)
{
   kal_uint32 status = 0;

   DRV_WriteReg16(BROM_A0710_START, 1);

   if (0 == brom_waitA0710Idle(30 * n + 90))
   {
      status = BROM_SEC_ERR_A0710_TIMEOUT;
   }

   return status;
}

/**********************************************************
Description : Wait up to 840 us for the 0xA0710000 block.
Input       : None
Output      : 0, or 0x7035 on time-out
Assumptions : was sub_FFF04E44 (0xFFF04E44).  Called by brom_bootMain.
***********************************************************/
kal_uint32 brom_a0710WaitLong(void)
{
   kal_uint32 status = 0;

   if (0 == brom_waitA0710Idle(840))
   {
      status = BROM_SEC_ERR_A0710_WAIT;
   }

   return status;
}

/**********************************************************
Description : Write the two unlock keys, each followed by a start.
Input       : None
Output      : 0, 0x7036 or 0x7037
Assumptions : was sub_FFF04E5C (0xFFF04E5C).
***********************************************************/
kal_uint32 brom_a0710Unlock(void)
{
   kal_uint32 r;

   DRV_WriteReg16(BROM_A0710_KEY, BROM_A0710_UNLOCK1);

   if (brom_a0710Start(1) >= 0xFF)
   {
      return BROM_SEC_ERR_A0710_UNLOCK1;
   }

   DRV_WriteReg16(BROM_A0710_KEY, BROM_A0710_UNLOCK2);
   r = brom_a0710Start(1);

   if (r >= 0xFF)
   {
      return BROM_SEC_ERR_A0710_UNLOCK2;
   }

   return r;
}

/**********************************************************
Description : Clear the key register again if it holds the second key.
Input       : None
Output      : 0, or 0x7038
Assumptions : was sub_FFF04E8A (0xFFF04E8A).
***********************************************************/
kal_uint32 brom_a0710Lock(void)
{
   kal_uint32 r = 0;

   if (BROM_A0710_UNLOCK2 == DRV_Reg16(BROM_A0710_KEY))
   {
      DRV_WriteReg16(BROM_A0710_KEY, 0);
      r = brom_a0710Start(1);

      if (r >= 0xFF)
      {
         return BROM_SEC_ERR_A0710_LOCK;
      }
   }

   return r;
}

/**********************************************************
Description : Set up the crypto engine before the ME ID is derived: the
              seed registers for boot configurations 1 and 3, then
              control bit 6.
Input       : None
Output      : None
Assumptions : was sub_FFF04EBC (0xFFF04EBC).  Meaning of the bits [guess].
***********************************************************/
void brom_secEngineSetup(void)
{
   kal_uint8 cfg = g_brom_bootcfg;

   if ((1 == cfg) || (3 == cfg))
   {
      brom_secSetSeed();
   }

   brom_secCtlBit6();
}

/**********************************************************
Description : Secure boot (SBC) enabled?
Input       : None
Output      : brom_scSbc(), or 0 when the parameter block clears it
Assumptions : was sub_FFF04ED4 (0xFFF04ED4).  Flag 0x8 of the parameter
              block switches it off.  Meaning from the public protocol
              [guess].
***********************************************************/
kal_uint32 brom_secSbc(void)
{
   kal_uint32 r = brom_scSbc();
   kal_uint8 *p = g_brom_sec_param;

   if ((0 != p) && (0 != (BROM_SEC_PARAM_FLAGS(p) & 8)))
   {
      r = 0;
   }

   return r;
}

/**********************************************************
Description : SLA (authentication of the host) required?
Input       : None
Output      : brom_scSla(), or 0
Assumptions : was sub_FFF04EEC (0xFFF04EEC).  Off when flag 0x1 of the
              parameter block or flag 0x1 of the authentication record
              is set.  [guess] meaning.
***********************************************************/
kal_uint32 brom_secSla(void)
{
   kal_uint32 r = brom_scSla();
   kal_uint8 *p = g_brom_sec_param;

   if ((0 != p) && (0 != (BROM_SEC_PARAM_FLAGS(p) & 1)))
   {
      r = 0;
   }

   p = g_brom_sec_auth;

   if ((0 != p) && (0 != (BROM_SEC_AUTH_FLAGS(p) & 1)))
   {
      r = 0;
   }

   return r;
}

/**********************************************************
Description : DAA (download agent authentication) required?
Input       : None
Output      : brom_scDaa(), or 0
Assumptions : was sub_FFF04F12 (0xFFF04F12).  Off with flag 0x2 of the
              parameter block.  [guess] meaning.
***********************************************************/
kal_uint32 brom_secDaa(void)
{
   kal_uint32 r = brom_scDaa();
   kal_uint8 *p = g_brom_sec_param;

   if ((0 != p) && (0 != (BROM_SEC_PARAM_FLAGS(p) & 2)))
   {
      r = 0;
   }

   return r;
}

/**********************************************************
Description : Does the parameter block switch secure boot off (flag 0x8)?
Input       : None
Output      : 1 or 0
Assumptions : was sub_FFF04F2A (0xFFF04F2A).  The same test as in
              brom_secSbc.
***********************************************************/
kal_uint32 brom_secSbcOff(void)
{
   kal_uint8 *p = g_brom_sec_param;

   if ((0 != p) && (0 != (BROM_SEC_PARAM_FLAGS(p) & 8)))
   {
      return 1;
   }

   return 0;
}

/**********************************************************
Description : Entry of ROM table A picked by brom_scKeyIdxA().
Input       : None
Output      : 0xFFF0B54C + 272 * index
Assumptions : was sub_FFF04F40 (0xFFF04F40).  Contents [unknown]
              (key material?).
***********************************************************/
const kal_uint8 *brom_secKeyTabA(void)
{
   return (const kal_uint8 *)(BROM_SEC_KEYTAB_A + BROM_SEC_ENTRY_SIZE * brom_scKeyIdxA());
}

/**********************************************************
Description : Entry of ROM table B picked by brom_scKeyIdxB().
Input       : None
Output      : 0xFFF0B98C + 272 * index
Assumptions : was sub_FFF04F52 (0xFFF04F52).
***********************************************************/
const kal_uint8 *brom_secKeyTabB(void)
{
   return (const kal_uint8 *)(BROM_SEC_KEYTAB_B + BROM_SEC_ENTRY_SIZE * brom_scKeyIdxB());
}

/**********************************************************
Description : Call brom_hashJob with an argument block {a, 0x20C, four
              words from brom_secTabA()}.
Input       : a, b
Output      : its result
Assumptions : was sub_FFF04F64 (0xFFF04F64).  Purpose [unknown].
***********************************************************/
kal_uint32 brom_secWrapA(kal_uint32 a, kal_uint32 b)
{
   kal_uint32 blk[6];
   const kal_uint32 *w;

   blk[0] = a;
   blk[1] = 0x20C;
   w = brom_secTabA();
   blk[2] = w[0];
   blk[3] = w[1];
   blk[4] = w[2];
   blk[5] = w[3];
   return brom_hashJob((brom_sec_handle_t *)BROM_SEC_CTX_A, BROM_SEC_CTX_B, (brom_hash_job_t *)blk,
                       (kal_uint8 *)b, 0);
}

/**********************************************************
Description : brom_rcCheck(a, b) when brom_scBit6() is set.
Input       : a, b
Output      : its result, else 0
Assumptions : was sub_FFF04F94 (0xFFF04F94).
***********************************************************/
kal_uint32 brom_secWrapB(kal_uint32 a, kal_uint32 b)
{
   kal_uint32 r = 0;

   if (0 != brom_scBit6())
   {
      r = brom_rcCheck(a, b);
   }

   return r;
}

/**********************************************************
Description : Call brom_hwDecrypt with an argument block built from the
              seven arguments, with the 8 words of `d` loaded around it.
Input       : a .. g
Output      : its result
Assumptions : was sub_FFF04FB2 (0xFFF04FB2).  The first word of the small
              block at sp+4 is left unset, as in the ROM.  Purpose
              [unknown].
***********************************************************/
kal_uint32 brom_secWrapC(kal_uint32 a, kal_uint32 b, kal_uint32 c, kal_uint32 d,
                         kal_uint32 e, kal_uint32 f, kal_uint32 g)
{
   struct
   {
      kal_uint32 unset;
      kal_uint32 c;
      kal_uint32 zero;
      kal_uint8  one;
   } small;
   kal_uint32 blk[8];
   kal_uint32 r;

   __rt_memclr_w(blk, sizeof(blk));
   blk[0]     = a;
   blk[1]     = b;
   blk[2]     = (kal_uint32)&small;
   small.c    = c;
   small.zero = 0;
   small.one  = 1;
   blk[4]     = e;
   blk[5]     = f;
   blk[6]     = g;
   blk[7]     = 3;
   brom_secKeyLoad((const kal_uint32 *)d);
   r = brom_hwDecrypt((brom_sec_handle_t *)BROM_SEC_CTX_A, BROM_SEC_CTX_B2, (brom_hwc_req_t *)blk);
   brom_secKeyClear();
   return r;
}

/**********************************************************
Description : Empty function, called once by brom_secBootInit.
Input       : None
Output      : None
Assumptions : was nullsub_10 (0xFFF0500A).
***********************************************************/
void brom_secNull2(void)
{
}

/**********************************************************
Description : Sum of two SRAM addresses, 0x70002940 + 0x70002D40.
Input       : None
Output      : 0xE0005680
Assumptions : was sub_FFF0500C (0xFFF0500C).  brom_secBootInit passes the
              result in r0 to brom_rcInit, which takes no argument.
              [guess] the start and end of a 1 KB area, added by mistake.
***********************************************************/
kal_uint32 brom_secSramSum(void)
{
   return (kal_uint32)BROM_SEC_SUM_A + BROM_SEC_SUM_B;
}

/**********************************************************
Description : Derive the ME ID: decrypt the 16 bytes at 0x70004230 with
              the engine (key 0x70004250, IV 0x70004240, three more
              blocks at 0x70004270) into `id`.
Input       : id -- 16 bytes out (0x70004548)
Output      : brom_secWrapC's result, or 0x700C after a failure (the ID
              is then zeroed and the failure goes to the detail word)
Assumptions : was sub_FFF05014 (0xFFF05014).  The source blocks are
              filled from rand() by brom_secBootInit, so the result
              depends on the engine's own keys.  [guess]
***********************************************************/
kal_uint32 brom_meIdDerive(kal_uint32 *id)
{
   const volatile kal_uint32 *src = BROM_ME_SRC;
   kal_uint32 r;

   brom_clearStatus(2);
   id[0] = src[0];
   id[1] = src[1];
   id[2] = src[2];
   id[3] = src[3];
   r = brom_secWrapC((kal_uint32)id, BROM_ME_ID_LEN, BROM_ME_IV, BROM_ME_KEY,
                     BROM_ME_E, BROM_ME_F, BROM_ME_G);

   if (r >= 0xFF)
   {
      id[0] = 0;
      id[1] = 0;
      id[2] = 0;
      id[3] = 0;
      g_brom_log.status_detail = r;
      return BROM_SEC_ERR_ME_ID;
   }

   return r;
}

/**********************************************************
Description : Security set-up of the boot prelude: fill the eight
              buffers of the table at 0x70004020 from rand() (seed = the
              entry number), RC record, the public-key argument block,
              engine set-up and the ME ID.  A failure is logged.
Input       : None
Output      : None
Assumptions : was sub_FFF05080 (0xFFF05080).  The argument block gets
              bl_timeStampMark / bl_timeStampSetInfo as its callbacks.
***********************************************************/
void brom_secBootInit(void)
{
   kal_uint32 i;
   kal_uint32 r;

   for (i = 0; i < BROM_SEED_BUFS; i++)
   {
      brom_randFill(g_brom_seed_tab[i].buf, g_brom_seed_tab[i].len >> 2, i, 1);
   }

   (void)brom_secSramSum();
   brom_rcInit();
   brom_secNull2();
   (void)brom_secArgInit((brom_sec_arg_t *)BROM_SEC_CTX_A, BROM_SEC_ARG_BUF,
                         BROM_SEC_OUTBUF_LEN, (kal_uint32)bl_timeStampMark,
                         (kal_uint32)bl_timeStampSetInfo);
   brom_secEngineSetup();
   r = brom_meIdDerive((kal_uint32 *)g_brom_me_id);

   if (r >= 0xFF)
   {
      brom_logError((kal_uint16)r, (kal_uint16)g_brom_log.status_detail);
      brom_clearStatus(2);
   }
}

/**********************************************************
Description : Reset the security state before the command loop.
Input       : None
Output      : None
Assumptions : was sub_FFF050E6 (0xFFF050E6).  Clears the "authenticated"
              flag; the hook behind brom_secZero() never runs.
***********************************************************/
void brom_secInit(void)
{
   g_brom_auth_ok = 0;

   if (0 != brom_secZero())
   {
      brom_secNull();
   }
}

/**********************************************************
Description : Constant 0.
Input       : None
Output      : 0
Assumptions : was sub_FFF065E0 (0xFFF065E0).
***********************************************************/
kal_uint32 brom_secZero(void)
{
   return 0;
}

/**********************************************************
Description : Empty hook.
Input       : None
Output      : None
Assumptions : was nullsub_11 (0xFFF06510).
***********************************************************/
void brom_secNull(void)
{
}

/**********************************************************
Description : Clean up after a crypto operation, as the flags at +16 of
              `cfg` ask.
Input       : a -- unused; ctx -- 48-byte area; cfg
Output      : 0
Assumptions : was sub_FFF0806E (0xFFF0806E).  0x10: write 2 to
              0xA01100C0; 0x20: brom_desSetKeys(0) and clear both halves of
              ctx; flag 0x40 clear: brom_secEngineKick(0) and clear ctx.
***********************************************************/
kal_uint32 brom_secCleanup(kal_uint32 a, kal_uint8 *ctx, const kal_uint8 *cfg)
{
   (void)a;

   if (0 != (*(volatile const kal_uint32 *)(cfg + 16) & 0x10))
   {
      DRV_WriteReg32(BROM_A01100C0, 2);
   }

   if (0 != (*(volatile const kal_uint32 *)(cfg + 16) & 0x20))
   {
      brom_desSetKeys(0);
      __rt_memclr_w(ctx, 24);
      __rt_memclr_w(ctx + 24, 24);
   }

   if (0 == (*(volatile const kal_uint32 *)(cfg + 16) & 0x40))
   {
      brom_secEngineKick(0);
      __rt_memclr_w(ctx, 48);
   }

   return 0;
}

/**********************************************************
Description : brom_desRun(a, b, c, 1, *d).
Input       : a, b, c, d
Output      : its result
Assumptions : was sub_FFF080B4 (0xFFF080B4).  Direction 1 [guess:
              encrypt].
***********************************************************/
kal_uint32 brom_secCallEnc(kal_uint32 a, kal_uint32 b, kal_uint32 c, const kal_uint32 *d)
{
   return brom_desRun(a, (kal_uint8 *)b, (const brom_des_arg_t *)c, 1, *d);
}

/**********************************************************
Description : brom_desRun(a, b, c, 0, *d).
Input       : a, b, c, d
Output      : its result
Assumptions : was sub_FFF080C6 (0xFFF080C6).
***********************************************************/
kal_uint32 brom_secCallDec(kal_uint32 a, kal_uint32 b, kal_uint32 c, const kal_uint32 *d)
{
   return brom_desRun(a, (kal_uint8 *)b, (const brom_des_arg_t *)c, 0, *d);
}

/**********************************************************
Description : Split a key of 7, 14 or 21 bytes into three 7-byte parts
              (a short key is repeated).
Input       : key, len, out -- receives three pointers
Output      : None
Assumptions : was sub_FFF080E0 (0xFFF080E0).  Any other length is
              treated like 7.  [guess: triple-DES style key parts]
***********************************************************/
void brom_keyParts(const kal_uint8 *key, kal_uint32 len, const kal_uint8 **out)
{
   const kal_uint8 *k2 = key;
   const kal_uint8 *k3 = key;

   if (14 == len)
   {
      k2 = key + 7;
   }
   else if (21 == len)
   {
      k2 = key + 7;
      k3 = key + 14;
   }

   out[0] = key;
   out[1] = k2;
   out[2] = k3;
}

/**********************************************************
Description : Copy the three key parts to dst (7 bytes each).
Input       : key, len, dst
Output      : None
Assumptions : was sub_FFF08104 (0xFFF08104).
***********************************************************/
void brom_keyCopy3(const kal_uint8 *key, kal_uint32 len, kal_uint8 *dst)
{
   const kal_uint8 *part[3];
   kal_uint32 i;

   brom_keyParts(key, len, part);

   for (i = 0; i < 3; i++)
   {
      __rt_memcpy(dst + 7 * i, part[i], 7);
   }
}
