/* boot.S - entry from the CDFJ+ driver (CALLFN $FF). The driver calls us in
 * ARM state through BX; we run main() in Thumb and return to the driver. */
	.syntax unified
	.thumb
	.section .boot, "ax", %progbits
	.global _entry
	.thumb_func
_entry:
	push    {r4-r7, lr}
	ldr     r0, =main
	bl      call_r0
	pop     {r4-r7}
	pop     {r0}
	bx      r0
	.thumb_func
call_r0:
	bx      r0
	.ltorg
