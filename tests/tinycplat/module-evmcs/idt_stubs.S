/* Guest IDT stubs for the route A carrier session.
 *
 * While the payload runs, the current CPU's IDT is the carrier's
 * own table, and these stubs are what the guest's exceptions and
 * interrupts land in. Everything a stub records goes to fixed
 * slots of the guest mailbox page (guest VA 0x601000, slot i at
 * byte offset 8*i):
 *
 *   slot 5/6  vector 6 (#UD) record: vector, then vector again
 *   slot 9    unexpected exception vector (then the stub fails
 *             the guest through CPUID leaf 0x400000FF)
 *   slot 10   IRQ 48 delivered marker
 *   slot 13   machine-check arrivals during the session (counted
 *             and dismissed; the session window is interrupts-off
 *             and microseconds long)
 *   slot 14   NMI arrivals during the session (counted, dismissed)
 *   slot 15   other interrupt arrivals (counted, dismissed; the
 *             host side issues the LAPIC EOI after the session)
 *
 * The stubs touch nothing outside the mailbox page: no stack
 * switch is configured (all gates IST=0) and the guest runs on
 * its own mapped stack. */
	.text
	.equ MB, 0x601000

	.macro EXC_STUB v, err
	.globl exc_stub_\v
	.type exc_stub_\v, @function
exc_stub_\v:
	.if \err == 0
	pushq $0
	.endif
	pushq $\v
	jmp exc_common
	.endm

	EXC_STUB 0, 0
	EXC_STUB 1, 0
	EXC_STUB 3, 0
	EXC_STUB 4, 0
	EXC_STUB 5, 0
	EXC_STUB 7, 0
	EXC_STUB 8, 1
	EXC_STUB 9, 0
	EXC_STUB 10, 1
	EXC_STUB 11, 1
	EXC_STUB 12, 1
	EXC_STUB 13, 1
	EXC_STUB 14, 1
	EXC_STUB 15, 0
	EXC_STUB 16, 0
	EXC_STUB 17, 1
	EXC_STUB 19, 0
	EXC_STUB 20, 0
	EXC_STUB 21, 1
	EXC_STUB 22, 0
	EXC_STUB 23, 0
	EXC_STUB 24, 0
	EXC_STUB 25, 0
	EXC_STUB 26, 0
	EXC_STUB 27, 0
	EXC_STUB 28, 0
	EXC_STUB 29, 1
	EXC_STUB 30, 1
	EXC_STUB 31, 0

/* Common tail for the generic exception stubs: record the vector
 * in slot 9 and terminate the guest through the payload's fail
 * leaf. Never returns. */
	.globl exc_common
exc_common:
	popq %rax		/* vector */
	popq %rcx		/* error code or dummy */
	movabs $(MB + 72), %rdx
	movq %rax, (%rdx)
	movl $0x400000FF, %eax
	xorl %ecx, %ecx
	cpuid
1:	jmp 1b

/* Vector 6 (#UD): record and resume - the payload's phase 3
 * expects its deliberate UD2 to be delivered here and skipped. */
	.globl ud_stub
	.type ud_stub, @function
ud_stub:
	pushq %rax
	pushq %rcx
	movabs $(MB + 40), %rax
	movq $6, (%rax)
	movabs $(MB + 48), %rax
	movq $6, (%rax)
	popq %rcx
	popq %rax
	iretq

/* Vector 2 (NMI) and vector 18 (#MC): arrivals while the host
 * CPU is lent to the session. Counted and dismissed so the
 * session can finish; the host kernel's own handlers never see
 * them, which the report names. */
	.globl nmi_stub
	.type nmi_stub, @function
nmi_stub:
	pushq %rax
	movabs $(MB + 112), %rax
	incq (%rax)
	popq %rax
	iretq

	.globl mc_stub
	.type mc_stub, @function
mc_stub:
	pushq %rax
	movabs $(MB + 104), %rax
	incq (%rax)
	popq %rax
	iretq

/* Vector 48: the payload injects this interrupt itself; delivery
 * is the phase 2 marker. */
	.globl carrier_irq48_stub
	.type carrier_irq48_stub, @function
carrier_irq48_stub:
	pushq %rax
	movabs $(MB + 80), %rax
	movq $48, (%rax)
	popq %rax
	iretq

/* Every other interrupt vector: count and dismiss. No EOI here -
 * the host side clears the LAPIC after the session, once per
 * counted arrival. */
	.globl carrier_irq_common
	.type carrier_irq_common, @function
carrier_irq_common:
	pushq %rax
	movabs $(MB + 120), %rax
	incq (%rax)
	popq %rax
	iretq

/* Entry table for vectors 0..31, indexed by vector. */
	.section .rodata, "a"
	.globl carrier_exc_entries
	.align 8
carrier_exc_entries:
	.quad exc_stub_0, exc_stub_1, nmi_stub, exc_stub_3
	.quad exc_stub_4, exc_stub_5, ud_stub, exc_stub_7
	.quad exc_stub_8, exc_stub_9, exc_stub_10, exc_stub_11
	.quad exc_stub_12, exc_stub_13, exc_stub_14, exc_stub_15
	.quad exc_stub_16, exc_stub_17, mc_stub, exc_stub_19
	.quad exc_stub_20, exc_stub_21, exc_stub_22, exc_stub_23
	.quad exc_stub_24, exc_stub_25, exc_stub_26, exc_stub_27
	.quad exc_stub_28, exc_stub_29, exc_stub_30, exc_stub_31
