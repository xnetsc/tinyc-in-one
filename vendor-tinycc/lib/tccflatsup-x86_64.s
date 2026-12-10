/* tccflatsup-x86_64.s - setjmp/longjmp for the compiler
 * library's flat support unit (tccflatsup.c), x86_64.
 *
 * Assembled by TCC's own assembler (AT&T syntax) as part of
 * the flat libtcc archives. The compiler core's error
 * recovery (TCC_ERROR_SETJMP in libtcc.c) needs a working
 * setjmp/longjmp for the architecture the library itself
 * runs on; the flat environment's header set declares
 * setjmp (through the C library headers the core is compiled
 * with) but no flat library provides it, so the compiler
 * library carries its own. The layout below is the buffer
 * layout the core's jmp_buf allocations contain - the eight
 * slots of the C library's __jmp_buf: rbx, rbp, r12-r15,
 * rsp, pc. _setjmp saves no signal mask, matching the
 * _setjmp the core calls. */

    .text

    .globl _setjmp
    .globl setjmp
_setjmp:
setjmp:
    movq %rbx, 0(%rdi)
    movq %rbp, 8(%rdi)
    movq %r12, 16(%rdi)
    movq %r13, 24(%rdi)
    movq %r14, 32(%rdi)
    movq %r15, 40(%rdi)
    leaq 8(%rsp), %rax      /* the caller's rsp after return */
    movq %rax, 48(%rdi)
    movq (%rsp), %rax       /* the return address */
    movq %rax, 56(%rdi)
    xorl %eax, %eax
    ret

    .globl longjmp
    .globl _longjmp
    .globl __longjmp
longjmp:
_longjmp:
__longjmp:
    movq 0(%rdi), %rbx
    movq 8(%rdi), %rbp
    movq 16(%rdi), %r12
    movq 24(%rdi), %r13
    movq 32(%rdi), %r14
    movq 40(%rdi), %r15
    movq 56(%rdi), %rcx     /* saved return address */
    movq 48(%rdi), %rsp
    movl %esi, %eax
    testl %eax, %eax
    jne tinyc_longjmp_go
    movl $1, %eax           /* longjmp(buf, 0) returns 1 */
tinyc_longjmp_go:
    jmp *%rcx
