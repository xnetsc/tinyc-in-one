/* The module carrier's transition stub (route A of the SVM
 * ladder, tests/tinycplat/run_svm_launch.sh).
 *
 * The module calls tc164_stub_entry in place, in its own
 * text (page-aligned, one page - see the note at the image
 * start below).  The stub moves the
 * CPU from the host kernel's environment to the carrier's
 * identity-mapped one - private IDT, dedicated stack, the
 * identity CR3 the module built - calls the payload's entry
 * (the region base), then restores everything and returns
 * the payload's result.  All data lives in slots at fixed
 * offsets from tc164_slots; the module patches the "in"
 * slots before the call:
 *
 *   +0   saved_rsp        +32  stack_top (in)
 *   +8   saved_cr3        +40  idt_va (in)
 *   +16  identity_cr3     +48  result (out)
 *   +24  entry_fn (in)    +56  event counter (handler bumps)
 *   +64  saved IDTR (10 bytes: limit, then base at +66)
 *   +80  work IDTR (10 bytes: limit, then base at +82)
 *
 * The interrupt handler is a safety net only: it counts the
 * event and iretq's.  That frame shape is exact for NMI and
 * maskable interrupts (maskable interrupts are off for the
 * whole run anyway); it is not an exception framework, and
 * the run is not expected to take exceptions at all.
 */
	.text
	.globl	tc164_stub_start
	.globl	tc164_stub_end
	.globl	tc164_stub_entry
	.globl	tc164_stub_handler
	.globl	tc164_slots
	/* the code image must fit in one page: the module
	 * runs it in place from its own text and maps that
	 * single page at its VA in the carrier tables (the
	 * slots have a page of their own in .data; the module
	 * checks both fits at load) */
	.balign	4096
tc164_stub_start:
tc164_stub_entry:
	cli
	pushfq
	push	%rbx
	push	%rbp
	push	%r12
	push	%r13
	push	%r14
	push	%r15
	lea	tc164_slots(%rip), %rbx
	mov	%rsp, 0(%rbx)		/* saved_rsp */
	mov	%cr3, %rax
	mov	%rax, 8(%rbx)		/* saved_cr3 */
	sidt	64(%rbx)		/* saved IDTR */
	mov	40(%rbx), %rax		/* idt_va */
	mov	%rax, 82(%rbx)		/* work IDTR base: the
					 * pseudo-descriptor is the
					 * limit on 2 bytes and the
					 * base on the 8 right after,
					 * no padding between */
	movw	$4095, 80(%rbx)		/* work IDTR limit */
	lidt	80(%rbx)
	mov	32(%rbx), %rsp		/* dedicated stack */
	mov	16(%rbx), %rax		/* identity CR3 */
	mov	%rax, %cr3
	mov	24(%rbx), %rax		/* payload entry */
	call	*%rax
	mov	%rax, 48(%rbx)		/* result */
	mov	8(%rbx), %rax		/* host CR3 */
	mov	%rax, %cr3
	lidt	64(%rbx)		/* host IDTR */
	mov	48(%rbx), %rax		/* result -> return value */
	mov	0(%rbx), %rsp		/* host stack */
	pop	%r15
	pop	%r14
	pop	%r13
	pop	%r12
	pop	%rbp
	pop	%rbx
	popfq
	ret

tc164_stub_handler:
	lock incq tc164_slots+56(%rip)
	iretq
tc164_stub_end:

	/* the slots live in .data, not with the code above:
	 * module text pages are read-only once the module is
	 * loaded, and the stub and its owner both write here.
	 * One page of their own, like the code image, so the
	 * carrier tables map them with a single entry each. */
	.section .data
	.balign	4096
tc164_slots:
	.space	128, 0
