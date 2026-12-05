/* Start shim for cpu-only (flat) images.
 *
 * A flat image has no header and no loader-side fixups: the first
 * byte of the image is the entry point, and this shim is that
 * first code - the flat link adds flatstart.o ahead of every user
 * file, so __tinyc_flat_entry lands at the image base.  The
 * linker refuses the link if it is not there.
 *
 * The loading contract this shim is one half of (the full text
 * ships with the target's documentation):
 *
 *   The loader places the file's bytes at the link base, provides
 *   memory covering the whole memory image (file bytes plus the
 *   .bss tail past the end of the file) in writable RAM, sets up
 *   a valid stack, and enters the image base the way a function
 *   is called in the architecture's calling convention - a
 *   return address is in place and the entry may return to the
 *   loader.  On entry the CPU is already in the mode the compiled
 *   C code assumes (x86_64: 64-bit long mode; aarch64: EL1 with
 *   the image reachable at its base; riscv64: M-mode with satp
 *   bare or identity-mapped).  Establishing that mode is not
 *   something compiled code can do - the instructions that switch
 *   modes are encoded in the mode being left - so it belongs to
 *   firmware or boot assembly ahead of the loader, exactly as DOS
 *   had already set up the CPU and memory model before it loaded
 *   a .COM file at its entry point.
 *
 *   What remains inside the mode - clearing .bss and calling the
 *   user entry - is this shim's job: it zeroes [__bss_start, _end)
 *   (the .bss section occupies addresses but no file bytes), then
 *   calls main() and returns its result to the loader.
 *
 * .data needs no copying: the image is loaded in place, so its
 * initial values are already at their link addresses.
 */

extern char __bss_start[]; /* first byte of .bss (linker symbol) */
extern char _end[];        /* first byte past .bss (linker symbol) */

int main(void);

int __tinyc_flat_entry(void)
{
    char *p;
    for (p = __bss_start; p < _end; ++p)
        *p = 0;
    return main();
}
