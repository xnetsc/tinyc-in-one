/* tinycvirt-sev-x86_64.c - the AMD SEV-SNP face declared in
 * tinycvirt-sev.h.  See that header for where the control
 * plane lives and why.  The pure parts (capability decode,
 * NPT building, ASID bookkeeping, RMP composition, GHCB
 * validity, message composition, PSP command buffers) are
 * plain state manipulation; the parts that touch hardware
 * go through the instruction wrappers in
 * tinycvirt-sev-ops.s and the registered PSP transport. */
#include "tinycvirt-sev.h"

/* The deployment marker (see tinycvirt-svc.h): the service
 * client TU defines it strongly; this surface's core TU
 * carries a weak definition of the same marker, so a program
 * that references this surface forms the same deployment unit
 * (program plus service image).  A program that references
 * both surfaces still links - the strong definition stands -
 * and the compiler's placement keys on the marker either way. */
__attribute__((weak)) const int __tinycsvc_required = 1;


static void memzero(void *p, size_t n)
{
    uint8_t *b = (uint8_t *)p;
    size_t i;
    for (i = 0; i < n; i++)
        b[i] = 0;
}

static void page_copy(uint8_t *dst, const uint8_t *src)
{
    int i;
    for (i = 0; i < 4096; i++)
        dst[i] = src[i];
}

static void svm_cpuid(uint32_t leaf, uint32_t subleaf,
                      uint32_t *a, uint32_t *b, uint32_t *c,
                      uint32_t *d)
{
    __asm__ volatile("cpuid"
                     : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
                     : "a"(leaf), "c"(subleaf));
}

static uint64_t rdmsr64(uint32_t msr)
{
    uint32_t lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}

static void wrmsr64(uint32_t msr, uint64_t v)
{
    __asm__ volatile("wrmsr" ::"c"(msr),
                     "a"((uint32_t)v), "d"((uint32_t)(v >> 32)));
}

#define MSR_AMD_EFER       0xC0000080u
#define MSR_AMD_VM_CR      0xC0010114u
#define MSR_AMD_VM_HSAVE_PA 0xC0010117u
#define EFER_SVME          (1ull << 12)

/* ---------------------------------------------------------- */
/* Capability probe                                            */
/* ---------------------------------------------------------- */

void tinycvirt_amd_svm_caps_decode(uint32_t eax_a, uint32_t ebx,
                                   uint32_t edx,
                                   struct tinycvirt_amd_svm_caps *caps)
{
    caps->revision = eax_a & 0xff;
    caps->nr_asids = ebx;
    caps->features = edx;
}

int tinycvirt_amd_svm_probe(struct tinycvirt_amd_svm_caps *caps)
{
    struct tinycvirt_plat_info info;
    uint32_t a, b, c, d;

    tinycvirt_plat_query(&info);
    if (info.vendor != TINYCVIRT_VENDOR_AMD)
        return TINYCVIRT_E_VENDOR;
    if (!(info.caps & TINYCVIRT_CAP_SVM))
        return TINYCVIRT_E_NODEV;
    svm_cpuid(0x8000000A, 0, &a, &b, &c, &d);
    tinycvirt_amd_svm_caps_decode(a, b, d, caps);
    if (!caps->nr_asids)
        return TINYCVIRT_E_NODEV;
    return 0;
}

/* ---------------------------------------------------------- */
/* Nested page tables                                          */
/*                                                             */
/* Four levels over the caller's page pool, entries in the   */
/* architecture's format: present is implied by R/W/X (an    */
/* entry with no access bit is not present), the user bit    */
/* carries MEM_USER, NX is the complement of MEM_X at the    */
/* leaf, PS marks a 2 MiB leaf.  Intermediate entries are    */
/* always present+writable+user so the leaf decides.         */
/* ---------------------------------------------------------- */

#define NPT_P    (1ull << 0)
#define NPT_RW   (1ull << 1)
#define NPT_US   (1ull << 2)
#define NPT_PS   (1ull << 7)
#define NPT_NX   (1ull << 63)
#define NPT_ADDR_MASK 0x000FFFFFFFFFF000ull
#define NPT_LEAF2M_MASK 0x000FFFFFFFE00000ull

static uint64_t npt_leaf_bits(uint64_t flags)
{
    uint64_t bits = 0;
    if (flags & TINYCVIRT_AMD_MEM_W)
        bits |= NPT_RW;
    if (flags & TINYCVIRT_AMD_MEM_USER)
        bits |= NPT_US;
    if (!(flags & TINYCVIRT_AMD_MEM_X))
        bits |= NPT_NX;
    return bits;
}

int tinycvirt_amd_npt_init(struct tinycvirt_amd_npt *npt,
                           void *pool_mem, unsigned long pool_size)
{
    int i;
    if (!npt || !pool_mem)
        return TINYCVIRT_E_INVAL;
    tinycvirt_pool_init(&npt->pool, pool_mem, pool_size);
    npt->root = (uint64_t *)tinycvirt_pool_alloc(&npt->pool, 4096, 4096);
    if (!npt->root)
        return TINYCVIRT_E_NOMEM;
    for (i = 0; i < 512; i++)
        npt->root[i] = 0;
    return 0;
}

static int npt_walk(struct tinycvirt_amd_npt *npt, uint64_t gpa,
                    int create, uint64_t **leaf_out, int *is_large)
{
    static const int shift[3] = { 39, 30, 21 };
    uint64_t *table = npt->root;
    int level;

    *is_large = 0;
    for (level = 0; level < 3; level++) {
        unsigned idx = (unsigned)((gpa >> shift[level]) & 0x1FF);
        uint64_t e = table[idx];
        if (level == 2 && (e & NPT_PS)) {
            *leaf_out = &table[idx];
            *is_large = 1;
            return 0;
        }
        if (!(e & NPT_P)) {
            uint64_t *next;
            int i;
            if (!create)
                return TINYCVIRT_E_INVAL;
            next = (uint64_t *)tinycvirt_pool_alloc(&npt->pool,
                                                    4096, 4096);
            if (!next)
                return TINYCVIRT_E_NOMEM;
            for (i = 0; i < 512; i++)
                next[i] = 0;
            table[idx] = ((uint64_t)(unsigned long)next &
                          NPT_ADDR_MASK) | NPT_P | NPT_RW | NPT_US;
            e = table[idx];
        }
        table = (uint64_t *)(unsigned long)(e & NPT_ADDR_MASK);
    }
    *leaf_out = &table[(gpa >> 12) & 0x1FF];
    return 0;
}

int tinycvirt_amd_npt_map(struct tinycvirt_amd_npt *npt, uint64_t gpa,
                          uint64_t hpa, uint64_t flags)
{
    uint64_t *leaf;
    int large, rc;

    if (!(flags & (TINYCVIRT_AMD_MEM_R | TINYCVIRT_AMD_MEM_W |
                   TINYCVIRT_AMD_MEM_X)))
        return TINYCVIRT_E_INVAL;
    if (flags & TINYCVIRT_AMD_MEM_LARGE) {
        /* Build the path to the PD level and write a 2 MiB
         * leaf there. */
        static const int shift[2] = { 39, 30 };
        uint64_t *table = npt->root;
        int level;
        if ((gpa & 0x1FFFFF) || (hpa & 0x1FFFFF))
            return TINYCVIRT_E_INVAL;
        for (level = 0; level < 2; level++) {
            unsigned idx = (unsigned)((gpa >> shift[level]) & 0x1FF);
            uint64_t e = table[idx];
            if (!(e & NPT_P)) {
                uint64_t *next;
                int i;
                next = (uint64_t *)tinycvirt_pool_alloc(&npt->pool,
                                                        4096, 4096);
                if (!next)
                    return TINYCVIRT_E_NOMEM;
                for (i = 0; i < 512; i++)
                    next[i] = 0;
                table[idx] = ((uint64_t)(unsigned long)next &
                              NPT_ADDR_MASK) | NPT_P | NPT_RW | NPT_US;
                e = table[idx];
            }
            table = (uint64_t *)(unsigned long)(e & NPT_ADDR_MASK);
        }
        table[(gpa >> 21) & 0x1FF] =
            (hpa & NPT_LEAF2M_MASK) | NPT_P | NPT_PS | npt_leaf_bits(flags);
        return 0;
    }
    rc = npt_walk(npt, gpa, 1, &leaf, &large);
    if (rc)
        return rc;
    if (large)
        return TINYCVIRT_E_INVAL; /* a 2 MiB leaf covers this GPA */
    *leaf = (hpa & NPT_ADDR_MASK) | NPT_P | npt_leaf_bits(flags);
    return 0;
}

int tinycvirt_amd_npt_unmap(struct tinycvirt_amd_npt *npt, uint64_t gpa)
{
    uint64_t *leaf;
    int large, rc = npt_walk(npt, gpa, 0, &leaf, &large);
    if (rc)
        return rc;
    *leaf = 0;
    return 0;
}

int tinycvirt_amd_npt_lookup(struct tinycvirt_amd_npt *npt, uint64_t gpa,
                             uint64_t *hpa, uint64_t *flags)
{
    uint64_t *leaf;
    uint64_t e, f = 0;
    int large, rc = npt_walk(npt, gpa, 0, &leaf, &large);
    if (rc)
        return rc;
    e = *leaf;
    if (!(e & NPT_P))
        return TINYCVIRT_E_INVAL;
    if (e & NPT_RW)
        f |= TINYCVIRT_AMD_MEM_W;
    else
        f |= TINYCVIRT_AMD_MEM_R;
    if (e & NPT_US)
        f |= TINYCVIRT_AMD_MEM_USER;
    if (!(e & NPT_NX))
        f |= TINYCVIRT_AMD_MEM_X;
    if (large) {
        f |= TINYCVIRT_AMD_MEM_LARGE;
        *hpa = (e & NPT_LEAF2M_MASK) | (gpa & 0x1FFFFF);
    } else {
        *hpa = (e & NPT_ADDR_MASK) | (gpa & 0xFFF);
    }
    if (flags)
        *flags = f;
    return 0;
}

/* ---------------------------------------------------------- */
/* ASID bookkeeping                                            */
/* ---------------------------------------------------------- */

void tinycvirt_amd_asids_init(struct tinycvirt_amd_asids *a,
                              uint64_t *storage, uint32_t nr_asids)
{
    uint32_t words = (nr_asids + 63) / 64, i;
    a->bits = storage;
    a->nr = nr_asids;
    for (i = 0; i < words; i++)
        storage[i] = 0;
    storage[0] |= 1ull; /* ASID 0 is the host's */
}

int tinycvirt_amd_asid_alloc(struct tinycvirt_amd_asids *a)
{
    uint32_t id;
    for (id = 1; id < a->nr; id++) {
        uint64_t *w = &a->bits[id / 64];
        uint64_t bit = 1ull << (id % 64);
        if (!(*w & bit)) {
            *w |= bit;
            return (int)id;
        }
    }
    return TINYCVIRT_E_NODEV;
}

int tinycvirt_amd_asid_free(struct tinycvirt_amd_asids *a, uint32_t asid)
{
    if (!asid || asid >= a->nr)
        return TINYCVIRT_E_INVAL;
    a->bits[asid / 64] &= ~(1ull << (asid % 64));
    return 0;
}

/* ---------------------------------------------------------- */
/* RMP                                                         */
/* ---------------------------------------------------------- */

uint64_t tinycvirt_amd_rmp_size(uint64_t covered_bytes)
{
    uint64_t pages = covered_bytes / 4096;
    return pages * 16 + 16 * 1024;
}

void tinycvirt_amd_rmp_desc_build(struct tinycvirt_amd_rmpupdate_desc *d,
                                  uint64_t spa, uint64_t gpa,
                                  uint32_t asid, int assigned,
                                  int validated, int is_vmsa,
                                  int immutable, int page_size_2m)
{
    uint64_t lo = 0;
    if (assigned)
        lo |= TINYCVIRT_AMD_RMP_ASSIGNED;
    if (page_size_2m)
        lo |= TINYCVIRT_AMD_RMP_PSIZE_2M;
    if (immutable)
        lo |= TINYCVIRT_AMD_RMP_IMMUTABLE;
    lo |= gpa & 0x000FFFFFFFFFF000ull;
    lo |= ((uint64_t)(asid & 0x3FF)) << 52;
    if (is_vmsa)
        lo |= TINYCVIRT_AMD_RMP_VMSA;
    if (validated)
        lo |= TINYCVIRT_AMD_RMP_VALIDATED;
    d->spa = spa;
    d->entry_lo = lo;
    d->entry_hi = 0;
    d->reserved = 0;
}

/* ---------------------------------------------------------- */
/* GHCB validity                                               */
/* ---------------------------------------------------------- */

void tinycvirt_amd_ghcb_set_valid(struct tinycvirt_amd_ghcb *g,
                                  unsigned byte_off)
{
    unsigned bit = byte_off / 8;
    g->save.valid_bitmap[bit / 8] |= (uint8_t)(1u << (bit % 8));
}

int tinycvirt_amd_ghcb_is_valid(const struct tinycvirt_amd_ghcb *g,
                                unsigned byte_off)
{
    unsigned bit = byte_off / 8;
    return (g->save.valid_bitmap[bit / 8] >> (bit % 8)) & 1;
}

/* ---------------------------------------------------------- */
/* PSP transport                                               */
/* ---------------------------------------------------------- */

static tinycvirt_amd_psp_fn psp_transport;
static void *psp_transport_ctx;

void tinycvirt_amd_psp_register(tinycvirt_amd_psp_fn fn, void *ctx)
{
    psp_transport = fn;
    psp_transport_ctx = ctx;
}

int tinycvirt_amd_psp_issue(uint32_t cmd, uint64_t buf_pa,
                            uint32_t *fw_error)
{
    uint32_t fw = 0;
    int rc;
    if (!psp_transport)
        return TINYCVIRT_E_NODEV;
    rc = psp_transport(psp_transport_ctx, cmd, buf_pa, &fw);
    if (fw_error)
        *fw_error = fw;
    if (rc)
        return rc;
    return fw ? TINYCVIRT_E_IO : 0;
}

/* ---------------------------------------------------------- */
/* Guest message composition                                   */
/* ---------------------------------------------------------- */

int tinycvirt_snp_msg_build(uint8_t *page, uint8_t msg_type,
                            const void *payload, uint16_t payload_len)
{
    struct tinycvirt_snp_msg_hdr *hdr =
        (struct tinycvirt_snp_msg_hdr *)page;
    const uint8_t *p = (const uint8_t *)payload;
    uint16_t i;

    if (payload_len > 4096 - sizeof(*hdr))
        return TINYCVIRT_E_INVAL;
    memzero(page, 4096);
    hdr->msg_sz = payload_len;
    hdr->hdr_version = 1;
    hdr->hdr_type = 0;
    hdr->msg_version = 1;
    hdr->msg_type = msg_type;
    for (i = 0; i < payload_len; i++)
        page[sizeof(*hdr) + i] = p[i];
    return 0;
}

/* ---------------------------------------------------------- */
/* Guests: lifecycle                                           */
/* ---------------------------------------------------------- */

static int amd_svm_enable(struct tinycvirt_amd_vm *vm)
{
    /* SVM enable is per-CPU and global in effect: EFER.SVME
     * plus the host save area the CPU parks host state in
     * across VMRUN.  Idempotent; the save area is the VM's
     * because this library runs one VMM per CPU context. */
    uint64_t efer = rdmsr64(MSR_AMD_EFER);
    if (!(efer & EFER_SVME))
        wrmsr64(MSR_AMD_EFER, efer | EFER_SVME);
    wrmsr64(MSR_AMD_VM_HSAVE_PA, vm->host_save_pa);
    return 0;
}

int tinycvirt_amd_vm_create(struct tinycvirt_amd_vm *vm,
                            void *host_save_page,
                            void *npt_pool_mem,
                            unsigned long npt_pool_size,
                            struct tinycvirt_amd_asids *asids,
                            uint64_t policy)
{
    int rc, asid;

    memzero(vm, sizeof *vm);
    rc = tinycvirt_amd_svm_probe(&vm->caps);
    if (rc)
        return rc;
    asid = tinycvirt_amd_asid_alloc(asids);
    if (asid < 0)
        return asid;
    vm->asid = (uint32_t)asid;
    vm->policy = policy;
    rc = tinycvirt_amd_npt_init(&vm->npt, npt_pool_mem, npt_pool_size);
    if (rc) {
        tinycvirt_amd_asid_free(asids, vm->asid);
        return rc;
    }
    vm->launch_scratch =
        tinycvirt_pool_alloc(&vm->npt.pool, 4096, 4096);
    if (!vm->launch_scratch) {
        tinycvirt_amd_asid_free(asids, vm->asid);
        return TINYCVIRT_E_NOMEM;
    }
    vm->launch_scratch_pa =
        (uint64_t)(unsigned long)vm->launch_scratch;
    vm->host_save = host_save_page;
    vm->host_save_pa = (uint64_t)(unsigned long)host_save_page;
    memzero(vm->launch_scratch, 4096);
    memzero(vm->host_save, 4096);
    amd_svm_enable(vm);
    vm->state = TINYCVIRT_AMD_VM_CREATED;
    return 0;
}

static int amd_decommission(struct tinycvirt_amd_vm *vm)
{
    struct tinycvirt_psp_snp_decommission *buf =
        (struct tinycvirt_psp_snp_decommission *)vm->launch_scratch;
    uint32_t fw = 0;
    int rc;
    memzero(buf, sizeof *buf);
    buf->gctx_paddr = vm->gctx_pa;
    rc = tinycvirt_amd_psp_issue(TINYCVIRT_PSP_CMD_SNP_DECOMMISSION,
                                 vm->launch_scratch_pa, &fw);
    vm->last_fw_error = fw;
    return rc;
}

int tinycvirt_amd_vm_terminate(struct tinycvirt_amd_vm *vm)
{
    int rc = 0;
    if (vm->state == TINYCVIRT_AMD_VM_LAUNCHED ||
        vm->state == TINYCVIRT_AMD_VM_RUNNING)
        rc = amd_decommission(vm);
    vm->gctx_pa = 0;
    vm->state = TINYCVIRT_AMD_VM_TERMINATED;
    return rc;
}

void tinycvirt_amd_vm_destroy(struct tinycvirt_amd_vm *vm,
                              struct tinycvirt_amd_asids *asids)
{
    if (vm->state == TINYCVIRT_AMD_VM_LAUNCHED ||
        vm->state == TINYCVIRT_AMD_VM_RUNNING)
        tinycvirt_amd_vm_terminate(vm);
    if (vm->asid)
        tinycvirt_amd_asid_free(asids, vm->asid);
    vm->asid = 0;
}

int tinycvirt_amd_vm_map(struct tinycvirt_amd_vm *vm, uint64_t gpa,
                         uint64_t hpa, uint64_t flags)
{
    return tinycvirt_amd_npt_map(&vm->npt, gpa, hpa, flags);
}

int tinycvirt_amd_vm_unmap(struct tinycvirt_amd_vm *vm, uint64_t gpa)
{
    return tinycvirt_amd_npt_unmap(&vm->npt, gpa);
}

int tinycvirt_amd_vcpu_create(struct tinycvirt_amd_vm *vm,
                              struct tinycvirt_amd_vcpu *vcpu,
                              void *vmcb_page, uint64_t vmcb_pa,
                              void *vmsa_page, uint64_t vmsa_pa,
                              void *ghcb_page, uint64_t ghcb_pa)
{
    struct tinycvirt_amd_vmcb_control *ctl;

    if (vm->nvcpus >= TINYCVIRT_AMD_MAX_VCPUS)
        return TINYCVIRT_E_NOMEM;
    memzero(vcpu, sizeof *vcpu);
    memzero(vmcb_page, 4096);
    vcpu->vm = vm;
    vcpu->vmcb = (struct tinycvirt_amd_vmcb *)vmcb_page;
    vcpu->vmcb_pa = vmcb_pa;
    vcpu->vmsa = (uint8_t *)vmsa_page;
    vcpu->vmsa_pa = vmsa_pa;
    vcpu->ghcb = (struct tinycvirt_amd_ghcb *)ghcb_page;
    vcpu->ghcb_pa = ghcb_pa;
    vcpu->id = (int)vm->nvcpus;

    ctl = &vcpu->vmcb->control;
    ctl->guest_asid = vm->asid;
    ctl->nested_ctl = TINYCVIRT_AMD_NESTED_NP |
                      TINYCVIRT_AMD_NESTED_SEV |
                      TINYCVIRT_AMD_NESTED_SEV_ES |
                      TINYCVIRT_AMD_NESTED_SNP;
    ctl->nested_cr3 = (uint64_t)(unsigned long)vm->npt.root;
    ctl->ghcb_gpa = ghcb_pa;
    ctl->vmsa_pa = vmsa_pa;
    /* Intercept what an SNP guest must not do unobserved:
     * CPUID (answered through the GHCB path) and the SVM
     * instructions themselves. */
    ctl->intercept = (1ull << TINYCVIRT_AMD_ICPT_CPUID) |
                     (1ull << TINYCVIRT_AMD_ICPT_VMLOAD) |
                     (1ull << TINYCVIRT_AMD_ICPT_VMSAVE) |
                     (1ull << TINYCVIRT_AMD_ICPT_STGI) |
                     (1ull << TINYCVIRT_AMD_ICPT_CLGI);
    ctl->int_ctl = TINYCVIRT_AMD_V_GIF;
    ctl->tlb_control = 1; /* flush this ASID on first entry */

    vm->vcpus[vm->nvcpus++] = vcpu;
    vcpu->created = 1;
    return 0;
}

void tinycvirt_amd_vcpu_destroy(struct tinycvirt_amd_vcpu *vcpu)
{
    struct tinycvirt_amd_vm *vm = vcpu->vm;
    unsigned i;
    for (i = 0; i < vm->nvcpus; i++) {
        if (vm->vcpus[i] == vcpu) {
            vm->vcpus[i] = vm->vcpus[--vm->nvcpus];
            break;
        }
    }
    vcpu->created = 0;
}

void tinycvirt_amd_set_handler(struct tinycvirt_amd_vm *vm,
                               tinycvirt_amd_exit_fn cb, void *ctx)
{
    vm->handler.cb = cb;
    vm->handler.ctx = ctx;
}

void tinycvirt_amd_backend_register(struct tinycvirt_amd_vm *vm,
                                    tinycvirt_amd_exit_fn cb, void *ctx)
{
    vm->backend.cb = cb;
    vm->backend.ctx = ctx;
}

/* ---------------------------------------------------------- */
/* Injection                                                   */
/* ---------------------------------------------------------- */

int tinycvirt_amd_inject_irq(struct tinycvirt_amd_vcpu *vcpu,
                             unsigned vector)
{
    struct tinycvirt_amd_vmcb_control *ctl = &vcpu->vmcb->control;
    if (ctl->event_inj & (1u << 31))
        return TINYCVIRT_E_STATE;
    ctl->event_inj = (vector & 0xff) |
                     (TINYCVIRT_AMD_EVTTYPE_INTR << 8) | (1u << 31);
    ctl->event_inj_err = 0;
    return 0;
}

int tinycvirt_amd_inject_exception(struct tinycvirt_amd_vcpu *vcpu,
                                   unsigned vector, int has_error,
                                   uint32_t error_code)
{
    struct tinycvirt_amd_vmcb_control *ctl = &vcpu->vmcb->control;
    if (ctl->event_inj & (1u << 31))
        return TINYCVIRT_E_STATE;
    ctl->event_inj = (vector & 0xff) |
                     (TINYCVIRT_AMD_EVTTYPE_EXCP << 8) |
                     (has_error ? (1u << 11) : 0) | (1u << 31);
    ctl->event_inj_err = error_code;
    return 0;
}

/* ---------------------------------------------------------- */
/* Exits: decode, default backend, the chain                   */
/* ---------------------------------------------------------- */

static void amd_decode_exit(struct tinycvirt_amd_vcpu *vcpu,
                            struct tinycvirt_amd_exit *e)
{
    struct tinycvirt_amd_vmcb_control *ctl = &vcpu->vmcb->control;
    memzero(e, sizeof *e);
    e->code = ctl->exit_code | ((uint64_t)ctl->exit_code_hi << 32);
    e->info1 = ctl->exit_info_1;
    e->info2 = ctl->exit_info_2;
    e->int_info = ctl->exit_int_info;
    if (e->code >= 0x40 && e->code < 0x60) {
        e->reason = TINYCVIRT_AMD_EXIT_EXCEPTION;
        e->vector = (uint32_t)(e->code - 0x40);
    } else if (e->code == TINYCVIRT_SVM_EXIT_INTR) {
        e->reason = TINYCVIRT_AMD_EXIT_INTERRUPT;
    } else if (e->code == TINYCVIRT_SVM_EXIT_NMI) {
        e->reason = TINYCVIRT_AMD_EXIT_NMI;
    } else if (e->code == TINYCVIRT_SVM_EXIT_CPUID) {
        e->reason = TINYCVIRT_AMD_EXIT_CPUID;
    } else if (e->code == TINYCVIRT_SVM_EXIT_HLT) {
        e->reason = TINYCVIRT_AMD_EXIT_HLT;
    } else if (e->code == TINYCVIRT_SVM_EXIT_IOIO) {
        e->reason = TINYCVIRT_AMD_EXIT_IO;
    } else if (e->code == TINYCVIRT_SVM_EXIT_MSR) {
        e->reason = TINYCVIRT_AMD_EXIT_MSR;
    } else if (e->code == TINYCVIRT_SVM_EXIT_VMMCALL) {
        e->reason = TINYCVIRT_AMD_EXIT_VMMCALL;
    } else if (e->code == TINYCVIRT_SVM_EXIT_NPF) {
        e->reason = TINYCVIRT_AMD_EXIT_NPF;
        e->fault_gpa = e->info2;
    } else if (e->code == TINYCVIRT_SVM_EXIT_VMGEXIT) {
        e->reason = TINYCVIRT_AMD_EXIT_VMGEXIT;
        e->vmgexit_code = vcpu->ghcb->save.sw_exitcode;
    } else {
        e->reason = TINYCVIRT_AMD_EXIT_UNKNOWN;
    }
}

/* Page state change, served from the GHCB shared buffer:
 * the guest names pages to make private (assign to itself)
 * or shared (assign back to the host).  Private transitions
 * are RMPUPDATEs in this guest's name; the guest validates
 * the pages itself afterwards with PVALIDATE. */
struct psc_hdr {
    uint16_t cur_entry;
    uint16_t end_entry;
    uint32_t reserved;
};
struct psc_entry {
    uint64_t raw; /* [51:12] GPA, [1:0] op: 1 private, 2 shared */
};

static int amd_serve_psc(struct tinycvirt_amd_vcpu *vcpu)
{
    struct tinycvirt_amd_ghcb *g = vcpu->ghcb;
    struct psc_hdr *hdr = (struct psc_hdr *)g->shared_buffer;
    struct psc_entry *entries =
        (struct psc_entry *)(g->shared_buffer + sizeof(*hdr));
    struct tinycvirt_amd_rmpupdate_desc desc;
    uint16_t i;

    if (hdr->end_entry > 64)
        return TINYCVIRT_E_INVAL;
    for (i = hdr->cur_entry; i < hdr->end_entry; i++) {
        uint64_t gpa = entries[i].raw & 0x000FFFFFFFFFF000ull;
        uint64_t op = entries[i].raw & 0x3;
        uint64_t hpa;
        int rc = tinycvirt_amd_npt_lookup(&vcpu->vm->npt, gpa,
                                          &hpa, NULL);
        if (rc)
            return rc;
        if (op == 1) {
            tinycvirt_amd_rmp_desc_build(&desc, hpa, gpa,
                                         vcpu->vm->asid, 1, 0, 0,
                                         0, 0);
        } else if (op == 2) {
            tinycvirt_amd_rmp_desc_build(&desc, hpa, gpa, 0, 1, 0,
                                         0, 0, 0);
        } else {
            return TINYCVIRT_E_INVAL;
        }
        /* RMPUPDATE addresses its descriptor by system
         * physical address; stage it in the VM's scratch
         * page, whose address the VM owns. */
        {
            struct tinycvirt_amd_rmpupdate_desc *staged =
                (struct tinycvirt_amd_rmpupdate_desc *)
                    vcpu->vm->launch_scratch;
            *staged = desc;
            rc = tinycvirt_amd_rmpupdate(vcpu->vm->launch_scratch_pa);
            if (rc)
                return rc;
        }
    }
    hdr->cur_entry = hdr->end_entry;
    g->save.sw_exitinfo2 = 0;
    tinycvirt_amd_ghcb_set_valid(g, TINYCVIRT_GHCB_VALID_SW_EXITINFO2);
    return 0;
}

/* The default backend: answers what has a defined answer
 * with no device behind it, forwards guest requests, serves
 * page state changes, and refuses the rest by name. */
static int amd_default_backend(void *ctx, struct tinycvirt_amd_vcpu *vcpu,
                               struct tinycvirt_amd_exit *e)
{
    struct tinycvirt_amd_ghcb *g = vcpu->ghcb;
    (void)ctx;

    if (e->reason == TINYCVIRT_AMD_EXIT_CPUID) {
        /* CPUID under SNP is answered through the GHCB: the
         * guest placed the leaf in RAX of the GHCB save area.
         * The default answer is the host's own leaf values;
         * a deployment that must hide or fabricate leaves
         * registers a backend or a handler instead. */
        uint32_t a, b, c, d;
        uint32_t leaf = (uint32_t)g->save.rax;
        uint32_t subleaf = (uint32_t)g->save.rcx;
        svm_cpuid(leaf, subleaf, &a, &b, &c, &d);
        g->save.rax = a;
        g->save.rbx = b;
        g->save.rcx = c;
        g->save.rdx = d;
        tinycvirt_amd_ghcb_set_valid(g, TINYCVIRT_GHCB_VALID_RAX);
        tinycvirt_amd_ghcb_set_valid(g, TINYCVIRT_GHCB_VALID_RBX);
        tinycvirt_amd_ghcb_set_valid(g, TINYCVIRT_GHCB_VALID_RCX);
        tinycvirt_amd_ghcb_set_valid(g, TINYCVIRT_GHCB_VALID_RDX);
        return TINYCVIRT_AMD_RESUME;
    }
    if (e->reason == TINYCVIRT_AMD_EXIT_VMGEXIT) {
        uint32_t fw = 0;
        int rc;
        switch (e->vmgexit_code) {
        case TINYCVIRT_VMGEXIT_GUEST_REQUEST:
        case TINYCVIRT_VMGEXIT_EXT_GUEST_REQUEST:
            /* The guest names the request page in
             * SW_EXITINFO1 and the response page in
             * SW_EXITINFO2; the extended form additionally
             * names the certificate page in RAX.  The result
             * word the guest reads back is SW_EXITINFO2:
             * firmware status in the low word, a VMM error
             * (2 = busy) in the high word when the request
             * never reached the firmware. */
            if (e->vmgexit_code == TINYCVIRT_VMGEXIT_GUEST_REQUEST)
                rc = tinycvirt_amd_snp_guest_request(
                    vcpu->vm, g->save.sw_exitinfo1,
                    g->save.sw_exitinfo2, &fw);
            else
                rc = tinycvirt_amd_snp_ext_guest_request(
                    vcpu->vm, g->save.sw_exitinfo1,
                    g->save.sw_exitinfo2, g->save.rax, &fw);
            if (rc == TINYCVIRT_E_IO)
                g->save.sw_exitinfo2 = fw;
            else if (rc)
                g->save.sw_exitinfo2 = (2ull << 32);
            else
                g->save.sw_exitinfo2 = 0;
            tinycvirt_amd_ghcb_set_valid(
                g, TINYCVIRT_GHCB_VALID_SW_EXITINFO2);
            /* The guest-request protocol reports every
             * outcome in the result word and carries on;
             * there is no run-level failure here. */
            return TINYCVIRT_AMD_RESUME;
        case TINYCVIRT_VMGEXIT_PSC:
            rc = amd_serve_psc(vcpu);
            return rc ? rc : TINYCVIRT_AMD_RESUME;
        case TINYCVIRT_VMGEXIT_HV_FEATURES:
            /* SNP present; AP creation is not offered by the
             * default backend. */
            g->save.sw_exitinfo1 = 1;
            tinycvirt_amd_ghcb_set_valid(
                g, TINYCVIRT_GHCB_VALID_SW_EXITINFO1);
            return TINYCVIRT_AMD_RESUME;
        case TINYCVIRT_VMGEXIT_NMI_COMPLETE:
            return TINYCVIRT_AMD_RESUME;
        default:
            return TINYCVIRT_E_INVAL;
        }
    }
    return TINYCVIRT_E_INVAL;
}

int tinycvirt_amd_exit_forward(struct tinycvirt_amd_vcpu *vcpu,
                               struct tinycvirt_amd_exit *exit)
{
    struct tinycvirt_amd_vm *vm = vcpu->vm;
    if (vm->backend.cb)
        return vm->backend.cb(vm->backend.ctx, vcpu, exit);
    return amd_default_backend(NULL, vcpu, exit);
}

/* Sync the glue-visible GPR view from the GHCB after an
 * exit: the fields the GHCB marks valid are the guest's.
 * (RIP and RSP are not part of the GPR view; a handler reads
 * them from the GHCB directly, where the guest put them.) */
static void amd_sync_regs(struct tinycvirt_amd_vcpu *vcpu)
{
    struct tinycvirt_amd_ghcb *g = vcpu->ghcb;
    struct tinycvirt_regs *r = &vcpu->regs;
    if (tinycvirt_amd_ghcb_is_valid(g, TINYCVIRT_GHCB_VALID_RAX))
        r->rax = g->save.rax;
    if (tinycvirt_amd_ghcb_is_valid(g, TINYCVIRT_GHCB_VALID_RCX))
        r->rcx = g->save.rcx;
    if (tinycvirt_amd_ghcb_is_valid(g, TINYCVIRT_GHCB_VALID_RDX))
        r->rdx = g->save.rdx;
    if (tinycvirt_amd_ghcb_is_valid(g, TINYCVIRT_GHCB_VALID_RBX))
        r->rbx = g->save.rbx;
}

int tinycvirt_amd_vcpu_run(struct tinycvirt_amd_vcpu *vcpu)
{
    struct tinycvirt_amd_vm *vm = vcpu->vm;

    if (!vcpu->created)
        return TINYCVIRT_E_STATE;
    if (vm->state != TINYCVIRT_AMD_VM_LAUNCHED &&
        vm->state != TINYCVIRT_AMD_VM_RUNNING)
        return TINYCVIRT_E_STATE;
    vm->state = TINYCVIRT_AMD_VM_RUNNING;

    for (;;) {
        struct tinycvirt_amd_exit e;
        int decision;

        tinycvirt_amd_vmrun(vcpu->vmcb_pa);
        amd_decode_exit(vcpu, &e);
        amd_sync_regs(vcpu);

        if (e.reason == TINYCVIRT_AMD_EXIT_INTERRUPT ||
            e.reason == TINYCVIRT_AMD_EXIT_NMI)
            continue; /* window only: re-enter */
        if (e.reason == TINYCVIRT_AMD_EXIT_VMGEXIT &&
            e.vmgexit_code == TINYCVIRT_VMGEXIT_TERM_REQUEST) {
            tinycvirt_amd_vm_terminate(vm);
            return 0;
        }

        if (vm->handler.cb) {
            decision = vm->handler.cb(vm->handler.ctx, vcpu, &e);
        } else {
            decision = TINYCVIRT_AMD_FORWARD;
        }
        /* The chain: FORWARD runs the backend; a backend (or
         * the default) may yield with TINYCVIRT_AMD_YIELD,
         * which re-enters the handler with the same exit -
         * or, with no handler registered, simply re-enters
         * the guest - per the interception discipline. */
        while (decision == TINYCVIRT_AMD_FORWARD) {
            int rc = tinycvirt_amd_exit_forward(vcpu, &e);
            if (rc == TINYCVIRT_AMD_YIELD) {
                decision = vm->handler.cb
                    ? vm->handler.cb(vm->handler.ctx, vcpu, &e)
                    : TINYCVIRT_AMD_RESUME;
                continue;
            }
            if (rc < 0)
                return rc;
            decision = rc; /* RESUME or TERMINATE from backend */
        }
        if (decision == TINYCVIRT_AMD_TERMINATE) {
            tinycvirt_amd_vm_terminate(vm);
            return 0;
        }
        if (decision != TINYCVIRT_AMD_RESUME)
            return TINYCVIRT_E_INVAL;
    }
}

/* ---------------------------------------------------------- */
/* Layer 2: measured launch                                    */
/* ---------------------------------------------------------- */

struct launch_ctx {
    struct tinycvirt_amd_vm *vm;
    struct tinycsnp_ld ld;
    uint8_t *staging;
    uint64_t staging_pa;
    int rc;
};

static unsigned upd_type_of(unsigned ld_type)
{
    switch (ld_type) {
    case TINYCSNP_LD_PAGE_NORMAL:  return TINYCVIRT_SNP_UPD_PAGE_NORMAL;
    case TINYCSNP_LD_PAGE_VMSA:    return TINYCVIRT_SNP_UPD_PAGE_VMSA;
    case TINYCSNP_LD_PAGE_ZERO:    return TINYCVIRT_SNP_UPD_PAGE_ZERO;
    case TINYCSNP_LD_PAGE_SECRETS: return TINYCVIRT_SNP_UPD_PAGE_SECRETS;
    case TINYCSNP_LD_PAGE_CPUID:   return TINYCVIRT_SNP_UPD_PAGE_CPUID;
    default:                       return 0xFF;
    }
}

static int launch_page_cb(void *vctx, unsigned page_type, uint64_t gpa,
                          const uint8_t page[TINYCSNP_PAGE_SIZE])
{
    struct launch_ctx *c = (struct launch_ctx *)vctx;
    struct tinycvirt_psp_snp_launch_update *upd =
        (struct tinycvirt_psp_snp_launch_update *)c->vm->launch_scratch;
    uint32_t fw = 0;
    int rc;

    tinycsnp_ld_add(&c->ld, page_type, gpa, page);
    page_copy(c->staging, page);
    memzero(upd, sizeof *upd);
    upd->gctx_paddr = c->vm->gctx_pa;
    upd->gpa = gpa;
    upd->imi_page = 0;
    upd->page_type = (uint8_t)upd_type_of(page_type);
    upd->page_size = 0;
    upd->contents_pa = c->staging_pa;
    rc = tinycvirt_amd_psp_issue(TINYCVIRT_PSP_CMD_SNP_LAUNCH_UPDATE,
                                 c->vm->launch_scratch_pa, &fw);
    c->vm->last_fw_error = fw;
    if (rc)
        c->rc = rc;
    return rc;
}

int tinycvirt_amd_snp_launch_measured(
    struct tinycvirt_amd_vm *vm,
    const struct tinycvirt_amd_snp_image *img,
    uint8_t *staging_page, uint64_t staging_pa,
    uint8_t measurement[TINYCSHA384_DIGEST_SIZE])
{
    struct tinycvirt_plat_info info;
    struct launch_ctx c;
    uint32_t fw = 0;
    int rc;

    if (vm->state != TINYCVIRT_AMD_VM_CREATED)
        return TINYCVIRT_E_STATE;
    tinycvirt_plat_query(&info);
    if (info.vendor != TINYCVIRT_VENDOR_AMD)
        return TINYCVIRT_E_VENDOR;
    if (!(info.caps & TINYCVIRT_CAP_SEV_SNP))
        return TINYCVIRT_E_NODEV;

    /* The guest context page is allocated from the same pool
     * the VM was created with. */
    {
        void *gctx = tinycvirt_pool_alloc(&vm->npt.pool, 4096, 4096);
        if (!gctx)
            return TINYCVIRT_E_NOMEM;
        memzero(gctx, 4096);
        vm->gctx_pa = (uint64_t)(unsigned long)gctx;
    }

    {
        struct tinycvirt_psp_snp_gctx_create *buf =
            (struct tinycvirt_psp_snp_gctx_create *)vm->launch_scratch;
        memzero(buf, sizeof *buf);
        buf->gctx_paddr = vm->gctx_pa;
        rc = tinycvirt_amd_psp_issue(TINYCVIRT_PSP_CMD_SNP_GCTX_CREATE,
                                     vm->launch_scratch_pa, &fw);
        vm->last_fw_error = fw;
        if (rc)
            goto fail;
    }
    {
        struct tinycvirt_psp_snp_launch_start *buf =
            (struct tinycvirt_psp_snp_launch_start *)vm->launch_scratch;
        memzero(buf, sizeof *buf);
        buf->gctx_paddr = vm->gctx_pa;
        buf->ma_gctx_paddr = 0;
        buf->policy = vm->policy;
        rc = tinycvirt_amd_psp_issue(TINYCVIRT_PSP_CMD_SNP_LAUNCH_START,
                                     vm->launch_scratch_pa, &fw);
        vm->last_fw_error = fw;
        if (rc)
            goto fail;
    }

    c.vm = vm;
    c.staging = staging_page;
    c.staging_pa = staging_pa;
    c.rc = 0;
    tinycsnp_ld_init(&c.ld);
    rc = tinycsnp_layout_emit(img->kernel, img->kernel_len,
                              img->ramfs, img->ramfs_len, &img->cfg,
                              launch_page_cb, &c);
    if (rc)
        goto fail;

    {
        struct tinycvirt_psp_snp_launch_finish *buf =
            (struct tinycvirt_psp_snp_launch_finish *)vm->launch_scratch;
        memzero(buf, sizeof *buf);
        buf->gctx_paddr = vm->gctx_pa;
        rc = tinycvirt_amd_psp_issue(TINYCVIRT_PSP_CMD_SNP_LAUNCH_FINISH,
                                     vm->launch_scratch_pa, &fw);
        vm->last_fw_error = fw;
        if (rc)
            goto fail;
    }
    {
        struct tinycvirt_psp_snp_activate *buf =
            (struct tinycvirt_psp_snp_activate *)vm->launch_scratch;
        memzero(buf, sizeof *buf);
        buf->gctx_paddr = vm->gctx_pa;
        buf->asid = vm->asid;
        rc = tinycvirt_amd_psp_issue(TINYCVIRT_PSP_CMD_SNP_ACTIVATE,
                                     vm->launch_scratch_pa, &fw);
        vm->last_fw_error = fw;
        if (rc)
            goto fail;
    }

    tinycsnp_ld_final(&c.ld, measurement);
    vm->state = TINYCVIRT_AMD_VM_LAUNCHED;
    return 0;

fail:
    amd_decommission(vm);
    vm->gctx_pa = 0;
    return rc;
}

/* ---------------------------------------------------------- */
/* Layer 2: guest-message forwarding                           */
/* ---------------------------------------------------------- */

int tinycvirt_amd_snp_guest_request(struct tinycvirt_amd_vm *vm,
                                    uint64_t req_pa, uint64_t res_pa,
                                    uint32_t *fw_error)
{
    struct tinycvirt_psp_snp_guest_request *buf =
        (struct tinycvirt_psp_snp_guest_request *)vm->launch_scratch;
    uint32_t fw = 0;
    int rc;
    if (vm->state != TINYCVIRT_AMD_VM_LAUNCHED &&
        vm->state != TINYCVIRT_AMD_VM_RUNNING)
        return TINYCVIRT_E_STATE;
    memzero(buf, sizeof *buf);
    buf->gctx_paddr = vm->gctx_pa;
    buf->req_paddr = req_pa;
    buf->res_paddr = res_pa;
    rc = tinycvirt_amd_psp_issue(TINYCVIRT_PSP_CMD_SNP_GUEST_REQUEST,
                                 vm->launch_scratch_pa, &fw);
    vm->last_fw_error = fw;
    if (fw_error)
        *fw_error = fw;
    return rc;
}

int tinycvirt_amd_snp_ext_guest_request(struct tinycvirt_amd_vm *vm,
                                        uint64_t req_pa, uint64_t res_pa,
                                        uint64_t certs_pa,
                                        uint32_t *fw_error)
{
    struct tinycvirt_psp_snp_ext_guest_request *buf =
        (struct tinycvirt_psp_snp_ext_guest_request *)vm->launch_scratch;
    uint32_t fw = 0;
    int rc;
    if (vm->state != TINYCVIRT_AMD_VM_LAUNCHED &&
        vm->state != TINYCVIRT_AMD_VM_RUNNING)
        return TINYCVIRT_E_STATE;
    memzero(buf, sizeof *buf);
    buf->gctx_paddr = vm->gctx_pa;
    buf->req_paddr = req_pa;
    buf->res_paddr = res_pa;
    buf->certs_paddr = certs_pa;
    rc = tinycvirt_amd_psp_issue(TINYCVIRT_PSP_CMD_SNP_EXT_GUEST_REQ,
                                 vm->launch_scratch_pa, &fw);
    vm->last_fw_error = fw;
    if (fw_error)
        *fw_error = fw;
    return rc;
}
