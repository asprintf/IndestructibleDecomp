/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_regioninit.S
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Copy the initialised data from ROM to SRAM and clear the rest.  Runs from
 *   the reset code before any C runtime exists, so it must not use globals.
 *
 * Source:
 * -------
 *   ROM 0xFFF0B3AC .. 0xFFF0B41F (code and literal pool)
 *   Original IDA functions covered: 0xFFF0B3AC (region init), 0xFFF0B3E4 (word copy) and 0xFFF0B3F8 (word zero).
 *   File name: [guess] (the original tree has bl_regioninit.s)
 *   Behaviour: [dump], byte-identical (tests/match_asm.sh) and differentially
 *              tested (tests/difftest.py)
 *
 *============================================================================
 ****************************************************************************/
        .syntax unified
        .arm
        .section .text.regioninit, "ax"

/* void bl_regionInit(void)                                    0xFFF0B3AC
 * copy .data (0x130 bytes ROM 0xFFF0BF88 -> SRAM 0x70003F60), then zero
 * 0x70004090 .. 0x70004764.  Preserves r0-r4 (pushes them).  [dump] */
        .globl  bl_regionInit
        .type   bl_regionInit, %function
bl_regionInit:
        push    {r0, r1, r2, r3, r4, lr}
        ldr     r0, rom_data                @ source
        ldr     r1, ram_data                @ destination
        mov     r2, r1
        ldr     r4, data_size
        add     r2, r2, r4                  @ end = destination + size
        bl      bl_copyWords
        ldr     r2, bss_size
        ldr     r0, bss_start
        mov     r1, r0
        add     r1, r1, r2                  @ end = start + size
        bl      bl_zeroWords
        pop     {r0, r1, r2, r3, r4, lr}
        bx      lr

/* void bl_copyWords(const u32 *src, u32 *dst, u32 *end)       0xFFF0B3E4
 * while (dst < end) *dst++ = *src++;   (unsigned compare)  [dump] */
        .globl  bl_copyWords
        .type   bl_copyWords, %function
bl_copyWords:
        cmp     r1, r2
        ldrcc   r3, [r0], #4
        strcc   r3, [r1], #4
        bcc     bl_copyWords
        bx      lr

/* void bl_zeroWords(u32 *start, u32 *end)                     0xFFF0B3F8
 * while (start < end) *start++ = 0;   [dump] */
        .globl  bl_zeroWords
        .type   bl_zeroWords, %function
bl_zeroWords:
        mov     r2, #0                      @ reloaded every iteration: the loop
        cmp     r0, r1                      @ branches back to this instruction
        strcc   r2, [r0], #4
        bcc     bl_zeroWords
        bx      lr

/* literal pool  [dump] */
rom_data:   .word 0xFFF0BF88                @ initialised data image in ROM
ram_data:   .word 0x70003F60                @ its SRAM address (the stack top)
data_size:  .word 0x130
bss_size:   .word 0x6D4
bss_start:  .word 0x70004090                @ .bss ends at 0x70004764

        .globl  bl_regioninit_end
bl_regioninit_end:
