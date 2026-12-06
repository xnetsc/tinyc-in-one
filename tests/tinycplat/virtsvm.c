/* x86_64 SVM backend of the unified virtualization face,
 * at the level this environment supports: the suite runs
 * this payload on qemu64 with the model pinned +npt - the
 * model advertises SVM and 16 ASIDs but not nested paging,
 * and the pin completes the advertised set the backend's
 * detection contract requires (SVM + NPT + ASIDs).  TCG
 * does not execute SVM under any model, so no VMRUN is
 * attempted here.  Everything that does not
 * need VMRUN is verified for real: the platform query and
 * the backend selection, the SVM capability decode, the
 * VMCB layout against the architecture's offsets, the
 * intercept vector's bit numbering, the exit decode table
 * and the injection encoding as pure functions, and the
 * unified face's create / map / vcpu_create path as data -
 * the NPT the dispatch builds, the VMCB it assembles, the
 * register accessors over it.  The launch loop itself is
 * verified on real SVM in CI (tests/tinycplat/
 * run_svm_launch.sh).  Prints VIRTSVM-OK and returns 0 when
 * all holds.
 */
#include "tinycvirt.h"
#include "tinycvirt-sev.h"
#include "tinycvirt-plat.h"

extern void *memset(void *s, int c, unsigned long n);

/* the backend's internals the data level asserts against */
enum tinycvirt_exit_reason tinycvirt_x86_svm_decode_reason(
    uint32_t exit_code);
uint32_t __tinycvirt_x86_svm_eventinj(uint32_t inject_info);

static uint8_t pool[256 * 1024] __attribute__((aligned(4096)));
static uint8_t hsave_page[4096] __attribute__((aligned(4096)));
static uint8_t vmcb_page[4096] __attribute__((aligned(4096)));
static uint8_t ram_page[4096] __attribute__((aligned(4096)));
static struct tinycvirt_x86_vm vm;
static struct tinycvirt_x86_vcpu vcpu;

#define FAIL(code) return (code)

/* offsetof without <stddef.h> in the freestanding set */
#define OFF(type, field) ((unsigned long)&(((type *)0)->field))

int main(void)
{
    struct tinycvirt_plat_info info;
    struct tinycvirt_amd_svm_caps caps;
    struct tinycvirt_amd_npt npt;
    struct tinycvirt_amd_vmcb *vmcb =
        (struct tinycvirt_amd_vmcb *)vmcb_page;
    unsigned long hpa;
    uint64_t nflags;
    int rc;

    tinycplat_console_bringup(0);

    /* every page the hardware consumes by physical address
     * must sit on a page boundary: the compiler's alignment
     * attributes on the statics and on the vm struct's
     * bitmap fields are load-bearing, VMRUN rejects a
     * misaligned VMCB / IOPM / MSRPM outright */
    if ((unsigned long)pool & 0xFFF)
        FAIL(52);
    if ((unsigned long)hsave_page & 0xFFF)
        FAIL(53);
    if ((unsigned long)vmcb_page & 0xFFF)
        FAIL(54);
    if ((unsigned long)vm.svm_iopm & 0xFFF)
        FAIL(55);
    if ((unsigned long)vm.svm_msrpm & 0xFFF)
        FAIL(56);

    /* the platform query on this CPU: AMD, SVM with nested
     * paging and ASIDs */
    rc = tinycvirt_plat_query(&info);
    if (rc != 0)
        FAIL(11);
    if (info.vendor != TINYCVIRT_VENDOR_AMD)
        FAIL(12);
    if (!(info.caps & TINYCVIRT_CAP_SVM))
        FAIL(13);
    if (!(info.caps & TINYCVIRT_CAP_SVM_NPT))
        FAIL(14);
    if (tinycvirt_x86_backend_probe() != TINYCVIRT_X86_BACKEND_SVM)
        FAIL(15);

    /* the substrate probe and its pure decode */
    rc = tinycvirt_amd_svm_probe(&caps);
    if (rc != TINYCVIRT_OK)
        FAIL(16);
    if (caps.nr_asids == 0)
        FAIL(17);
    if (!(caps.features & TINYCVIRT_AMD_SVM_F_NP))
        FAIL(18);
    tinycvirt_amd_svm_caps_decode(0x01, 0x40,
                                  TINYCVIRT_AMD_SVM_F_NP
                                  | TINYCVIRT_AMD_SVM_F_NRIPS,
                                  &caps);
    if (caps.revision != 1 || caps.nr_asids != 0x40
        || caps.features != (TINYCVIRT_AMD_SVM_F_NP
                             | TINYCVIRT_AMD_SVM_F_NRIPS))
        FAIL(19);

    /* VMCB layout against the architecture's offsets (the
     * same values the kernel's BUILD_BUG_ON checks pin) */
    if (sizeof(struct tinycvirt_amd_vmcb_control) != 0x400)
        FAIL(20);
    if (OFF(struct tinycvirt_amd_vmcb_control, intercept) != 0x0C
        || OFF(struct tinycvirt_amd_vmcb_control, iopm_base_pa) != 0x40
        || OFF(struct tinycvirt_amd_vmcb_control, guest_asid) != 0x58
        || OFF(struct tinycvirt_amd_vmcb_control, int_ctl) != 0x60
        || OFF(struct tinycvirt_amd_vmcb_control, exit_code) != 0x70
        || OFF(struct tinycvirt_amd_vmcb_control, exit_info_1) != 0x78
        || OFF(struct tinycvirt_amd_vmcb_control, nested_ctl) != 0x90
        || OFF(struct tinycvirt_amd_vmcb_control, event_inj) != 0xA8
        || OFF(struct tinycvirt_amd_vmcb_control, nested_cr3) != 0xB0
        || OFF(struct tinycvirt_amd_vmcb_control, next_rip) != 0xC8)
        FAIL(21);
    if (OFF(struct tinycvirt_amd_vmcb, save) != 0x400
        || OFF(struct tinycvirt_amd_vmcb_save, efer) != 0xD0
        || OFF(struct tinycvirt_amd_vmcb_save, cr4) != 0x148
        || OFF(struct tinycvirt_amd_vmcb_save, cr3) != 0x150
        || OFF(struct tinycvirt_amd_vmcb_save, cr0) != 0x158
        || OFF(struct tinycvirt_amd_vmcb_save, rip) != 0x178
        || OFF(struct tinycvirt_amd_vmcb_save, rsp) != 0x1D8
        || OFF(struct tinycvirt_amd_vmcb_save, rax) != 0x1F8)
        FAIL(22);

    /* the intercept vector's numbering (APM vol. 2; the
     * kernel's INTERCEPT_* enum agrees) */
    if (TINYCVIRT_AMD_ICPT_CPUID != 18
        || TINYCVIRT_AMD_ICPT_HLT != 24
        || TINYCVIRT_AMD_ICPT_IOIO != 27
        || TINYCVIRT_AMD_ICPT_MSR != 28
        || TINYCVIRT_AMD_ICPT_SHUTDOWN != 31
        || TINYCVIRT_AMD_ICPT_VMRUN != 32
        || TINYCVIRT_AMD_ICPT_VMMCALL != 33
        || TINYCVIRT_AMD_ICPT_VMLOAD != 34
        || TINYCVIRT_AMD_ICPT_VMSAVE != 35
        || TINYCVIRT_AMD_ICPT_STGI != 36
        || TINYCVIRT_AMD_ICPT_CLGI != 37)
        FAIL(23);

    /* the exit decode table, as data */
    if (tinycvirt_x86_svm_decode_reason(0x060) != TINYCVIRT_EXIT_INTERRUPT
        || tinycvirt_x86_svm_decode_reason(0x061) != TINYCVIRT_EXIT_INTERRUPT
        || tinycvirt_x86_svm_decode_reason(0x040) != TINYCVIRT_EXIT_EXCEPTION
        || tinycvirt_x86_svm_decode_reason(0x04E) != TINYCVIRT_EXIT_EXCEPTION
        || tinycvirt_x86_svm_decode_reason(0x05F) != TINYCVIRT_EXIT_EXCEPTION
        || tinycvirt_x86_svm_decode_reason(0x072) != TINYCVIRT_EXIT_CPUID
        || tinycvirt_x86_svm_decode_reason(0x078) != TINYCVIRT_EXIT_HLT
        || tinycvirt_x86_svm_decode_reason(0x07B) != TINYCVIRT_EXIT_IO
        || tinycvirt_x86_svm_decode_reason(0x07C) != TINYCVIRT_EXIT_MSR
        || tinycvirt_x86_svm_decode_reason(0x07F) != TINYCVIRT_EXIT_SHUTDOWN
        || tinycvirt_x86_svm_decode_reason(0x081) != TINYCVIRT_EXIT_HYPERCALL
        || tinycvirt_x86_svm_decode_reason(0x400) != TINYCVIRT_EXIT_MMIO
        || tinycvirt_x86_svm_decode_reason(0x403) != TINYCVIRT_EXIT_UNKNOWN
        || tinycvirt_x86_svm_decode_reason(0x080) != TINYCVIRT_EXIT_UNKNOWN
        || tinycvirt_x86_svm_decode_reason(0x123) != TINYCVIRT_EXIT_UNKNOWN)
        FAIL(24);

    /* the injection encoding translation, as data */
    if (__tinycvirt_x86_svm_eventinj(0x42 | (1u << 31)) != 0x80000042u)
        FAIL(25);
    if (__tinycvirt_x86_svm_eventinj(14 | (3u << 8) | (1u << 11)
                                     | (1u << 31)) != 0x80000B0Eu)
        FAIL(26);

    /* the unified face on this CPU: creation selects SVM */
    rc = tinycvirt_x86_vm_create(&vm, hsave_page, pool, sizeof pool);
    if (rc != TINYCVIRT_OK)
        FAIL(27);
    if (!vm.created
        || tinycvirt_x86_vm_backend(&vm) != TINYCVIRT_X86_BACKEND_SVM)
        FAIL(28);
    if (vm.svm_asid == 0)
        FAIL(29);

    /* map through the face, read it back through the shared
     * NPT builder the vm's state assembles */
    rc = tinycvirt_x86_vm_map(&vm, 0x200000,
                              (unsigned long)ram_page,
                              TINYCVIRT_X86_EPT_RWX
                              | TINYCVIRT_X86_EPT_MT_WB);
    if (rc != TINYCVIRT_OK)
        FAIL(30);
    npt.root = (uint64_t *)(unsigned long)vm.svm_npt_root;
    npt.pool = vm.svm_pool;
    rc = tinycvirt_amd_npt_lookup(&npt, 0x200123, &hpa, &nflags);
    if (rc != TINYCVIRT_OK
        || hpa != (unsigned long)ram_page + 0x123)
        FAIL(31);
    /* the substrate's lookup translation: the leaf's RW bit
     * reads back as W (read is the present bit itself), US as
     * USER, NX clear as X */
    if ((nflags & (TINYCVIRT_AMD_MEM_W | TINYCVIRT_AMD_MEM_X
                   | TINYCVIRT_AMD_MEM_USER))
        != (TINYCVIRT_AMD_MEM_W | TINYCVIRT_AMD_MEM_X
            | TINYCVIRT_AMD_MEM_USER))
        FAIL(32);
    rc = tinycvirt_x86_vm_unmap(&vm, 0x200000);
    if (rc != TINYCVIRT_OK)
        FAIL(33);
    npt.root = (uint64_t *)(unsigned long)vm.svm_npt_root;
    npt.pool = vm.svm_pool;
    rc = tinycvirt_amd_npt_lookup(&npt, 0x200000, &hpa, &nflags);
    if (rc == TINYCVIRT_OK)
        FAIL(34);

    /* vcpu_create assembles the VMCB, as data */
    rc = tinycvirt_x86_vcpu_create(&vm, &vcpu, vmcb_page, 0x3000);
    if (rc != TINYCVIRT_OK)
        FAIL(35);
    if (vmcb->control.guest_asid != vm.svm_asid)
        FAIL(36);
    if (!(vmcb->control.nested_ctl & TINYCVIRT_AMD_NESTED_NP)
        || vmcb->control.nested_cr3 != vm.svm_npt_root)
        FAIL(37);
    if (!(vmcb->control.intercept & (1ull << TINYCVIRT_AMD_ICPT_CPUID))
        || !(vmcb->control.intercept & (1ull << TINYCVIRT_AMD_ICPT_HLT))
        || !(vmcb->control.intercept & (1ull << TINYCVIRT_AMD_ICPT_IOIO))
        || !(vmcb->control.intercept & (1ull << TINYCVIRT_AMD_ICPT_MSR))
        || !(vmcb->control.intercept & (1ull << TINYCVIRT_AMD_ICPT_VMMCALL))
        || !(vmcb->control.intercept & (1ull << TINYCVIRT_AMD_ICPT_INTR)))
        FAIL(38);
    if (vmcb->control.iopm_base_pa
            != (uint64_t)(unsigned long)vm.svm_iopm
        || vmcb->control.msrpm_base_pa
            != (uint64_t)(unsigned long)vm.svm_msrpm
        || vm.svm_iopm[0] != 0xFF || vm.svm_iopm[12287] != 0xFF
        || vm.svm_msrpm[0] != 0 || vm.svm_msrpm[8191] != 0)
        FAIL(39);
    if (vmcb->save.cs.attrib != 0x0A9B
        || vmcb->save.ss.attrib != 0x0C93
        || vmcb->save.tr.attrib != 0x008B
        || vmcb->save.cr3 != 0x3000
        /* the guest state's EFER carries SVME: VMRUN
         * requires it set in the loaded state */
        || (vmcb->save.efer & (1ull << 12)) == 0
        || !(vmcb->control.int_ctl & TINYCVIRT_AMD_V_GIF))
        FAIL(40);

    /* reset and the register accessors over the VMCB */
    tinycvirt_x86_vcpu_reset(&vcpu, 0x200000, 0x210000);
    if (vmcb->save.rip != 0x200000 || vmcb->save.rsp != 0x210000
        || vmcb->save.cr3 != 0x3000)
        FAIL(41);
    if (tinycvirt_x86_vcpu_get_reg(&vcpu, TINYCVIRT_X86_REG_RIP)
            != 0x200000
        || tinycvirt_x86_vcpu_get_reg(&vcpu, TINYCVIRT_X86_REG_RSP)
            != 0x210000)
        FAIL(42);
    tinycvirt_x86_vcpu_set_reg(&vcpu, TINYCVIRT_X86_REG_RIP, 0x200100);
    tinycvirt_x86_vcpu_set_reg(&vcpu, TINYCVIRT_X86_REG_CR3, 0x4000);
    if (tinycvirt_x86_vcpu_get_reg(&vcpu, TINYCVIRT_X86_REG_RIP)
            != 0x200100
        || tinycvirt_x86_vcpu_get_reg(&vcpu, TINYCVIRT_X86_REG_CR3)
            != 0x4000)
        FAIL(43);
    vcpu.exit.instr_len = 2;
    tinycvirt_x86_vcpu_advance_rip(&vcpu);
    if (tinycvirt_x86_vcpu_get_reg(&vcpu, TINYCVIRT_X86_REG_RIP)
            != 0x200102)
        FAIL(44);

    /* injection staging, in the face's encoding */
    tinycvirt_x86_vcpu_inject_irq(&vcpu, 0x42);
    if (!vcpu.inject_pending
        || __tinycvirt_x86_svm_eventinj(vcpu.inject_info) != 0x80000042u)
        FAIL(45);
    tinycvirt_x86_vcpu_inject_exception(&vcpu, 14, 1, 0x1234);
    if (!vcpu.inject_pending || vcpu.inject_error != 0x1234
        || __tinycvirt_x86_svm_eventinj(vcpu.inject_info) != 0x80000B0Eu)
        FAIL(46);

    /* the pause / terminate flags the run loop consumes */
    tinycvirt_x86_vcpu_pause(&vcpu);
    if (!vcpu.pause)
        FAIL(47);
    tinycvirt_x86_vcpu_terminate(&vcpu);
    if (!vcpu.terminate)
        FAIL(48);

    tinycvirt_x86_vcpu_destroy(&vcpu);
    if (vcpu.created)
        FAIL(49);
    tinycvirt_x86_vm_destroy(&vm);
    if (vm.created)
        FAIL(50);

    /* a second create reuses the freed ASID space cleanly */
    rc = tinycvirt_x86_vm_create(&vm, hsave_page, pool, sizeof pool);
    if (rc != TINYCVIRT_OK || vm.svm_asid == 0)
        FAIL(51);
    tinycvirt_x86_vm_destroy(&vm);

    tinycplat_puts("VIRTSVM-OK\n");
    return 0;
}
