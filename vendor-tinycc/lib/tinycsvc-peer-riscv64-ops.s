/* tinycsvc-peer-riscv64-ops.s - the assembly floor of
 * the peer resource surface: the ledger's exclusive
 * atomics and the entry a migrated CPU starts on.
 *
 * This is the boundary compiled C cannot cross, the same
 * place the stub family's assembly always lived: a CPU
 * the stub releases arrives with no stack of its own, and
 * establishing one is the trampoline's first act.
 * Everything above this floor is C.
 *
 * Assembled by TCC's own assembler as part of
 * libtinycplat.a; its riscv64 assembler knows the A
 * extension's mnemonics (lr.w/sc.w with ordering
 * suffixes), so unlike the aarch64 floor nothing here is
 * emitted as encodings.
 *
 * The entry context is one struct the starting side
 * fills in before the release:
 *   +0   stack top for the new CPU
 *   +8   the CPU index the worker loop runs under
 * (No page-table field, the aarch64 context's second
 * word: the worker runs in M-mode with satp bare, the
 * mode the stub's park loop already leaves in place, so
 * there is no translation regime for the trampoline to
 * establish.)
 */

	.text

/* int __peer_cas32(volatile uint32_t *p, uint32_t old,
 *                  uint32_t new) - 1 when the swap landed */
	.globl	__peer_cas32
__peer_cas32:
1:	lr.w.aq	t0, (a0)
	bne	t0, a1, 2f
	sc.w.rl	t0, a2, (a0)
	bnez	t0, 1b
	li	a0, 1
	ret
2:	li	a0, 0
	ret

/* void __peer_lock(volatile uint32_t *p) */
	.globl	__peer_lock
__peer_lock:
1:	lr.w.aq	t0, (a0)
	bnez	t0, 1b
	li	t0, 1
	sc.w.rl	t0, t0, (a0)
	bnez	t0, 1b
	ret

/* void __peer_unlock(volatile uint32_t *p) */
	.globl	__peer_unlock
__peer_unlock:
	amoswap.w.rl	zero, zero, (a0)
	ret

/* void __peer_cpu_entry(void) - entered through the
 * stub's M-mode release with a0 = the context struct
 * above and interrupts masked; the stub has already
 * established the M-mode state (its own trap vector
 * stays installed for the worker's whole tenure). */
	.globl	__peer_cpu_entry
__peer_cpu_entry:
	ld	sp, 0(a0)
	ld	a0, 8(a0)
	call	tinycsvc_peer_cpu_main
1:	wfi			/* main hands the hart back
				 * through the park address;
				 * this loop is only a
				 * backstop */
	j	1b
