;=============================================================================
; Midnight Mansion 2600 - 6507 side (CDFJ+)
;
; ROM map (file offsets):
;   $00000-$007FF  CDFJ+ driver (ARM)
;   $00800-$017FF  bank 0: this file (6507 $1000-$1FFF)
;   $01800-...     ARM code and the mansion data (see src/arm/link.ld)
;
; The 6507 only runs the frame loop and the display kernel. The ARM builds a
; display list every frame: one routine address per scanline (FASTJMP stream)
; and the values each routine stores (fast-fetch datastreams).
;
; Every kernel routine takes exactly 76 cycles and ends with JMP FASTJMP1,
; so routines chain line after line with no WSYNC.
;=============================================================================
	PROCESSOR 6502

FF_LDX    = $A2             ; driver option: LDX # fast fetch on
FF_LDY    = $A0             ; driver option: LDY # fast fetch on
FF_OFFSET = 200             ; LDA/LDX/LDY #(200+n) read datastream n
POS_ADJ   = 3               ; PosObject calibration

	INCLUDE "vcs.h"
	INCLUDE "cdfjplus.h"
	INCLUDE "layout.inc"

; datastream operands
F_COLUPF  = FF_OFFSET + S_COLUPF
F_GRP0    = FF_OFFSET + S_GRP0
F_GRP1    = FF_OFFSET + S_GRP1
F_COLUP0  = FF_OFFSET + S_COLUP0
F_PF2L    = FF_OFFSET + S_PF2L
F_COLUP1  = FF_OFFSET + S_COLUP1
F_PF0R    = FF_OFFSET + S_PF0R
F_PF1R    = FF_OFFSET + S_PF1R
F_PF2R    = FF_OFFSET + S_PF2R
F_HMP0    = FF_OFFSET + S_HMP0
F_HMP1    = FF_OFFSET + S_HMP1
F_PF0L    = FF_OFFSET + S_PF0L
F_PF1L    = FF_OFFSET + S_PF1L
F_X       = FF_OFFSET + S_X
F_T0      = FF_OFFSET + S_T0
F_T1      = FF_OFFSET + S_T1
F_T2      = FF_OFFSET + S_T2
F_T3      = FF_OFFSET + S_T3
F_T4      = FF_OFFSET + S_T4
F_T5      = FF_OFFSET + S_T5
F_TC0     = FF_OFFSET + S_TC0
F_TC1     = FF_OFFSET + S_TC1
F_HDR     = FF_OFFSET + S_HDR

	SEG.U VARS
	ORG $80
tmp       ds 1

	SEG CODE

;---- CDFJ+ driver (2048 bytes; three option bytes between the pieces) ----
	ORG $0000
	INCBIN "cdfjplus48_p1.bin"
	.byte FF_LDX
	INCBIN "cdfjplus48_p2.bin"
	.byte FF_LDY
	INCBIN "cdfjplus48_p3.bin"
	.byte FF_OFFSET
	INCBIN "cdfjplus48_p4.bin"
	IF * != $0800
	ECHO "CDFJ+ driver must be 2048 bytes"
	ERR
	ENDIF

;---- bank 0 ----
	ORG $0800
	RORG $1000

;-----------------------------------------------------------------------------
; Line routines. Aligned so none crosses a page (they have no branches anyway).
;-----------------------------------------------------------------------------

; KG: game line. HMOVE, both players (graphics, colour, drift), asymmetric
; playfield, playfield colour, and the next line's COLUBK.
;   COLUPF  8 | GRP0 13 | GRP1 18 | COLUP0 23 | PF2(L) 28 | COLUP1 33
;   PF0(R) 38 | PF1(R) 43 | PF2(R) 48 | HMP0 53 | HMP1 58
;   PF0(next L) 63 | PF1(next L) 68 | COLUBK(next) 73 | JMP 76
;-----------------------------------------------------------------------------
; PosObject: X = object (0 P0, 1 P1), A = x (0-159). One line; HMOVE after.
;-----------------------------------------------------------------------------
PosObject:
	clc
	adc #POS_ADJ                ; calibration (measured in Stella)
	sec
	sta WSYNC
.div	sbc #15
	bcs .div
.divEnd
	eor #7
	asl
	asl
	asl
	asl
	sta HMP0,x
	sta RESP0,x
	rts

	IF (>.div) != (>.divEnd)
	ECHO "PosObject loop crosses a page"
	ERR
	ENDIF

KG:
	sta HMOVE                   ; 3
	lda #F_COLUPF               ; 5
	sta COLUPF                  ; 8
	lda #F_GRP0                 ; 10
	sta GRP0                    ; 13
	lda #F_GRP1                 ; 15
	sta GRP1                    ; 18
	lda #F_COLUP0               ; 20
	sta COLUP0                  ; 23
	lda #F_PF2L                 ; 25
	sta PF2                     ; 28
	lda #F_COLUP1               ; 30
	sta COLUP1                  ; 33
	lda #F_PF0R                 ; 35
	sta PF0                     ; 38
	lda #F_PF1R                 ; 40
	sta PF1                     ; 43
	lda #F_PF2R                 ; 45
	sta PF2                     ; 48
	lda #F_HMP0                 ; 50
	sta HMP0                    ; 53
	lda #F_HMP1                 ; 55
	sta HMP1                    ; 58
	lda #F_PF0L                 ; 60
	sta PF0                     ; 63
	lda #F_PF1L                 ; 65
	sta PF1                     ; 68
	lda #F_X                    ; 70
	sta COLUBK                  ; 73
	jmp FASTJMP1                ; 76

; KGN: as KG, but the last value goes to NUSIZ1 (P1 size for the next line).
KGN:
	sta HMOVE
	lda #F_COLUPF
	sta COLUPF
	lda #F_GRP0
	sta GRP0
	lda #F_GRP1
	sta GRP1
	lda #F_COLUP0
	sta COLUP0
	lda #F_PF2L
	sta PF2
	lda #F_COLUP1
	sta COLUP1
	lda #F_PF0R
	sta PF0
	lda #F_PF1R
	sta PF1
	lda #F_PF2R
	sta PF2
	lda #F_HMP0
	sta HMP0
	lda #F_HMP1
	sta HMP1
	lda #F_PF0L
	sta PF0
	lda #F_PF1L
	sta PF1
	lda #F_X
	sta NUSIZ1
	jmp FASTJMP1

; KTX: one line of 48-pixel text (P0 at x=55, P1 at x=63, three copies close,
; VDELP0/1 on). The four fast stores end at cycles 45, 48, 51, 54.
KTX:
	lda #F_T0                   ; 2
	sta GRP0                    ; 5
	lda #F_T1                   ; 7
	sta GRP1                    ; 10
	lda #F_T2                   ; 12
	sta GRP0                    ; 15
	lda #F_TC0                  ; 17
	sta COLUP0                  ; 20
	lda #F_TC1                  ; 22
	sta COLUP1                  ; 25
	lda #F_T3                   ; 27
	ldx #F_T4                   ; 29
	ldy #F_T5                   ; 31
	nop                         ; 33
	nop                         ; 35
	nop                         ; 37
	nop                         ; 39
	bit tmp                     ; 42
	sta GRP1                    ; 45
	stx GRP0                    ; 48
	sty GRP1                    ; 51
	sta GRP0                    ; 54
	nop                         ; 56
	nop                         ; 58
	nop                         ; 60
	nop                         ; 62
	nop                         ; 64
	nop                         ; 66
	nop                         ; 68
	nop                         ; 70
	bit tmp                     ; 73
	jmp FASTJMP1                ; 76

; KBL: a blank line (whatever the TIA already shows: set things up before).
KBL:
	lda #0                      ; 2
	sta GRP0                    ; 5
	sta GRP1                    ; 8
	sta GRP0                    ; 11 (VDEL copies)
	sta PF0                     ; 14
	sta PF1                     ; 17
	sta PF2                     ; 20
	ldx #10                     ; 22
.d1	dex                         ; 10 passes: 9*5+4 = 49
	bne .d1                     ; 71
	nop                         ; 73
	jmp FASTJMP1                ; 76

; KHUD: switch from the room to the text area. Takes 4 lines:
; clear, position P0 (55) and P1 (63), HMOVE, settle.
KHUD:
	lda #0                      ; 2
	sta GRP0                    ; 5
	sta GRP1                    ; 8
	sta PF0                     ; 11
	sta PF1                     ; 14
	sta PF2                     ; 17
	sta COLUBK                  ; 20
	lda #3                      ; 22
	sta NUSIZ0                  ; 25
	sta NUSIZ1                  ; 28
	lda #1                      ; 30
	sta VDELP0                  ; 33
	sta VDELP1                  ; 36
	lda #55
	ldx #0
	jsr PosObject               ; ends on line 2
	lda #63
	ldx #1
	jsr PosObject               ; ends on line 3
	sta WSYNC                   ; line 4
	sta HMOVE                   ; 3
	lda #F_HDR                  ; 5  HUD background colour (last header byte)
	sta COLUBK                  ; 8
	ldx #10                     ; 10
.d2	dex                         ; 10 passes: 9*5+4 = 49
	bne .d2                     ; 59
	lda #0                      ; 61 (>24 cycles after HMOVE)
	sta HMP0                    ; 64
	sta HMP1                    ; 67
	nop                         ; 69
	nop                         ; 71
	nop                         ; 73
	jmp FASTJMP1                ; 76

; KEND: the last visible line is done: start the overscan.
KEND:
	lda #2
	sta VBLANK
	lda #0
	sta GRP0
	sta GRP1
	sta GRP0
	sta PF0
	sta PF1
	sta PF2
	sta COLUBK
	sta VDELP0
	sta VDELP1
	lda #OVERSCAN_TIM
	sta TIM64T
	lda #1
	jsr CallArm                 ; game update
.wo	lda INTIM
	bne .wo
	jmp Frame

;-----------------------------------------------------------------------------
; Boot
;-----------------------------------------------------------------------------
Reset:
	sei
	cld
	ldx #$FF
	txs
	lda #0
.clr	sta $00,x
	dex
	bne .clr
	sta $00
	lda #FASTON
	sta SETMODE
	lda #2
	sta VBLANK
	lda #0
	jsr CallArm                 ; init

;-----------------------------------------------------------------------------
; Frame: VSYNC, VBLANK (ARM builds the frame), kernel, overscan (ARM updates)
;-----------------------------------------------------------------------------
Frame:
	lda #2
	sta WSYNC
	sta VSYNC
	sta WSYNC
	sta WSYNC
	sta WSYNC
	lda #0
	sta VSYNC
	lda #VBLANK_TIM
	sta TIM64T
	lda #2
	jsr CallArm                 ; build this frame's display list

	lda #F_HDR                  ; P0 x
	ldx #0
	jsr PosObject
	lda #F_HDR                  ; P1 x
	ldx #1
	jsr PosObject
	sta WSYNC
	sta HMOVE
	lda #F_HDR
	sta CTRLPF
	lda #F_HDR
	sta NUSIZ0
	lda #F_HDR
	sta NUSIZ1
	lda #F_HDR
	sta AUDC0
	lda #F_HDR
	sta AUDF0
	lda #F_HDR
	sta AUDV0
	lda #F_HDR
	sta AUDC1
	lda #F_HDR
	sta AUDF1
	lda #F_HDR
	sta AUDV1
	lda #0
	sta VDELP0
	sta VDELP1
	sta REFP0
	sta REFP1
	; values for the first room line
	lda #F_PF0L
	sta PF0
	lda #F_PF1L
	sta PF1
	lda #F_X
	sta COLUBK
	lda #F_HMP0
	sta HMP0
	lda #F_HMP1
	sta HMP1
.wv	lda INTIM
	bne .wv
	sta WSYNC
	lda #0                      ; 2
	sta VBLANK                  ; 5
	ldx #13                     ; 7
.d3	dex                         ; 13 passes: 12*5+4 = 64
	bne .d3                     ; 71
	nop                         ; 73
	jmp FASTJMP1                ; 76: the display list starts on the next line

;-----------------------------------------------------------------------------
; CallArm: A = function. Writes the inputs and the function number to display
; data offset 0, then runs the ARM code.
;-----------------------------------------------------------------------------
CallArm:
	ldx #0
	stx DSPTR
	stx DSPTR
	sta DSWRITE
	lda SWCHA
	sta DSWRITE
	lda INPT4
	sta DSWRITE
	lda INPT5
	sta DSWRITE
	lda SWCHB
	sta DSWRITE
	lda #$FF
	sta CALLFN
	rts

	IF * > $1FF3
	ECHO "bank 0 overflows into the hotspots"
	ERR
	ENDIF

;---- CDFJ+ header words (read by the driver/Stella from the file) and vectors ----
	ORG $17F4
	RORG $1FF4
	.byte $DC,$7F,$00,$40       ; C stack pointer $40007FDC (32 KB of cart RAM)
	.byte $01,$18,$00,$00       ; C entry $1800, Thumb
	ORG $17FC
	RORG $1FFC
	.word Reset
	.word Reset

;---- ARM code and data ----
	ORG $1800
	INCBIN "armcode.bin"
