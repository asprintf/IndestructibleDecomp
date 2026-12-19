/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_des.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   Block cipher engine at 0xA01100BC behind the descriptor at 0xFFF0BC44
 *   ({8, start, cleanup, encrypt, decrypt}).  8-byte blocks go through two
 *   input and two output registers; the three keys are 7-byte parts (key
 *   lengths 7, 14, 21) widened to 8 bytes.  Triple DES is a.  The
 *   cleanup and the encrypt/decrypt wrappers are in src/br_sec.c.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_regs.h"
#include "br_boot.h"
#include "br_log.h"
#include "br_sec.h"
#include "br_seccfg.h"
#include "br_des.h"
#include "usbdl_usb_drv.h"
#include "br_secsvc.h"
#include "br_secflow.h"
#include "br_cmd.h"
#include "bl_time_stamp_util.h"

/*****************************************************************************
 * Macro and constant definitions
 *****************************************************************************/

#define SEJ_CTRL_C0            (0xA01100C0)

/*****************************************************************************
 * Forward declarations
 *****************************************************************************/

static __inline void des_regSetBits(kal_uint32 addr, kal_uint32 bits);
static __inline void des_regClearBits(kal_uint32 addr, kal_uint32 bits);
static __inline void des_regWriteBack(kal_uint32 addr);
static __inline void des_chain(kal_uint8 *c, const brom_des_arg_t *a);

/*****************************************************************************
 * Code
 *****************************************************************************/

static __inline void des_regSetBits(kal_uint32 addr, kal_uint32 bits)
{
   DRV_WriteReg32(addr, DRV_Reg32(addr) | bits);
}
static __inline void des_regClearBits(kal_uint32 addr, kal_uint32 bits)
{
   DRV_WriteReg32(addr, DRV_Reg32(addr) & ~bits);
}
static __inline void des_regWriteBack(kal_uint32 addr)
{
   DRV_WriteReg32(addr, DRV_Reg32(addr));
}
static __inline void des_chain(kal_uint8 *c, const brom_des_arg_t *a)
{
   kal_uint32 *key   = (kal_uint32 *)c;
   kal_uint32 *chain = (kal_uint32 *)(c + 24);
   kal_uint32  len   = 24;
   brom_xorWords(key, len, chain, a->out, a->out_len);
   brom_desSetKeys(c);
}

/**********************************************************
Description : Widen a 7-byte key part to 8 bytes: the 7 bytes and a
              zero byte, or (when brom_secZero2() is 1) bytes 0-2, a
              zero byte, bytes 3-6.
Input       : part, out (8 bytes)
Output      : None
Assumptions : 8 bytes are copied first
              (one past the part).  brom_secZero2() is always 0 in this
              ROM.
***********************************************************/
void brom_desKeyPart(const kal_uint8 *part, kal_uint8 *out)
{
   memcpy(out, part, 8);
   if (1 == brom_secZero2())
   {
      out[7] = part[6];
      out[6] = part[5];
      out[5] = part[4];
      out[4] = part[3];
      out[3] = 0;
   }
   else
   {
      out[7] = 0;
   }
}
/**********************************************************
Description : Load the three keys from 3 x 7 bytes, or clear the key
              registers when keys is NULL.
Input       : keys
Output      : None
***********************************************************/
void brom_desSetKeys(const kal_uint8 *keys)
{
   kal_uint32 i;
   kal_uint32 w[2];

   if (0 == keys)
   {
      for (i = 0; i < 3; i++)
      {
         DRV_WriteReg32(BROM_DES_KEY + 8 * i, 0);
         DRV_WriteReg32(BROM_DES_KEY + 8 * i + 4, 0);
      }
      return;
   }
   for (i = 0; i < 3; i++)
   {
      brom_desKeyPart(keys + 7 * i, (kal_uint8 *)w);
      DRV_WriteReg32(BROM_DES_KEY + 8 * i, w[0]);
      DRV_WriteReg32(BROM_DES_KEY + 8 * i + 4, w[1]);
   }
}
/**********************************************************
Description : Run the engine over the job's buffer, block by block.
              With flag 3 set and opts bit 1 clear, the keys are then
              chained: the 24 key bytes in ctx (copy at ctx + 24) are
              XORed with the output and loaded again.
Input       : ctx (48-byte key area), arg, encrypt (direction bit),
              opts (bit 1: no chaining)
Output      : 0
Assumptions : For decrypt the mode
              register is read and written back unchanged.  The busy
              wait has no timeout.
***********************************************************/
kal_uint32 brom_desRun(kal_uint32 unused, kal_uint8 *ctx, const brom_des_arg_t *arg,
                       kal_uint32 encrypt, kal_uint32 opts)
{
   const kal_uint32 *in;
   kal_uint32        i;
   kal_uint32       *out;
   kal_uint32        len;
   kal_uint32        r = 0;
   kal_uint8        *buf = ctx;

   (void)unused;
   if (0 != encrypt)
   {
      des_regSetBits(BROM_DES_MODE, 1);
   }
   else
   {
      des_regWriteBack(BROM_DES_MODE);
   }
   if ((0 != (arg->flags & 0x8)) && (0 != (opts & 2)))
   {
      des_regSetBits(BROM_DES_CFG, 0x100);
   }
   else
   {
      des_regClearBits(BROM_DES_CFG, 0x100);
   }
   in = arg->in;
   out = arg->out;
   len = arg->len;
   for (i = 0; i < len; )
   {
      DRV_WriteReg32(BROM_DES_IN_HI, in[1]);
      DRV_WriteReg32(BROM_DES_IN_LO, in[0]);
      while (0 == (DRV_Reg32(BROM_DES_CTRL) & 0x8000))
      {
      }
      out[0] = DRV_Reg32(BROM_DES_OUT_LO);
      out[1] = DRV_Reg32(BROM_DES_OUT_HI);
      i += 8;
      in += 2;
      out += 2;
   }
   if ((0 != (arg->flags & 0x8)) && (0 == (opts & 2)))
   {
      des_chain(buf, arg);
   }
   return r;
}
/**********************************************************
Description : Descriptor op 1: check the job, switch the engine on, set
              the mode (4, or 6 with an IV), load the keys (from the key
              description, or from hardware when opts bit 0 is set) and
              the IV.
Input       : ctx (48-byte key area), arg, opts
Output      : 0 or a BROM_DES_ERR_* code
Assumptions : The first argument is not
              used.  Flag 2 set: the engine is already on and ctx is kept.
***********************************************************/
kal_uint32 brom_desStart(kal_uint32 unused, kal_uint8 *ctx, const brom_des_arg_t *arg,
                         const kal_uint32 *opts)
{
   kal_uint32 r = 0;
   const brom_des_key_t *key = arg->key;
   kal_uint8 *buf = ctx;
   register kal_uint32 mode;
   kal_uint32 i;
   const kal_uint32 *iv;

   (void)unused;
   if (0 == key)
   {
      r = BROM_DES_ERR_NO_KEY;
      goto done;
   }
   if ((0 != (arg->flags & 1)) && (0 == (*opts & 1)) && (0 == key->key))
   {
      r = BROM_DES_ERR_NO_KEY;
      goto done;
   }
   if ((0 == key->iv) && (1 == key->chained))
   {
      r = BROM_DES_ERR_NO_IV;
      goto done;
   }
   if ((0 != ((kal_uint32)arg->in & 3)) || (0 != ((kal_uint32)arg->out & 3)))
   {
      r = BROM_DES_ERR_ALIGN;
      goto done;
   }
   if (0 == arg->len)
   {
      r = BROM_DES_ERR_ZERO_LEN;
      goto done;
   }
   if (arg->len != arg->out_len)
   {
      r = BROM_DES_ERR_LEN_DIFF;
      goto done;
   }
   if (0 != (arg->len & 7))
   {
      r = BROM_DES_ERR_LEN_8;
      goto done;
   }
   if (0 == (arg->flags & 4))
   {
      __rt_memclr_w(buf, 48);
      brom_secEngineKick(1);
   }
   mode = 4;
   if (0 != key->chained)
   {
      mode = 6;
   }
   if ((0 != (arg->flags & 1)) && (0 == (*opts & 1)))
   {
      if ((7 != key->key_len) && (14 != key->key_len) && (21 != key->key_len))
      {
         r = BROM_DES_ERR_KEY_LEN;
         goto done;
      }
   }
   DRV_WriteReg32(BROM_DES_MODE, mode);
   if (0 != (arg->flags & 1))
   {
      brom_desSetKeys(0);
      if (0 != (*opts & 1))
      {
         DRV_WriteReg32(BROM_DES_CFG, 16);
      }
      else
      {
         brom_keyCopy3(key->key, key->key_len, buf);
         __rt_memcpy_w(buf + 24, buf, 21);
         brom_desSetKeys(buf);
      }
   }
   if (0 != (arg->flags & 2))
   {
      DRV_WriteReg32(BROM_DES_CTRL, 2);
      iv = key->iv;
      for (i = 0; i < 2; i++)
      {
         DRV_WriteReg32(BROM_DES_IV + 4 * i, iv[i]);
      }
   }
done:
   return r;
}
/**********************************************************
Description : Clean up after a crypto operation, as the flags at +16 of
              `cfg` ask.
Input       : a -- unused; ctx -- 48-byte area; cfg
Output      : 0
Assumptions : 0x10: write 2 to
              0xA01100C0; 0x20: brom_desSetKeys(0) and clear both halves of
              ctx; flag 0x40 clear: brom_secEngineKick(0) and clear ctx.
***********************************************************/
kal_uint32 brom_secCleanup(kal_uint32 a, kal_uint8 *ctx, const kal_uint8 *cfg)
{
   kal_uint8 *c = ctx;

   (void)a;

   if (0 != (*(volatile const kal_uint32 *)(cfg + 16) & 0x10))
   {
      DRV_WriteReg32(SEJ_CTRL_C0, 2);
   }

   if (0 != (*(volatile const kal_uint32 *)(cfg + 16) & 0x20))
   {
      brom_desSetKeys(0);
      __rt_memclr_w(c, 24);
      __rt_memclr_w(c + 24, 24);
   }

   if (0 == (*(volatile const kal_uint32 *)(cfg + 16) & 0x40))
   {
      brom_secEngineKick(0);
      __rt_memclr_w(c, 48);
   }

   return 0;
}
/**********************************************************
Description : brom_desRun(a, b, c, 1, *d).
Input       : a, b, c, d
Output      : its result
Assumptions : Direction 1 [guess:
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
***********************************************************/
kal_uint32 brom_secCallDec(kal_uint32 a, kal_uint32 b, kal_uint32 c, const kal_uint32 *d)
{
   return brom_desRun(a, (kal_uint8 *)b, (const brom_des_arg_t *)c, 0, *d);
}
