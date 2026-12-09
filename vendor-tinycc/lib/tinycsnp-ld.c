/* tinycsnp-ld.c - the SEV-SNP launch digest and the shared
 * measured-boot page layout.  See tinycsnp-ld.h for the
 * contract.  Pure computation: no platform headers, no
 * allocation, byte-wise little-endian construction so the
 * library, the ramfs tool and any checker agree exactly. */
#include "tinycsnp-ld.h"

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put64(uint8_t *p, uint64_t v)
{
    int i;
    for (i = 0; i < 8; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

static void zero(uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        p[i] = 0;
}

/* ---------------------------------------------------------- */
/* Digest                                                      */
/* ---------------------------------------------------------- */

void tinycsnp_ld_init(struct tinycsnp_ld *ld)
{
    zero(ld->cur, sizeof ld->cur);
}

void tinycsnp_ld_add(struct tinycsnp_ld *ld, unsigned page_type,
                     uint64_t gpa, const uint8_t *contents)
{
    /* PAGE_INFO (AMD SEV-SNP firmware ABI, launch digest
     * calculation), 0x70 bytes:
     *   0x00 DIGEST_CUR  48  the running digest
     *   0x30 CONTENTS    48  SHA-384 of the page contents
     *   0x60 LENGTH      u16 0x0070
     *   0x62 PAGE_TYPE   u8
     *   0x63 IMI_PAGE    u8  0 (no IMA in this layout)
     *   0x64 VMPL3/2/1_PERMS u8 each, 0 (VMPL0 launch)
     *   0x67 reserved    u8  0
     *   0x68 GPA         u64 guest physical address
     * The next digest is SHA-384 of this structure. */
    static const uint8_t zero_page[TINYCSNP_PAGE_SIZE] = { 0 };
    uint8_t info[0x70];
    uint8_t chash[TINYCSHA384_DIGEST_SIZE];
    int i;

    if (!contents)
        contents = zero_page;
    tinycsha384(contents, TINYCSNP_PAGE_SIZE, chash);

    for (i = 0; i < TINYCSHA384_DIGEST_SIZE; i++)
        info[i] = ld->cur[i];
    for (i = 0; i < TINYCSHA384_DIGEST_SIZE; i++)
        info[0x30 + i] = chash[i];
    put16(info + 0x60, 0x70);
    info[0x62] = (uint8_t)page_type;
    info[0x63] = 0;
    info[0x64] = 0;
    info[0x65] = 0;
    info[0x66] = 0;
    info[0x67] = 0;
    put64(info + 0x68, gpa);

    tinycsha384(info, sizeof info, ld->cur);
}

void tinycsnp_ld_final(const struct tinycsnp_ld *ld,
                       uint8_t out[TINYCSHA384_DIGEST_SIZE])
{
    int i;
    for (i = 0; i < TINYCSHA384_DIGEST_SIZE; i++)
        out[i] = ld->cur[i];
}

/* ---------------------------------------------------------- */
/* Builders                                                    */
/* ---------------------------------------------------------- */

void tinycsnp_build_cmdline_page(const struct tinycsnp_boot_cfg *cfg,
                                 uint8_t page[TINYCSNP_PAGE_SIZE])
{
    size_t i;
    zero(page, TINYCSNP_PAGE_SIZE);
    if (!cfg->cmdline)
        return;
    for (i = 0; i < TINYCSNP_PAGE_SIZE - 1 && cfg->cmdline[i]; i++)
        page[i] = (uint8_t)cfg->cmdline[i];
    page[i] = 0;
}

static void e820_entry(uint8_t *p, uint64_t addr, uint64_t size,
                       uint32_t type)
{
    put64(p + 0, addr);
    put64(p + 8, size);
    put32(p + 16, type);
}

void tinycsnp_build_bootparams_page(const struct tinycsnp_boot_cfg *cfg,
                                    uint8_t page[TINYCSNP_PAGE_SIZE])
{
    /* The x86 boot parameters page ("zero page"), reduced to
     * the fields this package's boot protocol defines: the
     * setup header identity, the command line pointer, and a
     * two-entry memory map (usable low memory, then usable
     * RAM from 1 MiB to the top of guest memory).  Everything
     * else is zero, and zero here is a definition, not an
     * omission: the loader that executes this protocol reads
     * only these fields. */
    uint8_t n = 0;
    zero(page, TINYCSNP_PAGE_SIZE);

    /* setup header (offset 0x1F1 in the page) */
    put16(page + 0x1FE, 0xAA55);              /* boot_flag   */
    put32(page + 0x202, 0x53726448u);         /* "HdrS"      */
    put16(page + 0x206, 0x020F);              /* version     */
    page[0x210] = 0xFF;                       /* type_of_loader: this VMM */
    page[0x211] = 0x01;                       /* loadflags: LOADED_HIGH   */
    put32(page + 0x214, (uint32_t)TINYCSNP_KERNEL_GPA); /* code32_start */
    put32(page + 0x218, (uint32_t)TINYCSNP_RAMFS_GPA);  /* ramdisk_image */
    put32(page + 0x228, (uint32_t)TINYCSNP_CMDLINE_GPA);/* cmd_line_ptr  */
    put32(page + 0x230, 0x200000);            /* kernel_alignment */

    /* memory map (count at 0x1E8, entries at 0x2D0) */
    e820_entry(page + 0x2D0 + 20 * n, 0, 0x9FC00, 1);
    n++;
    if (cfg->mem_size > 0x100000) {
        e820_entry(page + 0x2D0 + 20 * n, 0x100000,
                   cfg->mem_size - 0x100000, 1);
        n++;
    }
    page[0x1E8] = n;
}

/* One VMSA segment: selector, attribute, limit, base at the
 * save-area offsets of the AMD VMCB save area layout. */
static void vmsa_seg(uint8_t *page, unsigned off, uint16_t sel,
                     uint16_t attrib, uint32_t limit, uint64_t base)
{
    put16(page + off + 0, sel);
    put16(page + off + 2, attrib);
    put32(page + off + 4, limit);
    put64(page + off + 8, base);
}

void tinycsnp_build_vmsa_page(const struct tinycsnp_boot_cfg *cfg,
                              uint8_t page[TINYCSNP_PAGE_SIZE])
{
    /* The guest's initial VMSA: flat 64-bit segments, paging
     * on, entry state from cfg.  Offsets follow the VMCB save
     * area.  This is the reset state this package's boot
     * protocol starts a directly-loaded kernel from; a
     * firmware-booted guest (OVMF-style) would carry a
     * different VMSA and therefore a different measurement,
     * which is exactly what the digest is for. */
    zero(page, TINYCSNP_PAGE_SIZE);

    vmsa_seg(page, 0x000, 0x00, 0x0093, 0xFFFFFFFFu, 0); /* es */
    vmsa_seg(page, 0x010, 0x08, 0x029B, 0xFFFFFFFFu, 0); /* cs */
    vmsa_seg(page, 0x020, 0x10, 0x0093, 0xFFFFFFFFu, 0); /* ss */
    vmsa_seg(page, 0x030, 0x00, 0x0093, 0xFFFFFFFFu, 0); /* ds */
    vmsa_seg(page, 0x040, 0x00, 0x0093, 0xFFFFFFFFu, 0); /* fs */
    vmsa_seg(page, 0x050, 0x00, 0x0093, 0xFFFFFFFFu, 0); /* gs */
    vmsa_seg(page, 0x060, 0x00, 0x0000, 0x0000FFFFu, 0); /* gdtr */
    vmsa_seg(page, 0x070, 0x00, 0x0082, 0x0000FFFFu, 0); /* ldtr */
    vmsa_seg(page, 0x080, 0x00, 0x0000, 0x0000FFFFu, 0); /* idtr */
    vmsa_seg(page, 0x090, 0x00, 0x008B, 0x00000067u, 0); /* tr */

    page[0x0CB] = 0;                                     /* cpl */
    put64(page + 0x0D0, 0x501);                          /* efer: SCE|LME|LMA */
    put64(page + 0x148, 0x6A0);                          /* cr4: PAE|PGE|OSFXSR|OSXMMEXCPT */
    put64(page + 0x150, cfg->entry_cr3);                 /* cr3 */
    put64(page + 0x158, 0x80010033);                     /* cr0: PG|WP|NE|ET|MP|PE */
    put64(page + 0x160, 0x400);                          /* dr7 */
    put64(page + 0x168, 0xFFFF0FF0);                     /* dr6 */
    put64(page + 0x170, 0x2);                            /* rflags */
    put64(page + 0x178, cfg->entry_rip);                 /* rip */
    put64(page + 0x1D8, cfg->entry_rsp);                 /* rsp */
    put64(page + 0x1F8, 0);                              /* rax */
    put64(page + 0x268, 0x0007040600070406ull);          /* g_pat */
}

/* ---------------------------------------------------------- */
/* Layout walk                                                 */
/* ---------------------------------------------------------- */

static int emit_image_pages(const uint8_t *img, size_t len,
                            uint64_t gpa0, tinycsnp_page_cb cb,
                            void *ctx)
{
    uint8_t page[TINYCSNP_PAGE_SIZE];
    size_t off = 0;
    uint64_t gpa = gpa0;

    if (!len) {
        /* An empty image still contributes one zero page, so
         * "absent" and "present but empty" never collide. */
        zero(page, sizeof page);
        return cb(ctx, TINYCSNP_LD_PAGE_NORMAL, gpa, page);
    }
    while (off < len) {
        size_t chunk = len - off, i;
        if (chunk > TINYCSNP_PAGE_SIZE)
            chunk = TINYCSNP_PAGE_SIZE;
        zero(page, sizeof page);
        for (i = 0; i < chunk; i++)
            page[i] = img[off + i];
        {
            int rc = cb(ctx, TINYCSNP_LD_PAGE_NORMAL, gpa, page);
            if (rc)
                return rc;
        }
        off += chunk;
        gpa += TINYCSNP_PAGE_SIZE;
    }
    return 0;
}

int tinycsnp_layout_emit(const uint8_t *kernel, size_t kernel_len,
                         const uint8_t *ramfs, size_t ramfs_len,
                         const struct tinycsnp_boot_cfg *cfg,
                         tinycsnp_page_cb cb, void *ctx)
{
    static const uint8_t zero_page[TINYCSNP_PAGE_SIZE] = { 0 };
    uint8_t page[TINYCSNP_PAGE_SIZE];
    int rc;

    tinycsnp_build_cmdline_page(cfg, page);
    rc = cb(ctx, TINYCSNP_LD_PAGE_NORMAL, TINYCSNP_CMDLINE_GPA, page);
    if (rc)
        return rc;

    tinycsnp_build_bootparams_page(cfg, page);
    rc = cb(ctx, TINYCSNP_LD_PAGE_NORMAL, TINYCSNP_BOOTPARAMS_GPA,
            page);
    if (rc)
        return rc;

    rc = emit_image_pages(kernel, kernel_len, TINYCSNP_KERNEL_GPA,
                          cb, ctx);
    if (rc)
        return rc;
    rc = emit_image_pages(ramfs, ramfs_len, TINYCSNP_RAMFS_GPA,
                          cb, ctx);
    if (rc)
        return rc;

    rc = cb(ctx, TINYCSNP_LD_PAGE_SECRETS, TINYCSNP_SECRETS_GPA,
            zero_page);
    if (rc)
        return rc;

    tinycsnp_build_vmsa_page(cfg, page);
    return cb(ctx, TINYCSNP_LD_PAGE_VMSA, TINYCSNP_VMSA_GPA, page);
}

struct measure_ctx {
    struct tinycsnp_ld ld;
};

static int measure_cb(void *vctx, unsigned page_type, uint64_t gpa,
                      const uint8_t page[TINYCSNP_PAGE_SIZE])
{
    struct measure_ctx *c = (struct measure_ctx *)vctx;
    tinycsnp_ld_add(&c->ld, page_type, gpa, page);
    return 0;
}

int tinycsnp_measure(const uint8_t *kernel, size_t kernel_len,
                     const uint8_t *ramfs, size_t ramfs_len,
                     const struct tinycsnp_boot_cfg *cfg,
                     uint8_t out[TINYCSHA384_DIGEST_SIZE])
{
    struct measure_ctx c;
    int rc;
    tinycsnp_ld_init(&c.ld);
    rc = tinycsnp_layout_emit(kernel, kernel_len, ramfs, ramfs_len,
                              cfg, measure_cb, &c);
    if (rc)
        return rc;
    tinycsnp_ld_final(&c.ld, out);
    return 0;
}
