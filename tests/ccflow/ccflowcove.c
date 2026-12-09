/* ccflowcove.c - the CoVE host driver of the unified
 * confidential-computing flow's acceptance run (round 192).
 *
 * Runs as the host VM under Salus (the RISC-V CoVE TSM) and
 * builds one TVM whose initial image is the flow's fixed
 * boot item - the guest kernel, the ramfs that carries the
 * checker and the manifest, and the device tree, composed
 * into one flat image and measured page by page into the
 * TVM by the library's CoVE operation layer
 * (tinycvirt-cove.h).  The root filesystem image is NOT
 * part of the measured image: it sits in a guest physical
 * range outside the declared region, and when the guest
 * first touches a page of it the run loop's page-fault exit
 * lands here, where this driver backs the page with a host
 * page prefilled from the image and shares it in - the
 * checker's manifest verification is what makes the
 * unmeasured disk trustworthy, exactly as on the other
 * technologies.
 *
 * The guest's console is the legacy SBI console: Salus
 * forwards each putchar ecall to this host, and the exit
 * handler prints the byte on the host's own debug console.
 * The flow it drives is tinycplat-ccflow.h's, unchanged:
 * measured launch of the fixed boot item, in-guest
 * verification by the one checker, handover to the agent,
 * fail-stop on any mismatch (the guest powers itself off
 * through SBI reset; this driver only reports what it saw).
 * Markers: CCFLOWCOVE-* for the driver's own evidence; the
 * guest's CCCHK/CCAGT lines arrive through the forwarded
 * putchars on the same serial line.
 */
#include <tinycvirt.h>
#include <tinycvirt-cove.h>
#include "ccflowcove-image.h" /* generated: the composed TVM
                               * image and the rootfs image */

char cove_stack[65536] = { 1 };
unsigned long cove_stack_size = 65536;

extern char _end[];

void *memmove(void *dst, const void *src, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    unsigned long i;

    if (d == s)
        return dst;
    if (d < s) {
        for (i = 0; i < n; i++)
            d[i] = s[i];
    } else {
        for (i = n; i > 0; i--)
            d[i - 1] = s[i - 1];
    }
    return dst;
}

void *memcpy(void *dst, const void *src, unsigned long n)
{
    return memmove(dst, src, n);
}

void *memset(void *dst, int c, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    unsigned long i;

    for (i = 0; i < n; i++)
        d[i] = (unsigned char)c;
    return dst;
}

#define EID_DBCN        0x4442434Eul /* "DBCN" */
#define EID_LEGACY      0x1ul        /* legacy extensions */
#define FID_PUTCHAR     0ul          /* legacy console putchar */

/* TVM layout (guest physical): the declared region is the
 * guest RAM; the composed image (kernel at the base, ramfs
 * and DTB inside it) is its measured head and the rest is
 * zero-filled on first touch.  The rootfs range sits right
 * past the region, deliberately outside it; this driver
 * shares its pages into the TVM before the first run (see
 * main), so the guest reads it as ordinary shared memory. */
#define TVM_BASE        0x80200000ul
#define TVM_RAM_SIZE    0x4000000ul  /* 64 MiB */
#define ROOTFS_GPA      (TVM_BASE + TVM_RAM_SIZE)
#define ROOTFS_SIZE     0x800000ul   /* 8 MiB */

/* ---- console (SBI debug console, write by address) ---- */

static void con_write(const char *s, unsigned long n)
{
    unsigned long a = (unsigned long)s;

    tinycvirt_rv_sbi_call(EID_DBCN, 0, n,
                          a & 0xFFFFFFFFul, a >> 32, 0, 0, 0);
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

static void shutdown(void)
{
    volatile unsigned long i;

    for (i = 0; i < 30000000ul; i++)
        ;
    tinycvirt_rv_sbi_call(TINYCVIRT_RV_SBI_SRST, 0, 0, 0, 0, 0,
                          0, 0);
    for (;;)
        ;
}

static int failures;

static void die(const char *what)
{
    puts_("CCFLOWCOVE: FAIL ");
    puts_(what);
    puts_("\n");
    shutdown();
}

static void die_diag(const char *what, struct tinycvirt_cove_diag *d)
{
    puts_("CCFLOWCOVE: FAIL ");
    puts_(what);
    puts_(": ");
    puts_(d->text);
    puts_("\n");
    shutdown();
}

/* ---- FDT: find the first memory node's reg ---- */

static unsigned int be32(const unsigned char *p)
{
    return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) |
           ((unsigned int)p[2] << 8) | (unsigned int)p[3];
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

static unsigned long mem_base, mem_size;

static int fdt_find_memory(unsigned long fdt)
{
    const unsigned char *p = (const unsigned char *)fdt;
    const unsigned char *s;
    const char *strings;
    int addr_cells = 2, size_cells = 1;
    int depth = 0, in_memory = 0, found = 0;

    if (be32(p) != 0xd00dfeed)
        return -1;
    s = p + be32(p + 8);
    strings = (const char *)(p + be32(p + 12));
    for (;;) {
        unsigned int tok = be32(s);
        s += 4;
        if (tok == 1) {         /* BEGIN_NODE */
            const char *name = (const char *)s;
            unsigned long len = 0;

            while (name[len])
                len++;
            if (depth == 1 && name_starts(name, "memory"))
                in_memory = 1;
            s += (len + 4) & ~3ul;
            depth++;
        } else if (tok == 2) {  /* END_NODE */
            depth--;
            if (depth == 1)
                in_memory = 0;
        } else if (tok == 3) {  /* PROP */
            unsigned int len = be32(s);
            const char *pname = strings + be32(s + 4);

            s += 8;
            if (depth == 1 && name_is(pname, "#address-cells"))
                addr_cells = (int)be32(s);
            else if (depth == 1 && name_is(pname, "#size-cells"))
                size_cells = (int)be32(s);
            else if (in_memory && name_is(pname, "reg")) {
                const unsigned char *q = s;
                unsigned long b = 0, z = 0;
                int i;

                for (i = 0; i < addr_cells; i++) {
                    b = (b << 32) | be32(q);
                    q += 4;
                }
                for (i = 0; i < size_cells; i++) {
                    z = (z << 32) | be32(q);
                    q += 4;
                }
                mem_base = b;
                mem_size = z;
                found = 1;
            }
            s += (len + 3) & ~3u;
        } else if (tok == 4) {  /* NOP */
        } else if (tok == 9) {  /* END */
            break;
        } else {
            return -1;
        }
    }
    return found ? 0 : -1;
}

/* ---- bump page allocator over the host's RAM ---- */

static unsigned long bump_cur, bump_end;

static unsigned long bump_alloc(void *ctx, unsigned long n)
{
    unsigned long r = bump_cur;

    (void)ctx;
    bump_cur += n * 4096;
    if (bump_cur > bump_end)
        return 0;
    return r;
}

static struct tinycvirt_cove_alloc alloc = { 0, bump_alloc };

/* ---- the exit handler ---- */

static struct tinycvirt_cove_tvm tvm;
static int guest_reset;
static unsigned long rootfs_pages_backed;
static unsigned long guest_chars;

static enum tinycvirt_exit_decision on_exit(
    struct tinycvirt_cove_vcpu *v, struct tinycvirt_cove_exit *e,
    void *ctx)
{
    (void)v;
    (void)ctx;
    if (e->cls == TINYCVIRT_COVE_EXIT_RESET) {
        guest_reset = 1;
        return TINYCVIRT_EXIT_TERMINATE;
    }
    if (e->cls == TINYCVIRT_COVE_EXIT_SHARE) {
        /* The guest asks to convert a range to shared
         * memory.  The rootfs range is the one conversion
         * this driver serves: register it as a channel,
         * supply the root image as the channel's content,
         * and accept, which performs the TSM's share
         * sequence.  When the guest first touches the range
         * the library makes the backing, fills it with the
         * supplied image, and maps it whole - the guest
         * reads the image as memory, and its contents are
         * verified by the checker against the manifest like
         * any other part of the boot item.  (An earlier
         * design had this driver back the range page by
         * page from its fault handler; that path never
         * fires, because the channel machinery claims the
         * first touch of an established channel - and its
         * original whole-range zero fill is what the guest
         * read before the supply existed.  The fault
         * handler's rootfs branch below stays only as the
         * named failure it is: a fault inside the range
         * after the backing exists means the mapping is
         * not what the sequence promised.)  Anything else
         * is rejected by name in the guest. */
        if (e->args[0] == ROOTFS_GPA && e->args[1] == ROOTFS_SIZE) {
            struct tinycvirt_cove_diag d;
            if (tinycvirt_cove_channel_create(&tvm, ROOTFS_GPA,
                                              ROOTFS_SIZE, 0,
                                              &d) == TINYCVIRT_OK &&
                tinycvirt_cove_share_accept(v) == TINYCVIRT_OK) {
                int i;
                for (i = 0; i < tvm.nchannels; i++)
                    if (tvm.channels[i].gpa == ROOTFS_GPA)
                        tinycvirt_cove_channel_supply(
                            &tvm.channels[i], ccflow_rootfs);
                puts_("CCFLOWCOVE: rootfs range shared by guest request\n");
                return TINYCVIRT_EXIT_RESUME;
            }
        }
        tinycvirt_cove_share_reject(v);
        return TINYCVIRT_EXIT_RESUME;
    }
    if (e->cls == TINYCVIRT_COVE_EXIT_ECALL) {
        if (e->eid == EID_LEGACY && e->fid == FID_PUTCHAR) {
            /* The guest's console byte: print it on the
             * host's console (DBCN write-byte is
             * register-passed) and resume; the legacy call
             * has no return value the guest reads. */
            char c = (char)(e->args[0] & 0xff);

            tinycvirt_rv_sbi_call(EID_DBCN, 2, (unsigned long)c,
                                  0, 0, 0, 0, 0);
            guest_chars++;
            return TINYCVIRT_EXIT_RESUME;
        }
        /* Anything else forwarded is not this driver's to
         * answer: the standard disposition (not-supported
         * back to the guest, run continues). */
        return TINYCVIRT_EXIT_FORWARD;
    }
    if (e->cls == TINYCVIRT_COVE_EXIT_PAGE_FAULT) {
        unsigned long page = e->fault_gpa & ~0xffful;

        if (page >= ROOTFS_GPA && page < ROOTFS_GPA + ROOTFS_SIZE) {
            /* Back the rootfs page: a fresh host page,
             * prefilled from the image at the fault's
             * offset, shared into the TVM at the faulting
             * guest address. */
            unsigned long spa = bump_alloc(0, 1);
            struct tinycvirt_rv_sbi_ret rr;
            unsigned long off = page - ROOTFS_GPA;

            if (!spa)
                die("rootfs backing alloc");
            memcpy((void *)spa, ccflow_rootfs + off, 4096);
            rr = tinycvirt_rv_sbi_call(
                TINYCVIRT_COVE_EID_HOST,
                TINYCVIRT_COVE_FID_TVM_ADD_SHARED,
                tvm.id, spa, 0, 1, page, 0);
            if (rr.error != 0) {
                puts_("CCFLOWCOVE: FAIL add_shared error=");
                put_hex((unsigned long)rr.error);
                puts_(" gpa=");
                put_hex(page);
                puts_("\n");
                shutdown();
            }
            rootfs_pages_backed++;
            return TINYCVIRT_EXIT_RESUME;
        }
        puts_("CCFLOWCOVE: FAIL unplaceable fault gpa=");
        put_hex(e->fault_gpa);
        puts_("\n");
        shutdown();
        return TINYCVIRT_EXIT_TERMINATE;
    }
    puts_("CCFLOWCOVE: FAIL unexpected exit class=");
    put_dec((unsigned long)e->cls);
    puts_(" cause=");
    put_hex(e->cause);
    puts_("\n");
    shutdown();
    return TINYCVIRT_EXIT_TERMINATE;
}

int main(void)
{
    struct tinycvirt_cove_tsm_info info;
    struct tinycvirt_cove_diag diag;
    struct tinycvirt_cove_load_options load;
    struct tinycvirt_cove_vcpu vcpu;
    int rc, rounds;

    puts_("CCFLOWCOVE-BOOT host under Salus\n");
    if (fdt_find_memory(tinycvirt_cove_boot_a1) != 0)
        die("fdt memory node");
    rc = tinycvirt_cove_host_check_placement(mem_base, &diag);
    if (rc != TINYCVIRT_OK)
        die_diag("placement", &diag);

    if (!tinycvirt_cove_probe())
        die("covh absent");
    rc = tinycvirt_cove_tsm_info(&info, &diag);
    if (rc != TINYCVIRT_OK)
        die_diag("tsm info", &diag);
    if (info.tvm_max_vcpus < 1)
        die("tsm max_vcpus");

    {
        unsigned long start = mem_base + mem_size / 2;
        unsigned long img_end = (unsigned long)_end;

        start = (start + 0x3FFF) & ~0x3FFFul;
        img_end = (img_end + 0x3FFF) & ~0x3FFFul;
        bump_cur = start > img_end ? start : img_end;
        bump_end = mem_base + mem_size;
    }

    rc = tinycvirt_cove_tvm_create(&tvm, &alloc, &diag);
    if (rc != TINYCVIRT_OK)
        die_diag("tvm create", &diag);
    rc = tinycvirt_cove_tvm_attach_shmem(&tvm, &alloc, &diag);
    if (rc != TINYCVIRT_OK)
        die_diag("attach shmem", &diag);
    rc = tinycvirt_cove_tvm_add_pt_pages(&tvm, &alloc, 512, &diag);
    if (rc != TINYCVIRT_OK)
        die_diag("pt pages", &diag);
    rc = tinycvirt_cove_vcpu_create(&tvm, &vcpu, &alloc, 0, &diag);
    if (rc != TINYCVIRT_OK)
        die_diag("vcpu create", &diag);

    /* Declare the rootfs range as a second confidential
     * region of the TVM.  It starts confidential (empty)
     * like the RAM region; before the guest runs, nothing
     * is mapped there.  The guest itself converts the range
     * to shared memory (the TSM's rule: a region becomes
     * shared only at its owner's request), through its
     * seam module, with this driver's consent on the share
     * exit above, and the range is served as a channel
     * whose supplied content is the root image (see the
     * share branch of the exit handler): the library maps
     * host content only into a shared region (the same
     * mapping over a still-confidential range is
     * InvalidAddress, measured).  An undeclared range
     * faults as "unmapped" and the TSM reports those with
     * no fault address at all (measured), which is why the
     * range must be declared even though it starts empty. */
    {
        struct tinycvirt_rv_sbi_ret rr;
        rr = tinycvirt_rv_sbi_call(
            TINYCVIRT_COVE_EID_HOST,
            TINYCVIRT_COVE_FID_TVM_ADD_REGION,
            tvm.id, ROOTFS_GPA, ROOTFS_SIZE, 0, 0, 0);
        if (rr.error != 0)
            die("rootfs region declare");
    }

    load.image = ccflow_tvm_image;
    load.file_len = ccflow_tvm_image_len;
    load.footprint_len = TVM_RAM_SIZE;
    load.guest_base = TVM_BASE;
    load.region_pages = 0;
    load.entry = TVM_BASE;
    load.entry_arg = CCFLOW_DTB_GPA;
    rc = tinycvirt_cove_tvm_load_image(&tvm, &alloc, &load, &diag);
    if (rc != TINYCVIRT_OK)
        die_diag("load image", &diag);
    puts_("CCFLOWCOVE-SETUP-OK image_len=");
    put_hex(ccflow_tvm_image_len);
    puts_("\n");

    /* The library's run call serves a bounded number of
     * exits per call; a Linux boot needs many more (every
     * console byte is one).  Re-enter until the guest's own
     * reset ends the run. */
    for (rounds = 0; rounds < 100000 && !guest_reset; rounds++) {
        rc = tinycvirt_cove_vcpu_run(&vcpu, &alloc, on_exit, 0,
                                     &diag);
        if (rc < 0)
            die_diag("vcpu run", &diag);
    }
    if (!guest_reset)
        die("run ended without the guest's reset");
    puts_("CCFLOWCOVE-RUN-OK rounds=");
    put_dec((unsigned long)rounds);
    puts_(" guest_chars=");
    put_dec(guest_chars);
    puts_(" rootfs_pages_backed=");
    put_dec(vcpu.shared_pages_backed);
    puts_(" zero_pages_filled=");
    put_dec(vcpu.zero_pages_filled);
    puts_("\n");
    if (vcpu.shared_pages_backed == 0)
        die("rootfs never touched");

    rc = tinycvirt_cove_tvm_destroy(&tvm, &diag);
    if (rc != TINYCVIRT_OK)
        die_diag("tvm destroy", &diag);
    puts_("CCFLOWCOVE-OK\n");
    shutdown();
    for (;;)
        ;
    return 0;
}
