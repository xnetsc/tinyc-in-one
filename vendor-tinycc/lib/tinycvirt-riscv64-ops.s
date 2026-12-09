/* tinycvirt riscv64: the S/HS/VS CSR file, the ecall
 * instruction, and the guest-stage fences.
 *
 * Assembled by TCC's own assembler as part of libtinycplat.a.
 * A CSR instruction takes an immediate number, so the
 * complete translation is one function per CSR, named after
 * the register (the convention of tinycplat-riscv64-ops.s);
 * TCC's assembler takes CSR numbers, not names.  sret,
 * hfence.gvma and ecall's companions are emitted as encodings
 * with .long where the assembler has no mnemonic.
 */

    .text

/* --- the supervisor file (HS's own, or the guest's from VS) --- */

    .globl tinycvirt_rv_sstatus_read
tinycvirt_rv_sstatus_read:
    csrr a0, 0x100          /* sstatus */
    ret
    .globl tinycvirt_rv_sstatus_write
tinycvirt_rv_sstatus_write:
    csrw 0x100, a0
    ret
    .globl tinycvirt_rv_sie_read
tinycvirt_rv_sie_read:
    csrr a0, 0x104          /* sie */
    ret
    .globl tinycvirt_rv_sie_write
tinycvirt_rv_sie_write:
    csrw 0x104, a0
    ret
    .globl tinycvirt_rv_stvec_read
tinycvirt_rv_stvec_read:
    csrr a0, 0x105          /* stvec */
    ret
    .globl tinycvirt_rv_stvec_write
tinycvirt_rv_stvec_write:
    csrw 0x105, a0
    ret
    .globl tinycvirt_rv_sepc_read
tinycvirt_rv_sepc_read:
    csrr a0, 0x141          /* sepc */
    ret
    .globl tinycvirt_rv_sepc_write
tinycvirt_rv_sepc_write:
    csrw 0x141, a0
    ret
    .globl tinycvirt_rv_scause_read
tinycvirt_rv_scause_read:
    csrr a0, 0x142          /* scause */
    ret
    .globl tinycvirt_rv_sip_read
tinycvirt_rv_sip_read:
    csrr a0, 0x144          /* sip */
    ret
    .globl tinycvirt_rv_satp_write
tinycvirt_rv_satp_write:
    csrw 0x180, a0          /* satp */
    ret

/* --- the HS-only file --- */

    .globl tinycvirt_rv_hstatus_read
tinycvirt_rv_hstatus_read:
    csrr a0, 0x600          /* hstatus */
    ret
    .globl tinycvirt_rv_hstatus_write
tinycvirt_rv_hstatus_write:
    csrw 0x600, a0
    ret
    .globl tinycvirt_rv_hedeleg_read
tinycvirt_rv_hedeleg_read:
    csrr a0, 0x602          /* hedeleg */
    ret
    .globl tinycvirt_rv_hedeleg_write
tinycvirt_rv_hedeleg_write:
    csrw 0x602, a0
    ret
    .globl tinycvirt_rv_hie_read
tinycvirt_rv_hie_read:
    csrr a0, 0x604          /* hie */
    ret
    .globl tinycvirt_rv_hie_write
tinycvirt_rv_hie_write:
    csrw 0x604, a0
    ret
    .globl tinycvirt_rv_hideleg_read
tinycvirt_rv_hideleg_read:
    csrr a0, 0x603          /* hideleg */
    ret
    .globl tinycvirt_rv_hideleg_write
tinycvirt_rv_hideleg_write:
    csrw 0x603, a0
    ret
    .globl tinycvirt_rv_hvip_read
tinycvirt_rv_hvip_read:
    csrr a0, 0x645          /* hvip */
    ret
    .globl tinycvirt_rv_hvip_write
tinycvirt_rv_hvip_write:
    csrw 0x645, a0
    ret
    .globl tinycvirt_rv_hip_read
tinycvirt_rv_hip_read:
    csrr a0, 0x644          /* hip */
    ret
    .globl tinycvirt_rv_hgatp_read
tinycvirt_rv_hgatp_read:
    csrr a0, 0x680          /* hgatp */
    ret
    .globl tinycvirt_rv_hgatp_write
tinycvirt_rv_hgatp_write:
    csrw 0x680, a0
    ret
    .globl tinycvirt_rv_htval_read
tinycvirt_rv_htval_read:
    csrr a0, 0x643          /* htval */
    ret
    .globl tinycvirt_rv_hcounteren_read
tinycvirt_rv_hcounteren_read:
    csrr a0, 0x606          /* hcounteren */
    ret
    .globl tinycvirt_rv_hcounteren_write
tinycvirt_rv_hcounteren_write:
    csrw 0x606, a0
    ret
    .globl tinycvirt_rv_henvcfg_read
tinycvirt_rv_henvcfg_read:
    csrr a0, 0x60A          /* henvcfg */
    ret
    .globl tinycvirt_rv_henvcfg_write
tinycvirt_rv_henvcfg_write:
    csrw 0x60A, a0
    ret
    .globl tinycvirt_rv_stimecmp_write
tinycvirt_rv_stimecmp_write:
    csrw 0x14D, a0          /* stimecmp (Sstc) */
    ret
    .globl tinycvirt_rv_vstimecmp_read
tinycvirt_rv_vstimecmp_read:
    csrr a0, 0x24D          /* vstimecmp (Sstc) */
    ret
    .globl tinycvirt_rv_vstimecmp_write
tinycvirt_rv_vstimecmp_write:
    csrw 0x24D, a0
    ret

/* --- the guest's (VS) file, reached from HS --- */

    .globl tinycvirt_rv_vsstatus_read
tinycvirt_rv_vsstatus_read:
    csrr a0, 0x200          /* vsstatus */
    ret
    .globl tinycvirt_rv_vsstatus_write
tinycvirt_rv_vsstatus_write:
    csrw 0x200, a0
    ret
    .globl tinycvirt_rv_vstvec_read
tinycvirt_rv_vstvec_read:
    csrr a0, 0x205          /* vstvec */
    ret
    .globl tinycvirt_rv_vstvec_write
tinycvirt_rv_vstvec_write:
    csrw 0x205, a0
    ret
    .globl tinycvirt_rv_vsepc_read
tinycvirt_rv_vsepc_read:
    csrr a0, 0x241          /* vsepc */
    ret
    .globl tinycvirt_rv_vsepc_write
tinycvirt_rv_vsepc_write:
    csrw 0x241, a0
    ret
    .globl tinycvirt_rv_vscause_read
tinycvirt_rv_vscause_read:
    csrr a0, 0x242          /* vscause */
    ret
    .globl tinycvirt_rv_vscause_write
tinycvirt_rv_vscause_write:
    csrw 0x242, a0
    ret
    .globl tinycvirt_rv_vstval_read
tinycvirt_rv_vstval_read:
    csrr a0, 0x243          /* vstval */
    ret
    .globl tinycvirt_rv_vstval_write
tinycvirt_rv_vstval_write:
    csrw 0x243, a0
    ret
    .globl tinycvirt_rv_vsip_read
tinycvirt_rv_vsip_read:
    csrr a0, 0x244          /* vsip */
    ret
    .globl tinycvirt_rv_vsatp_read
tinycvirt_rv_vsatp_read:
    csrr a0, 0x280          /* vsatp */
    ret
    .globl tinycvirt_rv_vsatp_write
tinycvirt_rv_vsatp_write:
    csrw 0x280, a0
    ret

/* --- guest-stage fences --- */

    .globl tinycvirt_rv_hfence_gvma
tinycvirt_rv_hfence_gvma:
    .long 0x62000073        /* hfence.gvma zero, zero */
    ret
    .globl tinycvirt_rv_hfence_gvma_gpa
tinycvirt_rv_hfence_gvma_gpa:   /* (gpa in a0) */
    srli a0, a0, 2          /* the operand is GPA >> 2 */
    .long 0x62050073        /* hfence.gvma a0, zero */
    ret

/* --- the ecall instruction as a function call --- */
/* a0 = struct tinycvirt_rv_ecall_args*: a[0..7] out and back */

    .globl tinycvirt_rv_ecall
tinycvirt_rv_ecall:
    addi sp, sp, -16
    sd s1, 0(sp)
    sd ra, 8(sp)
    mv s1, a0
    ld a0, 0(s1)
    ld a1, 8(s1)
    ld a2, 16(s1)
    ld a3, 24(s1)
    ld a4, 32(s1)
    ld a5, 40(s1)
    ld a6, 48(s1)
    ld a7, 56(s1)
    .long 0x00000073        /* ecall */
    sd a0, 0(s1)
    sd a1, 8(s1)
    sd a2, 16(s1)
    sd a3, 24(s1)
    sd a4, 32(s1)
    sd a5, 40(s1)
    sd a6, 48(s1)
    sd a7, 56(s1)
    ld s1, 0(sp)
    ld ra, 8(sp)
    addi sp, sp, 16
    ret
