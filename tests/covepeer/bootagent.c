/* bootagent.c - the CoVE peer seat's boot agent (riscv64).
 *
 * The peer seat's partitioner.  On a CoVE machine the TSM
 * (Salus) owns one seat - the host VM, where the flat
 * program runs - and the service Linux is not the TSM's
 * guest: it is a second operating system beside the flat
 * program, on its own harts, in its own memory, at its
 * native privilege level.  Somebody has to draw that
 * partition before either side starts, and on this machine
 * the only code that runs before both is the payload
 * OpenSBI enters first.  That is this agent: the machine's
 * -kernel image, entered by OpenSBI in S-mode with the
 * machine device tree in a1.
 *
 * What it does, in order:
 *
 *   1. Builds the TSM's device tree from the machine tree:
 *      a structural copy with the service harts' cpu nodes
 *      removed (the TSM's world is the flat seat alone: one
 *      hart, its memory span), the memory node narrowed
 *      to the flat partition, staging area included, and
 *      the per-hart parent lists (interrupts-extended)
 *      trimmed to hart 0's entries and the IMSIC spans
 *      shrunk to hart 0's interrupt files - the TSM checks
 *      such a list's length against the CPUs its tree
 *      describes and walks the span hart by hart.
 *      Every other node - the IMSIC the TSM must probe, the
 *      PCIe root, the module node that names the flat
 *      program's staged image - is copied verbatim.
 *   2. Starts the service boot hart through SBI HSM at the
 *      service kernel's placed address, with the service
 *      device tree as its boot argument.  The service
 *      kernel brings its second hart up itself; the agent
 *      starts nothing else and keeps no control: from here
 *      the service's life is its own.
 *   3. Jumps to the TSM's entry with the TSM's device
 *      tree.  The TSM boots the host VM and the flat
 *      program runs; the agent's work is done and its
 *      memory (in the gap neither partition claims) is
 *      never touched again.
 *
 * The partition map (physical addresses; the run script
 * places every image named here):
 *
 *   0x80000000..0xE0000000  the flat partition: the TSM's
 *                           memory span.  The staged flat
 *                           program sits at 0xC0200000
 *                           (the module node names it);
 *                           the TSM image itself executes
 *                           at 0x80200000 inside it.  The
 *                           span is sized by what the TSM
 *                           needs: its own reservations
 *                           (image, heap, page map) come
 *                           out of it first, and the host
 *                           VM's tree is placed at a fixed
 *                           offset inside the host's RAM,
 *                           so the span must clear both
 *                           with room to spare.
 *   0xE0000000..0xE4000000  the gap: this agent (at
 *                           0xE1000000).  Neither OS is
 *                           told this memory exists.  (The
 *                           TSM's device tree copy sits at
 *                           0xC0700000, inside the flat
 *                           span past the staging area:
 *                           the TSM reserves the tree it
 *                           was handed in its own memory
 *                           map, so the tree must live in
 *                           the span it describes.)
 *   0xE4000000..0x100000000 the service partition: device
 *                           tree at 0xE4000000, kernel
 *                           Image at 0xE4200000, initramfs
 *                           at 0xE8000000.
 *
 * The service harts are 1 (boot) and 2; the flat hart is
 * 0.  The channel window and its companion areas live in
 * the flat partition's RAM at the addresses the peer
 * machine contract fixes (tinycvirt-svc-peer-riscv64.c);
 * the service side finds the window in physical memory
 * itself, so no address for it crosses this agent.
 *
 * Console is SBI DBCN, the same channel every early
 * component on this machine uses.
 */

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long u64;

/* the partition map */
#define SALUS_ENTRY     0x80200000ul
#define SALUS_DT_PA     0xC0700000ul /* inside the flat span,
                                        past the staging
                                        allowance: the TSM
                                        reserves the tree it
                                        was handed inside its
                                        own memory map, so
                                        the tree must live
                                        in that span */
#define HOST_MEM_SIZE   0x60000000ul /* from 0x80000000:
                                        the TSM's span plus
                                        the staging area at
                                        0xC0200000, sized to
                                        hold the staged flat
                                        program whole - the
                                        TSM refuses a module
                                        region its memory
                                        node does not cover */
#define SVC_DTB_PA      0xE4000000ul
#define SVC_KERNEL_PA   0xE4200000ul
#define SVC_BOOT_HART   1ul

#define EID_DBCN        0x4442434Eul /* "DBCN" */
#define EID_HSM         0x48534Dul   /* "HSM" */

/* ---------------------------------------------------------- */
/* SBI helpers                                                 */
/* ---------------------------------------------------------- */

struct sbi_ret { long error, value; };

static struct sbi_ret sbi_call(unsigned long eid,
                               unsigned long fid,
                               unsigned long a0, unsigned long a1,
                               unsigned long a2)
{
    register unsigned long r_a0 __asm__("a0") = a0;
    register unsigned long r_a1 __asm__("a1") = a1;
    register unsigned long r_a2 __asm__("a2") = a2;
    register unsigned long r_a6 __asm__("a6") = fid;
    register unsigned long r_a7 __asm__("a7") = eid;
    __asm__ volatile("ecall"
                     : "+r"(r_a0), "+r"(r_a1)
                     : "r"(r_a2), "r"(r_a6), "r"(r_a7)
                     : "memory");
    {
        struct sbi_ret r = { (long)r_a0, (long)r_a1 };
        return r;
    }
}

static void con_write(const char *s, unsigned long n)
{
    unsigned long a = (unsigned long)s;
    sbi_call(EID_DBCN, 0, n, a & 0xFFFFFFFFul, a >> 32);
}

static void puts_(const char *s)
{
    unsigned long n = 0;
    while (s[n])
        n++;
    con_write(s, n);
}

static void put_hex(unsigned long v)
{
    char buf[19];
    int i;
    buf[0] = '0';
    buf[1] = 'x';
    for (i = 0; i < 16; i++) {
        int d = (int)((v >> (60 - 4 * i)) & 0xF);
        buf[2 + i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
    }
    buf[18] = 0;
    puts_(buf);
}

static void put_dec(unsigned long v)
{
    char buf[24];
    int i = 24;
    if (!v) {
        puts_("0");
        return;
    }
    buf[--i] = 0;
    while (v) {
        buf[--i] = (char)('0' + (int)(v % 10));
        v /= 10;
    }
    puts_(&buf[i]);
}

/* ---------------------------------------------------------- */
/* The device tree editor                                      */
/* ---------------------------------------------------------- */

static u32 be32(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16)
         | ((u32)p[2] << 8) | (u32)p[3];
}

static void put_be32(u8 *p, u32 v)
{
    p[0] = (u8)(v >> 24);
    p[1] = (u8)(v >> 16);
    p[2] = (u8)(v >> 8);
    p[3] = (u8)v;
}

static int name_is(const char *a, const char *b)
{
    while (*b) {
        if (*a++ != *b++)
            return 0;
    }
    return *a == 0;
}

static int name_starts(const char *a, const char *prefix)
{
    while (*prefix) {
        if (*a++ != *prefix++)
            return 0;
    }
    return 1;
}

/* nodes that belong to the service seat alone: the service
 * harts' cpu nodes and their cpu-map entries */
static int node_is_service(const char *name)
{
    return name_is(name, "cpu@1") || name_is(name, "cpu@2")
        || name_is(name, "core1") || name_is(name, "core2");
}

#define FDT_BEGIN_NODE 1u
#define FDT_END_NODE   2u
#define FDT_PROP       3u
#define FDT_NOP        4u
#define FDT_END        9u

/* Find the phandle of hart 0's interrupt controller (the
 * child node of cpu@0): the per-hart parent lists elsewhere
 * in the tree (interrupts-extended) are trimmed to the
 * entry naming it, because the TSM checks such a list's
 * length against the CPUs its tree describes, and entries
 * naming removed controllers would dangle besides. */
static u32 find_hart0_intc_phandle(const u8 *src)
{
    u32 off_struct = be32(src + 8);
    u32 off_strings = be32(src + 12);
    u32 size_struct = be32(src + 36);
    const u8 *strings = src + off_strings;
    const u8 *sp = src + off_struct, *send = sp + size_struct;
    int depth = 0, in_cpu0 = 0;

    while (sp < send) {
        u32 tok = be32(sp);
        if (tok == FDT_BEGIN_NODE) {
            const char *name = (const char *)(sp + 4);
            unsigned long nlen = 0;
            while (name[nlen])
                nlen++;
            if (depth == 2 && name_is(name, "cpu@0"))
                in_cpu0 = 1;
            depth++;
            sp += 4 + ((nlen + 4) & ~3ul);
        } else if (tok == FDT_END_NODE) {
            depth--;
            if (depth == 2)
                in_cpu0 = 0;
            sp += 4;
        } else if (tok == FDT_PROP) {
            u32 len = be32(sp + 4);
            u32 nameoff = be32(sp + 8);
            if (in_cpu0 && depth == 4 && len >= 4
                && name_is((const char *)(strings + nameoff),
                           "phandle"))
                return be32(sp + 12);
            sp += 12 + ((len + 3) & ~3u);
        } else if (tok == FDT_NOP) {
            sp += 4;
        } else {
            return 0xFFFFFFFFu;
        }
    }
    return 0xFFFFFFFFu;
}

/* Build the TSM's tree at SALUS_DT_PA from the machine
 * tree at src_pa.  Returns the total size, or 0 when the
 * source does not parse. */
static unsigned long build_salus_dt(unsigned long src_pa)
{
    const u8 *src = (const u8 *)src_pa;
    u8 *dst = (u8 *)SALUS_DT_PA;
    u32 off_struct, off_strings, off_rsv, size_strings,
        size_struct;
    const u8 *sp, *send, *strings;
    u8 *dp;
    unsigned long i;
    u32 keep_phandle;
    int depth = 0;         /* depth of the node being read
                              (root = 1 once begun) */
    int in_memory = 0;     /* inside the root's memory node */
    int skip = 0;          /* subtree skip depth, 0 = copy */

    keep_phandle = find_hart0_intc_phandle(src);

    if (be32(src) != 0xd00dfeedu)
        return 0;
    for (i = 0; i < 65536; i++)
        dst[i] = 0;
    off_rsv = be32(src + 16);
    off_struct = be32(src + 8);
    off_strings = be32(src + 12);
    size_strings = be32(src + 32);
    size_struct = be32(src + 36);
    strings = src + off_strings;

    for (i = 0; i < 40; i++)
        dst[i] = src[i];
    /* the reserve map, verbatim */
    for (i = off_rsv; i < off_struct; i++)
        dst[i] = src[i];

    sp = src + off_struct;
    send = sp + size_struct;
    dp = dst + off_struct;

    while (sp < send) {
        u32 tok = be32(sp);

        if (tok == FDT_BEGIN_NODE) {
            const char *name = (const char *)(sp + 4);
            unsigned long nlen = 0, adv;
            while (name[nlen])
                nlen++;
            adv = 4 + ((nlen + 4) & ~3ul);
            if (skip) {
                skip++;
            } else if (depth >= 2 && node_is_service(name)) {
                skip = 1;   /* drop this subtree: the
                               service harts' cpu nodes sit
                               under /cpus (depth 2), their
                               cpu-map entries under
                               /cpu-map/cluster (depth 3);
                               the names are unique in the
                               tree */
            } else {
                unsigned long j;
                for (j = 0; j < adv; j++)
                    dp[j] = sp[j];
                dp += adv;
                if (depth == 1 && name_starts(name, "memory"))
                    in_memory = 1;
            }
            depth++;
            sp += adv;
        } else if (tok == FDT_END_NODE) {
            depth--;
            if (skip) {
                if (--skip == 0) {
                    sp += 4;
                    continue;
                }
            } else {
                put_be32(dp, tok);
                dp += 4;
                if (depth == 1)
                    in_memory = 0;
            }
            sp += 4;
        } else if (tok == FDT_PROP) {
            u32 len = be32(sp + 4);
            u32 nameoff = be32(sp + 8);
            unsigned long adv = 12 + ((len + 3) & ~3u);
            if (!skip) {
                unsigned long j;
                if (keep_phandle != 0xFFFFFFFFu
                    && name_is((const char *)(strings + nameoff),
                               "interrupts-extended")
                    && len >= 8 && (len & 7u) == 0) {
                    /* a per-hart parent list: keep only
                     * hart 0's (phandle, irq) pairs, and
                     * say so in the length */
                    u32 kept = 0, k;
                    for (k = 0; k + 8 <= len; k += 8)
                        if (be32(sp + 12 + k) == keep_phandle)
                            kept += 8;
                    if (kept && kept != len) {
                        for (j = 0; j < 12; j++)
                            dp[j] = sp[j];
                        put_be32(dp + 4, kept);
                        dp += 12;
                        for (k = 0; k + 8 <= len; k += 8)
                            if (be32(sp + 12 + k)
                                == keep_phandle) {
                                for (j = 0; j < 8; j++)
                                    dp[j] = sp[12 + k + j];
                                dp += 8;
                            }
                        sp += adv;
                        continue;
                    }
                }
                for (j = 0; j < adv; j++)
                    dp[j] = sp[j];
                if (in_memory
                    && name_is((const char *)(strings + nameoff),
                               "reg")
                    && len >= 16) {
                    /* reg = <addr(2 cells) size(2 cells)>:
                     * narrow the size to the flat
                     * partition's span */
                    put_be32(dp + 12 + 12, (u32)HOST_MEM_SIZE);
                }
                if (name_is((const char *)(strings + nameoff),
                            "reg")
                    && len == 16 && be32(sp + 12) == 0) {
                    /* the IMSIC nodes' spans count every
                     * hart's interrupt files; with the
                     * service harts gone from this tree the
                     * spans shrink to hart 0's files alone -
                     * the TSM walks the span hart by hart
                     * against the parent list */
                    if (be32(sp + 16) == 0x28000000u
                        && be32(sp + 24) == 0x18000u)
                        put_be32(dp + 12 + 12, 0x6000u);
                    if (be32(sp + 16) == 0x24000000u
                        && be32(sp + 24) == 0x3000u)
                        put_be32(dp + 12 + 12, 0x1000u);
                }
                dp += adv;
            }
            sp += adv;
        } else if (tok == FDT_NOP) {
            if (!skip) {
                put_be32(dp, tok);
                dp += 4;
            }
            sp += 4;
        } else if (tok == FDT_END) {
            put_be32(dp, tok);
            dp += 4;
            sp += 4;
            break;
        } else {
            return 0;
        }
    }

    {
        u32 new_struct_size = (u32)(dp - (dst + off_struct));
        u32 new_off_strings = off_struct + new_struct_size;
        u32 total = new_off_strings + size_strings;
        const u8 *ss = src + off_strings;
        u8 *ds = dst + new_off_strings;

        for (i = 0; i < size_strings; i++)
            ds[i] = ss[i];
        put_be32(dst + 4, total);            /* totalsize */
        put_be32(dst + 12, new_off_strings); /* off_dt_strings */
        put_be32(dst + 36, new_struct_size); /* size_dt_struct */
        return total;
    }
}

/* ---------------------------------------------------------- */

void agent_main(unsigned long hart, unsigned long dt_pa)
{
    unsigned long dt_size;
    struct sbi_ret r;

    puts_("AGENT: peer boot agent, hart=");
    put_dec(hart);
    puts_(" machine dt=");
    put_hex(dt_pa);
    puts_("\n");

    dt_size = build_salus_dt(dt_pa);
    if (!dt_size) {
        puts_("AGENT: FAIL machine device tree does not parse\n");
        for (;;)
            ;
    }
    puts_("AGENT: salus dt built at ");
    put_hex(SALUS_DT_PA);
    puts_(" size=");
    put_dec(dt_size);
    puts_("\n");

    /* start the service boot hart: it enters the service
     * kernel at its placed address with its own device
     * tree as the boot argument */
    r = sbi_call(EID_HSM, 0, SVC_BOOT_HART, SVC_KERNEL_PA,
                 SVC_DTB_PA);
    if (r.error) {
        puts_("AGENT: FAIL hart_start(service) error=");
        put_dec((unsigned long)(-r.error));
        puts_("\n");
        for (;;)
            ;
    }
    puts_("AGENT: service hart ");
    put_dec(SVC_BOOT_HART);
    puts_(" started at ");
    put_hex(SVC_KERNEL_PA);
    puts_("\n");

    puts_("AGENT: handing hart ");
    put_dec(hart);
    puts_(" to the TSM\n");
    {
        register unsigned long r_a0 __asm__("a0") = hart;
        register unsigned long r_a1 __asm__("a1") = SALUS_DT_PA;
        register unsigned long r_t0 __asm__("t0") = SALUS_ENTRY;
        __asm__ volatile("jr t0"
                         :
                         : "r"(r_a0), "r"(r_a1), "r"(r_t0)
                         : "memory");
    }
    for (;;)
        ;
}
