/* x86_64 VT-x entry-failure bisect vehicle (route B).
 *
 * A diagnostic twin of virtx86kvm.c: the guest code and the
 * exit callback are byte-identical, and main() performs the
 * layer-2 guest_run steps by hand (vm_create, the EPT span,
 * vcpu_create, vcpu_reset) so that, between the reset and
 * the run, it can
 *   - dump the VMCS guest state the layer assembled, and
 *   - apply exactly one field delta, selected at build
 *     time with -DVARIANT=n.
 * Each variant therefore answers one question: does this
 * single change to the assembled state let the first
 * VM-entry through?  The verdict line and the mailbox dump
 * use the payload's own codes, so a variant that passes
 * shows the full six-phase record, and one that does not
 * names the exit it ended on.  This file is a bisect tool,
 * not a gate: run_kvm_diag.sh runs every variant and the
 * reader compares the verdicts.
 *
 * Variants:
 *   0  baseline - no delta (reproduces the payload's run)
 *   1  EPT pointer: clear the accessed/dirty enable bit
 *   2  guest EFER := SCE|LME|LMA|NXE exactly
 *   3  guest CR4: clear LA57
 *   4  entry controls: clear "load IA32_EFER"
 *   5  guest CR0: clear NW and CD
 *   6  primary controls: deactivate secondary controls
 *      (EPT off - the guest runs on its own page tables)
 *   7  guest PAT := all write-back
 *   8  entry controls: clear "entry to SMM" (bit 3) - the
 *      caps this environment presents force it to 1
 *   9  entry controls: clear "deactivate dual-monitor" (4)
 *  10  entry controls: clear bit 1 (also forced by caps)
 *  11  entry controls: clear bit 12 (also forced by caps)
 *  12  entry controls := IA32E | load-EFER only (0x84),
 *      ignoring the caps' must-be-1 set entirely
 *  13  entry controls: clear "load PERF_GLOBAL_CTRL" (5)
 *  14  entry controls: clear "load IA32_BNDCFGS" (8)
 *  15  entry controls: clear "load debug controls" (0)
 *  16  guest CR4: clear VMXE
 *  17  entry controls: clear bits 3 and 4 together
 *  18  entry controls: clear "load IA32_PAT" (6)
 *  19  guest SMBASE := 0x30000 - the caps force the
 *      "entry to SMM" entry-control bit to 1, and the
 *      layer never writes the guest SMBASE field; if the
 *      entry check walks the SMM branch, a zero SMBASE
 *      may be the invalid field (clearing the control
 *      bit itself is refused by the provider's own launch
 *      gate, as variants 8/17 showed, so the SMM branch
 *      can only be tested from the state side)
 *  20  guest CR4: set CET - the caps likewise force the
 *      "load CET state" entry-control bit while the
 *      guest CR4 the layer assembles has CET clear
 *  21  mode control: drop the IA-32e entry bit (present
 *      in the legacy caps' must-be-1 set but not in the
 *      TRUE caps') and present a 32-bit code segment, so
 *      the entry is a protected-mode entry like the
 *      probe-era stub's.  The guest body is 64-bit code
 *      and cannot run sanely in that mode - the signal is
 *      only whether the first exit is still the entry
 *      failure (basic 33) or anything else, which splits
 *      the IA-32e-specific entry checks from the common
 *      set.  (If the provider's gate refuses the legacy
 *      must-be-1 change, the run ends E_STATE instead -
 *      that too is a datum about which caps form the
 *      gate enforces.)
 */
#include "tinycvirt.h"

#ifndef VARIANT
#define VARIANT 0
#endif

#define MAP_TOP   0x800000ul
#define RAM_BASE  0x400000ul
#define RAM_SIZE  0x100000ul
#define TEST_PAGE 0x600000ul
#define MAILBOX ((volatile uint64_t *)RAM_BASE)
#define IRQ_VECTOR 48

static struct tinycvirt_x86_vm vm;
static struct tinycvirt_x86_vcpu vcpu;
static uint8_t vmxon_page[4096] __attribute__((aligned(4096)));
static uint8_t vmcs_page[4096] __attribute__((aligned(4096)));
static uint8_t ept_pool[256 * 1024] __attribute__((aligned(4096)));

static volatile int guest_irq_seen;

/* ---------------- the guest (identical to virtx86kvm.c) --- */

static void guest_fail(uint64_t code)
{
    uint32_t a, b, c, d;
    MAILBOX[7] = code;
    tinycplat_cpuid(0x400000FF, 0, &a, &b, &c, &d);
    for (;;)
        ;
}

static int guest_irq_handler(int irq, struct tinycplat_regs *frame,
                             void *ctx)
{
    (void)frame; (void)ctx;
    guest_irq_seen = irq;
    return 0;
}

static int guest_exc_handler(enum tinycplat_exc_reason reason,
                             struct tinycplat_regs *frame, void *ctx)
{
    (void)ctx;
    MAILBOX[5] = (uint64_t)reason;
    MAILBOX[6] = frame->vector;
    return 0;
}

static void guest_main(void)
{
    uint32_t a, b, c, d;
    unsigned long guard;

    tinycplat_cpuid(0x40000001, 0x1111, &a, &b, &c, &d);
    if (a != 0x2222u || b != 0x3333u)
        guest_fail(31);
    MAILBOX[0] = 0x600D0001ul;

    tinycplat_irq_enable();
    tinycplat_cpuid(0x40000002, 0x2222, &a, &b, &c, &d);
    guard = 0;
    while (!guest_irq_seen) {
        if (++guard > 200000000ul)
            guest_fail(32);
    }
    if (guest_irq_seen != IRQ_VECTOR)
        guest_fail(33);
    MAILBOX[1] = 0x600D0002ul;

    tinycplat_cpuid(0x40000003, 0x3333, &a, &b, &c, &d);
    guard = 0;
    while (!MAILBOX[5]) {
        if (++guard > 200000000ul)
            guest_fail(34);
    }
    if (MAILBOX[5] != (uint64_t)TINYCPLAT_EXC_INVALID_OPCODE)
        guest_fail(35);
    if (MAILBOX[6] != 6)
        guest_fail(36);
    MAILBOX[2] = 0x600D0003ul;

    *(volatile uint64_t *)TEST_PAGE = 0xABCD000000000001ul;
    if (*(volatile uint64_t *)TEST_PAGE != 0xABCD000000000001ul)
        guest_fail(37);
    MAILBOX[3] = 0x600D0004ul;

    tinycplat_cpuid(1, 0, &a, &b, &c, &d);
    if (a != 0x5555u)
        guest_fail(38);
    if (!(c & (1u << 5)))
        guest_fail(39);
    MAILBOX[8] = 0x600D0005ul;

    tinycplat_cpuid(0x40000006, 0x6666, &a, &b, &c, &d);
    guest_fail(40);
}

/* ---------------- the hypervisor (identical callback) ----- */

static enum tinycvirt_exit_decision on_exit(
    struct tinycvirt_x86_vcpu *v, void *ctx)
{
    int fr;
    (void)ctx;
    MAILBOX[9] = (uint64_t)v->exit.reason;
    MAILBOX[10] = (uint64_t)v->exit.basic;
    MAILBOX[11]++;
    MAILBOX[12] = v->exit.guest_phys;
    MAILBOX[13] = v->exit.qualification;
    if (v->exit.reason == TINYCVIRT_EXIT_MMIO) {
        if (v->exit.guest_phys != TEST_PAGE)
            return TINYCVIRT_EXIT_TERMINATE;
        if (tinycvirt_x86_vm_map(&vm, TEST_PAGE, TEST_PAGE,
                                 TINYCVIRT_X86_EPT_RWX
                                 | TINYCVIRT_X86_EPT_MT_WB)
            != TINYCVIRT_OK)
            return TINYCVIRT_EXIT_TERMINATE;
        return TINYCVIRT_EXIT_RESUME;
    }
    if (v->exit.reason != TINYCVIRT_EXIT_CPUID)
        return TINYCVIRT_EXIT_TERMINATE;
    switch (v->regs.rax) {
    case 0x40000001:
        if (v->regs.rcx != 0x1111)
            return TINYCVIRT_EXIT_TERMINATE;
        v->regs.rax = 0x2222;
        v->regs.rbx = 0x3333;
        tinycvirt_x86_vcpu_advance_rip(v);
        return TINYCVIRT_EXIT_RESUME;
    case 0x40000002:
        if (v->regs.rcx != 0x2222)
            return TINYCVIRT_EXIT_TERMINATE;
        tinycvirt_x86_vcpu_inject_irq(v, IRQ_VECTOR);
        tinycvirt_x86_vcpu_advance_rip(v);
        return TINYCVIRT_EXIT_RESUME;
    case 0x40000003:
        if (v->regs.rcx != 0x3333)
            return TINYCVIRT_EXIT_TERMINATE;
        tinycvirt_x86_vcpu_inject_exception(v, 6, 0, 0);
        tinycvirt_x86_vcpu_advance_rip(v);
        return TINYCVIRT_EXIT_RESUME;
    case 1:
        fr = tinycvirt_x86_exit_forward(v);
        MAILBOX[4] = v->regs.rcx;
        if (fr != 0)
            return TINYCVIRT_EXIT_TERMINATE;
        v->regs.rax = 0x5555;
        return TINYCVIRT_EXIT_RESUME;
    case 0x40000006:
    case 0x400000FF:
        return TINYCVIRT_EXIT_TERMINATE;
    default:
        return TINYCVIRT_EXIT_TERMINATE;
    }
}

static void dump_mailbox(const char *tag, int run_rc,
                         unsigned long exits)
{
    int i;
    tinycplat_puts("mailbox-dump ");
    tinycplat_puts(tag);
    tinycplat_puts(" run_rc=");
    tinycplat_print_dec(run_rc);
    tinycplat_puts(" exits=");
    tinycplat_print_dec((long)exits);
    tinycplat_puts(" guest_irq_seen=");
    tinycplat_print_dec(guest_irq_seen);
    tinycplat_puts("\n");
    for (i = 0; i < 16; i++) {
        tinycplat_puts("  mbox[");
        tinycplat_print_dec(i);
        tinycplat_puts("]=");
        tinycplat_print_hex(MAILBOX[i]);
        tinycplat_puts("\n");
    }
}

/* ---------------- the diagnostic main --------------------- */

static uint64_t rd(unsigned long field)
{
    int st;
    return tinycvirt_x86_vmread(field, &st);
}

static void dump_field(const char *name, unsigned long field)
{
    tinycplat_puts("  vmcs ");
    tinycplat_puts(name);
    tinycplat_puts("=");
    tinycplat_print_hex(rd(field));
    tinycplat_puts("\n");
}

static void dump_vmcs(void)
{
    tinycplat_puts("vmcs-dump variant=");
    tinycplat_print_dec(VARIANT);
    tinycplat_puts("\n");
    dump_field("pin_ctls", 0x4000);
    dump_field("prim_ctls", 0x4002);
    dump_field("sec_ctls", 0x401E);
    dump_field("entry_ctls", 0x4012);
    dump_field("exit_ctls", 0x400C);
    dump_field("exc_bitmap", 0x4004);
    dump_field("cr3_target_count", 0x400A);
    dump_field("entry_msr_load_cnt", 0x4014);
    dump_field("exit_msr_store_cnt", 0x400E);
    dump_field("exit_msr_load_cnt", 0x4010);
    dump_field("eptp", 0x201A);
    dump_field("link_pointer", 0x2800);
    dump_field("guest_debugctl", 0x2802);
    dump_field("guest_pat", 0x2804);
    dump_field("guest_efer", 0x2806);
    dump_field("guest_cr0", 0x6800);
    dump_field("guest_cr3", 0x6802);
    dump_field("guest_cr4", 0x6804);
    dump_field("guest_cs_ar", 0x4816);
    dump_field("guest_ss_ar", 0x4818);
    dump_field("guest_tr_ar", 0x4822);
    dump_field("guest_tr_limit", 0x480E);
    dump_field("guest_gdtr_base", 0x6816);
    dump_field("guest_gdtr_limit", 0x4810);
    dump_field("guest_idtr_base", 0x6818);
    dump_field("guest_idtr_limit", 0x4812);
    dump_field("guest_dr7", 0x681A);
    dump_field("guest_rsp", 0x681C);
    dump_field("guest_rip", 0x681E);
    dump_field("guest_rflags", 0x6820);
    dump_field("guest_intr_state", 0x4824);
    dump_field("guest_activity", 0x4826);
    dump_field("guest_sysenter_esp", 0x6824);
    dump_field("guest_sysenter_eip", 0x6826);
    dump_field("guest_smbase", 0x4828);
    dump_field("guest_perf_global", 0x2808);
    dump_field("guest_bndcfgs", 0x2812);
    dump_field("guest_pending_dbg", 0x6822);
    dump_field("guest_es_sel", 0x0800);
    dump_field("guest_cs_sel", 0x0802);
    dump_field("guest_ss_sel", 0x0804);
    dump_field("guest_ds_sel", 0x0806);
    dump_field("guest_fs_sel", 0x0808);
    dump_field("guest_gs_sel", 0x080A);
    dump_field("guest_ldtr_sel", 0x080C);
    dump_field("guest_tr_sel", 0x080E);
    dump_field("guest_es_base", 0x6806);
    dump_field("guest_cs_base", 0x6808);
    dump_field("guest_ss_base", 0x680A);
    dump_field("guest_ds_base", 0x680C);
    dump_field("guest_fs_base", 0x680E);
    dump_field("guest_gs_base", 0x6810);
    dump_field("guest_ldtr_base", 0x6812);
    dump_field("guest_tr_base", 0x6814);
    dump_field("guest_es_limit", 0x4800);
    dump_field("guest_cs_limit", 0x4802);
    dump_field("guest_ss_limit", 0x4804);
    dump_field("guest_ds_limit", 0x4806);
    dump_field("guest_fs_limit", 0x4808);
    dump_field("guest_gs_limit", 0x480A);
    dump_field("guest_ldtr_limit", 0x480C);
    dump_field("guest_es_ar", 0x4814);
    dump_field("guest_ds_ar", 0x481A);
    dump_field("guest_fs_ar", 0x481C);
    dump_field("guest_gs_ar", 0x481E);
    dump_field("guest_ldtr_ar", 0x4820);
    dump_field("cr0_mask", 0x6000);
    dump_field("cr4_mask", 0x6002);
    dump_field("cr0_shadow", 0x6004);
    dump_field("cr4_shadow", 0x6006);
    dump_field("io_bitmap_a", 0x2000);
    dump_field("io_bitmap_b", 0x2002);
    dump_field("msr_bitmap", 0x2004);
    dump_field("host_cr3", 0x6C02);
    dump_field("host_rip", 0x6C16);
}

static void apply_variant(void)
{
    uint64_t v;
    switch (VARIANT) {
    case 1:
        v = rd(0x201A);
        tinycvirt_x86_vmwrite(0x201A, v & ~(1ull << 6));
        break;
    case 2:
        tinycvirt_x86_vmwrite(0x2806, 0xD01ull);
        break;
    case 3:
        v = rd(0x6804);
        tinycvirt_x86_vmwrite(0x6804, v & ~(1ull << 12));
        break;
    case 4:
        v = rd(0x4012);
        tinycvirt_x86_vmwrite(0x4012, v & ~(1ull << 7));
        break;
    case 5:
        v = rd(0x6800);
        tinycvirt_x86_vmwrite(0x6800,
                              v & ~((1ull << 29) | (1ull << 30)));
        break;
    case 6:
        v = rd(0x4002);
        tinycvirt_x86_vmwrite(0x4002, v & ~(1ull << 31));
        tinycvirt_x86_vmwrite(0x401E, 0);
        break;
    case 7:
        tinycvirt_x86_vmwrite(0x2804, 0x0606060606060606ull);
        break;
    case 8:
        v = rd(0x4012);
        tinycvirt_x86_vmwrite(0x4012, v & ~(1ull << 3));
        break;
    case 9:
        v = rd(0x4012);
        tinycvirt_x86_vmwrite(0x4012, v & ~(1ull << 4));
        break;
    case 10:
        v = rd(0x4012);
        tinycvirt_x86_vmwrite(0x4012, v & ~(1ull << 1));
        break;
    case 11:
        v = rd(0x4012);
        tinycvirt_x86_vmwrite(0x4012, v & ~(1ull << 12));
        break;
    case 12:
        tinycvirt_x86_vmwrite(0x4012, 0x84ull);
        break;
    case 13:
        v = rd(0x4012);
        tinycvirt_x86_vmwrite(0x4012, v & ~(1ull << 5));
        break;
    case 14:
        v = rd(0x4012);
        tinycvirt_x86_vmwrite(0x4012, v & ~(1ull << 8));
        break;
    case 15:
        v = rd(0x4012);
        tinycvirt_x86_vmwrite(0x4012, v & ~(1ull << 0));
        break;
    case 16:
        v = rd(0x6804);
        tinycvirt_x86_vmwrite(0x6804, v & ~(1ull << 13));
        break;
    case 17:
        v = rd(0x4012);
        tinycvirt_x86_vmwrite(0x4012, v & ~((1ull << 3) | (1ull << 4)));
        break;
    case 18:
        v = rd(0x4012);
        tinycvirt_x86_vmwrite(0x4012, v & ~(1ull << 6));
        break;
    case 19:
        tinycvirt_x86_vmwrite(0x4828, 0x30000ull);
        break;
    case 20:
        v = rd(0x6804);
        tinycvirt_x86_vmwrite(0x6804, v | (1ull << 23));
        break;
    case 21:
        v = rd(0x4012);
        tinycvirt_x86_vmwrite(0x4012, v & ~(1ull << 2));
        tinycvirt_x86_vmwrite(0x4816, 0xC09Bull);
        break;
    default:
        break;
    }
}

int main(void)
{
    struct tinycvirt_x86_vmx_caps caps;
    struct tinycplat_irq_options iopts;
    unsigned long off;
    int rc, i, verdict;

    tinycplat_console_bringup(0);

    rc = tinycvirt_x86_vmx_probe(&caps);
    if (rc != TINYCVIRT_OK)
        return 11;
    if (!caps.supported)
        return 12;
    tinycplat_puts("diag caps entry_msr=");
    tinycplat_print_hex(caps.entry_ctls);
    tinycplat_puts(" ept_vpid_cap=");
    tinycplat_print_hex(caps.ept_vpid_cap);
    tinycplat_puts(" basic=");
    tinycplat_print_hex(caps.basic);
    tinycplat_puts("\n");
    /* the raw control-capability MSRs as this environment
     * presents them to the payload: legacy and TRUE forms */
    tinycplat_puts("diag msr pinbased=");
    tinycplat_print_hex(tinycplat_rdmsr(0x481));
    tinycplat_puts(" true_pinbased=");
    tinycplat_print_hex(tinycplat_rdmsr(0x491));
    tinycplat_puts(" entry=");
    tinycplat_print_hex(tinycplat_rdmsr(0x484));
    tinycplat_puts(" true_entry=");
    tinycplat_print_hex(tinycplat_rdmsr(0x490));
    tinycplat_puts("\n");
    /* (IA32_VMX_TRUE_EXIT_CTLS, 0x493, is not read here:
     * the nested provider does not emulate it for the
     * payload - the read faults and takes the payload down
     * before any variant runs, as two CI samples showed.) */

    iopts.timer_hz = 0;
    iopts.controller = 0;
    iopts.enable_on_finish = 0;
    iopts.tick_fn = 0;
    iopts.tick_ctx = 0;
    if (tinycplat_irq_bringup(&iopts))
        return 13;
    if (tinycplat_irq_register(IRQ_VECTOR, guest_irq_handler, 0))
        return 14;
    tinycplat_exc_register(guest_exc_handler, 0);

    for (i = 0; i < 16; i++)
        MAILBOX[i] = 0;

    rc = tinycvirt_x86_vm_create(&vm, vmxon_page, ept_pool,
                                 sizeof ept_pool);
    if (rc != TINYCVIRT_OK)
        return 15;

    for (off = 0; off < MAP_TOP; off += 4096) {
        if (off == TEST_PAGE)
            continue;
        rc = tinycvirt_x86_vm_map(&vm, off, off,
                                  TINYCVIRT_X86_EPT_RWX
                                  | TINYCVIRT_X86_EPT_MT_WB);
        if (rc != TINYCVIRT_OK) {
            tinycplat_puts("diag map-fail off=");
            tinycplat_print_hex(off);
            tinycplat_puts(" rc=");
            tinycplat_print_dec(rc);
            tinycplat_puts("\n");
            return 16;
        }
    }
    /* the layer-2 window map, as guest_run performs it */
    for (off = 0; off < RAM_SIZE; off += 4096) {
        rc = tinycvirt_x86_vm_map(&vm, RAM_BASE + off,
                                  RAM_BASE + off,
                                  TINYCVIRT_X86_EPT_RWX
                                  | TINYCVIRT_X86_EPT_MT_WB);
        if (rc != TINYCVIRT_OK)
            return 16;
    }
    rc = tinycvirt_x86_vcpu_create(&vm, &vcpu, vmcs_page, 0);
    if (rc != TINYCVIRT_OK)
        return 17;

    tinycvirt_x86_vcpu_reset(&vcpu, (unsigned long)guest_main,
                             RAM_BASE + RAM_SIZE);
    dump_vmcs();
    apply_variant();
    if (VARIANT != 0) {
        tinycplat_puts("vmcs-dump after-delta\n");
        dump_field("entry_ctls", 0x4012);
        dump_field("prim_ctls", 0x4002);
        dump_field("sec_ctls", 0x401E);
        dump_field("eptp", 0x201A);
        dump_field("guest_efer", 0x2806);
        dump_field("guest_cr0", 0x6800);
        dump_field("guest_cr4", 0x6804);
        dump_field("guest_pat", 0x2804);
        dump_field("guest_smbase", 0x4828);
        dump_field("guest_cs_ar", 0x4816);
    }

    rc = tinycvirt_x86_vcpu_run(&vcpu, on_exit, 0);

    if (rc != TINYCVIRT_RUN_TERMINATED)
        verdict = 18;
    else if (MAILBOX[7])
        verdict = (int)MAILBOX[7];
    else if (MAILBOX[0] != 0x600D0001ul || MAILBOX[1] != 0x600D0002ul
             || MAILBOX[2] != 0x600D0003ul || MAILBOX[3] != 0x600D0004ul
             || MAILBOX[8] != 0x600D0005ul)
        verdict = 19;
    else if (!(MAILBOX[4] & (1u << 5)))
        verdict = 20;
    else if (vcpu.exits < 7)
        verdict = 21;
    else
        verdict = 0;

    tinycplat_puts("diag verdict variant=");
    tinycplat_print_dec(VARIANT);
    tinycplat_puts(" verdict=");
    tinycplat_print_dec(verdict);
    tinycplat_puts(" run_rc=");
    tinycplat_print_dec(rc);
    tinycplat_puts(" exits=");
    tinycplat_print_dec((long)vcpu.exits);
    tinycplat_puts("\n");
    dump_mailbox("diag", rc, vcpu.exits);
    return verdict;
}
