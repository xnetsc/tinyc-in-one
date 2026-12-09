/* peer-trampoline-x86_64.S - the AP startup trampoline of
 * the x86_64 peer seat: the small real-mode -> protected
 * -> long-mode climb a CPU that an INIT/SIPI starts has to
 * make before any compiled code can run on it.
 *
 * Two writers use it, through one page image each:
 *   - the UEFI entry stub, which starts the service
 *     kernel's boot CPU with it (page 0x8000);
 *   - the flat side's peer resource surface, which starts
 *     a migrated CPU under its worker loop with it (page
 *     0x9000).
 * Both pages are reserved by the stub at boot and struck
 * from the service kernel's memory map, so the page a
 * trampoline runs from is never another owner's memory.
 *
 * The page layout is fixed:
 *   0x000  this code (16-bit head, then 32-bit, then 64)
 *   0x040  the 32-bit entry (peer_tramp32)
 *   0x0C0  the 64-bit entry (peer_tramp64)
 *   0x200  the GDT (six entries)
 *   0x2E0  far pointer for the 16 -> 32 jump (writer fills
 *          the offset with page + 0x40, selector 0x08)
 *   0x2F0  the GDT descriptor (writer fills the base with
 *          page + 0x200)
 *   0xF00  the data block the writer fills:
 *            +0  entry      (64-bit address to jump to)
 *            +8  stack_top  (RSP for the 64-bit stage)
 *            +16 arg_rdi
 *            +24 arg_rsi
 *            +32 cr3        (low 32 bits are loaded)
 * The code is position-independent: the 16-bit head takes
 * the page from CS (a SIPI starts the CPU with CS set from
 * the vector, i.e. the page's own segment), keeps it in BX
 * through the mode climb, and the later stages address
 * everything page-relative through EBX/RBX.
 *
 * This file is the source the two C copies of the page
 * image (in uefi-stub.c and in tinycsvc-peer-x86_64.c) are
 * generated from - the flat library and the stub are both
 * built by toolchains whose assemblers do not take
 * .code16, so the image travels as bytes.  Regenerate:
 *   as --32 -o tramp.o peer-trampoline-x86_64.S
 *   ld -m elf_i386 -Ttext 0 -o tramp.elf tramp.o
 *   objcopy -O binary tramp.elf tramp.bin   (0x230 bytes)
 * and re-embed tramp.bin as the peer_trampoline_page[]
 * arrays; the layout constants above are asserted by the
 * .org directives below, so a code change that outgrows
 * its slot fails here, not on the machine.
 */
	.code16
	.globl peer_tramp_start
peer_tramp_start:
	cli
	movw %cs, %ax
	movw %ax, %ds
	movw %ax, %bx		/* BX = the page's segment */
	lgdt 0x2f0		/* the writer's GDT descriptor */
	movl %cr0, %eax
	orl $1, %eax		/* PE */
	andl $0x9fffffff, %eax	/* CD/NW off: the reset state
				 * runs with the cache disabled;
				 * the code being started
				 * expects normal caching, as
				 * the firmware leaves it on
				 * the boot CPU */
	movl %eax, %cr0
	.byte 0x66		/* operand size 32: the pointer is {u32, u16} */
	ljmp *0x2e0		/* the writer's far pointer */

	.org 0x40, 0x90
	.code32
	.globl peer_tramp32
peer_tramp32:
	movw $0x10, %ax		/* flat data32 */
	movw %ax, %ds
	movw %ax, %es
	movw %ax, %ss
	movzwl %bx, %ebx	/* EBX = the page base */
	shll $4, %ebx
	leal 0xf00(%ebx), %esp	/* scratch stack, this page */
	movl $0x620, %eax	/* PAE | OSFXSR | OSXMMEXCPT:
				 * the execution baseline
				 * compiled 64-bit code is
				 * entered with - PAE for the
				 * four-level tables (with it
				 * clear the CR0 write below
				 * cannot switch them on, and
				 * the walk would read them
				 * as the two-level kind),
				 * and the SSE pair because
				 * x86_64 code may hold any
				 * value in an SSE register
				 * (with OSFXSR clear the
				 * first SSE instruction
				 * faults #UD).  An INIT
				 * leaves CR4 at zero, so the
				 * climb establishes the
				 * whole baseline, the state
				 * the firmware leaves on the
				 * boot CPU. */
	movl %eax, %cr4
	movl 0xf20(%ebx), %eax	/* the writer's CR3 */
	movl %eax, %cr3
	movl $0xc0000080, %ecx	/* EFER */
	rdmsr
	orl $0x100, %eax	/* LME */
	wrmsr
	movl %cr0, %eax
	orl $0x80000001, %eax	/* PG | PE */
	movl %eax, %cr0
	pushl $0x18		/* flat code64 */
	leal 0xc0(%ebx), %eax
	pushl %eax
	lret

	.org 0xc0, 0x90
	.code64
	.globl peer_tramp64
peer_tramp64:
	movw $0x20, %ax		/* flat data64 */
	movw %ax, %ds
	movw %ax, %es
	movw %ax, %ss
	movq 0xf08(%rbx), %rsp	/* the writer's stack */
	movq 0xf10(%rbx), %rdi	/* the writer's arguments */
	movq 0xf18(%rbx), %rsi
	movq 0xf00(%rbx), %rax	/* the writer's entry */
	jmp *%rax

	.org 0x200, 0
	/* the GDT: null, code32, data32, code64, data64,
	 * and one spare null - flat, base 0, limit 4 GiB */
	.quad 0x0000000000000000
	.quad 0x00cf9a000000ffff	/* code32: D=1 */
	.quad 0x00cf92000000ffff	/* data32 */
	.quad 0x00af9a000000ffff	/* code64: L=1 */
	.quad 0x00cf92000000ffff	/* data64 */
	.quad 0x0000000000000000
	.org 0x230, 0
