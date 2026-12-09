/* x86_64 AMD SEV-SNP face of the bundled virtualization
 * library, verified at the level this environment supports.
 * The suite runs this payload on qemu64 with SVM removed
 * from the CPU model (qemu64's default model advertises SVM
 * and 16 ASIDs in CPUID even though TCG cannot execute SVM),
 * so the probe paths are exercised for real - probe,
 * vm_create and measured launch must refuse cleanly with
 * E_NODEV - and everything that does not need the hardware
 * is verified as data: structure layouts against the
 * architecture's offsets, the NPT builder, ASID bookkeeping,
 * RMP composition, GHCB validity, guest message composition,
 * the PSP transport contract through a mock, and the launch
 * layout walk against an independently computed digest.
 * Prints VIRTSEV-OK and returns 0 when all holds.
 */
#include "tinycvirt.h"
#include "tinycvirt-plat.h"
#include "tinycvirt-sev.h"

/* The flat payload environment has no libc; the memory
 * functions are the payload's own. */
static void *memset(void *s, int c, unsigned long n)
{
    uint8_t *p = (uint8_t *)s;
    unsigned long i;
    for (i = 0; i < n; i++)
        p[i] = (uint8_t)c;
    return s;
}

static void *memcpy(void *d, const void *s, unsigned long n)
{
    uint8_t *p = (uint8_t *)d;
    const uint8_t *q = (const uint8_t *)s;
    unsigned long i;
    for (i = 0; i < n; i++)
        p[i] = q[i];
    return d;
}

static int memcmp(const void *a, const void *b, unsigned long n)
{
    const uint8_t *p = (const uint8_t *)a;
    const uint8_t *q = (const uint8_t *)b;
    unsigned long i;
    for (i = 0; i < n; i++)
        if (p[i] != q[i])
            return (int)p[i] - (int)q[i];
    return 0;
}

static uint8_t npt_pool[128 * 1024] __attribute__((aligned(4096)));
static uint8_t host_save_page[4096] __attribute__((aligned(4096)));
static uint8_t vmcb_page[4096] __attribute__((aligned(4096)));
static uint8_t vmsa_page[4096] __attribute__((aligned(4096)));
static uint8_t ghcb_page[4096] __attribute__((aligned(4096)));
static uint8_t scratch_page[4096] __attribute__((aligned(4096)));
static uint64_t asid_storage[8];

static struct tinycvirt_amd_vm vm;
static struct tinycvirt_amd_vcpu vcpu;

#define FAIL(code) return (code)
#define OFF(st, f) ((unsigned long)&(((st *)0)->f))

/* ---- the layout walk, recorded ---------------------------- */
struct walk_rec {
    unsigned types[16];
    uint64_t gpas[16];
    unsigned n;
    struct tinycsnp_ld ld;
};

static int walk_cb(void *vctx, unsigned type, uint64_t gpa,
                   const uint8_t page[TINYCSNP_PAGE_SIZE])
{
    struct walk_rec *r = (struct walk_rec *)vctx;
    if (r->n < 16) {
        r->types[r->n] = type;
        r->gpas[r->n] = gpa;
    }
    r->n++;
    tinycsnp_ld_add(&r->ld, type, gpa, page);
    return 0;
}

/* ---- a mock PSP transport --------------------------------- */
static uint32_t mock_cmds[8];
static unsigned mock_ncmds;
static uint32_t mock_fw_reply;

static int mock_psp(void *ctx, uint32_t cmd, uint64_t buf_pa,
                    uint32_t *fw_error)
{
    (void)ctx;
    (void)buf_pa;
    if (mock_ncmds < 8)
        mock_cmds[mock_ncmds] = cmd;
    mock_ncmds++;
    *fw_error = mock_fw_reply;
    return 0;
}

int main(void)
{
    struct tinycvirt_amd_svm_caps caps;
    struct tinycvirt_amd_npt npt;
    struct tinycvirt_amd_asids asids;
    struct tinycvirt_amd_rmpupdate_desc desc;
    struct tinycvirt_amd_ghcb *ghcb =
        (struct tinycvirt_amd_ghcb *)ghcb_page;
    uint64_t hpa, fl;
    uint32_t fw;
    int rc, a1, a2, a3;

    tinycplat_console_bringup(0);

    /* ---- structure layouts against the architecture ------ */
    if (sizeof(struct tinycvirt_amd_vmcb_control) != 1024)
        FAIL(10);
    if (OFF(struct tinycvirt_amd_vmcb_control, exit_code) != 0x70)
        FAIL(11);
    if (OFF(struct tinycvirt_amd_vmcb_control, ghcb_gpa) != 0xA0)
        FAIL(12);
    if (OFF(struct tinycvirt_amd_vmcb_control, event_inj) != 0xA8)
        FAIL(13);
    if (OFF(struct tinycvirt_amd_vmcb_control, nested_cr3) != 0xB0)
        FAIL(14);
    if (OFF(struct tinycvirt_amd_vmcb_control, vmsa_pa) != 0x108)
        FAIL(15);
    if (OFF(struct tinycvirt_amd_vmcb_save, rip) != 0x178)
        FAIL(16);
    if (OFF(struct tinycvirt_amd_vmcb_save, rsp) != 0x1D8)
        FAIL(17);
    if (OFF(struct tinycvirt_amd_vmcb_save, rax) != 0x1F8)
        FAIL(18);
    if (OFF(struct tinycvirt_amd_vmcb_save, g_pat) != 0x268)
        FAIL(19);
    if (sizeof(struct tinycvirt_amd_ghcb) != 4096)
        FAIL(20);
    if (OFF(struct tinycvirt_amd_ghcb_save, sw_exitcode) != 0x390)
        FAIL(21);
    if (OFF(struct tinycvirt_amd_ghcb_save, valid_bitmap) != 0x3F0)
        FAIL(22);
    if (OFF(struct tinycvirt_amd_ghcb, shared_buffer) != 0x800)
        FAIL(23);
    if (OFF(struct tinycvirt_amd_ghcb, protocol_version) != 0xFFA)
        FAIL(24);
    if (sizeof(struct tinycvirt_snp_msg_hdr) != 64)
        FAIL(25);
    if (OFF(struct tinycvirt_snp_key_req, guest_field_select) != 8)
        FAIL(26);
    if (OFF(struct tinycvirt_snp_key_req, tcb_version) != 24)
        FAIL(27);
    if (sizeof(struct tinycvirt_snp_key_req) != 32)
        FAIL(28);
    if (sizeof(struct tinycvirt_psp_snp_launch_update) != 32)
        FAIL(29);

    /* ---- capability decode (pure) ------------------------- */
    tinycvirt_amd_svm_caps_decode(0x1, 0x8000, 0x1 | 0x40, &caps);
    if (caps.revision != 1 || caps.nr_asids != 0x8000)
        FAIL(30);
    if (!(caps.features & TINYCVIRT_AMD_SVM_F_NP))
        FAIL(31);
    if (!(caps.features & TINYCVIRT_AMD_SVM_F_FLUSHBYASID))
        FAIL(32);

    /* ---- probe + create on a CPU without SVM -------------- */
    rc = tinycvirt_amd_svm_probe(&caps);
    if (rc != TINYCVIRT_E_NODEV)
        FAIL(33);
    tinycvirt_amd_asids_init(&asids, asid_storage, 64);
    rc = tinycvirt_amd_vm_create(&vm, host_save_page, npt_pool,
                                 sizeof npt_pool, &asids,
                                 TINYCVIRT_SNP_POLICY_ABI(1, 0));
    if (rc != TINYCVIRT_E_NODEV)
        FAIL(34);
    if (vm.asid != 0)
        FAIL(35);

    /* ---- ASID bookkeeping --------------------------------- */
    tinycvirt_amd_asids_init(&asids, asid_storage, 3);
    a1 = tinycvirt_amd_asid_alloc(&asids);
    a2 = tinycvirt_amd_asid_alloc(&asids);
    a3 = tinycvirt_amd_asid_alloc(&asids);
    if (a1 != 1 || a2 != 2)
        FAIL(36);
    if (a3 != TINYCVIRT_E_NODEV)
        FAIL(37);
    if (tinycvirt_amd_asid_free(&asids, 0) != TINYCVIRT_E_INVAL)
        FAIL(38);
    if (tinycvirt_amd_asid_free(&asids, 1) != 0)
        FAIL(39);
    if (tinycvirt_amd_asid_alloc(&asids) != 1)
        FAIL(40);

    /* ---- NPT builder --------------------------------------- */
    rc = tinycvirt_amd_npt_init(&npt, npt_pool, sizeof npt_pool);
    if (rc)
        FAIL(41);
    rc = tinycvirt_amd_npt_map(&npt, 0x400000, 0x800000,
                               TINYCVIRT_AMD_MEM_R | TINYCVIRT_AMD_MEM_W |
                               TINYCVIRT_AMD_MEM_USER);
    if (rc)
        FAIL(42);
    rc = tinycvirt_amd_npt_lookup(&npt, 0x400123, &hpa, &fl);
    if (rc || hpa != 0x800123)
        FAIL(43);
    if (!(fl & TINYCVIRT_AMD_MEM_W) || !(fl & TINYCVIRT_AMD_MEM_USER))
        FAIL(44);
    if (fl & TINYCVIRT_AMD_MEM_X)
        FAIL(45);
    rc = tinycvirt_amd_npt_map(&npt, 0x600000, 0xA00000, 0);
    if (rc != TINYCVIRT_E_INVAL)
        FAIL(46);
    rc = tinycvirt_amd_npt_map(&npt, 0x200000, 0x400000,
                               TINYCVIRT_AMD_MEM_R | TINYCVIRT_AMD_MEM_X |
                               TINYCVIRT_AMD_MEM_LARGE);
    if (rc)
        FAIL(47);
    rc = tinycvirt_amd_npt_lookup(&npt, 0x2ABCDE, &hpa, &fl);
    if (rc || hpa != 0x4ABCDE || !(fl & TINYCVIRT_AMD_MEM_LARGE))
        FAIL(48);
    rc = tinycvirt_amd_npt_unmap(&npt, 0x400000);
    if (rc)
        FAIL(49);
    rc = tinycvirt_amd_npt_lookup(&npt, 0x400000, &hpa, &fl);
    if (rc != TINYCVIRT_E_INVAL)
        FAIL(50);

    /* ---- RMP geometry + descriptor composition ------------- */
    if (tinycvirt_amd_rmp_size(0) != 16 * 1024)
        FAIL(51);
    if (tinycvirt_amd_rmp_size(0x100000000ull) !=
        16777216ull + 16384ull)
        FAIL(52);
    tinycvirt_amd_rmp_desc_build(&desc, 0x800000, 0x400000, 7,
                                 1, 1, 1, 0, 0);
    if (desc.spa != 0x800000)
        FAIL(53);
    if (!(desc.entry_lo & TINYCVIRT_AMD_RMP_ASSIGNED))
        FAIL(54);
    if (!(desc.entry_lo & TINYCVIRT_AMD_RMP_VMSA))
        FAIL(55);
    if (!(desc.entry_lo & TINYCVIRT_AMD_RMP_VALIDATED))
        FAIL(56);
    if ((desc.entry_lo & 0x000FFFFFFFFFF000ull) != 0x400000)
        FAIL(57);
    if (((desc.entry_lo >> 52) & 0x3FF) != 7)
        FAIL(58);
    if (desc.entry_hi != 0)
        FAIL(59);

    /* ---- GHCB validity bitmap ------------------------------ */
    memset(ghcb_page, 0, sizeof ghcb_page);
    tinycvirt_amd_ghcb_set_valid(ghcb, TINYCVIRT_GHCB_VALID_RAX);
    if (!tinycvirt_amd_ghcb_is_valid(ghcb, TINYCVIRT_GHCB_VALID_RAX))
        FAIL(60);
    if (tinycvirt_amd_ghcb_is_valid(ghcb, TINYCVIRT_GHCB_VALID_RCX))
        FAIL(61);
    tinycvirt_amd_ghcb_set_valid(ghcb, TINYCVIRT_GHCB_VALID_SW_EXITCODE);
    if (!tinycvirt_amd_ghcb_is_valid(ghcb,
                                     TINYCVIRT_GHCB_VALID_SW_EXITCODE))
        FAIL(62);

    /* ---- guest message composition -------------------------- */
    {
        struct tinycvirt_snp_key_req kreq;
        uint8_t page[4096];
        struct tinycvirt_snp_msg_hdr *hdr =
            (struct tinycvirt_snp_msg_hdr *)page;
        memset(&kreq, 0, sizeof kreq);
        kreq.root_key_select = TINYCVIRT_SNP_ROOT_KEY_VMRK;
        kreq.guest_field_select = TINYCVIRT_SNP_KEYSEL_MEASUREMENT |
                                  TINYCVIRT_SNP_KEYSEL_GUEST_POLICY;
        kreq.guest_svn = 3;
        rc = tinycvirt_snp_msg_build(page, TINYCVIRT_SNP_MSG_KEY_REQ,
                                     &kreq, sizeof kreq);
        if (rc)
            FAIL(63);
        if (hdr->msg_type != TINYCVIRT_SNP_MSG_KEY_REQ ||
            hdr->msg_sz != 32 || hdr->hdr_version != 1 ||
            hdr->msg_version != 1)
            FAIL(64);
        if (memcmp(page + 64, &kreq, sizeof kreq) != 0)
            FAIL(65);
        rc = tinycvirt_snp_msg_build(page, TINYCVIRT_SNP_MSG_KEY_REQ,
                                     &kreq, 4096);
        if (rc != TINYCVIRT_E_INVAL)
            FAIL(66);
    }

    /* ---- PSP transport contract ------------------------------ */
    rc = tinycvirt_amd_psp_issue(TINYCVIRT_PSP_CMD_SNP_PLATFORM_STATUS,
                                 0x1000, &fw);
    if (rc != TINYCVIRT_E_NODEV)
        FAIL(67);
    mock_ncmds = 0;
    mock_fw_reply = 0;
    tinycvirt_amd_psp_register(mock_psp, 0);
    rc = tinycvirt_amd_psp_issue(TINYCVIRT_PSP_CMD_SNP_GCTX_CREATE,
                                 0x2000, &fw);
    if (rc != 0 || mock_ncmds != 1 ||
        mock_cmds[0] != TINYCVIRT_PSP_CMD_SNP_GCTX_CREATE)
        FAIL(68);
    mock_fw_reply = TINYCVIRT_PSP_FW_INVALID_STATE;
    rc = tinycvirt_amd_psp_issue(TINYCVIRT_PSP_CMD_SNP_LAUNCH_START,
                                 0x2000, &fw);
    if (rc != TINYCVIRT_E_IO || fw != TINYCVIRT_PSP_FW_INVALID_STATE)
        FAIL(69);
    tinycvirt_amd_psp_register(0, 0);

    /* ---- vCPU construction + injection (as data) -------------- */
    memset(&vm, 0, sizeof vm);
    vm.asid = 3;
    vm.state = TINYCVIRT_AMD_VM_CREATED;
    rc = tinycvirt_amd_npt_init(&vm.npt, npt_pool, sizeof npt_pool);
    if (rc)
        FAIL(70);
    rc = tinycvirt_amd_vcpu_create(&vm, &vcpu, vmcb_page,
                                   (uint64_t)(unsigned long)vmcb_page,
                                   vmsa_page,
                                   (uint64_t)(unsigned long)vmsa_page,
                                   ghcb_page,
                                   (uint64_t)(unsigned long)ghcb_page);
    if (rc)
        FAIL(71);
    if (vcpu.vmcb->control.guest_asid != 3)
        FAIL(72);
    if (!(vcpu.vmcb->control.nested_ctl & TINYCVIRT_AMD_NESTED_SNP))
        FAIL(73);
    if (vcpu.vmcb->control.ghcb_gpa !=
        (uint64_t)(unsigned long)ghcb_page)
        FAIL(74);
    if (!(vcpu.vmcb->control.intercept &
          (1ull << TINYCVIRT_AMD_ICPT_CPUID)))
        FAIL(75);
    rc = tinycvirt_amd_inject_irq(&vcpu, 0x40);
    if (rc)
        FAIL(76);
    if (vcpu.vmcb->control.event_inj !=
        (0x40u | (TINYCVIRT_AMD_EVTTYPE_INTR << 8) | (1u << 31)))
        FAIL(77);
    rc = tinycvirt_amd_inject_irq(&vcpu, 0x41);
    if (rc != TINYCVIRT_E_STATE)
        FAIL(78);
    vcpu.vmcb->control.event_inj = 0;
    rc = tinycvirt_amd_inject_exception(&vcpu, 13, 1, 0x1234);
    if (rc)
        FAIL(79);
    if (vcpu.vmcb->control.event_inj_err != 0x1234)
        FAIL(80);
    /* run before launch refuses by name, executes nothing */
    rc = tinycvirt_amd_vcpu_run(&vcpu);
    if (rc != TINYCVIRT_E_STATE)
        FAIL(81);

    /* ---- measured launch refusal on this CPU ------------------ */
    {
        struct tinycvirt_amd_snp_image img;
        uint8_t meas[48];
        static const uint8_t kimg[16] = { 1, 2, 3 };
        memset(&img, 0, sizeof img);
        img.kernel = kimg;
        img.kernel_len = sizeof kimg;
        img.ramfs = kimg;
        img.ramfs_len = 0;
        img.cfg.mem_size = 0x20000000;
        rc = tinycvirt_amd_snp_launch_measured(
            &vm, &img, scratch_page,
            (uint64_t)(unsigned long)scratch_page, meas);
        if (rc != TINYCVIRT_E_NODEV)
            FAIL(82);
    }

    /* ---- the layout walk + digest against the model ----------- */
    {
        /* Expected digest for this exact item, computed by
         * the independent model (sev-boot/ld-model.py) over
         * the layout's page sequence; the C walk and
         * tinycsnp_measure must both reproduce it. */
        static const uint8_t want[48] = {
            0x93, 0x90, 0x84, 0x51, 0x15, 0xd9, 0x07, 0x0c,
            0x67, 0xde, 0x4c, 0xd7, 0x35, 0xe3, 0x0d, 0x09,
            0x0a, 0x96, 0xf1, 0x5c, 0x7c, 0xb5, 0xfd, 0xb3,
            0x5b, 0xd6, 0x2b, 0xe6, 0xd9, 0x4f, 0x00, 0x8e,
            0x3d, 0xfd, 0x28, 0x7d, 0xf6, 0x87, 0x91, 0x24,
            0x7c, 0xa1, 0x11, 0x93, 0x19, 0x06, 0x13, 0x39
        };
        static uint8_t kimg[5000];
        static uint8_t rimg[100];
        struct tinycsnp_boot_cfg cfg;
        struct walk_rec rec;
        uint8_t meas[48];
        unsigned i;

        for (i = 0; i < sizeof kimg; i++)
            kimg[i] = (uint8_t)(i & 0xFF);
        for (i = 0; i < sizeof rimg; i++)
            rimg[i] = 0xA5;
        memset(&cfg, 0, sizeof cfg);
        cfg.mem_size = 0x20000000;
        cfg.entry_rip = 0x100000;
        cfg.entry_rsp = 0x7FFFC000;
        cfg.entry_cr3 = 0x101000;
        cfg.cmdline = "console=ttyS0 sevtest";

        memset(&rec, 0, sizeof rec);
        tinycsnp_ld_init(&rec.ld);
        rc = tinycsnp_layout_emit(kimg, sizeof kimg, rimg, sizeof rimg,
                                  &cfg, walk_cb, &rec);
        if (rc)
            FAIL(83);
        /* cmdline, bootparams, 2 kernel pages, 1 ramfs page,
         * secrets, vmsa */
        if (rec.n != 7)
            FAIL(84);
        if (rec.types[0] != TINYCSNP_LD_PAGE_NORMAL ||
            rec.gpas[0] != TINYCSNP_CMDLINE_GPA)
            FAIL(85);
        if (rec.types[1] != TINYCSNP_LD_PAGE_NORMAL ||
            rec.gpas[1] != TINYCSNP_BOOTPARAMS_GPA)
            FAIL(86);
        if (rec.gpas[2] != TINYCSNP_KERNEL_GPA ||
            rec.gpas[3] != TINYCSNP_KERNEL_GPA + 4096)
            FAIL(87);
        if (rec.gpas[4] != TINYCSNP_RAMFS_GPA)
            FAIL(88);
        if (rec.types[5] != TINYCSNP_LD_PAGE_SECRETS ||
            rec.gpas[5] != TINYCSNP_SECRETS_GPA)
            FAIL(89);
        if (rec.types[6] != TINYCSNP_LD_PAGE_VMSA ||
            rec.gpas[6] != TINYCSNP_VMSA_GPA)
            FAIL(90);
        tinycsnp_ld_final(&rec.ld, meas);
        if (memcmp(meas, want, 48) != 0)
            FAIL(91);
        rc = tinycsnp_measure(kimg, sizeof kimg, rimg, sizeof rimg,
                              &cfg, meas);
        if (rc || memcmp(meas, want, 48) != 0)
            FAIL(92);
    }

    tinycplat_puts("VIRTSEV-OK\n");
    return 0;
}
