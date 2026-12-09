/* tinycplat-cc-x86_64.c - the x86_64 implementation of the
 * confidential-computing convenience face (tinycplat-cc.h).
 *
 * Detection is the platform query (tinycvirt-plat.h) plus
 * the settled selection order - SGX, then TDX, then SEV -
 * plus, for SEV, one read-only firmware probe: the CPU can
 * advertise SNP while no PSP mailbox is in position, and
 * the capability bit alone must not be reported as "can
 * run".  The probe is SNP_PLATFORM_STATUS through whatever
 * PSP transport the platform registered; no transport
 * registered is itself the answer "no stack".
 *
 * Loading composes the lower faces only: SEV is the SEV
 * face's measured launch over its fixed boot item; SGX is
 * the service-side handover the status describes; TDX's
 * capability bit is not in this build's query face yet -
 * the selection slot below is written against its settled
 * name and compiles in when it lands.
 */


#include "tinycplat-cc.h"
#include "tinycvirt-plat.h"
#include "tinycsnp-ld.h"

/* The deployment marker (see tinycvirt-svc.h): the service
 * client TU defines it strongly; this surface's core TU
 * carries a weak definition of the same marker, so a program
 * that references this surface forms the same deployment unit
 * (program plus service image).  A program that references
 * both surfaces still links - the strong definition stands -
 * and the compiler's placement keys on the marker either way. */
__attribute__((weak)) const int __tinycsvc_required = 1;


/* The library's translation units carry no libc; the two
 * memory primitives this face needs are its own. */
static void cc_memset(void *dst, int c, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    unsigned long i;

    for (i = 0; i < n; i++)
        d[i] = (unsigned char)c;
}

static void cc_memcpy(void *dst, const void *src, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    unsigned long i;

    for (i = 0; i < n; i++)
        d[i] = s[i];
}


#define CC_SEV_DEFAULT_MEM_SIZE 0x20000000ull /* 512 MiB */
#define CC_SEV_DEFAULT_RSP      0x7FFFC000ull /* the layout's
                                               * stack top */
#define CC_SEV_DEFAULT_CR3      0x101000ull   /* the layout's
                                               * first table */

/* Built-in SEV workspace, used when the caller provides no
 * pool: the host-save page, the three per-vCPU pages and
 * the NPT pool, at the sizes the SEV face's own tests use. */
static uint8_t cc_sev_host_save[4096] __attribute__((aligned(4096)));
static uint8_t cc_sev_vmcb[4096] __attribute__((aligned(4096)));
static uint8_t cc_sev_vmsa[4096] __attribute__((aligned(4096)));
static uint8_t cc_sev_ghcb[4096] __attribute__((aligned(4096)));
static uint8_t cc_sev_npt[128 * 1024] __attribute__((aligned(4096)));
static uint8_t cc_psp_page[4096] __attribute__((aligned(4096)));

static void cc_status_none(struct tinycplat_cc_status *st,
                           int32_t reason, const char *text)
{
    st->tech = TINYCPLAT_CC_NONE;
    st->can_run = 0;
    st->can_measure = 0;
    st->host_events = 0;
    st->boundary_intercept = 0;
    st->exec_form = TINYCPLAT_CC_EXEC_LOCAL;
    st->stack = TINYCPLAT_CC_STACK_ABSENT;
    st->reason = reason;
    st->reason_text = text;
}

int tinycplat_cc_detect(struct tinycplat_cc_status *st)
{
    struct tinycvirt_plat_info info;

    if (!st)
        return TINYCPLAT_CC_E_INVAL;
    cc_memset(st, 0, sizeof(*st));
    if (tinycvirt_plat_query(&info) != 0) {
        cc_status_none(st, TINYCPLAT_CC_REASON_NO_TECH,
                       "the platform query itself failed");
        return 0;
    }
    st->evidence = info.caps;

    if (info.vendor == TINYCVIRT_VENDOR_INTEL) {
        /* Settled order, first slot: SGX. */
        if (info.caps & TINYCVIRT_CAP_SGX) {
            st->tech = TINYCPLAT_CC_SGX;
            st->can_run = 1;
            st->can_measure = 1;
            st->host_events = 0;
            st->boundary_intercept = 0;
            st->exec_form = TINYCPLAT_CC_EXEC_SERVICE_SIDE;
            st->stack = TINYCPLAT_CC_STACK_OWN;
            st->reason = TINYCPLAT_CC_REASON_SERVICE_SIDE;
            st->reason_text =
                "SGX runs on the service-Linux side: this "
                "program hands the enclave over and manages "
                "it; enclave exits and host calls are the "
                "service-side program's, not this program's";
            return 0;
        }
        /* Second slot: TDX.  The query face's TDX
         * capability bit is not in this build; the slot is
         * written against its settled name. */
#ifdef TINYCVIRT_CAP_TDX
        if (info.caps & TINYCVIRT_CAP_TDX) {
            st->tech = TINYCPLAT_CC_TDX;
            st->can_run = 0;
            st->can_measure = 1;
            st->host_events = 1;
            st->boundary_intercept = 1;
            st->exec_form = TINYCPLAT_CC_EXEC_LOCAL;
            st->stack = TINYCPLAT_CC_STACK_OWN;
            st->reason = TINYCPLAT_CC_REASON_PENDING_HW;
            st->reason_text =
                "TDX is advertised, but its launch face is "
                "not in this build yet";
            return 0;
        }
#endif
        cc_status_none(st, TINYCPLAT_CC_REASON_NO_CPU_CAP,
                       "this Intel CPU advertises neither SGX "
                       "nor TDX, and SEV is AMD's");
        st->evidence = info.caps;
        return 0;
    }

    if (info.vendor == TINYCVIRT_VENDOR_AMD) {
        /* Third slot: SEV, in its SNP form (the settled
         * selection: SNP, not first-generation SEV). */
        if (info.caps & TINYCVIRT_CAP_SEV_SNP) {
            uint32_t fw = 0;
            int rc;

            st->tech = TINYCPLAT_CC_SEV;
            st->can_measure = 1;
            st->host_events = 1;
            st->boundary_intercept = 1;
            st->exec_form = TINYCPLAT_CC_EXEC_LOCAL;
            st->stack = TINYCPLAT_CC_STACK_OWN;
            rc = tinycvirt_amd_psp_issue(
                TINYCVIRT_PSP_CMD_SNP_PLATFORM_STATUS,
                (uint64_t)(unsigned long)cc_psp_page, &fw);
            if (rc == 0) {
                st->can_run = 1;
                st->reason = TINYCPLAT_CC_REASON_OK;
                st->reason_text = tinycplat_cc_reason_text(
                    TINYCPLAT_CC_REASON_OK);
            } else if (rc == TINYCVIRT_E_NODEV) {
                st->can_run = 0;
                st->reason = TINYCPLAT_CC_REASON_NO_STACK;
                st->reason_text =
                    "the CPU advertises SEV-SNP, but no PSP "
                    "mailbox is in position (no transport "
                    "registered for it)";
            } else {
                st->can_run = 0;
                st->reason = TINYCPLAT_CC_REASON_STACK_REFUSED;
                st->reason_text =
                    "the PSP answered, but refused the "
                    "status probe";
            }
            return 0;
        }
        cc_status_none(st, TINYCPLAT_CC_REASON_NO_CPU_CAP,
                       "this AMD CPU does not advertise "
                       "SEV-SNP, and SGX and TDX are Intel's");
        st->evidence = info.caps;
        return 0;
    }

    cc_status_none(st, TINYCPLAT_CC_REASON_WRONG_VENDOR,
                   "the CPU vendor is neither Intel nor AMD; "
                   "no confidential-computing face applies");
    st->evidence = info.caps;
    return 0;
}

/* ------------------------------------------------------------------ */

static int cc_sev_load(const struct tinycplat_cc_image *img,
                       struct tinycplat_cc *cc)
{
    struct tinycvirt_amd_snp_image simg;
    uint8_t *host_save, *vmcb, *vmsa, *ghcb, *npt;
    unsigned long npt_size;
    uint64_t policy;
    int rc;

    if (!img->primary || img->primary_len == 0)
        return TINYCPLAT_CC_E_INVAL;

    if (cc->opts.pool_base) {
        uint64_t base = cc->opts.pool_base;

        if (cc->opts.pool_size < 5 * 4096 + 64 * 1024)
            return TINYCPLAT_CC_E_INVAL;
        host_save = (uint8_t *)(unsigned long)base;
        vmcb = host_save + 4096;
        vmsa = vmcb + 4096;
        ghcb = vmsa + 4096;
        npt = ghcb + 4096;
        npt_size = (unsigned long)(cc->opts.pool_size - 4 * 4096);
    } else {
        host_save = cc_sev_host_save;
        vmcb = cc_sev_vmcb;
        vmsa = cc_sev_vmsa;
        ghcb = cc_sev_ghcb;
        npt = cc_sev_npt;
        npt_size = sizeof cc_sev_npt;
    }

    policy = cc->opts.sev_policy
                 ? cc->opts.sev_policy
                 : TINYCVIRT_SNP_POLICY_ABI(1, 0);

    tinycvirt_amd_asids_init(&cc->sev_asids,
                             cc->sev_asid_storage, 64);
    rc = tinycvirt_amd_vm_create(&cc->sev_vm, host_save, npt,
                                 npt_size, &cc->sev_asids,
                                 policy);
    if (rc != 0) {
        cc->last_error = rc;
        return rc;
    }

    cc_memset(&simg, 0, sizeof simg);
    simg.kernel = img->primary;
    simg.kernel_len = (size_t)img->primary_len;
    simg.ramfs = img->secondary;
    simg.ramfs_len = (size_t)img->secondary_len;
    simg.cfg.mem_size = img->mem_size
                            ? img->mem_size
                            : CC_SEV_DEFAULT_MEM_SIZE;
    simg.cfg.entry_rip = img->entry
                             ? img->entry
                             : TINYCSNP_KERNEL_GPA;
    simg.cfg.entry_rsp = cc->opts.sev_entry_rsp
                             ? cc->opts.sev_entry_rsp
                             : CC_SEV_DEFAULT_RSP;
    simg.cfg.entry_cr3 = cc->opts.sev_entry_cr3
                             ? cc->opts.sev_entry_cr3
                             : CC_SEV_DEFAULT_CR3;
    simg.cfg.cmdline = img->cmdline;

    rc = tinycvirt_amd_snp_launch_measured(
        &cc->sev_vm, &simg, cc->sev_vm.launch_scratch,
        cc->sev_vm.launch_scratch_pa, cc->measurement);
    if (rc != 0) {
        cc->last_error = rc;
        tinycvirt_amd_vm_destroy(&cc->sev_vm, &cc->sev_asids);
        return rc;
    }
    cc->measurement_len = TINYCSHA384_DIGEST_SIZE;

    rc = tinycvirt_amd_vcpu_create(
        &cc->sev_vm, &cc->sev_vcpu, vmcb,
        (uint64_t)(unsigned long)vmcb, vmsa,
        (uint64_t)(unsigned long)vmsa, ghcb,
        (uint64_t)(unsigned long)ghcb);
    if (rc != 0) {
        cc->last_error = rc;
        (void)tinycvirt_amd_vm_terminate(&cc->sev_vm);
        tinycvirt_amd_vm_destroy(&cc->sev_vm, &cc->sev_asids);
        return rc;
    }
    cc->sev_vcpu_made = 1;

    if (cc->opts.sev_handler)
        tinycvirt_amd_set_handler(&cc->sev_vm,
                                  cc->opts.sev_handler->cb,
                                  cc->opts.sev_handler->ctx);
    if (cc->opts.sev_backend)
        tinycvirt_amd_backend_register(&cc->sev_vm,
                                       cc->opts.sev_backend->cb,
                                       cc->opts.sev_backend->ctx);
    cc->loaded = 1;
    return 0;
}

int tinycplat_cc_load(const struct tinycplat_cc_image *img,
                      const struct tinycplat_cc_options *opts,
                      struct tinycplat_cc *cc)
{
    struct tinycplat_cc_status st;
    uint32_t want;
    int rc;

    if (!img || !cc)
        return TINYCPLAT_CC_E_INVAL;
    if (cc->loaded)
        return TINYCPLAT_CC_E_STATE;
    cc_memset(&cc->opts, 0, sizeof cc->opts);
    if (opts)
        cc_memcpy(&cc->opts, opts, sizeof cc->opts);
    if (cc->opts.flags != 0)
        return TINYCPLAT_CC_E_INVAL;
    /* A value for a technology this CPU cannot select is
     * not silently accepted. */
    if (cc->opts.cca_on_exit != NULL)
        return TINYCPLAT_CC_E_INVAL;

    (void)tinycplat_cc_detect(&st);
    cc_memcpy(&cc->status, &st, sizeof st);
    want = cc->opts.tech ? cc->opts.tech : st.tech;
    if (cc->opts.tech && cc->opts.tech != st.tech) {
        /* A required technology the selection did not
         * reach: the conclusion already names why. */
        cc->last_error = TINYCPLAT_CC_E_NOSTACK;
        return TINYCPLAT_CC_E_NOSTACK;
    }

    switch (want) {
    case TINYCPLAT_CC_SEV:
        if (!st.can_run) {
            cc->last_error = TINYCPLAT_CC_E_NOSTACK;
            return TINYCPLAT_CC_E_NOSTACK;
        }
        rc = cc_sev_load(img, cc);
        if (rc == 0)
            cc_memcpy(&cc->status, &st, sizeof st);
        return rc;
    case TINYCPLAT_CC_SGX:
        /* The handover form: the status already says
         * everything plainly.  Nothing runs in this
         * program. */
        cc->last_error = TINYCPLAT_CC_E_SERVICE;
        return TINYCPLAT_CC_E_SERVICE;
    default:
        cc->last_error = TINYCPLAT_CC_E_NOSTACK;
        return TINYCPLAT_CC_E_NOSTACK;
    }
}

int tinycplat_cc_run(struct tinycplat_cc *cc)
{
    int rc;

    if (!cc)
        return TINYCPLAT_CC_E_INVAL;
    if (!cc->loaded)
        return TINYCPLAT_CC_E_STATE;
    if (cc->status.tech != TINYCPLAT_CC_SEV)
        return TINYCPLAT_CC_E_STATE;
    rc = tinycvirt_amd_vcpu_run(&cc->sev_vcpu);
    if (rc != 0)
        cc->last_error = rc;
    return rc;
}

int tinycplat_cc_destroy(struct tinycplat_cc *cc)
{
    if (!cc)
        return TINYCPLAT_CC_E_INVAL;
    if (!cc->loaded)
        return 0;
    if (cc->status.tech == TINYCPLAT_CC_SEV) {
        if (cc->sev_vcpu_made) {
            tinycvirt_amd_vcpu_destroy(&cc->sev_vcpu);
            cc->sev_vcpu_made = 0;
        }
        (void)tinycvirt_amd_vm_terminate(&cc->sev_vm);
        tinycvirt_amd_vm_destroy(&cc->sev_vm, &cc->sev_asids);
    }
    cc->loaded = 0;
    return 0;
}
