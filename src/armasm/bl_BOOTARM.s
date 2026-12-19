;*****************************************************************************
;
; Filename:
; ---------
;   bl_BOOTARM.s
;
; Project:
; --------
;   MT6260A BROM reconstruction
;
; Description:
; ------------
;   armasm (RVCT) syntax copy of src/bl_BOOTARM.S, for the optional byte-match
;   check tests/match_asm_rvct.sh.  src/bl_BOOTARM.S is the primary source and
;   the one documented in detail; keep both in step.
;
; Source:
; -------
;   ROM 0xFFF00000..0xFFF0013F
;   Behaviour: [dump], byte-identical (tests/match_asm_rvct.sh)
;
;============================================================================
;****************************************************************************

        AREA    |.text.boot|, CODE, READONLY
        CODE32                          ; ARM state (ADS 1.2 spelling; RVCT accepts it too)

        IMPORT  bl_timerInit                ; 0xFFF0AACC, ARM
        IMPORT  bl_regionInit               ; 0xFFF0B3AC, ARM
        IMPORT  brom_nullsub_64CC           ; 0xFFF064CC, ARM
        IMPORT  brom_main                   ; 0xFFF08148, Thumb

        EXPORT  brom_vectors
        EXPORT  brom_reset
        EXPORT  brom_reset_tail
        EXPORT  brom_boot_end

brom_vectors
        B       brom_reset                  ; 0x00 reset
        B       {PC}                        ; 0x04 undefined instruction
        B       {PC}                        ; 0x08 software interrupt
        B       {PC}                        ; 0x0C prefetch abort
        B       {PC}                        ; 0x10 data abort
        B       {PC}                        ; 0x14 reserved
        B       {PC}                        ; 0x18 irq
        B       {PC}                        ; 0x1C fiq

; SRAM bank base addresses; each one is read once at reset.  [dump]
brom_sram_bank0 DCD 0x70000000
brom_sram_bank1 DCD 0x70002000
brom_sram_bank2 DCD 0x70004000
brom_sram_bank3 DCD 0x70006000
brom_sram_bank4 DCD 0x70008000
brom_sram_bank5 DCD 0x7000B000
brom_marker     DCD 0xBBBBBBBB              ; also reloaded into r0-r3 before the jump

brom_reset
        MOV     r0, #0                      ; clear every register
        MOV     r1, #0
        MOV     r2, #0
        MOV     r3, #0
        MOV     r4, #0
        MOV     r5, #0
        MOV     r6, #0
        MOV     r7, #0
        MOV     r8, #0
        MOV     r9, #0
        MOV     sl, #0
        MOV     fp, #0
        MOV     ip, #0
        MOV     sp, #0
        MOV     lr, #0
        MRS     r0, CPSR                    ; mask IRQ and FIQ
        MOV     r1, #0xC0
        ORR     r0, r0, r1
        MSR     CPSR_fsxc, r0

        LDR     r2, brom_sram_bank0         ; touch each SRAM bank
        LDR     r2, [r2]
        LDR     r2, brom_sram_bank1
        LDR     r2, [r2]
        LDR     r2, brom_sram_bank2
        LDR     r2, [r2]
        LDR     r2, brom_sram_bank3
        LDR     r2, [r2]
        LDR     r2, brom_sram_bank4
        LDR     r2, [r2]
        LDR     r2, brom_sram_bank5
        LDR     r2, [r2]
        LDR     r2, brom_pool_unused        ; value is loaded but never used
        LDR     r2, [r2]
        LDR     r3, brom_pool_stack
        LDR     r3, [r3]                    ; stack top constant stored in ROM
        SUB     r1, r3, #8
        MOV     sp, r1
        MOV     r0, #1
        BL      bl_timerInit
        BL      bl_regionInit
        BL      brom_nullsub_64CC
        BLX     brom_main                   ; Thumb; does not return in practice
brom_reset_tail
        MOV     lr, r0
        MOV     r4, r1
        MOV     r5, r2
        LDR     r3, brom_pool_stack
        LDR     r3, [r3]
        SUB     r1, r3, #8
        MOV     sp, r1                      ; reset the stack
        LDR     r0, brom_pool_marker
        LDR     r0, [r0]
        MOV     r1, r0
        MOV     r2, r0
        MOV     r3, r0
        MOV     r6, #0
        MOV     r7, #0
        MOV     r8, #0
        MOV     r9, #0
        MOV     sl, #0
        MOV     fp, #0
        MOV     ip, #0
        BX      lr                          ; lr = r0 returned by brom_main

; literal pool: addresses of ROM cells.  [dump]
brom_pool_unused DCD 0xFFF0BC5C             ; cell holds 0x70003A60
brom_pool_stack  DCD 0xFFF0BC58             ; cell holds 0x70003F60 (stack top)
brom_pool_marker DCD 0xFFF00038             ; the 0xBBBBBBBB marker above
brom_boot_end

        END
