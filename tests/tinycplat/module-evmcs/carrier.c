/* eVMCS carrier: host the tinycvirt x86 layer in a kernel module
 * over a Hyper-V enlightened VMCS.
 *
 * The chassis is the route A carrier (same session shape, same
 * payload); what differs is the VMCS presentation. The layer's
 * VMCS page is presented to the CPU as an enlightened VMCS:
 * before the payload runs, the carrier locates (or registers)
 * this CPU's VP assist page, and the ops unit (evmcs_ops.c)
 * services the layer's VMPTRLD by arming that page with the
 * VMCS page's physical address instead of executing VMPTRLD,
 * and its VMREAD/VMWRITE as memory operations on the page.
 * Everything the assist registration held before the session is
 * restored after it.
 *
 * The layer was written for a flat cpu-only environment whose
 * machine the layer owns outright: it installs its own GDT and
 * TSS, programs CR0/CR4, executes VMXON, and addresses its own
 * buffers by their pointer value taken as a physical address
 * (the flat environment is identity-mapped, so the two are the
 * same number). This module re-hosts that environment inside the
 * Linux kernel for the length of one session, on one CPU:
 *
 *   - the layer's buffers (VM object, vCPU object, VMXON region,
 *     VMCS page, EPT pool) live in an "arena" of allocated pages,
 *     and for the session the current CPU lends its CR3 to a
 *     carrier page table: the kernel half is a verbatim copy of
 *     the running kernel's top-level entries, the low half
 *     identity-maps the arena pages at VA == PA, so the layer's
 *     addressing convention holds exactly while it runs;
 *   - the CPU's IDT is the carrier's own table for the session:
 *     guest exceptions land in stubs that record into the guest
 *     mailbox, interrupts are counted and dismissed, and the
 *     LAPIC is EOI'd by the carrier after the session;
 *   - everything the layer moves (GDTR, TR, segment selectors,
 *     FS/GS bases, CR3) is saved first and restored after, with
 *     the TSS busy bit in a private copy of the host GDT used to
 *     reload TR against the host's own TSS descriptor; the
 *     restore is verified by reading the state back.
 *
 * The session runs pinned to one CPU with interrupts off. The
 * module never prints from inside the session; results are
 * collected in structs and printed after the host state is back.
 *
 * EVMCS_SESSION selects whether module load runs the full
 * session (1) or only the environment probe (0). The staged
 * bring-up starts at 0: module loading itself is the first fact
 * to establish on a new kernel.
 */
#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/gfp.h>
#include <linux/mm.h>
#include <linux/smp.h>
#include <linux/io.h>
#include <linux/irqflags.h>
#include <linux/vmalloc.h>
#include <linux/stdarg.h>
#include <asm/msr.h>
#include "carrier.h"

/* The two VP assist page fields the carrier touches, at their
 * TLFS offsets. The generated evmcs_tlfs.h carries the full
 * struct, but it is spelled for the freestanding translation
 * units (guest.c, evmcs_ops.c): its <stdint.h> resolves to the
 * repository's freestanding header in this build and must not
 * leak into a kernel TU. This kernel-typed view is anchored to
 * the same offsets the generator verified (enlighten_vmentry
 * at 40, current_nested_vmcs at 48). */
struct vpap_view {
    uint8_t pad[40];
    uint8_t enlighten_vmentry;
    uint8_t reserved[7];
    uint64_t current_nested_vmcs;
};
_Static_assert(offsetof(struct vpap_view, enlighten_vmentry) == 40,
               "TLFS VP assist enlighten_vmentry offset");
_Static_assert(offsetof(struct vpap_view, current_nested_vmcs) == 48,
               "TLFS VP assist current_nested_vmcs offset");

#define EVMCS_SESSION 1

#define MSR_IA32_APIC_BASE 0x1Bu
#define MSR_IA32_FS_BASE   0xC0000100u
#define MSR_IA32_GS_BASE   0xC0000101u
#define MSR_X2APIC_EOI     0x80Bu

extern uint64_t plat_rdmsr(uint32_t msr);
extern void plat_wrmsr(uint32_t msr, uint64_t v);
extern uint64_t plat_read_cr3(void);
extern uint64_t plat_read_cr4(void);
extern void plat_write_cr3(uint64_t v);
extern void plat_lgdt(const void *dtr);
extern void plat_lidt(const void *dtr);
extern void plat_sgdt(void *dtr);
extern void plat_sidt(void *dtr);
extern uint16_t plat_read_cs(void);
extern uint16_t plat_read_ss(void);
extern uint16_t plat_read_ds(void);
extern uint16_t plat_read_es(void);
extern uint16_t plat_read_fs(void);
extern uint16_t plat_read_gs(void);
extern uint16_t plat_read_tr(void);
extern void plat_ltr(uint16_t sel);
extern void plat_load_es(uint16_t sel);
extern void plat_load_ss(uint16_t sel);
extern void plat_load_fs(uint16_t sel);
extern void plat_load_gs(uint16_t sel);
extern void plat_reload_cs(uint16_t cs, uint16_t data_sel);

struct dtr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

/* Milestone logging for the payload TU (guest.c has no kernel
 * headers). vprintk only appends to the ring buffer, which is
 * safe in the session's interrupts-off window; the console write
 * itself is deferred by the kernel as usual. */
void evmcs_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintk(fmt, ap);
    va_end(ap);
}

/* VP assist page state for the eVMCS ops unit (carrier.h). */
void *evmcs_assist_va;
unsigned int evmcs_vp_index_val;

/* Bisect axis: assist_own=1 makes the carrier register its own
 * VP assist page for the session even when the host kernel
 * already registered one (the default, KVM's arrangement, is
 * to reuse the registered page). */
static int assist_own;
module_param(assist_own, int, 0444);

/* ------------------------------------------------------------------ */
/* Hyper-V enlightened VMCS capability discovery                       */
/* ------------------------------------------------------------------ */

#define MSR_HV_VP_ASSIST_PAGE 0x40000073u
#define MSR_HV_VP_INDEX       0x40000002u

static void k_cpuid(uint32_t leaf, uint32_t subleaf, uint32_t *a,
                    uint32_t *b, uint32_t *c, uint32_t *d)
{
    __asm__ volatile("cpuid"
                     : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
                     : "a"(leaf), "c"(subleaf));
}

/* The discovery surface, evaluated with the same two conditions
 * KVM checks in vmx_init before enabling eVMCS: the
 * ENLIGHTENED_VMCS_RECOMMENDED hint (CPUID 0x40000004 EAX bit
 * 14) and a supported eVMCS version >= 1 (CPUID 0x4000000A EAX
 * low byte), under a genuine "Microsoft Hv" signature. The
 * EVMCS-CAP line is printed either way: it is the evidence. */
static int evmcs_capability(void)
{
    uint32_t a, b, c, d, max_leaf, hints, nested;
    char sig[13];
    int hv, sig_ok, rec, ver, exposed;

    k_cpuid(1, 0, &a, &b, &c, &d);
    hv = (int)((c >> 31) & 1);
    k_cpuid(0x40000000, 0, &max_leaf, &b, &c, &d);
    memcpy(sig + 0, &b, 4);
    memcpy(sig + 4, &c, 4);
    memcpy(sig + 8, &d, 4);
    sig[12] = 0;
    sig_ok = memcmp(sig, "Microsoft Hv", 12) == 0;
    k_cpuid(0x40000004, 0, &hints, &b, &c, &d);
    rec = (int)((hints >> 14) & 1);
    k_cpuid(0x4000000A, 0, &nested, &b, &c, &d);
    ver = (int)(nested & 0xFF);
    exposed = hv && sig_ok && rec && ver >= 1;
    pr_info("tinycvirt-evmcs: EVMCS-CAP hypervisor=%d sig=\"%s\" sig_ok=%d max_leaf=0x%x hints=0x%x recommended=%d nested=0x%x evmcs_version=%d exposed=%d\n",
            hv, sig, sig_ok, max_leaf, hints, rec, nested, ver,
            exposed);
    return exposed;
}

/* The runner kernels run with 5-level paging (CR4.LA57 set), so
 * every table the carrier builds or reads has to know which top
 * level the host is actually using. */
static int host_la57(void)
{
    return (int)((plat_read_cr4() >> 12) & 1);
}

/* ------------------------------------------------------------------ */
/* Guest IDT                                                           */
/* ------------------------------------------------------------------ */

struct gate_desc {
    uint16_t off_lo;
    uint16_t sel;
    uint8_t ist;
    uint8_t attr;
    uint16_t off_mid;
    uint32_t off_hi;
    uint32_t reserved;
} __attribute__((packed));

static struct gate_desc carrier_idt[256] __attribute__((aligned(16)));
extern unsigned long carrier_exc_entries[32];
extern void carrier_irq48_stub(void);
extern void carrier_irq_common(void);

static void set_gate(int v, void *entry)
{
    uint64_t off = (uint64_t)(unsigned long)entry;
    carrier_idt[v].off_lo = (uint16_t)(off & 0xFFFF);
    carrier_idt[v].sel = 0x08;      /* the layer GDT's code segment */
    carrier_idt[v].ist = 0;
    carrier_idt[v].attr = 0x8E;     /* present, ring 0, interrupt gate */
    carrier_idt[v].off_mid = (uint16_t)((off >> 16) & 0xFFFF);
    carrier_idt[v].off_hi = (uint32_t)(off >> 32);
    carrier_idt[v].reserved = 0;
}

static void build_idt(void)
{
    int v;
    for (v = 0; v < 256; v++)
        set_gate(v, carrier_irq_common);
    for (v = 0; v < 32; v++)
        set_gate(v, (void *)carrier_exc_entries[v]);
    set_gate(48, carrier_irq48_stub);
}

/* ------------------------------------------------------------------ */
/* Host state save / restore                                           */
/* ------------------------------------------------------------------ */

struct host_state {
    struct dtr gdtr, idtr;
    uint16_t cs, ss, ds, es, fs, gs, tr;
    uint64_t fs_base, gs_base;
    uint64_t cr3, cr4;
    uint8_t gdt_copy[4096];
    struct dtr copy_dtr;
};

static void save_host_state(struct host_state *s)
{
    plat_sgdt(&s->gdtr);
    plat_sidt(&s->idtr);
    s->cs = plat_read_cs();
    s->ss = plat_read_ss();
    s->ds = plat_read_ds();
    s->es = plat_read_es();
    s->fs = plat_read_fs();
    s->gs = plat_read_gs();
    s->tr = plat_read_tr();
    s->fs_base = plat_rdmsr(MSR_IA32_FS_BASE);
    s->gs_base = plat_rdmsr(MSR_IA32_GS_BASE);
    s->cr3 = plat_read_cr3();
    s->cr4 = plat_read_cr4();
    memset(s->gdt_copy, 0, sizeof(s->gdt_copy));
    memcpy(s->gdt_copy, (void *)(unsigned long)s->gdtr.base,
           (unsigned long)s->gdtr.limit + 1);
    /* The copy's TSS descriptor must not be busy when TR is
     * reloaded from it; the host GDT itself is never written. */
    {
        unsigned idx = (unsigned)(s->tr >> 3);
        uint8_t *access = &s->gdt_copy[idx * 8 + 5];
        *access = (uint8_t)(*access & ~0x02);
    }
    s->copy_dtr.limit = s->gdtr.limit;
    s->copy_dtr.base = (uint64_t)(unsigned long)s->gdt_copy;
}

static void restore_host_state(const struct host_state *s)
{
    plat_lgdt(&s->copy_dtr);
    plat_ltr(s->tr);
    plat_lgdt(&s->gdtr);
    plat_reload_cs(s->cs, s->ds);
    plat_load_es(s->es);
    plat_load_ss(s->ss);
    plat_load_fs(s->fs);
    plat_wrmsr(MSR_IA32_FS_BASE, s->fs_base);
    plat_load_gs(s->gs);
    plat_wrmsr(MSR_IA32_GS_BASE, s->gs_base);
    plat_lidt(&s->idtr);
}

static int verify_host_state(const struct host_state *s)
{
    struct dtr g, i;
    int ok = 1;
    plat_sgdt(&g);
    plat_sidt(&i);
    if (g.base != s->gdtr.base || g.limit != s->gdtr.limit) {
        ok = 0;
        pr_info("tinycvirt-evmcs: verify gdtr got base=0x%llx lim=0x%x want base=0x%llx lim=0x%x\n",
                (unsigned long long)g.base, g.limit,
                (unsigned long long)s->gdtr.base, s->gdtr.limit);
    }
    if (i.base != s->idtr.base || i.limit != s->idtr.limit) {
        ok = 0;
        pr_info("tinycvirt-evmcs: verify idtr got base=0x%llx lim=0x%x want base=0x%llx lim=0x%x\n",
                (unsigned long long)i.base, i.limit,
                (unsigned long long)s->idtr.base, s->idtr.limit);
    }
    if (plat_read_tr() != s->tr) {
        ok = 0;
        pr_info("tinycvirt-evmcs: verify tr got 0x%x want 0x%x\n",
                plat_read_tr(), s->tr);
    }
    if (plat_read_cr3() != s->cr3) {
        ok = 0;
        pr_info("tinycvirt-evmcs: verify cr3 got 0x%llx want 0x%llx\n",
                (unsigned long long)plat_read_cr3(),
                (unsigned long long)s->cr3);
    }
    if (plat_read_cr4() & (1ull << 13)) {
        ok = 0;
        pr_info("tinycvirt-evmcs: verify cr4 vmxe still set 0x%llx\n",
                (unsigned long long)plat_read_cr4());
    }
    if (plat_rdmsr(MSR_IA32_GS_BASE) != s->gs_base) {
        ok = 0;
        pr_info("tinycvirt-evmcs: verify gs got 0x%llx want 0x%llx\n",
                (unsigned long long)plat_rdmsr(MSR_IA32_GS_BASE),
                (unsigned long long)s->gs_base);
    }
    if (plat_rdmsr(MSR_IA32_FS_BASE) != s->fs_base) {
        ok = 0;
        pr_info("tinycvirt-evmcs: verify fs got 0x%llx want 0x%llx\n",
                (unsigned long long)plat_rdmsr(MSR_IA32_FS_BASE),
                (unsigned long long)s->fs_base);
    }
    return ok;
}

#if EVMCS_SESSION
/* ------------------------------------------------------------------ */
/* Session allocations                                                 */
/* ------------------------------------------------------------------ */

struct session {
    /* guest-visible pages */
    struct page *mbox_page, *test_page, *stack_page;
    /* guest page tables */
    struct page *gpml4, *gpdpt, *gpd, *gpt;
    /* arena: the layer's buffers, identity-mapped for the session */
    struct page *vm_pg, *vcpu_pg, *vmxon_pg, *vmcs_pg, *pool_pg;
    /* carrier page table (the lent CR3) */
    struct page *cpml4, *cpdpt, *cmid;
    struct page *cpd[16];
    int ncpd;
    /* module span enumeration */
    unsigned long *span_pas;
    unsigned long span_va, span_pages;
    /* LAPIC mapping for the xAPIC EOI path */
    void __iomem *lapic;
    int x2apic;
    /* VP assist page: our own page, used only when the
     * hypervisor left the registration MSR off. */
    struct page *assist_pg;
    uint64_t vpap_old_msr;
    int vpap_owned;
    uint64_t vpap_saved_current;
    uint8_t vpap_saved_enlighten;
    int assist_armed;
    int assist_err;
    unsigned int vp_index;
    struct evmcs_env env;
};

static unsigned long page_pa(struct page *p)
{
    return page_to_phys(p);
}

static void *page_va(struct page *p)
{
    return page_address(p);
}

static void free_session(struct session *s)
{
    int i;
    if (s->span_pas)
        kfree(s->span_pas);
    if (s->lapic)
        iounmap(s->lapic);
#define FREEPG(f) do { if (s->f) __free_pages(s->f, 0); } while (0)
    FREEPG(assist_pg);
    FREEPG(mbox_page); FREEPG(test_page); FREEPG(stack_page);
    FREEPG(gpml4); FREEPG(gpdpt); FREEPG(gpd); FREEPG(gpt);
    FREEPG(vcpu_pg); FREEPG(vmxon_pg); FREEPG(vmcs_pg);
    FREEPG(cpml4); FREEPG(cpdpt); FREEPG(cmid);
#undef FREEPG
    if (s->vm_pg)
        __free_pages(s->vm_pg, 3);
    if (s->pool_pg)
        __free_pages(s->pool_pg, 6);
    for (i = 0; i < s->ncpd; i++)
        __free_pages(s->cpd[i], 0);
}

static int build_span(struct session *s)
{
    unsigned long lo = ~0ul, hi = 0, va;
    unsigned int t;
    for (t = 0; t < MOD_MEM_NUM_TYPES; t++) {
        unsigned long base, size;
        if (t == MOD_INIT_TEXT || t == MOD_INIT_DATA)
            continue;
        base = (unsigned long)THIS_MODULE->mem[t].base;
        size = THIS_MODULE->mem[t].size;
        if (!base || !size)
            continue;
        if (base < lo)
            lo = base;
        if (base + size > hi)
            hi = base + size;
    }
    if (lo == ~0ul || hi <= lo)
        return -1;
    s->span_va = lo & ~0xFFFull;
    s->span_pages = ((hi + 0xFFF) & ~0xFFFull) - s->span_va;
    s->span_pages /= 4096;
    s->span_pas = kmalloc_array(s->span_pages, sizeof(unsigned long),
                                GFP_KERNEL);
    if (!s->span_pas)
        return -1;
    for (va = 0; va < s->span_pages; va++)
        s->span_pas[va] = vmalloc_to_pfn(
            (void *)(s->span_va + va * 4096)) << 12;
    return 0;
}

/* The host's PML4-level entry for a kernel VA, walking through
 * the PML5 level first when the host runs 5-level paging. The
 * guest tables are built 4-level (the payload clears LA57 in the
 * guest CR4), so this is the entry the guest's top level needs. */
static uint64_t host_pml4_entry(unsigned long va)
{
    uint64_t *top = phys_to_virt(plat_read_cr3() & ~0xFFFull);
    if (host_la57()) {
        uint64_t *pml4 = phys_to_virt(
            top[(va >> 48) & 0x1FF] & ~0xFFFull);
        return pml4[(va >> 39) & 0x1FF];
    }
    return top[(va >> 39) & 0x1FF];
}

static int build_guest_tables(struct session *s)
{
    uint64_t *pml4 = page_va(s->gpml4);
    uint64_t *pdpt = page_va(s->gpdpt);
    uint64_t *pd = page_va(s->gpd);
    uint64_t *pt = page_va(s->gpt);
    memset(pml4, 0, 4096);
    memset(pdpt, 0, 4096);
    memset(pd, 0, 4096);
    memset(pt, 0, 4096);
    /* Low fixed window: test page, mailbox, guest stack. */
    pml4[0] = page_pa(s->gpdpt) | 0x3;
    pdpt[0] = page_pa(s->gpd) | 0x3;
    pd[3] = page_pa(s->gpt) | 0x3;
    pt[0] = page_pa(s->test_page) | 0x3;
    pt[1] = page_pa(s->mbox_page) | 0x3;
    pt[2] = page_pa(s->stack_page) | 0x3;
    /* The module's own span rides the host's subtree, so the
     * guest sees module text and data at their kernel addresses
     * and nothing else of the kernel half. The span is far
     * smaller than one top-level slot; copy the entry for its
     * first page and, if it crosses a slot boundary, its last. */
    {
        unsigned long a0 = s->span_va;
        unsigned long a1 = s->span_va + s->span_pages * 4096 - 1;
        pml4[(a0 >> 39) & 0x1FF] = host_pml4_entry(a0);
        if (((a1 >> 39) & 0x1FF) != ((a0 >> 39) & 0x1FF))
            pml4[(a1 >> 39) & 0x1FF] = host_pml4_entry(a1);
    }
    return 0;
}

/* Identity-map one arena chunk's pages into the carrier table
 * with 2 MiB pages. */
static int carrier_map_chunk(struct session *s, unsigned long pa,
                             unsigned long bytes)
{
    uint64_t *pdpt = page_va(s->cpdpt);
    unsigned long b, end = pa + bytes;
    for (b = pa & ~0x1FFFFFull; b < end; b += 0x200000) {
        unsigned pidx = (unsigned)((b >> 30) & 0x1FF);
        unsigned didx = (unsigned)((b >> 21) & 0x1FF);
        uint64_t *pd;
        if (b >= (1ull << 39))
            return -1;
        if (!pdpt[pidx]) {
            struct page *p = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
            if (!p)
                return -1;
            if (s->ncpd >= 16) {
                __free_pages(p, 0);
                return -1;
            }
            s->cpd[s->ncpd++] = p;
            pdpt[pidx] = page_pa(p) | 0x3;
        }
        pd = phys_to_virt(pdpt[pidx] & ~0xFFFull);
        pd[didx] = b | 0x83;    /* present, writable, 2 MiB page */
    }
    return 0;
}

static int build_carrier_table(struct session *s)
{
    uint64_t *cp = page_va(s->cpml4);
    uint64_t *host_top = phys_to_virt(plat_read_cr3() & ~0xFFFull);
    int i;
    memset(cp, 0, 4096);
    memset(page_va(s->cpdpt), 0, 4096);
    /* The kernel half is copied from the host's top level,
     * whichever level that is; root-mode code keeps using the
     * kernel's own mappings throughout the session. */
    for (i = 256; i < 512; i++)
        cp[i] = host_top[i];
    if (host_la57()) {
        /* The identity subtree hangs one level further down:
         * top[0] -> carrier PML4 -> [0] -> carrier PDPT. */
        uint64_t *mid = page_va(s->cmid);
        memset(mid, 0, 4096);
        mid[0] = page_pa(s->cpdpt) | 0x3;
        cp[0] = page_pa(s->cmid) | 0x3;
    } else {
        cp[0] = page_pa(s->cpdpt) | 0x3;
    }
    if (carrier_map_chunk(s, page_pa(s->vm_pg), 32768))
        return -1;
    if (carrier_map_chunk(s, page_pa(s->vcpu_pg), 4096))
        return -1;
    if (carrier_map_chunk(s, page_pa(s->vmxon_pg), 4096))
        return -1;
    if (carrier_map_chunk(s, page_pa(s->vmcs_pg), 4096))
        return -1;
    if (carrier_map_chunk(s, page_pa(s->pool_pg), 262144))
        return -1;
    return 0;
}

static int alloc_session(struct session *s)
{
    memset(s, 0, sizeof(*s));
    s->mbox_page = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->test_page = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->stack_page = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->gpml4 = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->gpdpt = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->gpd = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->gpt = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->vm_pg = alloc_pages(GFP_KERNEL | __GFP_ZERO, 3);
    s->vcpu_pg = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->vmxon_pg = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->vmcs_pg = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->pool_pg = alloc_pages(GFP_KERNEL | __GFP_ZERO, 6);
    s->cpml4 = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->cpdpt = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->cmid = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    s->assist_pg = alloc_pages(GFP_KERNEL | __GFP_ZERO, 0);
    if (!s->assist_pg || !s->mbox_page || !s->test_page || !s->stack_page
        || !s->gpml4 || !s->gpdpt || !s->gpd || !s->gpt
        || !s->vm_pg || !s->vcpu_pg || !s->vmxon_pg || !s->vmcs_pg
        || !s->pool_pg || !s->cpml4 || !s->cpdpt || !s->cmid)
        return -1;
    if (build_span(s))
        return -1;
    pr_info("tinycvirt-evmcs: alloc span ok va=0x%lx pages=%lu\n",
            s->span_va, s->span_pages);
    if (build_guest_tables(s))
        return -1;
    pr_info("tinycvirt-evmcs: alloc gtables ok\n");
    if (build_carrier_table(s))
        return -1;
    pr_info("tinycvirt-evmcs: alloc ctables ok\n");
    s->x2apic = (plat_rdmsr(MSR_IA32_APIC_BASE) & (1ull << 10)) != 0;
    if (!s->x2apic) {
        s->lapic = ioremap(0xFEE00000, 0x1000);
        if (!s->lapic)
            return -1;
    }
    s->env.guest_cr3 = page_pa(s->gpml4);
    s->env.span_va = s->span_va;
    s->env.span_pas = (unsigned long)s->span_pas;
    s->env.span_pages = s->span_pages;
    s->env.mbox_host_va = (unsigned long)page_va(s->mbox_page);
    s->env.mbox_pa = page_pa(s->mbox_page);
    s->env.stack_pa = page_pa(s->stack_page);
    s->env.test_host_va = (unsigned long)page_va(s->test_page);
    s->env.test_pa = page_pa(s->test_page);
    s->env.arena_vm = page_pa(s->vm_pg);
    s->env.arena_vcpu = page_pa(s->vcpu_pg);
    s->env.arena_vmxon = page_pa(s->vmxon_pg);
    s->env.arena_vmcs = page_pa(s->vmcs_pg);
    s->env.arena_pool = page_pa(s->pool_pg);
    s->env.arena_pool_size = 262144;
    return 0;
}

/* VP assist page arming, inside the session window (interrupts
 * off, pinned CPU, carrier CR3 live - its kernel half is the
 * host's own, so phys_to_virt and page_address work as usual).
 * If the hypervisor (or the host kernel) already registered a
 * VP assist page on this CPU, that page is used and its two
 * enlightenment fields are saved for restoration; otherwise the
 * carrier registers its own page for the length of the session
 * and restores the MSR afterwards. KVM is unloaded before the
 * module loads (run_evmcs_module.sh), so nothing else arms
 * enlightened entries on this CPU meanwhile. */
static int evmcs_assist_arm(struct session *s)
{
    struct vpap_view *ap;
    uint32_t lo = 0, hi = 0;
    uint64_t msr;
    int err;

    err = rdmsr_safe(MSR_HV_VP_ASSIST_PAGE, &lo, &hi);
    if (err) {
        s->assist_err = err;
        return -1;
    }
    msr = ((uint64_t)hi << 32) | lo;
    s->vpap_old_msr = msr;
    if (!assist_own && (msr & 1) && (msr & ~0xFFFull)) {
        ap = (struct vpap_view *)phys_to_virt(msr & ~0xFFFull);
        s->vpap_owned = 0;
    } else {
        memset(page_va(s->assist_pg), 0, 4096);
        wrmsr(MSR_HV_VP_ASSIST_PAGE,
              (uint32_t)page_pa(s->assist_pg) | 1u,
              (uint32_t)(page_pa(s->assist_pg) >> 32));
        ap = (struct vpap_view *)page_va(s->assist_pg);
        s->vpap_owned = 1;
    }
    s->vpap_saved_current = ap->current_nested_vmcs;
    s->vpap_saved_enlighten = ap->enlighten_vmentry;
    evmcs_assist_va = ap;
    lo = 0;
    hi = 0;
    if (rdmsr_safe(MSR_HV_VP_INDEX, &lo, &hi) == 0)
        evmcs_vp_index_val = lo;
    else
        evmcs_vp_index_val = 0;
    s->vp_index = evmcs_vp_index_val;
    s->assist_armed = 1;
    return 0;
}

static void evmcs_assist_disarm(struct session *s)
{
    struct vpap_view *ap = evmcs_assist_va;

    if (!s->assist_armed)
        return;
    if (ap) {
        ap->enlighten_vmentry = 0;
        ap->current_nested_vmcs = 0;
        if (!s->vpap_owned) {
            ap->current_nested_vmcs = s->vpap_saved_current;
            ap->enlighten_vmentry = s->vpap_saved_enlighten;
        }
    }
    if (s->vpap_owned)
        wrmsr(MSR_HV_VP_ASSIST_PAGE, (uint32_t)s->vpap_old_msr,
              (uint32_t)(s->vpap_old_msr >> 32));
    evmcs_assist_va = NULL;
    s->assist_armed = 0;
}

static void lapic_eoi(struct session *s, unsigned long count)
{
    unsigned long i;
    if (count > 64)
        count = 64;
    for (i = 0; i < count; i++) {
        if (s->x2apic)
            plat_wrmsr(MSR_X2APIC_EOI, 0);
        else if (s->lapic)
            writel(0, s->lapic + 0xB0);
    }
}
#endif /* EVMCS_SESSION */

static int __init evmcs_init(void)
{
    struct evmcs_result res;
    unsigned long cr4;
    uint64_t fc;
    int cpu, r;

    memset(&res, 0, sizeof(res));
    pr_info("tinycvirt-evmcs: init evmcs carrier session=%d\n",
            EVMCS_SESSION);
    cpu = get_cpu();
    cr4 = plat_read_cr4();
    {
        /* IA32_FEATURE_CONTROL is an Intel MSR; on an AMD host
         * it does not exist and a plain rdmsr would fault the
         * module load. Read it fault-safely (route A's carrier
         * never met an AMD host - its ladder gated it out). */
        uint32_t lo = 0, hi = 0;

        if (rdmsr_safe(0x3A, &lo, &hi) == 0)
            fc = ((uint64_t)hi << 32) | lo;
        else
            fc = ~0ull;
    }
    pr_info("tinycvirt-evmcs: cpu=%d cr4=0x%lx cr4.vmxe=%lu feature_control=0x%llx\n",
            cpu, cr4, (cr4 >> 13) & 1, (unsigned long long)fc);
    put_cpu();
    if (cr4 & (1ull << 13)) {
        pr_info("tinycvirt-evmcs: EVMCS-REFUSED vmx already owned (cr4.vmxe=1)\n");
        return 0;
    }
    if (!evmcs_capability()) {
        pr_info("tinycvirt-evmcs: EVMCS-NOT-EXPOSED hypervisor does not offer enlightened VMCS to this guest; no session run\n");
        return 0;
    }

#if !EVMCS_SESSION
    r = evmcs_probe_only(&res);
    pr_info("tinycvirt-evmcs: probe rc=%d supported=%d run=%d\n",
            res.probe_rc, res.probe_supported, r);
    pr_info("tinycvirt-evmcs: STAGE1-DONE\n");
    return 0;
#else
    {
        struct session s;
        struct host_state hs;
        struct dtr carrier_dtr;
        unsigned long flags;
        int verify_ok = 0;

        pr_info("tinycvirt-evmcs: alloc begin\n");
        if (alloc_session(&s)) {
            pr_info("tinycvirt-evmcs: EVMCS-FAIL stage=alloc\n");
            free_session(&s);
            return 0;
        }
        pr_info("tinycvirt-evmcs: alloc ok\n");
        build_idt();
        pr_info("tinycvirt-evmcs: idt built\n");
        save_host_state(&hs);
        pr_info("tinycvirt-evmcs: host state saved gdtr.limit=%u tr=0x%x\n",
                (unsigned)hs.gdtr.limit, (unsigned)hs.tr);
        carrier_dtr.limit = 4095;
        carrier_dtr.base = (uint64_t)(unsigned long)carrier_idt;

        cpu = get_cpu();
        pr_info("tinycvirt-evmcs: session begin cpu=%d la57=%d span_pages=%lu\n",
                cpu, host_la57(), s.span_pages);
        local_irq_save(flags);
        plat_lidt(&carrier_dtr);
        plat_write_cr3(page_pa(s.cpml4));   /* PCID 0 */
        if (evmcs_assist_arm(&s) == 0) {
            r = evmcs_run_payload(&res, &s.env);
            evmcs_assist_disarm(&s);
        } else {
            r = -1;
            res.stage = 40;         /* VP assist arm failed */
            res.rc = s.assist_err;
        }
        plat_write_cr3(hs.cr3);
        restore_host_state(&hs);
        verify_ok = verify_host_state(&hs);
        lapic_eoi(&s, res.mbox[15]);
        local_irq_restore(flags);
        put_cpu();

        pr_info("tinycvirt-evmcs: session cpu=%d run=%d stage=%d rc=%d exits=%lu\n",
                cpu, r, res.stage, res.rc, res.exits);
        pr_info("tinycvirt-evmcs: mailbox %lu %lu %lu %lu %lu %lu %lu %lu\n",
                res.mbox[0], res.mbox[1], res.mbox[2], res.mbox[3],
                res.mbox[4], res.mbox[5], res.mbox[6], res.mbox[7]);
        pr_info("tinycvirt-evmcs: mailbox2 %lu %lu %lu %lu %lu %lu %lu %lu\n",
                res.mbox[8], res.mbox[9], res.mbox[10], res.mbox[11],
                res.mbox[12], res.mbox[13], res.mbox[14], res.mbox[15]);
        pr_info("tinycvirt-evmcs: test_word=0x%lx verify_restore=%d\n",
                res.test_word, verify_ok);
        pr_info("tinycvirt-evmcs: assist old_msr=0x%llx owned=%d force_own=%d vp_index=%u arm_err=%d\n",
                (unsigned long long)s.vpap_old_msr, s.vpap_owned,
                assist_own, s.vp_index, s.assist_err);
        pr_info("tinycvirt-evmcs: evmcs dump reason=0x%lx instr_err=%lu rip=0x%lx clean=0x%lx vp_id=%lu\n",
                res.dump_reason, res.dump_instr_err, res.dump_rip,
                res.dump_clean, res.dump_vp_id);
        if (!res.stage && verify_ok)
            pr_info("tinycvirt-evmcs: EVMCS-PASS exits=%lu\n", res.exits);
        else
            pr_info("tinycvirt-evmcs: EVMCS-FAIL stage=%d rc=%d verify=%d\n",
                    res.stage, res.rc, verify_ok);
        free_session(&s);
        return 0;
    }
#endif
}

static void __exit evmcs_exit(void)
{
    pr_info("tinycvirt-evmcs: exit clean\n");
}

module_init(evmcs_init);
module_exit(evmcs_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("eVMCS carrier: tinycvirt x86 layer over Hyper-V enlightened VMCS");
