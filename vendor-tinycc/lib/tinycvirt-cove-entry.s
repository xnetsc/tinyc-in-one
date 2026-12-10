/* tinycvirt-cove-entry.s - the library CoVE entry stub
 * (riscv64), staged as the flatstart object for CoVE host and
 * TVM guest payloads.
 *
 * Round 173: this is the round-169 payload shim promoted into
 * the library, extended with the placement self-check.  The
 * TSM enters both the host VM and a TVM vCPU with exactly
 * SEPC, A0 (id) and A1 (FDT pointer / entry argument) set;
 * SP is 0, so the stock flatstart - whose contract requires
 * a loader-provided stack - cannot be the first code.  This
 * stub does flatstart's job under those entry conditions: it
 * takes the stack from the payload's own file-backed stack
 * array (cove_stack / cove_stack_size, which the payload
 * defines - in .data, so the guest copy is part of its
 * measured image), saves A0/A1 for C, clears .bss, and calls
 * main.  If main ever returns the stub spins; CoVE payloads
 * end through SBI system reset instead.
 *
 * Placement self-check: the host payload must be linked at
 * the address it executes at inside the host VM, which is
 * not the physical address the loader placed the image at.
 * Before anything that could depend on the link being right,
 * the stub compares the address execution actually began at
 * (its own PC, read with auipc) against the linked address
 * of the entry symbol as recorded in the image's data (an
 * absolute word the linker filled in).  On a mismatch it
 * writes a naming message through the debug console - using
 * only PC-relative addressing, which is valid either way -
 * and spins.  The recorded execution address is also left in
 * tinycvirt_cove_exec_base for the C-side contract check
 * (tinycvirt_cove_host_check_placement).
 *
 * Address materialization uses lla, not la: in this
 * assembler la is the GOT-load form (auipc + lw, it loads
 * the pointer a GOT slot holds), while lla is the
 * local-address form (auipc + addi) that computes the
 * symbol's own address.
 *
 * CSR operands are numbers: TCC's assembler takes no CSR
 * names.
 */

    .text
    .globl __tinyc_flat_entry
__tinyc_flat_entry:
    auipc t2, 0                 /* t2 = address execution began at */
    lla   t0, tinycvirt_cove_exec_base
    sd    t2, 0(t0)
    lla   t0, cove_link_base_word
    ld    t1, 0(t0)             /* linked address, from the image */
    beq   t2, t1, cove_entry_ok
    /* Mislinked (or misplaced): report with PC-relative
     * addressing only, then spin.  DBCN write: a0 = length,
     * a1 = address low, a2 = address high, a6 = fid 0,
     * a7 = "DBCN". */
    lla   a1, cove_place_msg
    mv    a0, a1
    lla   a0, cove_place_msg_end
    sub   a0, a0, a1
    mv    a2, a1
    srli  a2, a2, 32
    li    a6, 0
    li    a7, 0x4442434E
    ecall
cove_place_hang:
    j     cove_place_hang
cove_entry_ok:
    mv   s0, a0                 /* entry id (hart / vCPU) */
    mv   s1, a1                 /* FDT pointer / boot argument */
    lla  sp, cove_stack
    lla  t0, cove_stack_size
    ld   t0, 0(t0)
    add  sp, sp, t0
    andi sp, sp, -16
    lla  t0, __bss_start
    lla  t1, _end
cove_bss_loop:
    bgeu t0, t1, cove_bss_done
    sb   zero, 0(t0)
    addi t0, t0, 1
    j    cove_bss_loop
cove_bss_done:
    lla  t0, tinycvirt_cove_boot_a0
    sd   s0, 0(t0)
    lla  t0, tinycvirt_cove_boot_a1
    sd   s1, 0(t0)
    call main
cove_hang:
    j    cove_hang

    .data
    /* tinycvirt_cove_boot_a0/a1 and tinycvirt_cove_exec_base
     * live in the C file (the registers in .bss on purpose:
     * for the guest, the stub's stores to them are what
     * touches the image's zero-filled tail first; exec_base
     * as an initialized definition, because the stub writes
     * it before its .bss clearing).  Only the link-address
     * word is the stub's own data. */
cove_link_base_word:
    .quad __tinyc_flat_entry
cove_place_msg:
    .ascii "COVEHOST: FAIL host payload linked at the wrong address (see tinycvirt_cove_host_placement_check)\n"
cove_place_msg_end:
