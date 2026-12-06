/* The layer's environment face, hosted by the kernel.
 *
 * The tinycvirt x86 layer calls a small set of tinycplat_*
 * primitives (CPUID, MSR and control-register access, descriptor
 * table load/read). In the flat cpu-only environment those come
 * from the platform library's machine code; in this module they
 * are the same instructions executed in kernel context. This is
 * the whole of the layer's environment surface - the undefined
 * symbols of the layer objects are exactly these names. */
#include <stdint.h>
#include "tinycplat.h"

extern void plat_cpuid(uint32_t leaf, uint32_t subleaf,
                       uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d);
extern uint64_t plat_rdmsr(uint32_t msr);
extern uint64_t plat_read_cr0(void);
extern uint64_t plat_read_cr3(void);
extern uint64_t plat_read_cr4(void);
extern void plat_write_cr0(uint64_t v);
extern void plat_write_cr4(uint64_t v);
extern void plat_lgdt(const void *dtr);
extern void plat_sidt(void *dtr);

void tinycplat_cpuid(uint32_t leaf, uint32_t subleaf,
                     uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d)
{
    plat_cpuid(leaf, subleaf, a, b, c, d);
}

uint64_t tinycplat_rdmsr(uint32_t msr)
{
    return plat_rdmsr(msr);
}

uint64_t tinycplat_read_cr0(void) { return plat_read_cr0(); }
uint64_t tinycplat_read_cr3(void) { return plat_read_cr3(); }
uint64_t tinycplat_read_cr4(void) { return plat_read_cr4(); }
void tinycplat_write_cr0(uint64_t v) { plat_write_cr0(v); }
void tinycplat_write_cr4(uint64_t v) { plat_write_cr4(v); }

void tinycplat_lgdt(const struct tinycplat_dtr *d) { plat_lgdt(d); }
void tinycplat_sidt(struct tinycplat_dtr *d) { plat_sidt(d); }
