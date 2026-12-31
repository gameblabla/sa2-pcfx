/*
 * One floor line of the special stage's affine BG0, after FE_game's
 * asm/floor7_irq.S. The timer runs at one interrupt per scanline (91 ticks of
 * 15 clocks) and starts at the horizon. The raster counter picks the row, so a
 * late interrupt corrects itself. It may land between a KING register select
 * and its data: the select is read first and written back.
 *
 * FLOOR_Z is low RAM below 0x7C00, where nothing is linked. It is reached from
 * r0 and shares a DRAM page with the interrupt vectors.
 *   +0x00 saved r10 r11 r12
 *   +0x0C rows of the shown frame, 8 bytes each
 *   +0x10 offset of the floor's last row, which ends it
 *   +0x14 register list that brings the sky back: value << 16 | register, 0 ends
 */
FLOOR_Z = 0x7BC0
FLOOR_FIRST = 121	/* FIRST_ROW in special.h */

	.section .text.floor_irq,"ax"
	.global	_floor_line_irq
	.balign	8
_floor_line_irq:
	st.w	r10, FLOOR_Z+0x00[r0]
	st.w	r11, FLOOR_Z+0x04[r0]
	in.h	0x600[r0], r11
	st.w	r12, FLOOR_Z+0x08[r0]
	shl	16, r11			/* the select rides in the upper half */
1:	in.h	0x300[r0], r12		/* the counter can return one bad sample */
	in.h	0x300[r0], r10
	andi	0x3FE0, r12, r12
	andi	0x3FE0, r10, r10
	cmp	r10, r12
	bne	1b
	ld.w	FLOOR_Z+0x10[r0], r10
	shr	2, r12			/* counter * 8 */
	addi	-8*FLOOR_FIRST, r12, r12	/* a line of the next field counts as past the end */
	cmp	r10, r12
	bnl	3f
	ld.w	FLOOR_Z+0x0C[r0], r10
	movea	0x38, r11, r11
	add	r12, r10
	ld.w	0[r10], r12		/* A | C << 16 */
	out.h	r11, 0x600[r0]
	add	2, r11
	out.h	r12, 0x604[r0]
	shr	16, r12
	out.h	r11, 0x600[r0]
	out.h	r12, 0x604[r0]
	addi	-10, r11, r11		/* 0x30: X scroll, equal to the center X */
	nop
	ld.w	4[r10], r12		/* X | Y << 16 */
	out.h	r11, 0x600[r0]
	out.h	r12, 0x604[r0]
	addi	12, r11, r11		/* 0x3C, 0x3D: center */
	out.h	r11, 0x600[r0]
	out.h	r12, 0x604[r0]
	add	1, r11
	shr	16, r12
	out.h	r11, 0x600[r0]
	out.h	r12, 0x604[r0]
	mov	3, r10			/* acknowledge and go on */
2:	shr	16, r11
	andi	0x7F, r11, r11
	out.h	r11, 0x600[r0]
	out.h	r10, 0xF00[r0]
	ld.w	FLOOR_Z+0x08[r0], r12
	ld.w	FLOOR_Z+0x00[r0], r10
	ld.w	FLOOR_Z+0x04[r0], r11
	reti

3:	ld.w	FLOOR_Z+0x14[r0], r10	/* below the floor */
	br	5f
4:	out.h	r12, 0x600[r0]
	shr	16, r12
	add	4, r10
	out.h	r12, 0x604[r0]
5:	ld.w	0[r10], r12
	cmp	r0, r12
	bne	4b
	mov	r0, r10			/* stop the timer */
	br	2b
