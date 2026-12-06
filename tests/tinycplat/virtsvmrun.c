/* The SVM launch loop of the unified x86 face, exercised
 * end to end on hardware (or nested) SVM: a long-mode guest
 * runs a short program that exits for CPUID, an I/O write, an
 * I/O read and a hypercall, with a pause / resume cycle on
 * the I/O write.  This payload runs only under the CI
 * carriers (tests/tinycplat/run_svm_launch.sh): the kernel
 * module carrier, which calls it at ring 0 on the runner
 * itself, and the bare-KVM carrier, which runs it as an L1
 * under the host KVM with SVM exposed.  Neither qemu TCG
 * (no SVM execution) nor an ordinary environment can run it,
 * and it is not part of the TCG suite.
 *
 * The guest's exits, in order, must be
 *   run 1: CPUID (forwarded), I/O write (forwarded, then the
 *          handler's pause takes effect: the run returns
 *          PAUSED with the write completed - the same point
 *          the VT-x loop stops at)
 *   run 2: I/O read (forwarded; the port model answers
 *          0xA5), VMMCALL (the handler terminates; the run
 *          returns TERMINATED)
 * and the guest's own writes prove each step landed: 0x5A at
 * marker A after the CPUID, 0xA5 at marker B from the I/O
 * read.  Layout, from this image's own base B (its 1 MiB
 * floor): the guest's RAM is B+0x100000..B+0x1F0000 and the
 * log page is B+0x1F0000, where the carrier reads it; the
 * return code is stored at the log page's first 8 bytes and
 * also returned from main.
 */
#include "tinycvirt.h"
#include "tinycvirt-sev.h"

extern void *memset(void *s, int c, unsigned long n);

static void copy_bytes(void *d, const void *s, unsigned long n)
{
    uint8_t *dd = (uint8_t *)d;
    const uint8_t *ss = (const uint8_t *)s;
    unsigned long i;
    for (i = 0; i < n; i++)
        dd[i] = ss[i];
}

static uint8_t pool[256 * 1024] __attribute__((aligned(4096)));
static uint8_t hsave_page[4096] __attribute__((aligned(4096)));
static uint8_t vmcb_page[4096] __attribute__((aligned(4096)));
static struct tinycvirt_x86_vm vm;
static struct tinycvirt_x86_vcpu vcpu;

/* ---- the log page ---------------------------------------- */

static char *log_base;
static unsigned long log_off;

static void log_ch(char c)
{
    if (log_off < 4000)
        log_base[16 + log_off++] = c;
}

static void log_s(const char *s)
{
    while (*s)
        log_ch(*s++);
}

static void log_x(unsigned long v)
{
    char buf[16];
    int i;
    for (i = 0; i < 16; i++) {
        buf[15 - i] = "0123456789ABCDEF"[v & 15];
        v >>= 4;
    }
    for (i = 0; i < 16; i++)
        log_ch(buf[i]);
}

static int fail(unsigned long code, const char *what)
{
    log_s("FAIL ");
    log_x(code);
    log_s(" ");
    log_s(what);
    log_s("\n");
    *(volatile unsigned long *)log_base = code;
    return (int)code;
}

/* ---- the guest ------------------------------------------- */

/* xor eax,eax; cpuid; mov rcx,A; mov byte [rcx],0x5A;
 * mov al,0x42; mov dx,0x501; out dx,al; in al,dx;
 * mov [rcx+1],al; vmmcall; hlt - with A patched to
 * guest_base+0x100 as a full 64-bit immediate (the guest
 * RAM can sit above 4 GiB, where a disp32 absolute
 * address would silently truncate) */
static uint8_t guest_image[] = {
    0x31, 0xC0,
    0x0F, 0xA2,
    0x48, 0xB9, 0, 0, 0, 0, 0, 0, 0, 0,
    0xC6, 0x01, 0x5A,
    0xB0, 0x42,
    0x66, 0xBA, 0x01, 0x05,
    0xEE,
    0xEC,
    0x88, 0x41, 0x01,
    0x0F, 0x01, 0xD9,
    0xF4
};
#define IMG_A_OFF 6

static int seen[8];
static unsigned long seen_basic[8];
static int nseen;
static int out_paused_once;

static enum tinycvirt_exit_decision
handler(struct tinycvirt_x86_vcpu *v, void *ctx)
{
    (void)ctx;
    if (nseen < 8) {
        seen[nseen] = (int)v->exit.reason;
        seen_basic[nseen] = v->exit.basic;
    }
    nseen++;
    switch (v->exit.reason) {
    case TINYCVIRT_EXIT_CPUID:
        return TINYCVIRT_EXIT_FORWARD;
    case TINYCVIRT_EXIT_IO:
        if (v->exit.io_is_in) {
            /* an IN is answered by the callback itself,
             * in the chain's wrapped shape: forward first
             * (the standard disposition completes the
             * exit and advances RIP), then write the
             * device value into the guest's AL, then
             * resume on the edited state */
            uint64_t rax;
            tinycvirt_x86_exit_forward(v);
            rax = tinycvirt_x86_vcpu_get_reg(v,
                                             TINYCVIRT_X86_REG_RAX);
            rax = (rax & ~0xFFull)
                | (v->exit.io_port == 0x501 ? 0xA5 : 0);
            tinycvirt_x86_vcpu_set_reg(v, TINYCVIRT_X86_REG_RAX,
                                       rax);
            return TINYCVIRT_EXIT_RESUME;
        }
        if (!out_paused_once) {
            out_paused_once = 1;
            tinycvirt_x86_vcpu_pause(v);
        }
        return TINYCVIRT_EXIT_FORWARD;
    case TINYCVIRT_EXIT_HYPERCALL:
        tinycvirt_x86_vcpu_terminate(v);
        return TINYCVIRT_EXIT_RESUME;
    default:
        tinycvirt_x86_vcpu_terminate(v);
        return TINYCVIRT_EXIT_RESUME;
    }
}

/* identity tables for the guest's own range: PML4 / PDPT /
 * PD pages at guest_base+0x70000.., one 1 GiB block of 2 MiB
 * pages containing guest_base */
static void build_guest_tables(unsigned long gbase)
{
    uint64_t *pml4 = (uint64_t *)(gbase + 0x70000);
    uint64_t *pdpt = (uint64_t *)(gbase + 0x71000);
    uint64_t *pd = (uint64_t *)(gbase + 0x72000);
    unsigned long block = gbase & ~0x3FFFFFFFul;
    int i;
    for (i = 0; i < 512; i++) {
        pml4[i] = 0;
        pdpt[i] = 0;
        pd[i] = 0;
    }
    pml4[(gbase >> 39) & 0x1FF] = (gbase + 0x71000) | 0x3;
    pdpt[(gbase >> 30) & 0x1FF] = (gbase + 0x72000) | 0x3;
    for (i = 0; i < 512; i++)
        pd[i] = (block + (unsigned long)i * 0x200000) | 0x83;
}

/* a minimal guest IDT, built in guest RAM and patched
 * into the VMCB after reset: the face loads the host's
 * IDTR into the guest, whose page tables do not map the
 * host's tables - the first guest exception would cascade
 * to a shutdown and hide its own cause.  With this IDT the
 * first exception lands here instead: the stub records
 * the vector and CR2 in guest RAM (readable from the host
 * side after the run) and halts, which exits to the
 * handler like any HLT. */
#define GUEST_IDT_OFF   0x73000
#define GUEST_STUB_OFF  0x74000
#define GUEST_BODY_OFF  0x74080
#define GUEST_CELL_OFF  0x75000

static void build_guest_idt(unsigned long gbase)
{
    uint8_t *idt = (uint8_t *)(gbase + GUEST_IDT_OFF);
    uint8_t *stub = (uint8_t *)(gbase + GUEST_STUB_OFF);
    uint8_t *body = (uint8_t *)(gbase + GUEST_BODY_OFF);
    uint32_t rel;
    int i, j;
    for (i = 0; i < 32 * 16; i++)
        idt[i] = 0;
    for (i = 0; i < 32; i++) {
        unsigned long s = gbase + GUEST_STUB_OFF + i * 4;
        uint8_t *g = idt + i * 16;
        g[0] = (uint8_t)s; g[1] = (uint8_t)(s >> 8);
        g[2] = 0x08; g[3] = 0;
        g[4] = 0; g[5] = 0x8E;
        g[6] = (uint8_t)(s >> 16); g[7] = (uint8_t)(s >> 24);
        g[8] = (uint8_t)(s >> 32); g[9] = (uint8_t)(s >> 40);
        g[10] = (uint8_t)(s >> 48); g[11] = (uint8_t)(s >> 56);
        stub[i * 4 + 0] = 0x6A;
        stub[i * 4 + 1] = (uint8_t)i;
        stub[i * 4 + 2] = 0xEB;
        stub[i * 4 + 3] = (uint8_t)(0x7C - i * 4);
    }
    /* body: pop rbx (vector); mov rax, cr2;
     * mov [rip+..], rbx (vector); mov [rip+..], rax (cr2);
     * mov rax, [rsp] (the exception's error code);
     * mov [rip+..], rax; hlt */
    j = 0;
    body[j++] = 0x5B;
    body[j++] = 0x0F; body[j++] = 0x20; body[j++] = 0xD0;
    body[j++] = 0x48; body[j++] = 0x89; body[j++] = 0x1D;
    rel = (uint32_t)((gbase + GUEST_CELL_OFF)
                     - (gbase + GUEST_BODY_OFF + j + 4));
    body[j++] = (uint8_t)rel; body[j++] = (uint8_t)(rel >> 8);
    body[j++] = (uint8_t)(rel >> 16); body[j++] = (uint8_t)(rel >> 24);
    body[j++] = 0x48; body[j++] = 0x89; body[j++] = 0x05;
    rel = (uint32_t)((gbase + GUEST_CELL_OFF + 8)
                     - (gbase + GUEST_BODY_OFF + j + 4));
    body[j++] = (uint8_t)rel; body[j++] = (uint8_t)(rel >> 8);
    body[j++] = (uint8_t)(rel >> 16); body[j++] = (uint8_t)(rel >> 24);
    body[j++] = 0x48; body[j++] = 0x8B; body[j++] = 0x04;
    body[j++] = 0x24;
    body[j++] = 0x48; body[j++] = 0x89; body[j++] = 0x05;
    rel = (uint32_t)((gbase + GUEST_CELL_OFF + 16)
                     - (gbase + GUEST_BODY_OFF + j + 4));
    body[j++] = (uint8_t)rel; body[j++] = (uint8_t)(rel >> 8);
    body[j++] = (uint8_t)(rel >> 16); body[j++] = (uint8_t)(rel >> 24);
    body[j++] = 0xF4;
    *(volatile unsigned long *)(gbase + GUEST_CELL_OFF)
        = ~0ul;   /* sentinel: no exception recorded */
    *(volatile unsigned long *)(gbase + GUEST_CELL_OFF + 8) = 0;
    *(volatile unsigned long *)(gbase + GUEST_CELL_OFF + 16) = 0;
}

int main(void)
{
    unsigned long anchor = (unsigned long)&pool;
    unsigned long base = anchor & ~0xFFFFFul;
    unsigned long gbase = base + 0x100000;
    const unsigned long ram_size = 0xF0000;
    uint64_t a64;
    int rc, rc1, rc2;

    log_base = (char *)(base + 0x1F0000);
    log_off = 0;
    *(volatile unsigned long *)log_base = 0xD1E5; /* running */
    log_s("VIRTSVMRUN start\n");

    a64 = gbase + 0x100;
    copy_bytes(guest_image + IMG_A_OFF, &a64, 8);
    copy_bytes((void *)gbase, guest_image, sizeof guest_image);
    build_guest_tables(gbase);

    rc = tinycvirt_x86_vm_create(&vm, hsave_page, pool, sizeof pool);
    if (rc != TINYCVIRT_OK)
        return fail(1, "vm_create");
    if (tinycvirt_x86_vm_backend(&vm) != TINYCVIRT_X86_BACKEND_SVM)
        return fail(2, "backend is not SVM");
    {
        unsigned long p;
        for (p = gbase; p < gbase + ram_size; p += 0x1000) {
            rc = tinycvirt_x86_vm_map(&vm, p, p,
                                      TINYCVIRT_X86_EPT_RWX
                                      | TINYCVIRT_X86_EPT_MT_WB);
            if (rc != TINYCVIRT_OK)
                return fail(3, "vm_map");
        }
        /* the face loads the guest GDTR with the library's
         * own table page; that page is a guest linear
         * address like any other, so the guest's delivery
         * machinery can only read it if the page is also
         * mapped in the nested tables - map it identity */
        p = (unsigned long)vm.gdt & ~0xFFFul;
        rc = tinycvirt_x86_vm_map(&vm, p, p,
                                  TINYCVIRT_X86_EPT_RWX
                                  | TINYCVIRT_X86_EPT_MT_WB);
        if (rc != TINYCVIRT_OK)
            return fail(3, "vm_map");
    }
    rc = tinycvirt_x86_vcpu_create(&vm, &vcpu, vmcb_page,
                                   gbase + 0x70000);
    if (rc != TINYCVIRT_OK)
        return fail(4, "vcpu_create");
    tinycvirt_x86_vcpu_reset(&vcpu, gbase, gbase + ram_size);
    build_guest_idt(gbase);
    {
        struct tinycvirt_amd_vmcb *cb =
            (struct tinycvirt_amd_vmcb *)vmcb_page;
        cb->save.idtr.base = gbase + GUEST_IDT_OFF;
        cb->save.idtr.limit = 32 * 16 - 1;
        /* the patched fields must be reloaded on entry */
        cb->control.clean = 0;
    }

    rc1 = tinycvirt_x86_vcpu_run(&vcpu, handler, 0);
    if (rc1 != TINYCVIRT_RUN_PAUSED) {
        int i;
        log_s("run1 rc=");
        log_x((unsigned long)(long)rc1);
        log_s(" exits=");
        log_x(vcpu.exits);
        log_s(" nseen=");
        log_x((unsigned long)nseen);
        for (i = 0; i < nseen && i < 8; i++) {
            log_s(" seen[");
            log_x((unsigned long)i);
            log_s("]=");
            log_x((unsigned long)seen[i]);
            log_s("/");
            log_x(seen_basic[i]);
        }
        log_s(" guest-exc vec=");
        log_x(*(volatile unsigned long *)(gbase + GUEST_CELL_OFF));
        log_s(" cr2=");
        log_x(*(volatile unsigned long *)(gbase + GUEST_CELL_OFF + 8));
        log_s(" err=");
        log_x(*(volatile unsigned long *)(gbase + GUEST_CELL_OFF + 16));
        log_s("\n");
        /* the VMCB as the failed entry left it: the fields
         * VMRUN validates, for the record */
        {
            struct tinycvirt_amd_vmcb *cb =
                (struct tinycvirt_amd_vmcb *)vmcb_page;
            log_s("vmcb exit=");
            log_x(cb->control.exit_code);
            log_s(" intinfo=");
            log_x(cb->control.exit_int_info);
            log_s(" intctl=");
            log_x(cb->control.int_ctl);
            log_s(" asid=");
            log_x(cb->control.guest_asid);
            log_s(" nctl=");
            log_x(cb->control.nested_ctl);
            log_s(" ncr3=");
            log_x(cb->control.nested_cr3);
            log_s("\nvmcb iopm=");
            log_x(cb->control.iopm_base_pa);
            log_s(" msrpm=");
            log_x(cb->control.msrpm_base_pa);
            log_s(" icpt=");
            log_x(cb->control.intercept);
            log_s(" efer=");
            log_x(cb->save.efer);
            log_s(" cr0=");
            log_x(cb->save.cr0);
            log_s(" cr4=");
            log_x(cb->save.cr4);
            log_s(" cr3=");
            log_x(cb->save.cr3);
            log_s("\nvmcb cs=");
            log_x(cb->save.cs.attrib);
            log_s("/");
            log_x(cb->save.cs.selector);
            log_s(" ss=");
            log_x(cb->save.ss.attrib);
            log_s(" tr=");
            log_x(cb->save.tr.attrib);
            log_s("/");
            log_x(cb->save.tr.base);
            log_s("/");
            log_x(cb->save.tr.limit);
            log_s(" ldtr=");
            log_x(cb->save.ldtr.attrib);
            log_s("\nvmcb gdtr=");
            log_x(cb->save.gdtr.base);
            log_s("/");
            log_x(cb->save.gdtr.limit);
            log_s(" idtr=");
            log_x(cb->save.idtr.base);
            log_s("/");
            log_x(cb->save.idtr.limit);
            log_s(" rip=");
            log_x(cb->save.rip);
            log_s(" rsp=");
            log_x(cb->save.rsp);
            log_s(" dr6=");
            log_x(cb->save.dr6);
            log_s(" dr7=");
            log_x(cb->save.dr7);
            log_s(" pat=");
            log_x(cb->save.g_pat);
            log_s(" cpl=");
            log_x(cb->save.cpl);
            log_s("\nvmcb fs=");
            log_x(cb->save.fs.attrib);
            log_s("/");
            log_x(cb->save.fs.base);
            log_s(" gs=");
            log_x(cb->save.gs.attrib);
            log_s("/");
            log_x(cb->save.gs.base);
            log_s(" kgb=");
            log_x(cb->save.kernel_gs_base);
            log_s(" star=");
            log_x(cb->save.star);
            log_s(" lstar=");
            log_x(cb->save.lstar);
            log_s("\nvmcb clean=");
            log_x(cb->control.clean);
            log_s(" tlb=");
            log_x(cb->control.tlb_control);
            log_s(" info1=");
            log_x(cb->control.exit_info_1);
            log_s(" info2=");
            log_x(cb->control.exit_info_2);
            log_s(" rax=");
            log_x(cb->save.rax);
            log_s(" rflags=");
            log_x(cb->save.rflags);
            log_s("\n");
        }
        return fail(5, "run 1 did not return PAUSED");
    }
    if (vcpu.exits != 2 || nseen != 2
        || seen[0] != TINYCVIRT_EXIT_CPUID
        || seen[1] != TINYCVIRT_EXIT_IO)
        return fail(6, "run 1 exit sequence");

    rc2 = tinycvirt_x86_vcpu_run(&vcpu, handler, 0);
    if (rc2 != TINYCVIRT_RUN_TERMINATED)
        return fail(7, "run 2 did not return TERMINATED");
    if (vcpu.exits != 4 || nseen != 4
        || seen[2] != TINYCVIRT_EXIT_IO
        || seen[3] != TINYCVIRT_EXIT_HYPERCALL)
        return fail(8, "run 2 exit sequence");
    if (*(volatile uint8_t *)(gbase + 0x100) != 0x5A)
        return fail(9, "marker A");
    if (*(volatile uint8_t *)(gbase + 0x101) != 0xA5)
        return fail(10, "marker B");

    tinycvirt_x86_vcpu_destroy(&vcpu);
    tinycvirt_x86_vm_destroy(&vm);
    log_s("VIRTSVMRUN-OK exits=");
    log_x(vcpu.exits);
    log_s("\n");
    *(volatile unsigned long *)log_base = 0;
    return 0;
}
