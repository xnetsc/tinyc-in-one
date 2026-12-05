/* The virtrv guest's own trap vector (harness code standing
 * in for guest-owned code: a real guest brings its own
 * vectors; the hypervisor library neither provides nor needs
 * them).  Direct mode at the address the guest writes into
 * vstvec.  It records vscause / vsepc and a trap count in the
 * shared mailbox page (GPA 0x81000000, slots 8..10), masks VS
 * interrupts so a level-held virtual interrupt does not
 * re-trap forever, and srets to vsepc - the interrupted
 * address for interrupts, the continuation the hypervisor
 * staged for injected exceptions.
 *
 * Written for TCC's assembler (CSR numbers, sret as its
 * encoding), like the library's own glue.
 */
    .text
    .globl __rv_guest_trap
    .align 2
__rv_guest_trap:
    addi sp, sp, -16
    sd t0, 0(sp)
    sd t1, 8(sp)
    li t1, 0x81000000       /* mailbox base */
    csrr t0, 0x142          /* scause: at VS this reads vscause;
                             * the vs* numbers themselves are
                             * HS-level CSRs and a guest touching
                             * them takes a virtual-instruction
                             * exception (measured: cause 22) */
    sd t0, 64(t1)           /* mailbox[8] */
    csrr t0, 0x141          /* sepc -> vsepc */
    sd t0, 72(t1)           /* mailbox[9] */
    ld t0, 80(t1)           /* mailbox[10]: trap count */
    addi t0, t0, 1
    sd t0, 80(t1)
    csrw 0x104, zero        /* sie (-> vsie) = 0: mask VS irqs */
    ld t0, 0(sp)
    ld t1, 8(sp)
    addi sp, sp, 16
    .long 0x10200073        /* sret */
