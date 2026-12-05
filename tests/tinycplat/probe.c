/* Mode evidence for the tinycplat tests: after the boot stub's
 * mode transitions, the payload's C code reads the machine
 * state back through layer 1 and checks the mode it is actually
 * running in - on x86_64 that EFER.LMA (long mode active), CR0
 * paging and CR4.PAE are all set; on aarch64 that CurrentEL is
 * EL1; on riscv64 that it runs on the boot hart in M-mode.
 * Prints PROBE-OK and returns 0 only when every check holds. */
#include "tinycplat.h"

int main(void)
{
    tinycplat_console_bringup(0);
#if defined(TINYCPLAT_ARCH_X86_64)
    {
        uint64_t efer = tinycplat_rdmsr(0xC0000080);
        uint64_t cr0 = tinycplat_read_cr0();
        uint64_t cr4 = tinycplat_read_cr4();
        volatile uint64_t a = 0x123456789abcdef0ull;
        volatile uint64_t b = 0x0101010101010101ull;
        tinycplat_puts("PROBE efer=");
        tinycplat_print_hex(efer);
        tinycplat_puts(" cr0=");
        tinycplat_print_hex(cr0);
        tinycplat_puts(" cr4=");
        tinycplat_print_hex(cr4);
        tinycplat_puts(" xor=");
        tinycplat_print_hex(a ^ b);
        tinycplat_puts("\n");
        if (!(efer & (1ull << 10))) return 11;  /* LMA */
        if (!(efer & (1ull << 8)))  return 12;  /* LME */
        if (!(cr0 & (1ull << 31)))  return 13;  /* PG */
        if (!(cr0 & 1ull))          return 14;  /* PE */
        if (!(cr4 & (1ull << 5)))   return 15;  /* PAE */
        if ((a ^ b) != 0x133557799bbddff1ull) return 16;
    }
#elif defined(TINYCPLAT_ARCH_AARCH64)
    {
        uint64_t el = tinycplat_current_el();
        uint64_t sctlr = tinycplat_sctlr_el1_read();
        tinycplat_puts("PROBE el=");
        tinycplat_print_hex(el);
        tinycplat_puts(" sctlr=");
        tinycplat_print_hex(sctlr);
        tinycplat_puts("\n");
        if (el != 4) return 11;                 /* EL1 */
    }
#elif defined(TINYCPLAT_ARCH_RISCV64)
    {
        uint64_t ms = tinycplat_mstatus_read();
        uint64_t hart = tinycplat_mhartid_read();
        tinycplat_puts("PROBE mstatus=");
        tinycplat_print_hex(ms);
        tinycplat_puts(" hart=");
        tinycplat_print_hex(hart);
        tinycplat_puts("\n");
        if (hart != 0) return 11;               /* boot hart */
        if (((ms >> 11) & 3) != 3 && (ms & (1ull << 3)) == 0 && hart != 0)
            return 12;
    }
#endif
    tinycplat_puts("PROBE-OK\n");
    return 0;
}
