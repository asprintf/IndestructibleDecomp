/*****************************************************************************
 *
 * Filename:
 * ---------
 *   bl_BOOTARM.S
 *
 * Project:
 * --------
 *   MT6260A BROM reconstruction
 *
 * Description:
 * ------------
 *   Exception vectors, SRAM bank table and reset code of the BROM.
 *   Layout: 0x00 vectors | 0x20 SRAM bank table | 0x38 marker | 0x3C reset code
 *           0x130 final bx lr (end of reset code) | 0x134 literal pool
 *
 * Source:
 * -------
 *   ROM 0xFFF00000..0xFFF0013F
 *   Original IDA functions covered: 0xFFF0003C (reset code up to main) and 0xFFF000E4 (the tail after main returns).
 *   File name: [guess]
 *   Behaviour: [dump], byte-identical (tests/match_asm.sh)
 *
 *============================================================================
 ****************************************************************************/
        .syntax unified
        .arm
        .section .text.boot, "ax"
        .globl  brom_vectors
brom_vectors:
        b       brom_reset                  @ 0x00 reset
        b       .                           @ 0x04 undefined instruction
        b       .                           @ 0x08 software interrupt
        b       .                           @ 0x0C prefetch abort
        b       .                           @ 0x10 data abort
        b       .                           @ 0x14 reserved
        b       .                           @ 0x18 irq
        b       .                           @ 0x1C fiq

/* SRAM bank base addresses; each one is read once at reset.  [dump] */
brom_sram_bank0: .word 0x70000000
brom_sram_bank1: .word 0x70002000
brom_sram_bank2: .word 0x70004000
brom_sram_bank3: .word 0x70006000
brom_sram_bank4: .word 0x70008000
brom_sram_bank5: .word 0x7000B000
brom_marker:     .word 0xBBBBBBBB           @ also reloaded into r0-r3 before the jump

        .globl  brom_reset
brom_reset:
        mov     r0, #0                      @ clear every register
        mov     r1, #0
        mov     r2, #0
        mov     r3, #0
        mov     r4, #0
        mov     r5, #0
        mov     r6, #0
        mov     r7, #0
        mov     r8, #0
        mov     r9, #0
        mov     sl, #0
        mov     fp, #0
        mov     ip, #0
        mov     sp, #0
        mov     lr, #0
        mrs     r0, CPSR                    @ mask IRQ and FIQ
        mov     r1, #0xC0
        orr     r0, r0, r1
        msr     CPSR_fsxc, r0

        ldr     r2, brom_sram_bank0         @ touch each SRAM bank
        ldr     r2, [r2]
        ldr     r2, brom_sram_bank1
        ldr     r2, [r2]
        ldr     r2, brom_sram_bank2
        ldr     r2, [r2]
        ldr     r2, brom_sram_bank3
        ldr     r2, [r2]
        ldr     r2, brom_sram_bank4
        ldr     r2, [r2]
        ldr     r2, brom_sram_bank5
        ldr     r2, [r2]
        ldr     r2, brom_pool_unused        @ value is loaded but never used
        ldr     r2, [r2]
        ldr     r3, brom_pool_stack
        ldr     r3, [r3]                    @ stack top constant stored in ROM
        sub     r1, r3, #8
        mov     sp, r1
        mov     r0, #1
        bl      bl_timerInit                @ 0xFFF0AACC
        bl      bl_regionInit               @ 0xFFF0B3AC
        bl      brom_nullsub_64CC           @ 0xFFF064CC
        blx     brom_main                   @ 0xFFF08148, Thumb; does not return in practice
                                            @ (it ends in loops/jumps); the code below is
                                            @ only reached if it ever does
        .globl  brom_reset_tail
brom_reset_tail:
        mov     lr, r0
        mov     r4, r1
        mov     r5, r2
        ldr     r3, brom_pool_stack
        ldr     r3, [r3]
        sub     r1, r3, #8
        mov     sp, r1                      @ reset the stack
        ldr     r0, brom_pool_marker
        ldr     r0, [r0]
        mov     r1, r0
        mov     r2, r0
        mov     r3, r0
        mov     r6, #0
        mov     r7, #0
        mov     r8, #0
        mov     r9, #0
        mov     sl, #0
        mov     fp, #0
        mov     ip, #0
        bx      lr                          @ lr = r0 returned by brom_main

/* literal pool: addresses of ROM cells.  [dump] */
brom_pool_unused: .word 0xFFF0BC5C          @ cell holds 0x70003A60
brom_pool_stack:  .word 0xFFF0BC58          @ cell holds 0x70003F60 (stack top)
brom_pool_marker: .word 0xFFF00038          @ the 0xBBBBBBBB marker above
        .globl  brom_boot_end
brom_boot_end:
