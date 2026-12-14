/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_sha1.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   SHA-1 behind the hash descriptor at 0xFFF0BC34 ({1, 20, start, nop,
 *   run}).  The state keeps a SHA-0 switch (sha1 = 0 drops the one-bit
 *   rotate of the message schedule); init always selects SHA-1.  The
 *   message schedule lives in a shared SRAM scratch of 80 words.
 *
 * Source:
 * -------
 *   ROM 0xFFF07A68 .. 0xFFF07ABB, one object of the ROM (its literal pool, ARM/Thumb
 *       state and calls into later objects mark its ends)
 *   File name: [guess]
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_boot.h"
#include "br_seccfg.h"
#include "br_sha1.h"

/**********************************************************
Description : Descriptor op 1: clear the state, check the input and
              start a new hash.
Input       : ctx, in (buffer and length)
Output      : 0, BROM_SHA1_ERR_ALIGN or BROM_SHA1_ERR_EMPTY
Assumptions : was sub_FFF07A68 (0xFFF07A68).  The first argument is not
              used.  The state is cleared even when the check fails.
***********************************************************/
kal_uint32 brom_sha1Start(kal_uint32 unused, brom_sha1_ctx_t *ctx, const brom_sec_arg_t *in)
{
   brom_sha1_ctx_t *c = ctx;

   (void)unused;
   __rt_memclr_w(c, sizeof(brom_sha1_ctx_t));
   if (0 != (in->buf & 3))
   {
      return BROM_SHA1_ERR_ALIGN;
   }
   if (0 == in->len)
   {
      return BROM_SHA1_ERR_EMPTY;
   }
   brom_sha1Init(c);
   return 0;
}
/**********************************************************
Description : Descriptor op 2: nothing to do.
Input       : None
Output      : 0
Assumptions : was sub_FFF07A96 (0xFFF07A96).
***********************************************************/
kal_uint32 brom_sha1Nop(void)
{
   return 0;
}
/**********************************************************
Description : Descriptor op 3: hash the whole buffer and write the digest.
Input       : ctx (started), in (buffer and length), digest (20 bytes)
Output      : 0
Assumptions : was sub_FFF07A9A (0xFFF07A9A).
***********************************************************/
kal_uint32 brom_sha1Run(kal_uint32 unused, brom_sha1_ctx_t *ctx, const brom_sec_arg_t *in, kal_uint8 *digest)
{
   brom_sha1_ctx_t *ctx_ = ctx;
   (void)unused;
   brom_sha1Update(ctx_, (const kal_uint8 *)in->buf, (kal_int32)in->len);
   brom_sha1Final(ctx_, digest);
   return 0;
}
