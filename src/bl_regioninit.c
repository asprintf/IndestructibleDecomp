/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_regioninit.c
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Copy initialised data to SRAM and clear the rest at reset.
 *
 * Source:
 * -------
 *   ROM 0xFFF0B3AC, 0xFFF0B3E4, 0xFFF0B3F8
 *   File name: [guess] (original tree has bl_regioninit.s)
 *   Behaviour: [dump], differentially tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
#include "bl_regioninit.h"

/**********************************************************
Description : Copy words from src to dst while dst < end.
Input       : src, dst, end -- word aligned
Output      : None
Assumptions : was sub_FFF0B3E4 (0xFFF0B3E4).  Unsigned pointer compare.
***********************************************************/
void bl_copyWords(const kal_uint32 *src, kal_uint32 *dst, kal_uint32 *end)
{
   while (dst < end)
   {
      *dst++ = *src++;
   }
}

/**********************************************************
Description : Write zero words from start while start < end.
Input       : start, end -- word aligned
Output      : None
Assumptions : was sub_FFF0B3F8 (0xFFF0B3F8).
***********************************************************/
void bl_zeroWords(kal_uint32 *start, kal_uint32 *end)
{
   while (start < end)
   {
      *start++ = 0;
   }
}

/**********************************************************
Description : Set up SRAM: copy .data from ROM, zero .bss.
Input       : None
Output      : None
Assumptions : was sub_FFF0B3AC (0xFFF0B3AC).  The .bss range contains the
              USBDL state (0x700040B4) and the I/O block (0x70004558).
***********************************************************/
void bl_regionInit(void)
{
   kal_uint32 *dst = (kal_uint32 *)BROM_DATA_RAM_ADDR;
   kal_uint32 *bss = (kal_uint32 *)BROM_BSS_ADDR;

   bl_copyWords((const kal_uint32 *)BROM_DATA_ROM_ADDR, dst,
                (kal_uint32 *)(BROM_DATA_RAM_ADDR + BROM_DATA_SIZE));
   bl_zeroWords(bss, (kal_uint32 *)(BROM_BSS_ADDR + BROM_BSS_SIZE));
}
