/* tinycplat.h - platform library for cpu-only (flat) targets.
 *
 * The user-facing surface of libtinycplat.a.  A flat program is
 * plain C from top to bottom: every machine operation it may need
 * is a C function in this header, and every place where the
 * hardware hands control to the program (interrupt, exception,
 * trap) enters through library assembly glue that packs the
 * machine state into a C struct and calls a registered C callback.
 * The user writes no assembly, no entry stub and no raw
 * register save/restore code.
 *
 * The interface is organised in two layers (the platform library
 * layering rule):
 *
 *   Layer 1 (machine layer) is the complete C translation of the
 *   assembly / register operations of the architecture: one C
 *   function per operation, nothing left out.  Flexibility lives
 *   here.
 *
 *   Layer 2 (convenience layer) integrates multi-step flows on
 *   top of layer 1 only - vector table + interrupt controller +
 *   periodic timer tick in one bring-up call, a ready console, and
 *   so on.  A convenience function is implemented exclusively
 *   with layer 1 calls, has no capability layer 1 lacks, and
 *   takes its defaults from an options struct whose fields the
 *   caller may override one by one.
 *
 *   The two layers interleave: they share the one state object
 *   (struct tinycplat_state, fully public below).  The convenience
 *   layer keeps no private shadow state; every intermediate result
 *   of a convenience flow lands in the shared state, a convenience
 *   function reads the current state on entry, never redoes a
 *   step that is already done and never overwrites a value the
 *   user changed through layer 1.  A flow may be started with the
 *   convenience layer, adjusted in the middle through layer 1 and
 *   handed back to the convenience layer to finish.
 *
 * Between the layers sits the dispatch surface: the handler
 * registration functions and the frame / reason types the
 * callbacks receive.  A callback's only decision channels are its
 * return value and the frame fields it rewrites; the glue
 * restores exactly the (possibly edited) frame.
 *
 * Architecture selection: exactly one of TINYCPLAT_ARCH_X86_64,
 * TINYCPLAT_ARCH_AARCH64, TINYCPLAT_ARCH_RISCV64 is defined,
 * from the compiler's own target macros.
 */
#ifndef TINYCPLAT_H
#define TINYCPLAT_H

#include <stdint.h>
#include <stddef.h>

#if defined(__x86_64__)
# define TINYCPLAT_ARCH_X86_64 1
#elif defined(__aarch64__)
# define TINYCPLAT_ARCH_AARCH64 1
#elif defined(__riscv) && __riscv_xlen == 64
# define TINYCPLAT_ARCH_RISCV64 1
#else
# error "tinycplat.h: not a supported cpu-only target architecture"
#endif

/* ------------------------------------------------------------------ */
/* Dispatch surface: frames, reasons, handler types                    */
/* ------------------------------------------------------------------ */

/* The machine state of the interrupted context, packed by the
 * library glue.  Field order is the stack order the glue builds;
 * the fields are named one by one per architecture.  A handler
 * may rewrite any field; the glue restores the edited values.
 * The program-counter field (rip / elr / epc) is always the
 * resume address: for a breakpoint exception it already points
 * past the breakpoint instruction on every architecture. */
#if defined(TINYCPLAT_ARCH_X86_64)
struct tinycplat_regs {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rdi, rsi, rbp, rbx, rdx, rcx, rax;
    uint64_t fault_addr;  /* CR2 for #PF, 0 for other vectors */
    uint64_t vector;      /* interrupt / exception vector */
    uint64_t error;       /* hardware error code, 0 when none */
    uint64_t rip, cs, rflags, rsp, ss;
};
#elif defined(TINYCPLAT_ARCH_AARCH64)
struct tinycplat_regs {
    uint64_t x[31];       /* x0 .. x30 */
    uint64_t sp;          /* SP_EL1 of the interrupted context */
    uint64_t elr;         /* resume address */
    uint64_t spsr;
    uint64_t esr;         /* raw ESR_EL1 (exception syndrome) */
    uint64_t far;         /* raw FAR_EL1 (fault address) */
};
#elif defined(TINYCPLAT_ARCH_RISCV64)
struct tinycplat_regs {
    uint64_t ra, sp, gp, tp;
    uint64_t t0, t1, t2;
    uint64_t s0, s1;
    uint64_t a0, a1, a2, a3, a4, a5, a6, a7;
    uint64_t s2, s3, s4, s5, s6, s7, s8, s9, s10, s11;
    uint64_t t3, t4, t5, t6;
    uint64_t epc;         /* resume address */
    uint64_t cause;       /* raw mcause */
    uint64_t tval;        /* raw mtval */
    uint64_t status;      /* raw mstatus */
};
#endif

/* Unified exception reasons.  The architecture's raw code is
 * always preserved in the frame (x86: vector + error; aarch64:
 * esr; riscv64: cause + tval); this enum is the decoded form the
 * exception callback receives. */
enum tinycplat_exc_reason {
    TINYCPLAT_EXC_UNKNOWN = 0,
    TINYCPLAT_EXC_DIVIDE_ERROR,
    TINYCPLAT_EXC_DEBUG,
    TINYCPLAT_EXC_BREAKPOINT,
    TINYCPLAT_EXC_OVERFLOW,
    TINYCPLAT_EXC_BOUND_RANGE,
    TINYCPLAT_EXC_INVALID_OPCODE,
    TINYCPLAT_EXC_DEVICE_NOT_AVAILABLE,
    TINYCPLAT_EXC_DOUBLE_FAULT,
    TINYCPLAT_EXC_SEGMENT_NOT_PRESENT,
    TINYCPLAT_EXC_STACK_FAULT,
    TINYCPLAT_EXC_GENERAL_PROTECTION,
    TINYCPLAT_EXC_PAGE_FAULT,
    TINYCPLAT_EXC_FPU_ERROR,
    TINYCPLAT_EXC_ALIGNMENT_CHECK,
    TINYCPLAT_EXC_MACHINE_CHECK,
    TINYCPLAT_EXC_SIMD_FP,
    TINYCPLAT_EXC_INSTRUCTION_ABORT,
    TINYCPLAT_EXC_DATA_ABORT,
    TINYCPLAT_EXC_MISALIGNED,
    TINYCPLAT_EXC_ILLEGAL_INSTRUCTION,
    TINYCPLAT_EXC_SYSCALL,
    TINYCPLAT_EXC_SERROR
};

/* IRQ handler: return 0 = handled (the dispatcher completes the
 * interrupt with the controller and the glue restores the frame);
 * nonzero = not handled: the interrupt is recorded by number in
 * the shared state and still completed (an uncompleted interrupt
 * would wedge the controller). */
typedef int (*tinycplat_irq_handler)(int irq, struct tinycplat_regs *frame,
                                     void *ctx);
/* Exception handler: return 0 = handled, resume with the
 * (possibly edited) frame; nonzero = default disposition:
 * register dump on the serial console, then halt. */
typedef int (*tinycplat_exc_handler)(enum tinycplat_exc_reason reason,
                                     struct tinycplat_regs *frame,
                                     void *ctx);

/* IRQ numbers are controller numbers, per architecture:
 *   x86_64:  0..15 ISA IRQs; TINYCPLAT_IRQ_TIMER is the PIT
 *            channel (0); the local APIC timer is 240.
 *   aarch64: GIC interrupt ids; the generic timer (PPI) is 30.
 *   riscv64: PLIC source ids for external interrupts; local
 *            interrupts are 0x1000 + cause code (timer = 0x1007).
 */
#if defined(TINYCPLAT_ARCH_X86_64)
# define TINYCPLAT_IRQ_TIMER 0
# define TINYCPLAT_IRQ_LAPIC_TIMER 240
#elif defined(TINYCPLAT_ARCH_AARCH64)
# define TINYCPLAT_IRQ_TIMER 30
#elif defined(TINYCPLAT_ARCH_RISCV64)
# define TINYCPLAT_IRQ_TIMER 0x1007
# define TINYCPLAT_IRQ_MSOFTWARE 0x1003
#endif

/* ------------------------------------------------------------------ */
/* Shared state: the one object both layers work on                    */
/* ------------------------------------------------------------------ */

#define TINYCPLAT_F_VECTORS    0x01 /* vector table built+installed */
#define TINYCPLAT_F_CONTROLLER 0x02 /* interrupt controller ready   */
#define TINYCPLAT_F_TIMER      0x04 /* periodic tick running        */
#define TINYCPLAT_F_SERIAL     0x08 /* serial port initialised      */
#define TINYCPLAT_F_IRQ_ON     0x10 /* interrupts globally enabled  */

#define TINYCPLAT_IRQ_SLOTS 64

struct tinycplat_irq_slot {
    int irq;
    tinycplat_irq_handler fn;
    void *ctx;
};

struct tinycplat_state {
    unsigned flags;               /* TINYCPLAT_F_* */
    /* timer */
    unsigned timer_hz;            /* configured tick rate */
    unsigned timer_divisor;       /* hardware divisor in use */
    volatile unsigned long tick_count;
    tinycplat_irq_handler tick_fn; /* user tick callback, may be 0 */
    void *tick_ctx;
    /* dispatch tables */
    struct tinycplat_irq_slot irqs[TINYCPLAT_IRQ_SLOTS];
    tinycplat_exc_handler exc_fn;
    void *exc_ctx;
    /* accounting */
    unsigned long unhandled_irqs;
    int last_unhandled_irq;
    unsigned long exc_count;
    /* device addresses in use (layer 1 may move them) */
    unsigned long serial_base;
    unsigned long ctrl_base;      /* PIC io base / GICD / CLINT */
    unsigned long ctrl_base2;     /* LAPIC base / GICC / PLIC */
    /* per-architecture scratch, public like everything else */
    unsigned long arch[8];
};

/* The one shared state object.  Both layers read and write it;
 * nothing about the library's progress lives anywhere else. */
extern struct tinycplat_state tinycplat_state;
struct tinycplat_state *tinycplat_get_state(void);

/* Registration (dispatch surface).  Registering replaces any
 * handler already registered for the same irq.  Returns 0, or
 * -1 when the registration table is full. */
int tinycplat_irq_register(int irq, tinycplat_irq_handler fn, void *ctx);
int tinycplat_irq_unregister(int irq);
tinycplat_irq_handler tinycplat_irq_lookup(int irq, void **ctx_out);
void tinycplat_exc_register(tinycplat_exc_handler fn, void *ctx);

/* ------------------------------------------------------------------ */
/* Boot handoff: the one structure every entry variant fills           */
/* ------------------------------------------------------------------ */

/* How a flat image learns what its loader knew.  The loading
 * contract lets the loader pass one pointer as the entry's
 * first argument: the address of a struct tinycplat_bootinfo
 * the loader filled in before the jump, or 0 when it has
 * nothing to pass.  The start shim captures the argument after
 * clearing .bss, and the access functions below validate it
 * (magic + version) before handing it out - a loader that
 * enters with an unrelated value in the argument register
 * (the aarch64 -kernel path arrives with the DTB pointer
 * there, the riscv64 path with the hart id) simply reads as
 * "no handoff", never as a false one.
 *
 * The structure is one shape for every entry variant: a
 * variant fills the fields its firmware can supply and leaves
 * the rest zero with the matching flag clear.  The UEFI
 * variant (round 148) is the first producer - it fills every
 * field, because ExitBootServices makes the memory map, the
 * GOP framebuffer and the ACPI root pointer unrecoverable
 * afterwards.  The BIOS and -kernel variants currently pass
 * no pointer: their payloads lose nothing, because everything
 * those firmwares knew stays readable after entry.
 *
 * The memory map is the loader's own snapshot, normalised to
 * the types below.  It is a snapshot, not a live view: entries
 * marked LOADER cover the image itself, this structure and
 * its map; entries marked USABLE are the memory the program
 * may treat as its own. */
#define TINYCPLAT_BOOTINFO_MAGIC 0x42504354u /* "TCPB" */
#define TINYCPLAT_BOOTINFO_VERSION 1u

enum tinycplat_boot_variant {
    TINYCPLAT_BOOT_NONE = 0,
    TINYCPLAT_BOOT_BIOS = 1,   /* real-mode firmware chain */
    TINYCPLAT_BOOT_KERNEL = 2, /* loader-protocol entry */
    TINYCPLAT_BOOT_UEFI = 3    /* UEFI, after ExitBootServices */
};

#define TINYCPLAT_BOOT_F_MEMMAP 0x01 /* memmap array is filled */
#define TINYCPLAT_BOOT_F_FB     0x02 /* framebuffer fields are filled */
#define TINYCPLAT_BOOT_F_ACPI   0x04 /* acpi_rsdp is filled */

enum tinycplat_boot_mem_type {
    TINYCPLAT_MEM_RESERVED = 0,
    TINYCPLAT_MEM_USABLE = 1,
    TINYCPLAT_MEM_ACPI_RECLAIM = 2,
    TINYCPLAT_MEM_ACPI_NVS = 3,
    TINYCPLAT_MEM_MMIO = 4,
    TINYCPLAT_MEM_LOADER = 5,  /* the image, this info, its map */
    TINYCPLAT_MEM_RUNTIME = 6, /* firmware runtime services */
    TINYCPLAT_MEM_FRAMEBUFFER = 7
};

struct tinycplat_boot_mem {
    uint64_t base;
    uint64_t length;           /* bytes */
    uint32_t type;             /* enum tinycplat_boot_mem_type */
    uint32_t reserved;
};

/* Pixel formats follow the GOP enumeration: RGBX8888 keeps
 * red in the lowest-addressed byte, BGRX8888 blue. */
enum tinycplat_fb_format {
    TINYCPLAT_FB_NONE = 0,
    TINYCPLAT_FB_RGBX8888 = 1,
    TINYCPLAT_FB_BGRX8888 = 2,
    TINYCPLAT_FB_BITMASK = 3,  /* masks live in the firmware's mode info */
    TINYCPLAT_FB_BLT_ONLY = 4  /* no linear framebuffer exists */
};

struct tinycplat_bootinfo {
    uint32_t magic;            /* TINYCPLAT_BOOTINFO_MAGIC */
    uint32_t version;          /* TINYCPLAT_BOOTINFO_VERSION */
    uint32_t variant;          /* enum tinycplat_boot_variant */
    uint32_t flags;            /* TINYCPLAT_BOOT_F_* */
    uint64_t memmap;           /* struct tinycplat_boot_mem array */
    uint64_t memmap_count;
    uint64_t fb_base;
    uint32_t fb_width;
    uint32_t fb_height;
    uint32_t fb_pitch;         /* bytes per scan line */
    uint32_t fb_format;        /* enum tinycplat_fb_format */
    uint64_t acpi_rsdp;        /* 0 when the firmware has none */
    uint64_t image_base;       /* where this image was placed */
    uint64_t image_size;       /* image file bytes placed there */
    /* the service image (the framework's service Linux,
     * tinycvirt-svc.h) placed beside the payload by the same
     * loader: a variant that can read files loads it under a
     * fixed name next to the payload and fills these in; a
     * variant that cannot leaves them zero.  The payload
     * itself never contains the service image. */
    uint64_t svc_image_base;   /* where the service image sits */
    uint64_t svc_image_size;   /* its size in bytes */
    /* the peer partition descriptor (tinycsvc-peer.h): when
     * the entry variant partitioned the machine and started
     * a peer operating system beside this program (the
     * co-resident service seat), the address and size of a
     * struct tinycplat_peer_desc the loader filled in; zero
     * when this program runs alone on the machine. */
    uint64_t peer_desc;        /* struct tinycplat_peer_desc */
    uint64_t peer_desc_size;   /* its size in bytes */
    uint64_t reserved[2];


};

/* The validated handoff, or NULL when the loader passed none
 * (or passed a value that is not a handoff). */
const struct tinycplat_bootinfo *tinycplat_bootinfo(void);
/* The handoff's memory map: the array and its entry count,
 * or NULL / 0 without a handoff carrying one. */
const struct tinycplat_boot_mem *tinycplat_boot_memmap(uint64_t *count_out);
/* Total bytes the map marks USABLE; 0 without a memory map. */
uint64_t tinycplat_boot_ram_bytes(void);

/* ------------------------------------------------------------------ */

/* Layer 1: the machine layer - one C function per machine operation   */
/* ------------------------------------------------------------------ */

/* CPU control, all architectures */
void tinycplat_irq_enable(void);
void tinycplat_irq_disable(void);
int  tinycplat_irq_is_enabled(void);
void tinycplat_cpu_halt(void);          /* halt until an interrupt */
void tinycplat_cpu_relax(void);         /* one wait-for-interrupt */
void tinycplat_breakpoint(void);        /* raise a breakpoint exc. */

/* Memory-mapped IO (all architectures) */
uint8_t  tinycplat_mmio_read8(unsigned long addr);
uint16_t tinycplat_mmio_read16(unsigned long addr);
uint32_t tinycplat_mmio_read32(unsigned long addr);
uint64_t tinycplat_mmio_read64(unsigned long addr);
void tinycplat_mmio_write8(unsigned long addr, uint8_t v);
void tinycplat_mmio_write16(unsigned long addr, uint16_t v);
void tinycplat_mmio_write32(unsigned long addr, uint32_t v);
void tinycplat_mmio_write64(unsigned long addr, uint64_t v);

/* Serial port, register level.  Register numbers are the device
 * offsets in device units (x86: port offset from the COM base;
 * aarch64/riscv: byte offset from the UART base). */
void     tinycplat_serial_init_raw(unsigned baud);
void     tinycplat_serial_reg_write(unsigned reg, unsigned v);
unsigned tinycplat_serial_reg_read(unsigned reg);
void     tinycplat_serial_putc(char c);
int      tinycplat_serial_getc(void);   /* poll; -1 when empty */
void     tinycplat_serial_write(const char *s, unsigned long n);

/* Vector table, raw */
void tinycplat_vectors_install(void);   /* build + load the table */

#if defined(TINYCPLAT_ARCH_X86_64)
/* port IO */
uint8_t  tinycplat_inb(uint16_t port);
uint16_t tinycplat_inw(uint16_t port);
uint32_t tinycplat_inl(uint16_t port);
void tinycplat_outb(uint16_t port, uint8_t v);
void tinycplat_outw(uint16_t port, uint16_t v);
void tinycplat_outl(uint16_t port, uint32_t v);
void tinycplat_io_wait(void);
/* MSR and control registers */
uint64_t tinycplat_rdmsr(uint32_t msr);
void     tinycplat_wrmsr(uint32_t msr, uint64_t v);
uint64_t tinycplat_read_cr0(void);
uint64_t tinycplat_read_cr2(void);
uint64_t tinycplat_read_cr3(void);
uint64_t tinycplat_read_cr4(void);
uint64_t tinycplat_read_cr8(void);
void tinycplat_write_cr0(uint64_t v);
void tinycplat_write_cr3(uint64_t v);
void tinycplat_write_cr4(uint64_t v);
void tinycplat_write_cr8(uint64_t v);
void tinycplat_cpuid(uint32_t leaf, uint32_t subleaf,
                     uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d);
uint64_t tinycplat_rdtsc(void);
/* caches and TLB */
void tinycplat_tlb_flush_all(void);
void tinycplat_tlb_flush_page(unsigned long addr);
void tinycplat_cache_flush(void);      /* wbinvd */
/* descriptor tables */
struct tinycplat_dtr { uint16_t limit; uint64_t base; }
    __attribute__((packed));
void tinycplat_lgdt(const struct tinycplat_dtr *d);
void tinycplat_lidt(const struct tinycplat_dtr *d);
void tinycplat_sgdt(struct tinycplat_dtr *d);
void tinycplat_sidt(struct tinycplat_dtr *d);
/* IDT entries, raw: gate for vector pointing at an entry stub.
 * The library's own stubs are installed by vectors_install; this
 * is the layer-1 handle for replacing one. */
void tinycplat_idt_set(int vector, void *entry);
void *tinycplat_idt_get(int vector);
/* 8259 PIC (bases in tinycplat_state.ctrl_base, master cmd port) */
void tinycplat_pic_init(int master_vector, int slave_vector);
void tinycplat_pic_mask(int irq, int masked);
void tinycplat_pic_eoi(int irq);
uint16_t tinycplat_pic_read_irr(void);
uint16_t tinycplat_pic_read_isr(void);
/* local APIC (base in tinycplat_state.ctrl_base2) */
uint32_t tinycplat_lapic_read(unsigned reg);
void     tinycplat_lapic_write(unsigned reg, uint32_t v);
void     tinycplat_lapic_eoi(void);
uint32_t tinycplat_lapic_id(void);
void     tinycplat_lapic_timer_set(unsigned vector, unsigned divide,
                                   uint32_t initial_count, int periodic);
/* IOAPIC */
uint32_t tinycplat_ioapic_read(unsigned long base, unsigned reg);
void     tinycplat_ioapic_write(unsigned long base, unsigned reg,
                                uint32_t v);
void     tinycplat_ioapic_route(int irq, unsigned vector,
                                unsigned dest_apic, int masked);
/* PIT (channel 0 drives IRQ0) */
unsigned tinycplat_pit_set_hz(unsigned hz);  /* returns divisor */
uint16_t tinycplat_pit_read_count(void);
#endif /* x86_64 */

#if defined(TINYCPLAT_ARCH_AARCH64)
/* system registers, named */
uint64_t tinycplat_current_el(void);
uint64_t tinycplat_sctlr_el1_read(void);
void     tinycplat_sctlr_el1_write(uint64_t v);
void     tinycplat_vbar_el1_write(uint64_t v);
uint64_t tinycplat_vbar_el1_read(void);
uint64_t tinycplat_elr_el1_read(void);
uint64_t tinycplat_spsr_el1_read(void);
uint64_t tinycplat_esr_el1_read(void);
uint64_t tinycplat_far_el1_read(void);
uint64_t tinycplat_mpidr_read(void);
void     tinycplat_ttbr0_el1_write(uint64_t v);
void     tinycplat_tcr_el1_write(uint64_t v);
void     tinycplat_mair_el1_write(uint64_t v);
/* barriers and cache/TLB maintenance */
void tinycplat_dsb(void);
void tinycplat_dmb(void);
void tinycplat_isb(void);
void tinycplat_icache_flush_all(void);
void tinycplat_dcache_clean_range(unsigned long addr, unsigned long n);
void tinycplat_dcache_inval_range(unsigned long addr, unsigned long n);
void tinycplat_tlb_flush_all(void);
void tinycplat_tlb_flush_page(unsigned long addr);
/* generic timer */
uint64_t tinycplat_cntfrq(void);
uint64_t tinycplat_cntpct(void);
void     tinycplat_cntp_tval_write(uint32_t v);
uint32_t tinycplat_cntp_tval_read(void);
void     tinycplat_cntp_ctl_write(uint32_t v);
uint32_t tinycplat_cntp_ctl_read(void);
/* GIC (v2): distributor base in state.ctrl_base, CPU interface
 * base in state.ctrl_base2 */
uint32_t tinycplat_gicd_read(unsigned reg);
void     tinycplat_gicd_write(unsigned reg, uint32_t v);
uint32_t tinycplat_gicc_read(unsigned reg);
void     tinycplat_gicc_write(unsigned reg, uint32_t v);
void     tinycplat_gic_enable_intid(int intid, int on);
void     tinycplat_gic_set_priority(int intid, unsigned prio);
void     tinycplat_gic_set_target(int intid, unsigned cpu_mask);
uint32_t tinycplat_gic_ack(void);       /* ICCIAR */
void     tinycplat_gic_eoi(uint32_t iar);
#endif /* aarch64 */

#if defined(TINYCPLAT_ARCH_RISCV64)
/* CSRs, named (a CSR instruction takes an immediate number, so
 * the complete translation is one function per CSR) */
uint64_t tinycplat_mstatus_read(void);
void     tinycplat_mstatus_write(uint64_t v);
uint64_t tinycplat_mie_read(void);
void     tinycplat_mie_write(uint64_t v);
uint64_t tinycplat_mip_read(void);
void     tinycplat_mtvec_write(uint64_t v);
uint64_t tinycplat_mtvec_read(void);
uint64_t tinycplat_mepc_read(void);
uint64_t tinycplat_mcause_read(void);
uint64_t tinycplat_mhartid_read(void);
void     tinycplat_satp_write(uint64_t v);
uint64_t tinycplat_satp_read(void);
/* fences */
void tinycplat_fence_i(void);
void tinycplat_sfence_vma(void);
void tinycplat_sfence_vma_va(unsigned long addr);
/* CLINT (base in state.ctrl_base) */
uint64_t tinycplat_clint_mtime(void);
void     tinycplat_clint_set_mtimecmp(uint64_t v);
uint64_t tinycplat_clint_mtimecmp(void);
/* PLIC (base in state.ctrl_base2), context = the M-mode context
 * of this hart as wired by the machine */
void     tinycplat_plic_set_priority(int source, unsigned prio);
void     tinycplat_plic_enable(int ctx, int source, int on);
void     tinycplat_plic_set_threshold(int ctx, unsigned prio);
int      tinycplat_plic_claim(int ctx);
void     tinycplat_plic_complete(int ctx, int source);
#endif /* riscv64 */

/* Interrupt controller + timer, layer 1 named operations (the
 * per-device raw registers are above; these are the smallest
 * complete operations on the arch's default devices). */
void tinycplat_controller_init(void);
void tinycplat_irq_line_enable(int irq, int on);
void tinycplat_timer_arm(unsigned hz);  /* start the periodic tick */
void tinycplat_timer_stop(void);

/* ------------------------------------------------------------------ */
/* Layer 2: convenience - multi-step flows built on layer 1 only       */
/* ------------------------------------------------------------------ */

struct tinycplat_irq_options {
    unsigned timer_hz;      /* 0 = keep state's, else default 100 */
    int controller;         /* 0 = architecture default */
    int enable_on_finish;   /* 0 = leave interrupts disabled */
    tinycplat_irq_handler tick_fn;  /* optional tick callback */
    void *tick_ctx;
};

/* Interrupt subsystem bring-up: vector table, controller and
 * periodic timer tick, then (unless disabled) interrupts on.
 * Steps already done - by an earlier bring-up or by the user's
 * own layer-1 calls - are not redone; values the user set
 * through layer 1 (state.timer_hz, registered handlers, device
 * bases) are honoured, not overwritten.  opts may be NULL for
 * all defaults.  Returns 0 on success. */
int tinycplat_irq_bringup(const struct tinycplat_irq_options *opts);

/* Serial console bring-up + tiny console output on layer 1. */
struct tinycplat_console_options {
    unsigned baud;          /* 0 = default 115200 */
};
int  tinycplat_console_bringup(const struct tinycplat_console_options *opts);
void tinycplat_puts(const char *s);
void tinycplat_print_hex(uint64_t v);
void tinycplat_print_dec(long v);

#endif /* TINYCPLAT_H */
