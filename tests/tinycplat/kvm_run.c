/* Bare-KVM carrier for the virtx86kvm payload: route B of
 * the VT-x verification ladder.
 *
 * A plain ioctl program in the kvm-unit-tests / KVM selftests
 * shape.  It creates one VM on /dev/kvm, recreates the x86
 * BIOS stub's machine contract in it (long mode, the stub's
 * identity page tables and GDT, the payload at its link base,
 * a stack with a return address), and runs the payload as the
 * guest.  qemu is nowhere in the path: no device model, no
 * CPU model, no intermediation beyond the host kernel's KVM
 * itself - and the guest CPUID is KVM's supported set passed
 * through, so the VMX the payload exercises (its own VMXON,
 * through KVM's nested VMX) is the CI machine's real VT-x.
 *
 * The devices the carrier itself answers are the ones the
 * stub contract and the platform library involve: the 16550
 * at 0x3F8 (bytes out are the serial log; the status
 * register always reports ready), the isa-debug-exit port
 * 0x501, whose write ends the run with the payload's own
 * result, exactly as under the stub - and the i8254 PIT
 * with its channel-2 gate and output on port 0x61, which
 * the platform's LAPIC calibration polls: the in-kernel
 * PIT does not carry port 0x61, so the timer lives here,
 * timed by the host clock.  The interrupt controllers and
 * the local APIC belong to KVM's in-kernel irqchip, as the
 * payload expects.
 *
 * Usage: kvm_run <payload.bin>
 * Exit:  0 = the payload exited through the debug port with
 *        result 0; 1 = the payload reported a nonzero result
 *        or the run broke (the log says which); 2 = usage or
 *        carrier setup failure (named on stderr).
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <linux/kvm.h>

#define RAM_SIZE   (32ul << 20)
#define LOAD_BASE  0x100000ul
#define PT_BASE    0x70000ul
#define GDT_BASE   0x600ul
#define TRAMP_BASE 0x500ul
#define STACK_TOP  0x1F0000ul

static uint8_t *ram;

static void die(const char *what)
{
    fprintf(stderr, "kvm-run: %s: %s\n", what, strerror(errno));
    exit(2);
}

static void put64(uint64_t addr, uint64_t v)
{
    memcpy(ram + addr, &v, 8);
}

static void put32(uint64_t addr, uint32_t v)
{
    memcpy(ram + addr, &v, 4);
}

/* the stub's page tables (tests/tinycplat/stubs/x86-stage2.S):
 * PML4 at 0x70000, PDPT at 0x71000, PD at 0x72000 identity-
 * mapping 0..8 MiB in 2 MiB pages, and a second PD at 0x73000
 * under PDPT[3] carrying the IOAPIC and local APIC pages */
static void build_page_tables(void)
{
    int i;
    put32(PT_BASE + 0x0000, 0x71003);          /* PML4[0] */
    put32(PT_BASE + 0x1000, 0x72003);          /* PDPT[0] */
    put32(PT_BASE + 0x1000 + 3 * 8, 0x73003);  /* PDPT[3] */
    for (i = 0; i < 4; i++)
        put64(PT_BASE + 0x2000 + (uint64_t)i * 8,
              0x83 + (uint64_t)i * 0x200000);
    put64(PT_BASE + 0x3000 + 502 * 8, 0xFEC00083);  /* IOAPIC */
    put64(PT_BASE + 0x3000 + 503 * 8, 0xFEE00083);  /* LAPIC  */
}

/* the stub's GDT, verbatim */
static void build_gdt(void)
{
    put64(GDT_BASE + 0x00, 0x0000000000000000ull);
    put64(GDT_BASE + 0x08, 0x00CF9A000000FFFFull);  /* 32-bit code */
    put64(GDT_BASE + 0x10, 0x00CF92000000FFFFull);  /* 32-bit data */
    put64(GDT_BASE + 0x18, 0x00AF9A000000FFFFull);  /* 64-bit code */
}

/* where the payload's entry "returns" to: out %eax, $0x501
 * (the debug-exit write the stub performs with the result),
 * then hlt as a backstop */
static void build_trampoline(void)
{
    static const uint8_t code[] = {
        0xBA, 0x01, 0x05, 0x00, 0x00,   /* mov $0x501, %edx */
        0xEF,                           /* out %eax, %dx    */
        0xF4                            /* hlt              */
    };
    memcpy(ram + TRAMP_BASE, code, sizeof code);
    put64(STACK_TOP - 8, TRAMP_BASE);   /* the return address */
}

/* ---- the i8254, carrier side --------------------------------
 * The platform library uses channel 0 (mode 3, with latch
 * reads) and channel 2 (mode 0: the LAPIC calibration loads
 * a 10 ms count and polls the channel's OUT pin on port
 * 0x61 bit 5).  Only those behaviours are modelled, against
 * the host's monotonic clock; channel 1 is inert storage. */
#define PIT_HZ 1193182ull

struct pit_channel {
    uint8_t  access;        /* 1 = lo, 2 = hi, 3 = lo/hi      */
    uint8_t  mode;
    uint8_t  write_hi_next; /* lo/hi write flip-flop          */
    uint8_t  read_hi_next;  /* lo/hi read flip-flop           */
    uint16_t reload;        /* last count written (0 = 65536) */
    uint16_t latched;       /* the latch command's snapshot   */
    int      latch_valid;
    int      loaded;        /* a count is in the counter      */
    uint64_t base_ticks;    /* ticks banked in past gate-high
                               segments (mode 0 freeze)       */
    uint64_t seg_start_ns;  /* when the current segment began */
};

static struct pit_channel pit[3];
static uint8_t port61;      /* stored bits (gate = bit 0)     */

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static int pit_gate(int c)
{
    return c == 2 ? (port61 & 1) : 1;
}

static uint64_t pit_elapsed_ticks(int c)
{
    struct pit_channel *ch = &pit[c];
    uint64_t ticks = ch->base_ticks;
    if (ch->loaded && pit_gate(c))
        ticks += (now_ns() - ch->seg_start_ns) * PIT_HZ / 1000000000ull;
    return ticks;
}

static uint32_t pit_full_count(int c)
{
    return pit[c].reload ? pit[c].reload : 65536;
}

static int pit_out(int c)
{
    struct pit_channel *ch = &pit[c];
    if (!ch->loaded)
        return ch->mode == 0 ? 0 : 1;
    if (ch->mode == 0)
        return pit_elapsed_ticks(c) >= pit_full_count(c);
    return 1;                       /* mode 3 output: a square
                                       wave the payload never
                                       polls (its pin is IRQ0) */
}

static uint16_t pit_current_count(int c)
{
    struct pit_channel *ch = &pit[c];
    uint64_t el;
    if (!ch->loaded)
        return 0;
    el = pit_elapsed_ticks(c);
    if (ch->mode == 0) {
        if (el >= pit_full_count(c))
            return 0;
        return (uint16_t)(pit_full_count(c) - el);
    }
    return (uint16_t)(pit_full_count(c) - (el % pit_full_count(c)));
}

static void pit_load_count(int c, uint16_t v)
{
    struct pit_channel *ch = &pit[c];
    ch->reload = v;
    ch->loaded = 1;
    ch->base_ticks = 0;
    ch->seg_start_ns = now_ns();
    ch->latch_valid = 0;
    ch->read_hi_next = 0;
}

static void pit_port_write(unsigned port, uint8_t v)
{
    if (port == 0x61) {
        int was = port61 & 1;
        port61 = v;
        if (pit[2].loaded) {
            if (!was && (v & 1))
                pit[2].seg_start_ns = now_ns();
            else if (was && !(v & 1))
                pit[2].base_ticks +=
                    (now_ns() - pit[2].seg_start_ns) * PIT_HZ
                    / 1000000000ull;
        }
        return;
    }
    if (port == 0x43) {
        int c = (v >> 6) & 3;
        int access = (v >> 4) & 3;
        struct pit_channel *ch;
        if (c == 3)
            return;                 /* read-back command: unused */
        ch = &pit[c];
        if (access == 0) {          /* latch this channel */
            ch->latched = pit_current_count(c);
            ch->latch_valid = 1;
            ch->read_hi_next = 0;
            return;
        }
        ch->access = (uint8_t)access;
        ch->mode = (v >> 1) & 7;
        if (ch->mode > 5)
            ch->mode -= 4;          /* modes 6/7 alias 2/3 */
        ch->write_hi_next = 0;
        ch->read_hi_next = 0;
        return;
    }
    /* data ports 0x40..0x42 */
    {
        int c = (int)(port - 0x40);
        struct pit_channel *ch = &pit[c];
        static uint8_t lo_hold[3];
        if (ch->access == 1) {
            pit_load_count(c, v);
        } else if (ch->access == 2) {
            pit_load_count(c, (uint16_t)(v << 8));
        } else {
            if (!ch->write_hi_next) {
                lo_hold[c] = v;
                ch->write_hi_next = 1;
            } else {
                ch->write_hi_next = 0;
                pit_load_count(c, (uint16_t)(lo_hold[c] | (v << 8)));
            }
        }
    }
}

static uint8_t pit_port_read(unsigned port)
{
    if (port == 0x61) {
        uint8_t refresh = (uint8_t)((now_ns() / 15000ull) & 1);
        return (uint8_t)((port61 & 0x03) | (refresh << 4)
                         | (pit_out(2) ? 0x20 : 0));
    }
    if (port >= 0x40 && port <= 0x42) {
        int c = (int)(port - 0x40);
        struct pit_channel *ch = &pit[c];
        uint16_t val = ch->latch_valid ? ch->latched
                                       : pit_current_count(c);
        if (ch->access == 1)
            return (uint8_t)(val & 0xFF);
        if (ch->access == 2)
            return (uint8_t)(val >> 8);
        if (!ch->read_hi_next) {
            ch->read_hi_next = 1;
            return (uint8_t)(val & 0xFF);
        }
        ch->read_hi_next = 0;
        ch->latch_valid = 0;        /* a completed lo/hi read
                                       releases the latch */
        return (uint8_t)(val >> 8);
    }
    return 0;
}

/* the vCPU's state at a dead end: where the guest actually
 * was when it stopped, for the log */
static void dump_state(int vcpu)
{
    struct kvm_regs r;
    struct kvm_sregs s;
    if (ioctl(vcpu, KVM_GET_REGS, &r) == 0 && ioctl(vcpu, KVM_GET_SREGS, &s) == 0)
        fprintf(stderr, "kvm-run: state: rip=0x%llx rsp=0x%llx "
                "rflags=0x%llx cr0=0x%llx cr2=0x%llx cr3=0x%llx "
                "cr4=0x%llx efer=0x%llx cs=0x%x ss=0x%x tr=0x%x "
                "idt.limit=0x%x gdt.limit=0x%x\n",
                (unsigned long long)r.rip, (unsigned long long)r.rsp,
                (unsigned long long)r.rflags,
                (unsigned long long)s.cr0, (unsigned long long)s.cr2,
                (unsigned long long)s.cr3, (unsigned long long)s.cr4,
                (unsigned long long)s.efer,
                s.cs.selector, s.ss.selector, s.tr.selector,
                s.idt.limit, s.gdt.limit);
}

static void seg(struct kvm_segment *s, uint16_t selector, uint8_t type,
                uint8_t present, uint8_t dpl, uint8_t db, uint8_t is_code_seg,
                uint8_t l, uint8_t g)
{
    memset(s, 0, sizeof *s);
    s->base = 0;
    s->limit = 0xFFFFFFFFu;
    s->selector = selector;
    s->type = type;
    s->present = present;
    s->dpl = dpl;
    s->db = db;
    s->s = 1;
    s->l = l;
    s->g = g;
    (void)is_code_seg;
}

int main(int argc, char **argv)
{
    int kvm, vm, vcpu, run_size, i;
    struct kvm_userspace_memory_region region;
    struct kvm_sregs sregs;
    struct kvm_regs regs;
    struct kvm_run *run;
    FILE *f;
    long fsize;
    int done = 0, payload_rc = -1;
    uint8_t lcr = 0;                    /* serial LCR (DLAB)  */

    if (argc != 2) {
        fprintf(stderr, "usage: kvm_run <payload.bin>\n");
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (!f)
        die("open payload");
    fseek(f, 0, SEEK_END);
    fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsize <= 0 || LOAD_BASE + (uint64_t)fsize > RAM_SIZE) {
        fprintf(stderr, "kvm-run: payload size %ld out of range\n", fsize);
        return 2;
    }

    kvm = open("/dev/kvm", O_RDWR);
    if (kvm < 0)
        die("open /dev/kvm");
    if (ioctl(kvm, KVM_GET_API_VERSION, 0) != 12) {
        fprintf(stderr, "kvm-run: KVM API version is not 12\n");
        return 2;
    }
    vm = ioctl(kvm, KVM_CREATE_VM, 0ul);
    if (vm < 0)
        die("KVM_CREATE_VM");
    if (ioctl(vm, KVM_CREATE_IRQCHIP, 0) < 0)
        die("KVM_CREATE_IRQCHIP");
    /* no in-kernel PIT: the carrier's own i8254 answers
     * ports 0x40-0x43 and 0x61 (see above) */

    ram = mmap(NULL, RAM_SIZE, PROT_READ | PROT_WRITE,
               MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (ram == MAP_FAILED)
        die("mmap guest RAM");
    memset(ram, 0, RAM_SIZE);
    if (fread(ram + LOAD_BASE, 1, (size_t)fsize, f) != (size_t)fsize)
        die("read payload");
    fclose(f);
    build_page_tables();
    build_gdt();
    build_trampoline();

    memset(&region, 0, sizeof region);
    region.slot = 0;
    region.guest_phys_addr = 0;
    region.memory_size = RAM_SIZE;
    region.userspace_addr = (uint64_t)(uintptr_t)ram;
    if (ioctl(vm, KVM_SET_USER_MEMORY_REGION, &region) < 0)
        die("KVM_SET_USER_MEMORY_REGION");

    vcpu = ioctl(vm, KVM_CREATE_VCPU, 0ul);
    if (vcpu < 0)
        die("KVM_CREATE_VCPU");

    /* the guest CPUID is the host KVM's supported set, passed
     * through untouched: on a nested-capable host that set
     * carries the VMX bit, which is what lets the payload's
     * own VMXON run on the machine's real VT-x */
    {
        struct kvm_cpuid2 *cpuid;
        int nent = 256;
        cpuid = calloc(1, sizeof *cpuid
                       + (size_t)nent * sizeof(struct kvm_cpuid_entry2));
        if (!cpuid)
            die("calloc cpuid");
        cpuid->nent = (uint32_t)nent;
        if (ioctl(kvm, KVM_GET_SUPPORTED_CPUID, cpuid) < 0)
            die("KVM_GET_SUPPORTED_CPUID");
        if (ioctl(vcpu, KVM_SET_CPUID2, cpuid) < 0)
            die("KVM_SET_CPUID2");
        free(cpuid);
    }

    /* the guest's IA32_FEATURE_CONTROL: KVM leaves it at 0
     * (unlocked, VMXON disabled) unless the carrier sets it,
     * and its nested VMXON emulation refuses VMXON while the
     * enable bit is clear - the same value the host itself
     * reports for the runner (lock | enable VMXON outside
     * SMX), set the way every VMM sets it for a VMX guest */
    {
        struct kvm_msrs *msrs;
        msrs = calloc(1, sizeof *msrs + sizeof(struct kvm_msr_entry));
        if (!msrs)
            die("calloc msrs");
        msrs->nmsrs = 1;
        msrs->entries[0].index = 0x3A;  /* IA32_FEATURE_CONTROL */
        msrs->entries[0].data = 0x5;
        if (ioctl(vcpu, KVM_SET_MSRS, msrs) != 1)
            die("KVM_SET_MSRS IA32_FEATURE_CONTROL");
        free(msrs);
    }

    run_size = ioctl(kvm, KVM_GET_VCPU_MMAP_SIZE, 0);
    if (run_size < 0)
        die("KVM_GET_VCPU_MMAP_SIZE");
    run = mmap(NULL, (size_t)run_size, PROT_READ | PROT_WRITE,
               MAP_SHARED, vcpu, 0);
    if (run == MAP_FAILED)
        die("mmap kvm_run");

    if (ioctl(vcpu, KVM_GET_SREGS, &sregs) < 0)
        die("KVM_GET_SREGS");
    sregs.cr0 |= 0x80000001ul;              /* PG | PE (stub parity) */
    sregs.cr3 = PT_BASE;
    sregs.cr4 |= 0x20ul;                    /* PAE */
    sregs.efer |= 0x500ul;                  /* LME | LMA */
    sregs.gdt.base = GDT_BASE;
    sregs.gdt.limit = 0x1F;
    seg(&sregs.cs, 0x18, 0xA, 1, 0, 0, 1, 1, 1);   /* 64-bit code */
    seg(&sregs.ds, 0x10, 0x2, 1, 0, 1, 0, 0, 1);
    seg(&sregs.es, 0x10, 0x2, 1, 0, 1, 0, 0, 1);
    seg(&sregs.ss, 0x10, 0x2, 1, 0, 1, 0, 0, 1);
    seg(&sregs.fs, 0x10, 0x2, 1, 0, 1, 0, 0, 1);
    seg(&sregs.gs, 0x10, 0x2, 1, 0, 1, 0, 0, 1);
    if (ioctl(vcpu, KVM_SET_SREGS, &sregs) < 0)
        die("KVM_SET_SREGS");

    memset(&regs, 0, sizeof regs);
    regs.rip = LOAD_BASE;
    regs.rsp = STACK_TOP - 8;              /* return addr in place */
    regs.rflags = 0x2;
    if (ioctl(vcpu, KVM_SET_REGS, &regs) < 0)
        die("KVM_SET_REGS");

    fprintf(stderr, "kvm-run: guest running (payload %ld bytes at "
            "0x%lx, nested VMX via host KVM)\n", fsize, LOAD_BASE);
    while (!done) {
        if (ioctl(vcpu, KVM_RUN, 0) < 0) {
            if (errno == EINTR)
                continue;
            fprintf(stderr, "kvm-run: KVM_RUN: %s\n", strerror(errno));
            return 1;
        }
        switch (run->exit_reason) {
        case KVM_EXIT_IO: {
            uint8_t *data = (uint8_t *)run + run->io.data_offset;
            unsigned port = run->io.port;
            unsigned n = run->io.count;
            unsigned size = run->io.size;
            if (port == 0x501 && run->io.direction == KVM_EXIT_IO_OUT) {
                uint32_t v = 0;
                memcpy(&v, data, size <= 4 ? size : 4);
                payload_rc = (int)v;
                done = 1;
                break;
            }
            if (port >= 0x3F8 && port <= 0x3FF) {
                unsigned reg = port - 0x3F8;
                if (run->io.direction == KVM_EXIT_IO_OUT) {
                    for (i = 0; i < (int)(n * size); i++) {
                        uint8_t b = data[i];
                        if (reg == 3)
                            lcr = b;
                        else if (reg == 0 && !(lcr & 0x80)) {
                            putchar(b);
                            fflush(stdout);
                        }
                    }
                } else {
                    for (i = 0; i < (int)(n * size); i++) {
                        uint8_t b = 0;
                        if (reg == 5)
                            b = 0x60;   /* LSR: THRE | TEMT */
                        else if (reg == 2)
                            b = 0x01;   /* IIR: none pending */
                        data[i] = b;
                    }
                }
                break;
            }
            if ((port >= 0x40 && port <= 0x43) || port == 0x61) {
                unsigned k;
                for (k = 0; k < n * size; k++) {
                    if (run->io.direction == KVM_EXIT_IO_OUT)
                        pit_port_write(port, data[k]);
                    else
                        data[k] = pit_port_read(port);
                }
                break;
            }
            /* any other port: report each (port, direction)
             * once - a guest polling an unmodelled register
             * must not be able to flood the log - and answer
             * with zeroes */
            {
                static uint32_t reported[64];
                static int nreported;
                uint32_t key = (port << 1)
                    | (run->io.direction == KVM_EXIT_IO_OUT ? 1u : 0u);
                int seen = 0, k;
                for (k = 0; k < nreported; k++)
                    if (reported[k] == key)
                        seen = 1;
                if (!seen) {
                    if (nreported < 64)
                        reported[nreported++] = key;
                    fprintf(stderr, "kvm-run: unhandled IO %s port "
                            "0x%x size %u count %u (answered with "
                            "zeroes; further repeats not logged)\n",
                            run->io.direction == KVM_EXIT_IO_OUT
                                ? "out" : "in",
                            port, size, n);
                }
            }
            if (run->io.direction == KVM_EXIT_IO_IN)
                memset(data, 0, (size_t)n * size);
            break;
        }
        case KVM_EXIT_MMIO:
            fprintf(stderr, "kvm-run: unhandled MMIO %s at 0x%llx "
                    "len %u\n",
                    run->mmio.is_write ? "write" : "read",
                    (unsigned long long)run->mmio.phys_addr,
                    run->mmio.len);
            return 1;
        case KVM_EXIT_HLT:
            fprintf(stderr, "kvm-run: guest halted without the "
                    "debug-exit write\n");
            return 1;
        case KVM_EXIT_FAIL_ENTRY:
            fprintf(stderr, "kvm-run: entry failed, hardware "
                    "reason 0x%llx\n",
                    (unsigned long long)
                    run->fail_entry.hardware_entry_failure_reason);
            dump_state(vcpu);
            return 1;
        case KVM_EXIT_INTERNAL_ERROR:
            fprintf(stderr, "kvm-run: internal error, suberror %u\n",
                    run->internal.suberror);
            return 1;
        case KVM_EXIT_SHUTDOWN:
            fprintf(stderr, "kvm-run: guest shutdown (triple fault)\n");
            dump_state(vcpu);
            return 1;
        default:
            fprintf(stderr, "kvm-run: unhandled exit reason %u\n",
                    run->exit_reason);
            return 1;
        }
    }
    fprintf(stderr, "kvm-run: payload exited through the debug "
            "port with result %d\n", payload_rc);
    return payload_rc == 0 ? 0 : 1;
}
