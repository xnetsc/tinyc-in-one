/* Boot stub for the tinycplat-ev hat test (wsvirt) on qemu's
 * riscv64 virt machine: the riscv64-virt-stub.S HS setup, with
 * an M-mode trap handler that plays the firmware role the HS
 * host needs (the OpenSBI shape, reduced to what this test
 * uses):
 *
 *   - Timer forwarding: a machine timer interrupt bumps the
 *     memory-mapped mtimecmp by the period in the mailbox at
 *     0x803FF000 ([0] = period in CLINT ticks, 0 = off) and
 *     writes the same instant to stimecmp, which is what
 *     raises STIP for HS.  The payload arms it by writing the
 *     mailbox and the first mtimecmp itself (both are plain
 *     MMIO from HS).  STIP is delegated to HS (mideleg bit 5):
 *     an M-owned STIP pends in mip but is delivered nowhere
 *     (mie.STIE is off) and never exits a VS guest, while a
 *     delegated STIP is driven by stimecmp (Sstc) and, with
 *     hie.STIE set by the host's run loop, exits the guest to
 *     HS.  The payload consumes a tick by writing stimecmp
 *     with the next tick instant (read back from mtimecmp);
 *     HS runs with sstatus.SIE clear, so a pending STIP never
 *     traps the host itself.
 *
 *   - CSR shadowing: the platform library's interrupt-mask
 *     discipline is M-mode shaped (it reads and writes mstatus
 *     and mie).  An HS host executing those accesses traps
 *     here with an illegal instruction (medeleg bit 2 stays
 *     with M for exactly this); the handler emulates the CSR
 *     read/write forms for those two CSRs against shadow
 *     words, mapping nothing onto real HS interrupt state -
 *     this host takes no HS interrupts (see above).  Any
 *     other M trap hangs visibly.
 *
 * The handler's frame lives in the stub's own scratch area,
 * reached by an mscratch swap at entry - never below the
 * interrupted sp: the hypervisor's trap glue runs with sp
 * pointing at its vCPU register block (a live structure, not
 * a stack) while it captures an exit, and a frame written
 * under that sp would overwrite the block's neighbours with
 * the interrupted register set.  A trapped instruction that
 * names x2 reads the trapped sp back from mscratch.
 */
    /* norelax: the M handler's `la` on the shadow words must
     * stay auipc-based - the linker otherwise relaxes it to a
     * gp-relative addi, and gp is never initialised here (the
     * handler runs on the interrupted context's gp). */
    .option norelax
    .text
    .globl _start
_start:
    li sp, 0x80400000
    li t0, 0xF0FDFB         /* delegate exceptions to S/HS as in
                             * the virt stub, except illegal
                             * instruction (bit 2) and ecall
                             * from HS (bit 9), kept at M */
    csrw medeleg, t0
    li t0, 0x222
    csrw mideleg, t0        /* delegate SS/ST/SE to HS: STIP
                             * must be HS-owned to exit a VS
                             * guest (see the header) */
    li t0, -1
    csrw 0x306, t0          /* mcounteren: TM on (with menvcfg
                             * .STCE this is what licenses the
                             * host's own stimecmp accesses -
                             * without the pair they trap as
                             * illegal instructions) */
    li t0, 1
    slli t0, t0, 63
    csrw 0x30A, t0          /* menvcfg.STCE */
    li t0, -1
    csrw pmpaddr0, t0       /* all of memory ... */
    li t0, 0x1F
    csrw pmpcfg0, t0        /* ... R/W/X, NAPOT */
    la t0, m_trap
    csrw mtvec, t0
    la t0, m_frame_top
    csrw 0x340, t0          /* mscratch: the handler's frame */
    li t0, 0x2004000        /* CLINT mtimecmp (hart 0) */
    li t1, -1
    sd t1, 0(t0)            /* no timer pend until the payload
                             * arms the forwarder (an M interrupt
                             * enabled in mie preempts any lower
                             * mode at once, so a reset mtimecmp
                             * of 0 would storm the handler) */
    li t0, 0xA0
    csrw mie, t0            /* MTIE: the forwarding timer;
                             * STIE rides along - qemu's pending
                             * computation gates every delivery
                             * on mie, so a delegated STIP with
                             * mie.STIE clear pends undelivered */
    li t0, (1 << 11)        /* mstatus.MPP = S */
    csrw mstatus, t0
    li t0, 0x80200000       /* payload base */
    csrw mepc, t0
    la ra, exit             /* the entry "returns" here */
    mret

exit:
    slli a0, a0, 16
    li t1, 0x3333
    or a0, a0, t1
    li t0, 0x100000         /* test finisher */
    sw a0, 0(t0)
1:  j 1b

/* ---------------- M trap handler ----------------
 * Frame slots hold x1 and x3..x31 at (index-1)*8; x2 (the
 * trapped sp) is held in mscratch for the handler's duration
 * and has no slot. */
m_trap:
    csrrw sp, 0x340, sp     /* sp = frame top, mscratch = the
                             * trapped sp */
    addi sp, sp, -256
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
    csrr t0, 0x342          /* mcause */
    bltz t0, m_interrupt
    li t1, 2                /* illegal instruction */
    bne t0, t1, m_hang
    /* --- emulate a CSR access on mstatus (0x300) / mie (0x304) */
    csrr t0, 0x341          /* mepc */
    ld t1, 0(t0)            /* the trapped instruction */
    andi t3, t1, 0x7F
    li t2, 0x73             /* SYSTEM opcode */
    bne t3, t2, m_hang
    srli t3, t1, 20
    li t2, 0xFFF
    and t3, t3, t2          /* csr number (andi imm cannot reach) */
    li t2, 0x300
    beq t3, t2, csr_mstatus
    li t2, 0x304
    beq t3, t2, csr_mie
    li t2, 0xF14            /* mhartid: read-only, the platform
                             * layer's cpu-index read */
    beq t3, t2, csr_mhartid
    j m_hang
csr_mhartid:
    csrr a1, 0xF14          /* the real hart id is the value;
                             * only reads occur (the CSR is
                             * read-only on hardware too) */
    j csr_rd
csr_mstatus:
    la t4, shadow_mstatus
    j csr_apply
csr_mie:
    la t4, shadow_mie
csr_apply:
    ld a1, 0(t4)            /* a1 = old CSR value (rd write-back) */
    srli t6, t1, 12
    andi t6, t6, 7          /* funct3 */
    srli a0, t1, 15
    andi a0, a0, 31         /* rs1 index / immediate field */
    li t2, 5
    blt t6, t2, csr_regsrc
    mv t0, a0               /* immediate forms: field is the value */
    j csr_have_src
csr_regsrc:
    beqz a0, csr_src_zero
    li t2, 2
    beq a0, t2, csr_src_sp
    slli a0, a0, 3
    addi a0, a0, -8         /* frame slot = (index-1)*8 */
    add a0, a0, sp
    ld t0, 0(a0)
    j csr_have_src
csr_src_sp:
    csrr t0, 0x340          /* the trapped sp (in mscratch) */
    j csr_have_src
csr_src_zero:
    li t0, 0
csr_have_src:
    /* write decision: csrrw/csrrwi always write; csrrs/csrrc
     * (and immediate forms) with a zero source do not */
    li t2, 1
    beq t6, t2, csr_write
    li t2, 5
    beq t6, t2, csr_write
    beqz t0, csr_rd
csr_write:
    li t2, 1
    beq t6, t2, csr_w_rw
    li t2, 5
    beq t6, t2, csr_w_rw
    li t2, 2
    beq t6, t2, csr_w_rs
    li t2, 6
    beq t6, t2, csr_w_rs
    not t3, t0              /* csrrc / csrrci */
    and t5, a1, t3
    j csr_store
csr_w_rw:
    mv t5, t0
    j csr_store
csr_w_rs:
    or t5, a1, t0
csr_store:
    sd t5, 0(t4)
csr_rd:
    srli a2, t1, 7
    andi a2, a2, 31         /* rd index */
    beqz a2, csr_done
    li t2, 2
    beq a2, t2, csr_done    /* a CSR result into sp: not supported
                             * by this stub (never occurs here) */
    slli a2, a2, 3
    addi a2, a2, -8
    add a2, a2, sp
    sd a1, 0(a2)            /* rd = old value */
csr_done:
    csrr t0, 0x341
    addi t0, t0, 4
    csrw 0x341, t0          /* mepc += 4 */
    j m_return

m_interrupt:
    andi t0, t0, 0xFF
    li t1, 7                /* machine timer interrupt */
    bne t0, t1, m_hang
    li t2, 0x803FF000       /* mailbox */
    ld t3, 0(t2)            /* period */
    li t0, 0x2004000        /* CLINT mtimecmp (hart 0) */
    beqz t3, mi_off
    ld t4, 0(t0)            /* the compare that just fired */
    add t1, t4, t3          /* next tick one period later */
    sd t1, 0(t0)            /* mtimecmp = next: MTIP drops */
    csrw 0x14D, t4          /* stimecmp = the fired instant:
                             * the delegated STIP is driven by
                             * this compare (Sstc), so it pends
                             * now and HOLDS until the host
                             * consumes the tick - pointing it
                             * at the next tick instead would
                             * erase the pulse before HS could
                             * ever take it (MTIP wins the race
                             * at the shared instant) */
    j m_return
mi_off:
    li t1, -1               /* forwarder off: park both compares */
    sd t1, 0(t0)
    csrw 0x14D, t1
    j m_return

m_return:
    ld x1, 0(sp)
    ld x3, 16(sp)
    ld x4, 24(sp)
    ld x5, 32(sp)
    ld x6, 40(sp)
    ld x7, 48(sp)
    ld x8, 56(sp)
    ld x9, 64(sp)
    ld x10, 72(sp)
    ld x11, 80(sp)
    ld x12, 88(sp)
    ld x13, 96(sp)
    ld x14, 104(sp)
    ld x15, 112(sp)
    ld x16, 120(sp)
    ld x17, 128(sp)
    ld x18, 136(sp)
    ld x19, 144(sp)
    ld x20, 152(sp)
    ld x21, 160(sp)
    ld x22, 168(sp)
    ld x23, 176(sp)
    ld x24, 184(sp)
    ld x25, 192(sp)
    ld x26, 200(sp)
    ld x27, 208(sp)
    ld x28, 216(sp)
    ld x29, 224(sp)
    ld x30, 232(sp)
    ld x31, 240(sp)
    addi sp, sp, 256        /* back to the frame top */
    csrrw sp, 0x340, sp     /* sp back to the trapped sp,
                             * mscratch re-armed at the frame */
    .long 0x30200073        /* mret */

m_hang:
    /* named evidence instead of a silent spin: report the
     * trap state on the UART (hex), then hang */
    li a0, 'M'
    call m_putc
    li a0, 'H'
    call m_putc
    li a0, ' '
    call m_putc
    csrr a0, 0x342          /* mcause */
    call m_puthex
    li a0, ' '
    call m_putc
    csrr a0, 0x341          /* mepc */
    call m_puthex
    li a0, ' '
    call m_putc
    csrr a0, 0x343          /* mtval */
    call m_puthex
    li a0, ' '
    call m_putc
    csrr a0, 0x600          /* hstatus */
    call m_puthex
    li a0, '\n'
    call m_putc
1:  j 1b

m_putc:                     /* a0 = byte; clobbers t0 only */
    li t0, 0x10000000       /* UART THR */
    sb a0, 0(t0)
    ret

m_puthex:                   /* a0 = value; prints 16 hex digits */
    mv t5, a0
    li t4, 60               /* shift of the top nibble */
1:  srl t0, t5, t4
    andi t0, t0, 0xF
    li t1, 10
    blt t0, t1, 2f
    addi t0, t0, 7          /* 'a' - '0' - 10 */
2:  addi a0, t0, '0'
    li t0, 0x10000000
    sb a0, 0(t0)
    addi t4, t4, -4
    bgez t4, 1b
    ret

    .data
    .align 3
shadow_mstatus:
    .quad 0
shadow_mie:
    .quad 0
    .align 4
m_frame:
    .space 256
m_frame_top:
