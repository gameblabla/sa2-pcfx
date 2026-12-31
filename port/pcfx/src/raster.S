/*
 * One BG3 scroll band. A heat haze changes the scroll on every second line, so
 * this runs about 107 times a field and does no more than it has to. Vertical
 * blank goes on to raster_blank() in effects.h, which starts the next field.
 *
 * raster_page is in low RAM and is reached from r0:
 *   +0x00 saved r10 r11 r12 r13
 *   +0x10 next band: line, X, Y, raster count at which to write it
 *         (0x7FFF ends the table)
 * The interrupt may land between a KING register select and its data: the
 * select is read first, which also acknowledges it, and written back.
 */
PAGE = _raster_page
RASTER_TOP = 22
RASTER_BLANK = 4

	.section .text.raster_irq,"ax"
	.global	_raster_line_irq
	.balign	8
_raster_line_irq:
	st.w	r10, lo(PAGE+0x00)[r0]
	st.w	r11, lo(PAGE+0x04)[r0]
	in.h	0x600[r0], r11
	st.w	r12, lo(PAGE+0x08)[r0]
	andi	0x800, r11, r12
	be	8f
1:	in.h	0x300[r0], r10		/* the counter can return one bad sample */
	in.h	0x300[r0], r12
	andi	0x3FE0, r10, r10
	andi	0x3FE0, r12, r12
	cmp	r10, r12
	bne	1b
	shr	5, r10
	addi	2-RASTER_TOP, r10, r12
	addi	-242, r12, r0		/* outside the picture? */
	bc	9f
	st.w	r13, lo(PAGE+0x0C)[r0]
	ld.w	lo(PAGE+0x10)[r0], r13
2:	ld.h	6[r13], r12		/* skip to the last band that is due */
	cmp	r10, r12
	bgt	3f
	movea	8, r13, r13
	br	2b
3:	ld.w	lo(PAGE+0x10)[r0], r10
	cmp	r10, r13
	be	4f
	st.w	r13, lo(PAGE+0x10)[r0]
	/* A negative line tags a split screen band. Both terrain planes share
	   its scroll and its low bits are the Y scroll of BG0. The entry after
	   it holds the X scroll of BG0, the scenery and the count of the next
	   tagged band. */
	ld.h	-8[r13], r10
	cmp	0, r10
	bge	10f
	movea	0x32, r0, r10
11:	out.h	r10, 0x600[r0]
	ld.h	-6[r13], r12
	out.h	r12, 0x604[r0]
	add	1, r10
	out.h	r10, 0x600[r0]
	ld.h	-4[r13], r12
	out.h	r12, 0x604[r0]
	add	1, r10
	addi	-0x36, r10, r0
	bne	11b
	movea	0x30, r0, r10
	out.h	r10, 0x600[r0]
	ld.h	0[r13], r12
	out.h	r12, 0x604[r0]
	add	1, r10
	out.h	r10, 0x600[r0]
	ld.h	-8[r13], r12
	andi	0x1FF, r12, r12
	out.h	r12, 0x604[r0]
	movea	8, r13, r13
	ld.h	-2[r13], r12
10:	movea	0x36, r0, r10
	out.h	r10, 0x600[r0]
	ld.h	-6[r13], r10
	out.h	r10, 0x604[r0]
	movea	0x37, r0, r10
	out.h	r10, 0x600[r0]
	ld.h	-4[r13], r10
	out.h	r10, 0x604[r0]
4:	movea	0x44, r0, r10
	out.h	r10, 0x600[r0]
	movea	0x7FFF, r0, r10
	cmp	r10, r12
	be	7f
	out.h	r12, 0x604[r0]
5:	in.h	0x300[r0], r10
	in.h	0x300[r0], r12
	andi	0x3FE0, r10, r10
	andi	0x3FE0, r12, r12
	cmp	r10, r12
	bne	5b
	shr	5, r10
	ld.h	6[r13], r12
	cmp	r12, r10
	bge	2b			/* too late for the comparator */
6:	ld.w	lo(PAGE+0x0C)[r0], r13
	andi	0x7F, r11, r11
	out.h	r11, 0x600[r0]
	ld.w	lo(PAGE+0x08)[r0], r12
	ld.w	lo(PAGE+0x04)[r0], r11
	ld.w	lo(PAGE+0x00)[r0], r10
	reti
7:	mov	RASTER_BLANK, r10
	out.h	r10, 0x604[r0]
	br	6b

8:	movea	0x53, r0, r12		/* ADPCM. Its status port releases the line. */
	out.h	r12, 0x600[r0]
	in.h	0x604[r0], r12
	andi	0x7F, r11, r11
	out.h	r11, 0x600[r0]
	ld.w	lo(PAGE+0x08)[r0], r12
	ld.w	lo(PAGE+0x04)[r0], r11
	ld.w	lo(PAGE+0x00)[r0], r10
	reti

9:	addi	-60, r3, r3
	st.w	r1, 0[r3]
	st.w	r6, 4[r3]
	st.w	r7, 8[r3]
	st.w	r8, 12[r3]
	st.w	r9, 16[r3]
	st.w	r11, 20[r3]
	st.w	r13, 24[r3]
	st.w	r14, 28[r3]
	st.w	r15, 32[r3]
	st.w	r16, 36[r3]
	st.w	r17, 40[r3]
	st.w	r18, 44[r3]
	st.w	r19, 48[r3]
	st.w	r30, 52[r3]
	st.w	r31, 56[r3]
	jal	_raster_blank
	ld.w	20[r3], r11
	ld.w	0[r3], r1
	ld.w	4[r3], r6
	ld.w	8[r3], r7
	ld.w	12[r3], r8
	ld.w	16[r3], r9
	ld.w	24[r3], r13
	ld.w	28[r3], r14
	ld.w	32[r3], r15
	ld.w	36[r3], r16
	ld.w	40[r3], r17
	ld.w	44[r3], r18
	ld.w	48[r3], r19
	ld.w	52[r3], r30
	ld.w	56[r3], r31
	addi	60, r3, r3
	andi	0x7F, r11, r11
	out.h	r11, 0x600[r0]
	ld.w	lo(PAGE+0x08)[r0], r12
	ld.w	lo(PAGE+0x04)[r0], r11
	ld.w	lo(PAGE+0x00)[r0], r10
	reti
