/* Kernel-context machine primitives for the route A carrier.
 *
 * Two consumers: plat_shim.c forwards the layer's tinycplat_*
 * environment calls here, and carrier.c uses the save/restore
 * helpers to hand the CPU back to the host kernel exactly as it
 * was found. Plain mnemonics throughout - this file is assembled
 * by the kernel build's GNU assembler, not by TCC. */
	.text

/* void plat_cpuid(u32 leaf, u32 subleaf, u32 *a, u32 *b, u32 *c, u32 *d) */
	.globl plat_cpuid
	.type plat_cpuid, @function
plat_cpuid:
	pushq %rbx
	movq %rcx, %r10		/* %rcx is both arg 4 and the cpuid input */
	movq %rdx, %r11		/* %rdx is arg 3 and a cpuid output */
	movl %edi, %eax
	movl %esi, %ecx
	cpuid
	movl %eax, (%r11)
	movl %ebx, (%r10)
	movl %ecx, (%r8)
	movl %edx, (%r9)
	popq %rbx
	ret

/* u64 plat_rdmsr(u32 msr) */
	.globl plat_rdmsr
	.type plat_rdmsr, @function
plat_rdmsr:
	movl %edi, %ecx
	rdmsr
	shlq $32, %rdx
	orq %rdx, %rax
	ret

/* void plat_wrmsr(u32 msr, u64 value) */
	.globl plat_wrmsr
	.type plat_wrmsr, @function
plat_wrmsr:
	movq %rsi, %rax
	movq %rsi, %rdx
	shrq $32, %rdx
	movl %edi, %ecx
	wrmsr
	ret

/* u64 plat_read_cr0/cr2/cr3/cr4(void) */
	.globl plat_read_cr0
	.type plat_read_cr0, @function
plat_read_cr0:
	movq %cr0, %rax
	ret
	.globl plat_read_cr2
	.type plat_read_cr2, @function
plat_read_cr2:
	movq %cr2, %rax
	ret
	.globl plat_read_cr3
	.type plat_read_cr3, @function
plat_read_cr3:
	movq %cr3, %rax
	ret
	.globl plat_read_cr4
	.type plat_read_cr4, @function
plat_read_cr4:
	movq %cr4, %rax
	ret

/* void plat_write_cr0/cr3/cr4(u64) */
	.globl plat_write_cr0
	.type plat_write_cr0, @function
plat_write_cr0:
	movq %rdi, %cr0
	ret
	.globl plat_write_cr3
	.type plat_write_cr3, @function
plat_write_cr3:
	movq %rdi, %cr3
	ret
	.globl plat_write_cr4
	.type plat_write_cr4, @function
plat_write_cr4:
	movq %rdi, %cr4
	ret

/* Descriptor tables: the pseudo-descriptor is the packed
 * { u16 limit; u64 base } layout of struct tinycplat_dtr. */
	.globl plat_lgdt
	.type plat_lgdt, @function
plat_lgdt:
	lgdt (%rdi)
	ret
	.globl plat_lidt
	.type plat_lidt, @function
plat_lidt:
	lidt (%rdi)
	ret
	.globl plat_sgdt
	.type plat_sgdt, @function
plat_sgdt:
	sgdt (%rdi)
	ret
	.globl plat_sidt
	.type plat_sidt, @function
plat_sidt:
	sidt (%rdi)
	ret

/* u16 plat_read_cs/ss/ds/es/fs/gs/tr/ldtr(void) */
	.globl plat_read_cs
	.type plat_read_cs, @function
plat_read_cs:
	movl %cs, %eax
	ret
	.globl plat_read_ss
	.type plat_read_ss, @function
plat_read_ss:
	movl %ss, %eax
	ret
	.globl plat_read_ds
	.type plat_read_ds, @function
plat_read_ds:
	movl %ds, %eax
	ret
	.globl plat_read_es
	.type plat_read_es, @function
plat_read_es:
	movl %es, %eax
	ret
	.globl plat_read_fs
	.type plat_read_fs, @function
plat_read_fs:
	movl %fs, %eax
	ret
	.globl plat_read_gs
	.type plat_read_gs, @function
plat_read_gs:
	movl %gs, %eax
	ret
	.globl plat_read_tr
	.type plat_read_tr, @function
plat_read_tr:
	xorl %eax, %eax
	str %ax
	ret
	.globl plat_read_ldtr
	.type plat_read_ldtr, @function
plat_read_ldtr:
	xorl %eax, %eax
	sldt %ax
	ret

/* void plat_ltr(u16 selector) */
	.globl plat_ltr
	.type plat_ltr, @function
plat_ltr:
	ltr %di
	ret

/* void plat_load_ds/es/ss/fs/gs(u16 selector) */
	.globl plat_load_ds
	.type plat_load_ds, @function
plat_load_ds:
	movw %di, %ds
	ret
	.globl plat_load_es
	.type plat_load_es, @function
plat_load_es:
	movw %di, %es
	ret
	.globl plat_load_ss
	.type plat_load_ss, @function
plat_load_ss:
	movw %di, %ss
	ret
	.globl plat_load_fs
	.type plat_load_fs, @function
plat_load_fs:
	movw %di, %fs
	ret
	.globl plat_load_gs
	.type plat_load_gs, @function
plat_load_gs:
	movw %di, %gs
	ret

/* void plat_reload_cs(u16 cs, u16 data_selector)
 * Far-return into the given code selector, then reload DS/ES/SS
 * from the data selector. FS/GS are loaded separately by the
 * caller: their bases live in MSRs and are rewritten after the
 * selector load, in that order. */
	.globl plat_reload_cs
	.type plat_reload_cs, @function
plat_reload_cs:
	pushq %rdi
	leaq 1f(%rip), %rax
	pushq %rax
	lretq
1:	movw %si, %ds
	movw %si, %es
	movw %si, %ss
	ret
