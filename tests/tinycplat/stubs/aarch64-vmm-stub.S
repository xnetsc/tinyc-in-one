/* Boot stub for the round-153 VMM payload on qemu's aarch64
 * virt machine: the EL2-retaining stub shape of
 * aarch64-virt-stub.S with the stack moved up.  qemu loads
 * this stub at 0x40080000 (-kernel) and the flat payload at
 * 0x40100000 (-device loader); it enters the stub at EL2.
 *
 * The VMM payload's image span is larger than the other virt
 * tests' (its stage-2 page-table pool alone is 4 MiB of
 * .bss), so the EL2 stack top is 0x40800000 - the first
 * address past the payload's reserved window, and the first
 * address the VMM hands to its guest as RAM.  The payload's
 * result (w0) is reported through semihosting SYS_EXIT from
 * EL2, so qemu exits with the payload's own return value.
 */
    .text
    .globl _start
_start:
    mrs x9, CurrentEL
    cmp x9, #8              /* EL2 */
    b.ne 1f
    ldr x10, =0x40800000
    mov sp, x10
    ldr x16, =0x40100000    /* payload base */
    adr x30, exit           /* the entry "returns" here */
    br x16
1:  wfi                     /* not entered at EL2: not supported */
    b 1b

exit:
    ldr x1, =exit_params
    str x0, [x1, #8]        /* exit code = payload result */
    mov x0, #0x18           /* SYS_EXIT */
    hlt 0xf000              /* semihosting trap */
1:  wfi
    b 1b

    .data
    .align 3
exit_params:
    .quad 0x20026           /* ADP_Stopped_ApplicationExit */
    .quad 0
