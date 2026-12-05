/* tinycvirt riscv64: the HS trap entry and the guest-entry
 * helper.
 *
 * Assembled by TCC's own assembler as part of libtinycplat.a.
 * stvec (direct mode) points at __tinycvirt_rv_trap.  The
 * sscratch discipline is the one the shape needs: while HS
 * code runs sscratch is 0; __tinycvirt_rv_enter plants the
 * vCPU pointer (the base of its regs block) there just before
 * sret, so a guest trap swaps sp with the vCPU object and
 * stores the guest registers straight into it, while a trap
 * from HS itself finds 0 and takes the host path.  The guest
 * path fills the raw exit fields (vcpu offsets: regs at 0,
 * pc at 248, host_sp at 256, exit at 264) and returns into
 * the C run loop inside enter; the host path hands scause /
 * stval to the C host-fault hook, which reports and halts.
 * CSR operands are numbers: TCC's assembler takes no CSR
 * names.  sret is emitted as its encoding.
 */

    .text

    .globl __tinycvirt_rv_enter
__tinycvirt_rv_enter:           /* (vcpu in a0) -> 0 */
    addi sp, sp, -112
    sd ra, 0(sp)
    sd s0, 8(sp)
    sd s1, 16(sp)
    sd s2, 24(sp)
    sd s3, 32(sp)
    sd s4, 40(sp)
    sd s5, 48(sp)
    sd s6, 56(sp)
    sd s7, 64(sp)
    sd s8, 72(sp)
    sd s9, 80(sp)
    sd s10, 88(sp)
    sd s11, 96(sp)
    sd sp, 256(a0)              /* host_sp */
    csrw 0x140, a0              /* sscratch = &vcpu->regs */
    ld x1, 0(a0)
    ld x3, 16(a0)
    ld x4, 24(a0)
    ld x5, 32(a0)
    ld x6, 40(a0)
    ld x7, 48(a0)
    ld x8, 56(a0)
    ld x9, 64(a0)
    ld x11, 80(a0)
    ld x12, 88(a0)
    ld x13, 96(a0)
    ld x14, 104(a0)
    ld x15, 112(a0)
    ld x16, 120(a0)
    ld x17, 128(a0)
    ld x18, 136(a0)
    ld x19, 144(a0)
    ld x20, 152(a0)
    ld x21, 160(a0)
    ld x22, 168(a0)
    ld x23, 176(a0)
    ld x24, 184(a0)
    ld x25, 192(a0)
    ld x26, 200(a0)
    ld x27, 208(a0)
    ld x28, 216(a0)
    ld x29, 224(a0)
    ld x30, 232(a0)
    ld x31, 240(a0)
    ld x2, 8(a0)                /* guest sp */
    ld x10, 72(a0)              /* guest a0, base consumed last */
    .long 0x10200073            /* sret */

    .globl __tinycvirt_rv_trap
    .align 2
__tinycvirt_rv_trap:
    csrrw sp, 0x140, sp         /* sp = vcpu (guest) or 0 (host) */
    beqz sp, trap_host
    /* guest trap: sp is the vCPU object, guest sp in sscratch */
    sd x1, 0(sp)
    sd x3, 16(sp)
    sd x4, 24(sp)
    sd x5, 32(sp)
    sd x6, 40(sp)
    sd x7, 48(sp)
    sd x8, 56(sp)
    sd x9, 64(sp)
    sd x10, 72(sp)
    sd x11, 80(sp)
    sd x12, 88(sp)
    sd x13, 96(sp)
    sd x14, 104(sp)
    sd x15, 112(sp)
    sd x16, 120(sp)
    sd x17, 128(sp)
    sd x18, 136(sp)
    sd x19, 144(sp)
    sd x20, 152(sp)
    sd x21, 160(sp)
    sd x22, 168(sp)
    sd x23, 176(sp)
    sd x24, 184(sp)
    sd x25, 192(sp)
    sd x26, 200(sp)
    sd x27, 208(sp)
    sd x28, 216(sp)
    sd x29, 224(sp)
    sd x30, 232(sp)
    sd x31, 240(sp)
    csrr x1, 0x140              /* the guest's sp */
    sd x1, 8(sp)
    csrr x1, 0x142              /* scause */
    sd x1, 264(sp)
    csrr x1, 0x143              /* stval */
    sd x1, 272(sp)
    csrr x1, 0x643              /* htval */
    sd x1, 280(sp)
    csrr x1, 0x600              /* hstatus */
    sd x1, 288(sp)
    csrr x1, 0x141              /* sepc: the exit PC */
    sd x1, 248(sp)
    csrw 0x140, zero            /* host discipline: sscratch 0 */
    ld t0, 256(sp)              /* host_sp */
    mv sp, t0
    ld ra, 0(sp)
    ld s0, 8(sp)
    ld s1, 16(sp)
    ld s2, 24(sp)
    ld s3, 32(sp)
    ld s4, 40(sp)
    ld s5, 48(sp)
    ld s6, 56(sp)
    ld s7, 64(sp)
    ld s8, 72(sp)
    ld s9, 80(sp)
    ld s10, 88(sp)
    ld s11, 96(sp)
    addi sp, sp, 112
    li a0, 0                    /* enter(): exit captured */
    ret

trap_host:
    csrr sp, 0x140              /* the interrupted host sp */
    csrr a0, 0x142              /* scause */
    csrr a1, 0x143              /* stval */
    call __tinycvirt_rv_host_fault
trap_hang:
    j trap_hang
