/* stimecmp write for the riscv64 wsvirt test (harness code,
 * TCC-assembled): the host consumes a forwarded timer tick by
 * writing the next tick instant (the CLINT mtimecmp value) to
 * stimecmp, which drops the delegated STIP until that instant.
 * CSR operands are numbers: TCC's assembler takes no CSR
 * names. */
    .text
    .globl ws_rv_stimecmp_write
ws_rv_stimecmp_write:
    csrw 0x14D, a0          /* stimecmp */
    ret
