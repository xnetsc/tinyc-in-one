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
 *
 * The loader may pass one pointer as the entry's first
 * argument: a struct tinycplat_bootinfo (see tinycplat.h) it
 * filled in before the jump, or 0 when it has nothing to pass.
 * The shim captures the argument below, after the .bss clear -
 * the variable it lands in is itself .bss - and validates it
 * on the spot, so a loader that enters with an unrelated value
 * in the argument register reads as "no handoff", never as a
 * false one.  The validation has to happen here, not at first
 * use: this shim runs in the loader's own regime, where the
 * argument address is reachable by construction, while a later
 * accessor may run somewhere it is not - a guest under a
 * stage-2 window that does not cover the address cannot even
 * read the magic to reject it, it can only fault on it.
 * (Round 196: the peer-seat consult in the aarch64 GIC init
 * was exactly such an accessor, and a guest calling it as its
 * first bootinfo use died on the handoff address.)

 */

extern char __bss_start[]; /* first byte of .bss (linker symbol) */
extern char _end[];        /* first byte past .bss (linker symbol) */

/* The entry argument the loader passed, captured by the shim.
 * Read by the platform library (tinycplat_bootinfo); the
 * pointee is a struct tinycplat_bootinfo. */
void *__tinycplat_bootinfo_ptr;

int main(void);

int __tinyc_flat_entry(unsigned long boot_info)
{
    char *p;
    for (p = __bss_start; p < _end; ++p)
        *p = 0;
    /* Capture only a handoff that validates (the predicate
     * mirrors tinycplat_bootinfo() in tinycplat.c: magic,
     * version at least the current one, a known variant);
     * anything else is stored as no-handoff, so the stored
     * pointer is always either 0 or safe to dereference for
     * any later accessor, in any context.  The first three
     * words are all the check reads. */
    if (boot_info) {
        const unsigned int *w = (const unsigned int *)boot_info;
        if (w[0] != 0x42504354u        /* TINYCPLAT_BOOTINFO_MAGIC */
            || w[1] < 1u               /* TINYCPLAT_BOOTINFO_VERSION */
            || w[2] > 3u)              /* TINYCPLAT_BOOT_UEFI */
            boot_info = 0;
    }

    __tinycplat_bootinfo_ptr = (void *)boot_info;
    return main();
}
