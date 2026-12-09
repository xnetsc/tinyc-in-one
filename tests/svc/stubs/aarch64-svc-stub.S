/* Boot stub for the service acceptance payloads on qemu's
 * aarch64 virt machine: the EL2-retaining VMM stub shape
 * (tests/tinycplat/stubs/aarch64-vmm-stub.S) plus the boot
 * handoff.  qemu loads this stub at 0x40080000 (-kernel), the
 * flat payload at 0x40100000 and the harness-built bootinfo
 * block at 0x47F00000 (both -device loader); the stub enters
 * the payload with the bootinfo address as the first
 * argument, the entry contract of tinycplat.h.  The bootinfo
 * carries the service image's address and size (the image
 * itself sits at 0x78000000, placed by another loader line),
 * which is how a payload that never contains the image still
 * names it for the framework.
 *
 * The payload's result (w0) is reported through semihosting
 * SYS_EXIT from EL2, so qemu exits with the payload's own
 * return value.
 */
    .text
    .globl _start
_start:
    mrs x9, CurrentEL
    cmp x9, #8              /* EL2 */
    b.ne 1f
    ldr x10, =0x40800000
    mov sp, x10
    ldr x0, =0x47F00000     /* the bootinfo block */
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
