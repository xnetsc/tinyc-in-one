/* Boot stub for the tinycplat tests on qemu's riscv64 virt
 * machine.  With -bios none, qemu enters this stub at
 * 0x80000000 in M-mode; the flat payload is loaded at
 * 0x80200000 (-device loader).
 *
 * The flat loading contract for riscv64 wants M-mode with satp
 * bare (the reset state) and a valid stack, the image entered
 * the way a function is called.  The stub sets the stack and
 * jumps to the payload base with ra = the exit path.  The
 * payload's result (a0) goes to the virt machine's test
 * finisher (0x100000): writing (result << 16) | 0x3333 makes
 * qemu exit with the payload's own return value.
 */
    .text
    .globl _start
_start:
    li t0, (1 << 13)        /* mstatus.FS = Initial: FP registers
                               accessible - part of the mode the
                               compiled C code assumes */
    csrs mstatus, t0
    li sp, 0x80400000
    la ra, exit
    li t0, 0x80200000       /* payload base */
    jr t0

exit:
    slli a0, a0, 16
    li t1, 0x3333
    or a0, a0, t1
    li t0, 0x100000         /* test finisher */
    sw a0, 0(t0)
1:  j 1b
