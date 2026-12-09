/* tinycvirt-cove-ops.s - CoVE operation layer helpers that
 * need real instructions (riscv64).
 *
 * The host payload runs in VS mode under the TSM, where the
 * supervisor trap CSRs read as the virtual supervisor file:
 * after a TVM run call returns, scause/stval hold the vCPU's
 * exit cause and trap value - the read the run loop's exit
 * classification is built on.  scause already has a reader in
 * the H-extension surface (tinycvirt_rv_scause_read); stval
 * has none there (only the HS-side vstval reader), so the
 * CoVE layer carries its own.
 *
 * CSR operands are numbers: TCC's assembler takes no CSR
 * names.
 */

    .text
    .globl tinycvirt_cove_stval_read
tinycvirt_cove_stval_read:
    csrr a0, 0x143              /* stval */
    ret
