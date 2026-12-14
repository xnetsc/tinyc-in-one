/* tinycsvc-peer-aarch64-ops.s - the assembly floor of the
 * peer resource surface: the ledger's exclusive atomics,
 * the PSCI calls, and the entry a migrated CPU starts on.
 *
 * This is the boundary compiled C cannot cross, the same
 * place the stub family's assembly always lived: a CPU
 * that PSCI starts arrives with no stack, no MMU and no
 * FP access, and the instructions that establish those are
 * encoded in the state being left.  Everything above this
 * floor is C.
 *
 * TCC's assembler covers only part of the instruction set,
 * so the exclusive accesses, the system-register moves,
 * the barriers and the conditional branches are emitted as
 * .long encodings with the mnemonic annotated, the
 * convention of tinycplat-aarch64-ops.s; the branch
 * encodings carry the offsets of the layout below them,
 * which is why each function keeps its exact shape.
 *
 * The entry context is one struct the starting side fills
 * in before the call:
 *   +0   stack top for the new CPU
 *   +8   page table base (an identity table of 1 GiB blocks,
 *        built by tinycsvc-peer-aarch64.c)
 *   +16  the CPU index the worker loop runs under
 */

	.text

/* int __peer_cas32(volatile uint32_t *p, uint32_t old,
 *                  uint32_t new) - 1 when the swap landed */
	.globl	__peer_cas32
	.type	__peer_cas32, %function
__peer_cas32:
1:	.long	0x885ffc03	/* ldaxr w3, [x0] */
	.long	0x6b01007f	/* cmp   w3, w1 */
	.long	0x540000a1	/* b.ne  2f */
	.long	0x8803fc02	/* stlxr w3, w2, [x0] */
	.long	0x35ffff83	/* cbnz  w3, 1b */
	movz	w0, #1
	ret
2:	.long	0xd5033f5f	/* clrex */
	movz	w0, #0
	ret

/* void __peer_lock(volatile uint32_t *p) */
	.globl	__peer_lock
	.type	__peer_lock, %function
__peer_lock:
	movz	x1, #1
1:	.long	0x885ffc02	/* ldaxr w2, [x0] */
	.long	0x35000082	/* cbnz  w2, 2f */
	.long	0x8802fc01	/* stlxr w2, w1, [x0] */
	.long	0x35ffffa2	/* cbnz  w2, 1b */
	ret
2:	.long	0xd503205f	/* wfe */
	.long	0x17fffffa	/* b 1b (retry the ldaxr);
				 * written as a word because
				 * this assembler resolves a
				 * numeric backward branch to
				 * offset 0 */

/* void __peer_unlock(volatile uint32_t *p) */
	.globl	__peer_unlock
	.type	__peer_unlock, %function
__peer_unlock:
	.long	0x889ffc1f	/* stlr wzr, [x0] */
	ret

/* void __peer_cntv_arm(uint32_t tval) - arm the virtual
 * timer as a private wake source and unmask it at the
 * source.  The pump's halt waits on this, never on the
 * program's own physical-timer tick: the virtual timer is
 * a separate comparator with its own interrupt line, so
 * arming it cannot disturb any tick the program runs on
 * the physical timer, and the wait stays bounded even
 * when the program has no tick of its own. */
	.globl	__peer_cntv_arm
	.type	__peer_cntv_arm, %function
__peer_cntv_arm:
	.long	0xd51be300	/* msr cntv_tval_el0, x0
				 * (S3_3_C14_C3_0) */
	movz	w1, #1		/* ENABLE, IMASK clear */
	.long	0xd51be321	/* msr cntv_ctl_el0, x1
				 * (S3_3_C14_C3_1) */
	ret

/* void __peer_cntv_mask(void) - mask the virtual timer at
 * the source again once the wait is over */
	.globl	__peer_cntv_mask
	.type	__peer_cntv_mask, %function
__peer_cntv_mask:
	movz	w0, #2		/* IMASK set */
	.long	0xd51be320	/* msr cntv_ctl_el0, x0 */
	ret

/* uint64_t __peer_ttbr0_read(void) - the running
 * translation table base, for the machine start's table
 * relocation */
	.globl	__peer_ttbr0_read
	.type	__peer_ttbr0_read, %function
__peer_ttbr0_read:
	.long	0xd5382000	/* mrs x0, ttbr0_el1 */
	ret

/* uint64_t __peer_tcr_read(void) */
	.globl	__peer_tcr_read
	.type	__peer_tcr_read, %function
__peer_tcr_read:
	.long	0xd5382040	/* mrs x0, tcr_el1 */
	ret

/* void __peer_ttbr0_write(uint64_t) - install a new
 * translation table base.  The invalidation around it
 * is the library's own flush, called from C: the raw
 * encodings for the shareable TLBI forms are not used
 * here. */
	.globl	__peer_ttbr0_write
	.type	__peer_ttbr0_write, %function
__peer_ttbr0_write:
	.long	0xd5182000	/* msr ttbr0_el1, x0 */
	ret

/* long __peer_psci_cpu_on(uint64_t mpidr, uint64_t entry,
 *                         uint64_t ctx) */
	.globl	__peer_psci_cpu_on
	.type	__peer_psci_cpu_on, %function
__peer_psci_cpu_on:
	mov	x3, x2
	mov	x2, x1
	mov	x1, x0
	movz	x0, #0x0003
	movk	x0, #0xc400, lsl #16	/* PSCI_CPU_ON (64-bit) */
	b	__peer_psci_call

/* void __peer_psci_cpu_off(void) - never returns */
	.globl	__peer_psci_cpu_off
	.type	__peer_psci_cpu_off, %function
__peer_psci_cpu_off:
	movz	x0, #0x0002
	movk	x0, #0x8400, lsl #16	/* PSCI_CPU_OFF */
	bl	__peer_psci_call
1:	wfi
	.long	0x17ffffff	/* b 1b (see __peer_lock) */

/* the PSCI conduit is a property of the machine, not a
 * choice: with EL3 implemented the call goes by SMC,
 * without it (the cloud-instance shape, where the
 * hypervisor owns the conduit) by HVC - picked from
 * ID_AA64PFR0_EL1's EL3 field on every call */
	.globl	__peer_psci_call
	.type	__peer_psci_call, %function
__peer_psci_call:
	.long	0xd5380404	/* mrs x4, id_aa64pfr0_el1 */
	.long	0xd34c3c84	/* ubfx x4, x4, #12, #4 */
	.long	0x35000064	/* cbnz w4, +3 words (SMC) */
	.long	0xd4000002	/* hvc #0 */
	ret
	.long	0xd4000003	/* smc #0 */
	ret

/* void __peer_cpu_entry(void) - entered by PSCI with
 * x0 = the context struct above, DAIF masked, MMU off */
	.globl	__peer_cpu_entry
	.type	__peer_cpu_entry, %function
__peer_cpu_entry:
	ldr	x1, [x0, #0]
	.long	0x9100003f	/* mov sp, x1 */
	.long	0xd2a00601	/* mov x1, #(3 << 20) */
	.long	0xd5181041	/* msr cpacr_el1, x1: FP/SIMD
				 * access does not trap */
	ldr	x1, [x0, #8]
	.long	0xd5182001	/* msr ttbr0_el1, x1 */
	movz	x1, #0xff	/* MAIR: attr0 = normal WB */
	.long	0xd518a201	/* msr mair_el1, x1 */
	movz	x1, #0x3519	/* TCR: 39-bit VA, 4K pages,
				 * WB walks, 40-bit PA.  The
				 * worker's table is a single
				 * level-1 table of 1 GiB blocks
				 * (tinycsvc-peer-aarch64.c), so
				 * the walk must start at level
				 * 1: T0SZ=25.  With T0SZ=16 the
				 * walk starts at level 0, where
				 * a block entry is not a valid
				 * descriptor, and the first
				 * fetch after the MMU is enabled
				 * faults - measured on the peer
				 * seat: the migrated CPU spun
				 * in the vector entry at the
				 * reset VBAR and never ran. */
	movk	x1, #0x2, lsl #32
	.long	0xd5182041	/* msr tcr_el1, x1 */
	isb
	.long	0xd5381001	/* mrs x1, sctlr_el1 */
	.long	0xb2400021	/* orr x1, x1, #0x1    (MMU) */
	.long	0xb27e0021	/* orr x1, x1, #0x4    (D-cache) */
	.long	0xb2740021	/* orr x1, x1, #0x1000 (I-cache) */
	.long	0xd5181001	/* msr sctlr_el1, x1 */
	isb
	ldr	x0, [x0, #16]
	bl	tinycsvc_peer_cpu_main
1:	wfi			/* main ends in CPU_OFF; this */
	.long	0x17ffffff	/* b 1b is only a backstop */
