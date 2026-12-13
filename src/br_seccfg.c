/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_seccfg.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Security configuration: read-only configuration bits (0xA01C0060,
 *   0xA01C0130), the control word and key registers at 0xA0110000, the
 *   reboot path behind function-table entry 7, size checks and small table
 *   accessors of the crypto engines.
 *
 * Source:
 * -------
 *   ROM 0xFFF06398 .. 0xFFF06481, 0xFFF06490 .. 0xFFF064CF,
 *       0xFFF06512 .. 0xFFF06569, 0xFFF0657C .. 0xFFF065DB,
 *       0xFFF065E4 .. 0xFFF0668F (parts), 0xFFF0669C .. 0xFFF067E7 (parts)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_mpu.h"
#include "br_timer.h"
#include "bl_time_stamp_util.h"
#include "br_sec.h"
#include "br_seccfg.h"
#include "br_secsvc.h"
#include "br_boot.h"

#define BROM_REBOOT_WAIT_TICKS   (0x32DD)       /* [dump] */
#define BROM_SEC_TAB_A           (0xFFF0BC34)
#define BROM_SEC_TAB_B           (0xFFF0BC1C)
#define BROM_SEC_TAB_C           (0xFFF0BC44)
#define BROM_SEC_KICK_ON         (0xA0010324)   /* half-word */
#define BROM_SEC_KICK_OFF        (0xA0010314)   /* half-word */
#define BROM_SECSEED             (0xA0110080)   /* 3 words */
#define BROM_SECSEED_0           (0xAE0ACBEA)   /* [dump] */
#define BROM_SECSEED_1           (0xCD957018)
#define BROM_SECSEED_2           (0x46293911)

typedef void (*brom_ft7_fn)(const kal_uint8 *rec, const kal_uint8 *dev, const kal_uint8 *cfg);

/* remainder of the library divide (divisor first)  [dump] */
static kal_uint32 brom_umod(kal_uint32 n, kal_uint32 d)
{
   return BROM_DIV_REM(__rt_udiv(d, n));
}

/**********************************************************
Description : Configuration bits.  Each returns one bit (or field) of
              BROM_SECCFG_A / BROM_SECCFG_B.
Input       : None
Output      : the bit, 0 or 1 (brom_scKeyIdxA: 0..3, brom_scField9: 0..31)
Assumptions : was sub_FFF065E4 (0xFFF065E4), was sub_FFF065EE (0xFFF065EE),
              was sub_FFF065F8 (0xFFF065F8), was sub_FFF06602 (0xFFF06602),
              was sub_FFF06622 (0xFFF06622), was sub_FFF0662E (0xFFF0662E),
              was sub_FFF06656 (0xFFF06656), was sub_FFF0666A (0xFFF0666A),
              was sub_FFF0668A (0xFFF0668A).
***********************************************************/
kal_uint32 brom_scBit5(void)     { return (DRV_Reg32(BROM_SECCFG_A) >> 5) & 1; }
kal_uint32 brom_scSbc(void)      { return (DRV_Reg32(BROM_SECCFG_A) >> 1) & 1; }
kal_uint32 brom_scDaa(void)      { return (DRV_Reg32(BROM_SECCFG_A) >> 2) & 1; }
kal_uint32 brom_scSla(void)      { return (DRV_Reg32(BROM_SECCFG_A) >> 3) & 1; }
kal_uint32 brom_scKeyIdxA(void)  { return DRV_Reg32(BROM_SECCFG_B) & 3; }
kal_uint32 brom_scKeyIdxB(void)  { return (DRV_Reg32(BROM_SECCFG_B) >> 7) & 1; }
kal_uint32 brom_scField9(void)   { return (DRV_Reg32(BROM_SECCFG_A) >> 9) & 0x1F; }
kal_uint32 brom_scB5(void)       { return (DRV_Reg32(BROM_SECCFG_B) >> 5) & 1; }
kal_uint32 brom_scB9(void)       { return (DRV_Reg32(BROM_SECCFG_B) >> 9) & 1; }

/**********************************************************
Description : More configuration bits: bit 8 and bit 0 of BROM_SECCFG_A,
              and "bit 6 of BROM_SECCFG_B is clear".
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0660C (0xFFF0660C), was sub_FFF06660 (0xFFF06660),
              was sub_FFF06676 (0xFFF06676).  brom_scBit8 makes
              brom_bootModeFromImage skip the host checks; brom_scBit0
              sets hand-over flag 8; brom_scB6Clear keeps brom_clockUp /
              brom_clockDown from touching the clock.  [dump]
***********************************************************/
kal_uint32 brom_scBit8(void)     { return (DRV_Reg32(BROM_SECCFG_A) >> 8) & 1; }
kal_uint32 brom_scBit0(void)     { return DRV_Reg32(BROM_SECCFG_A) & 1; }

kal_uint32 brom_scB6Clear(void)
{
   kal_uint32 bit = (DRV_Reg32(BROM_SECCFG_B) >> 6) & 1;
   kal_uint32 r = 1;

   if (0 != bit)
   {
      r = 0;
   }

   return r;
}

/**********************************************************
Description : Constant 1.
Input       : None
Output      : 1
Assumptions : was sub_FFF0663A (0xFFF0663A).  Probably a compile-time
              switch turned into a function.  [guess]
***********************************************************/
kal_uint32 brom_scOne(void)
{
   return 1;
}

/**********************************************************
Description : 1 when brom_scOne says so (always), else bit 6 of
              BROM_SECCFG_A.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF0663E (0xFFF0663E).
***********************************************************/
kal_uint32 brom_scBit6(void)
{
   if (0 != brom_scOne())
   {
      return 1;
   }

   return (DRV_Reg32(BROM_SECCFG_A) >> 6) & 1;
}

/**********************************************************
Description : Load / clear the eight key words.
Input       : key -- 8 words (load only)
Output      : None
Assumptions : was sub_FFF06512 (0xFFF06512) and was sub_FFF06528 (0xFFF06528).
***********************************************************/
void brom_secKeyLoad(const kal_uint32 *key)
{
   kal_uint32 i;

   for (i = 0; i < BROM_SECKEY_WORDS; i++)
   {
      DRV_WriteReg32(BROM_SECKEY + 4 * i, key[i]);
   }
}

void brom_secKeyClear(void)
{
   kal_uint32 i;

   for (i = 0; i < BROM_SECKEY_WORDS; i++)
   {
      DRV_WriteReg32(BROM_SECKEY + 4 * i, 0);
   }
}

/**********************************************************
Description : Bits of the control word BROM_SECCTL: bit 4 set, bit 8 set
              or cleared, bit 9 set (directly, through a branch, through a
              call).
Input       : on (brom_secCtlBit8 only)
Output      : None
Assumptions : was sub_FFF0653C (0xFFF0653C), was sub_FFF065A4 (0xFFF065A4),
              was sub_FFF065C8 (0xFFF065C8), was sub_FFF064C8 (0xFFF064C8),
              was sub_FFF063B4 (0xFFF063B4).  Bit meanings [unknown]; bit 8
              precedes the reboot wait.
***********************************************************/
void brom_secCtlBit4(void)
{
   DRV_WriteReg32(BROM_SECCTL, DRV_Reg32(BROM_SECCTL) | 0x10);
}

void brom_secCtlBit8(kal_uint32 on)
{
   if (0 != on)
   {
      DRV_WriteReg32(BROM_SECCTL, DRV_Reg32(BROM_SECCTL) | 0x100);
   }
   else
   {
      DRV_WriteReg32(BROM_SECCTL, DRV_Reg32(BROM_SECCTL) & ~0x100);
   }
}

void brom_secCtlBit9(void)
{
   DRV_WriteReg32(BROM_SECCTL, DRV_Reg32(BROM_SECCTL) | 0x200);
}

void brom_secCtlBit9b(void)
{
   brom_secCtlBit9();
}

void brom_secCtlBit9c(void)
{
   brom_secCtlBit9b();
}

/**********************************************************
Description : More bits of BROM_SECCTL: clear bit 8, set bit 6, read
              bits 16 and 8.
Input       : None
Output      : the bit (getters)
Assumptions : was sub_FFF064C0 (0xFFF064C0), was sub_FFF0654A (0xFFF0654A),
              was sub_FFF0657C (0xFFF0657C), was sub_FFF06590 (0xFFF06590).
              brom_secCtlBit8Off, brom_secCtlBit16 and brom_secCtlBit8Get
              are ARM in the ROM; brom_secCtlBit8Get is not called.
              Meaning [unknown].
***********************************************************/
void brom_secCtlBit8Off(void)
{
   brom_secCtlBit8(0);
}

void brom_secCtlBit6(void)
{
   DRV_WriteReg32(BROM_SECCTL, DRV_Reg32(BROM_SECCTL) | 0x40);
}

kal_uint32 brom_secCtlBit16(void)  { return (DRV_Reg32(BROM_SECCTL) >> 16) & 1; }
kal_uint32 brom_secCtlBit8Get(void) { return (DRV_Reg32(BROM_SECCTL) >> 8) & 1; }

/**********************************************************
Description : Write three constant words to 0xA0110080 .. 0xA0110088.
Input       : None
Output      : None
Assumptions : was sub_FFF06558 (0xFFF06558).  Called by
              brom_secEngineSetup for boot configurations 1 and 3.
              [guess] seed or key registers of the engine.
***********************************************************/
void brom_secSetSeed(void)
{
   DRV_WriteReg32(BROM_SECSEED + 0, BROM_SECSEED_0);
   DRV_WriteReg32(BROM_SECSEED + 4, BROM_SECSEED_1);
   DRV_WriteReg32(BROM_SECSEED + 8, BROM_SECSEED_2);
}

/**********************************************************
Description : Empty function, called from the reset code right after
              bl_regionInit (ARM in the ROM).
Input       : None
Output      : None
Assumptions : was brom_nullsub_64CC (0xFFF064CC).  [guess] a hook left
              empty in this ROM.
***********************************************************/
void brom_nullsub_64CC(void)
{
}

/**********************************************************
Description : Set control bit 8, then wait about 0x32DD timer ticks.
Input       : None
Output      : None
Assumptions : was sub_FFF06490 (0xFFF06490).  [guess] the hardware resets
              the chip during the wait.
***********************************************************/
void brom_rebootWait(void)
{
   kal_uint32 start;

   brom_secCtlBit8(1);
   start = bl_getTick();

   while (!bl_isTimeout(start, BROM_REBOOT_WAIT_TICKS))
   {
   }
}

/**********************************************************
Description : Mark the reboot flag and reboot.
Input       : unused -- the ROM ignores it
Output      : None
Assumptions : was sub_FFF06398 (0xFFF06398).
***********************************************************/
void brom_reboot(kal_uint32 unused)
{
   (void)unused;
   g_brom_reboot_flag = 1;
   brom_rebootWait();
}

/**********************************************************
Description : Function table entry 7: decide whether to reboot after a
              boot attempt, and do it.
Input       : rec -- boot image record (state +13, status +14);
              dev -- device record (bytes +8, +9); cfg -- flags word +8
Output      : None (returns only when no reboot is needed, or when the
              reboot wait ends)
Assumptions : was sub_FFF063C2 (0xFFF063C2).  With parameter flag 0x4 the
              reboot always happens.  When SBC, brom_secZero and bit 5 are
              all off, the image state decides (0, 2, >= 5: reboot; 1: no;
              3: reboot unless the status is below 0xFF; 4: reboot unless
              the device has byte +8 or +9 set, then as below).  Otherwise a
              loaded image (state >= 4, status below 0xFF) reboots when cfg
              flag 0x1 is set.  The argument passed to brom_reboot (1 for
              flag 0x10 / state cases / cfg flag 0x2) is ignored.  Around
              the reboot the protection unit is stopped and restarted.
***********************************************************/
void brom_ftRebootCheck(const kal_uint8 *rec, const kal_uint8 *dev, const kal_uint8 *cfg)
{
   kal_uint32 hard = 0;
   kal_uint32 sbc  = brom_scSbc();
   kal_uint32 zero = brom_secZero();
   kal_uint32 bit5 = brom_scBit5();
   kal_uint8 *param = *(kal_uint8 *volatile *)0x70004214;
   kal_uint32 flags;
   kal_bool   active;

   if ((0 != param) && (0 != ((flags = *(volatile kal_uint32 *)(param + 0x40)) & 4)))
   {
      if (0 != (flags & 0x10))
      {
         hard = 1;
      }

      goto reboot;
   }

   if ((0 == sbc) && (0 == (bit5 | zero)))
   {
      if ((0 == rec) || (rec[13] >= 5))
      {
         hard = 1;
         goto reboot;
      }

      switch (rec[13])
      {
         case 1:
            return;
         case 3:
            if (*(volatile const kal_uint16 *)(rec + 14) < 0xFF)
            {
               return;
            }
            hard = 1;
            goto reboot;
         case 4:
            if ((0 != dev) && ((0 != dev[8]) || (0 != dev[9])))
            {
               break;
            }
            hard = 1;
            goto reboot;
         default:
            hard = 1;
            goto reboot;
      }
   }

   if ((0 == rec) || (rec[13] < 4) || (*(volatile const kal_uint16 *)(rec + 14) >= 0xFF) || (0 == cfg))
   {
      return;
   }

   flags = *(volatile const kal_uint32 *)(cfg + 8);

   if (0 == (flags & 1))
   {
      return;
   }

   if (0 != (flags & 2))
   {
      hard = 1;
   }

reboot:
   bl_timeStampMark(1, 1);
   active = brom_mpuIsActive();

   if (active)
   {
      brom_mpuStop();
   }

   brom_reboot(hard);

   if (active)
   {
      brom_mpuStart();
   }
}

/**********************************************************
Description : Clear the reboot flag and control bit 8 (the opposite of
              brom_reboot).
Input       : None
Output      : None
Assumptions : was sub_FFF063A6 (0xFFF063A6).  Not called in this ROM.
***********************************************************/
void brom_rebootCancel(void)
{
   g_brom_reboot_flag = 0;
   brom_secCtlBit8Off();
}

/**********************************************************
Description : The reboot flag set by brom_reboot.
Input       : None
Output      : 0 or 1
Assumptions : was sub_FFF063BC (0xFFF063BC).
***********************************************************/
kal_uint32 brom_rebootFlag(void)
{
   return g_brom_reboot_flag;
}

/**********************************************************
Description : Call entry 7 of the function table (brom_ftRebootCheck by
              default) with the three arguments.
Input       : rec, dev, cfg -- passed on
Output      : None
Assumptions : was sub_FFF06476 (0xFFF06476).
***********************************************************/
void brom_ftabCall7(const kal_uint8 *rec, const kal_uint8 *dev, const kal_uint8 *cfg)
{
   ((brom_ft7_fn)g_brom_func_table->fn2_7[7 - 2])(rec, dev, cfg);
}

/**********************************************************
Description : Size checks: is n at least 16 / 0xE60?
Input       : n; need -- receives the minimum when n is too small (may
              be NULL)
Output      : 0, or 0x6027 / 0x602A / 0x6029
Assumptions : was sub_FFF0669C (0xFFF0669C), was sub_FFF06704 (0xFFF06704),
              was sub_FFF067D0 (0xFFF067D0).
***********************************************************/
kal_uint32 brom_secNeed16(kal_uint32 n, kal_uint32 *need)
{
   if (n < 16)
   {
      if (0 != need)
      {
         *need = 16;
      }

      return BROM_SEC_ERR_BUF16;
   }

   return 0;
}

kal_uint32 brom_secNeedWorkB(kal_uint32 n, kal_uint32 *need)
{
   if (n < BROM_SEC_WORK_SIZE)
   {
      if (0 != need)
      {
         *need = BROM_SEC_WORK_SIZE;
      }

      return BROM_SEC_ERR_BUF_E60_B;
   }

   return 0;
}

kal_uint32 brom_secNeedWorkA(kal_uint32 n, kal_uint32 *need)
{
   if (n < BROM_SEC_WORK_SIZE)
   {
      if (0 != need)
      {
         *need = BROM_SEC_WORK_SIZE;
      }

      return BROM_SEC_ERR_BUF_E60_A;
   }

   return 0;
}

/**********************************************************
Description : All size checks for a work area of n bytes in a row:
              brom_secNeed16(16), then brom_secNeedWorkC/A/B(0xE60).
Input       : need -- receives the minimum of the first check that fails
Output      : 0 or the first failure
Assumptions : was sub_FFF06754 (0xFFF06754).  Not called in this ROM; the
              checks are made with the fixed sizes, so it returns 0.
***********************************************************/
kal_uint32 brom_secNeedAll(kal_uint32 *need)
{
   kal_uint32 r = brom_secNeed16(16, need);

   if (0 == r)
   {
      r = brom_secNeedWorkC(BROM_SEC_WORK_SIZE, need);

      if (0 == r)
      {
         r = brom_secNeedWorkA(BROM_SEC_WORK_SIZE, need);

         if (0 == r)
         {
            r = brom_secNeedWorkB(BROM_SEC_WORK_SIZE, need);
         }
      }
   }

   return r;
}

/**********************************************************
Description : Fill an argument block {buf, len, a3, a4}.
Input       : arg; buf (word aligned, may be 0); len (at least 256 when
              buf is given); a3; a4
Output      : 0, 0x6026 (no block), 0x6022 (len 0), 0x6021 (len below
              256), 0x6023 (buf not aligned)
Assumptions : was sub_FFF066B0 (0xFFF066B0).  The block is cleared first,
              so a refused buf leaves zeros.
***********************************************************/
kal_uint32 brom_secArgInit(brom_sec_arg_t *arg, kal_uint32 buf, kal_uint32 len, kal_uint32 a3, kal_uint32 a4)
{
   if (0 == arg)
   {
      return BROM_SEC_ERR_ARG_NULL;
   }

   arg->buf = 0;
   arg->len = 0;
   arg->a3  = 0;
   arg->a4  = 0;

   if (0 != buf)
   {
      if (0 == len)
      {
         return BROM_SEC_ERR_ARG_ZERO;
      }

      if (len < 256)
      {
         return BROM_SEC_ERR_ARG_LEN;
      }

      if (0 != (buf & 3))
      {
         return BROM_SEC_ERR_ARG_ALIGN;
      }

      arg->buf = buf;
      arg->len = len;
   }

   arg->a3 = a3;
   arg->a4 = a4;
   return 0;
}

/**********************************************************
Description : dst[i] = src[i] ^ key[i mod key words], for len / 4 words.
Input       : dst, len (bytes), src, key, key_len (bytes)
Output      : None
Assumptions : was sub_FFF0671C (0xFFF0671C).  The remainder comes from the
              ARM library divide (a zero key length behaves as that
              routine does).
***********************************************************/
void brom_xorWords(kal_uint32 *dst, kal_uint32 len, const kal_uint32 *src, const kal_uint32 *key, kal_uint32 key_len)
{
   kal_uint32 i;
   kal_uint32 n = len >> 2;
   kal_uint32 k = key_len >> 2;

   for (i = 0; i < n; i++)
   {
      dst[i] = key[brom_umod(i, k)] ^ src[i];
   }
}

/**********************************************************
Description : ROM table accessors.
Input       : None
Output      : table address or its first word
Assumptions : was sub_FFF0678A (0xFFF0678A), was sub_FFF0678E (0xFFF0678E),
              was sub_FFF06794 (0xFFF06794), was sub_FFF06798 (0xFFF06798),
              was sub_FFF0679C (0xFFF0679C).  Contents [unknown].
***********************************************************/
const kal_uint32 *brom_secTabA(void)  { return (const kal_uint32 *)BROM_SEC_TAB_A; }
kal_uint32 brom_secTabAWord(void)     { return *(const kal_uint32 *)BROM_SEC_TAB_A; }
const kal_uint32 *brom_secTabB(void)  { return (const kal_uint32 *)BROM_SEC_TAB_B; }
const kal_uint32 *brom_secTabC(void)  { return (const kal_uint32 *)BROM_SEC_TAB_C; }
kal_uint32 brom_secTabCWord(void)     { return *(const kal_uint32 *)BROM_SEC_TAB_C; }

/**********************************************************
Description : Write 1 to one of two engine registers.
Input       : which -- non-zero: 0xA0010324, zero: 0xA0010314
Output      : 0
Assumptions : was sub_FFF067A2 (0xFFF067A2).  [guess] clock gate
              set/clear of a crypto engine.
***********************************************************/
kal_uint32 brom_secEngineKick(kal_uint32 which)
{
   if (0 != which)
   {
      DRV_WriteReg16(BROM_SEC_KICK_ON, 1);
   }
   else
   {
      DRV_WriteReg16(BROM_SEC_KICK_OFF, 1);
   }

   return 0;
}

/**********************************************************
Description : Constant 0.
Input       : None
Output      : 0
Assumptions : was sub_FFF067BA (0xFFF067BA).
***********************************************************/
kal_uint32 brom_secZero2(void)
{
   return 0;
}
