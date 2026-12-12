;*****************************************************************************
;
; Filename:
; ---------
;   bl_regioninit.s
;
; Project:
; --------
;   MT6260A BROM reconstruction
;
; Description:
; ------------
;   armasm (RVCT) syntax copy of src/bl_regioninit.S, for the optional
;   byte-match check tests/match_asm_rvct.sh.  src/bl_regioninit.S is the
;   primary source and the one documented in detail; keep both in step.
;
; Source:
; -------
;   ROM 0xFFF0B3AC .. 0xFFF0B41F (code and literal pool)
;   Behaviour: [dump], byte-identical (tests/match_asm_rvct.sh)
;
;============================================================================
;****************************************************************************

        AREA    |.text.regioninit|, CODE, READONLY
        CODE32                          ; ARM state (ADS 1.2 spelling; RVCT accepts it too)

        EXPORT  bl_regionInit
        EXPORT  bl_copyWords
        EXPORT  bl_zeroWords
        EXPORT  bl_regioninit_end

; void bl_regionInit(void)                                    0xFFF0B3AC
bl_regionInit
        STMFD   sp!, {r0-r4, lr}
        LDR     r0, rom_data                ; source
        LDR     r1, ram_data                ; destination
        MOV     r2, r1
        LDR     r4, data_size
        ADD     r2, r2, r4                  ; end = destination + size
        BL      bl_copyWords
        LDR     r2, bss_size
        LDR     r0, bss_start
        MOV     r1, r0
        ADD     r1, r1, r2                  ; end = start + size
        BL      bl_zeroWords
        LDMFD   sp!, {r0-r4, lr}
        BX      lr

; void bl_copyWords(const u32 *src, u32 *dst, u32 *end)       0xFFF0B3E4
bl_copyWords
        CMP     r1, r2
        LDRCC   r3, [r0], #4
        STRCC   r3, [r1], #4
        BCC     bl_copyWords
        BX      lr

; void bl_zeroWords(u32 *start, u32 *end)                     0xFFF0B3F8
bl_zeroWords
        MOV     r2, #0
        CMP     r0, r1
        STRCC   r2, [r0], #4
        BCC     bl_zeroWords
        BX      lr

; literal pool  [dump]
rom_data    DCD 0xFFF0BF88                  ; initialised data image in ROM
ram_data    DCD 0x70003F60                  ; its SRAM address (the stack top)
data_size   DCD 0x130
bss_size    DCD 0x6D4
bss_start   DCD 0x70004090                  ; .bss ends at 0x70004764
bl_regioninit_end

        END
