/* tinycsvc-peer-x86_64-ops.s - the assembly floor of the
 * peer resource surface on x86_64: the ledger's lock.
 *
 * The ledger lock is the one primitive the two sides of
 * the partition must speak identically (the service side's
 * worker speaks it with the compiler's atomic builtins,
 * which lower to the same locked compare-and-swap).  The
 * unlock is a plain store: on this architecture a store is
 * not reordered ahead of the stores it must publish, which
 * is all the release half of the protocol needs.
 *
 * The migrated CPU's startup climb (real mode to long
 * mode) is not here: it is a page image both this library
 * and the entry stub share, kept as data in
 * tinycsvc-peer-x86_64.c - see
 * tests/tinycplat/stubs/peer-trampoline-x86_64.S for its
 * source.
 */

	.text

/* void __peer_lock(volatile uint32_t *p) */
	.globl	__peer_lock
	.type	__peer_lock, %function
__peer_lock:
1:	movl	$1, %ecx
	xorl	%eax, %eax
	lock cmpxchg %ecx, (%rdi)
	je	2f
3:	pause
	cmpl	$0, (%rdi)
	jne	3b
	jmp	1b
2:	ret

/* void __peer_unlock(volatile uint32_t *p) */
	.globl	__peer_unlock
	.type	__peer_unlock, %function
__peer_unlock:
	movl	$0, (%rdi)
	ret

/* uint16_t peer_read_cs(void) / peer_read_ss(void): the
 * calling CPU's current segment selectors, which flat_start
 * records into the handover block for the migrated CPU */
	.globl	peer_read_cs
	.type	peer_read_cs, %function
peer_read_cs:
	xorl	%eax, %eax
	movw	%cs, %ax
	ret

	.globl	peer_read_ss
	.type	peer_read_ss, %function
peer_read_ss:
	xorl	%eax, %eax
	movw	%ss, %ax
	ret

/* void peer_cpu_adopt_gdt(const struct tinycplat_dtr *d,
 *                         uint64_t cs, uint64_t ss)
 *
 * Load the flat side's GDT on the migrated CPU and reload
 * every segment register from it, so this CPU runs with the
 * same descriptor tables as the CPU that sent it here.  The
 * far return reloads CS; the plain moves reload the data
 * selectors (their bases are the descriptors' own, which
 * for the flat data segments is zero).  Runs with
 * interrupts masked: no gate can be delivered between the
 * lgdt and the reloads. */
	.globl	peer_cpu_adopt_gdt
	.type	peer_cpu_adopt_gdt, %function
peer_cpu_adopt_gdt:
	lgdt	(%rdi)
	pushq	%rsi
	leaq	1f(%rip), %rax
	pushq	%rax
	.byte	0x48, 0xcb	/* lretq: reload CS from the stack */
1:	movq	%rdx, %rax
	movw	%ax, %ss
	movw	%ax, %ds
	movw	%ax, %es
	movw	%ax, %fs
	movw	%ax, %gs
	ret
