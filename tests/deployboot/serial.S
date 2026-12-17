# serial_puts(const char *) - write a NUL-terminated
# string to COM1 (0x3F8), byte by byte.  The marker and
# seed applications report over the serial line because
# it is what the harness reads; the firmware console is
# not involved.  MS x64 ABI: the pointer arrives in RCX.
	.text
	.globl	serial_puts
serial_puts:
	mov	%rcx, %r8
1:
	mov	(%r8), %al
	test	%al, %al
	je	2f
	mov	$0x3F8, %dx
	out	%al, %dx
	inc	%r8
	jmp	1b
2:
	ret
