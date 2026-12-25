; Pocket80 simulator - startup code of the demo ROM

.module crt0
.z80

.globl _main
.globl _on_timer
.globl _on_serial

.area _HEADER (ABS)
.org 0x0000
			di
			ld sp, #0x0000
			im 2
			ld a, #0x01
			ld i, a
			call gsinit
			call _main
halted:
			halt
			jr halted

.org 0x0100
			; CTC, only the channel 3 is used
			.word unexpected, unexpected, unexpected, timer
			; SIO, one vector
			.word serial

unexpected:
			ei
			reti
serial:
			push hl
			ld hl, #_on_serial
			jr handler
timer:
			push hl
			ld hl, #_on_timer
handler:
			push af
			push bc
			push de
			push ix
			push iy
			call call_hl
			pop iy
			pop ix
			pop de
			pop bc
			pop af
			pop hl
			ei
			reti
call_hl:
			jp (hl)

.area _HOME
.area _CODE
.area _INITIALIZER
.area _GSINIT
.area _GSFINAL
.area _DATA
.area _INITIALIZED
.area _BSEG
.area _BSS
.area _HEAP

.globl l__DATA
.globl s__DATA

.area _GSINIT
gsinit:
			ld hl, #s__DATA
			ld de, #s__DATA + 1
			ld bc, #l__DATA
			ld (hl), #0
			ldir
.area _GSFINAL
			ret
