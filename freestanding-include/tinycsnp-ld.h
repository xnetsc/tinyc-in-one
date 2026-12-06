/* tinycsnp-ld.h - SEV-SNP launch digest and the measured-boot
 * page layout this package's VMM face and its ramfs tool share.
 *
 * The launch digest is the value the AMD firmware (the PSP)
 * computes while a guest is launched page by page, and the
 * value a verifier later compares against the attestation
 * report.  It is a pure function of the page sequence: page
 * types, guest physical addresses and page contents, folded
 * together with SHA-384 exactly as the AMD SEV-SNP firmware
 * ABI specifies (the PAGE_INFO construction below).  Because
 * it is pure, the expected value for a given boot item can be
 * computed offline - which is what the shipped ramfs tool
 * does when it prints the measurement to pin.
 *
 * That only works if the tool and the VMM construct the same
 * page sequence from the same boot item.  This header is that
 * contract: the layout (which pages, in which order, at which
 * addresses, with contents built by which builders) is defined
 * once here, and both sides emit through tinycsnp_layout_emit.
 * A page the layout does not name is not measured; in
 * particular the guest's general RAM is populated after
 * launch and is not part of the digest - the boot item's
 * integrity chain continues in the guest through the checker
 * and its manifest, not through this digest.
 *
 * Layout v1, in emission order:
 *   1. command line page   (NORMAL, builder contents)
 *   2. boot parameters page (NORMAL, builder contents)
 *   3. kernel image pages  (NORMAL, file bytes, zero tail)
 *   4. ramfs image pages   (NORMAL, file bytes, zero tail)
 *   5. secrets page        (SECRETS, zero contents)
 *   6. VMSA page           (VMSA, builder contents)
 * A CPUID page is deliberately not in v1: adding one is a
 * layout revision (its contents depend on the host's CPUID,
 * which an offline tool cannot know for an unnamed host), and
 * the slot for it is reserved in the address map below.
 */
#ifndef TINYCSNP_LD_H
#define TINYCSNP_LD_H

#include <stddef.h>
#include <stdint.h>

#include "tinycsha384.h"

#define TINYCSNP_PAGE_SIZE 4096

/* Page types as they appear in the launch digest's PAGE_INFO
 * (AMD SEV-SNP firmware ABI, launch digest calculation).
 * These are not the SNP_LAUNCH_UPDATE page types; the two
 * numberings differ and both are defined, here and in
 * tinycvirt-sev.h respectively, under distinct names. */
#define TINYCSNP_LD_PAGE_NORMAL   0x01
#define TINYCSNP_LD_PAGE_VMSA     0x02
#define TINYCSNP_LD_PAGE_ZERO     0x03
#define TINYCSNP_LD_PAGE_SECRETS  0x04
#define TINYCSNP_LD_PAGE_CPUID    0x05

/* Guest physical addresses of the layout.  Kernel and ramfs
 * sit in low RAM; the secrets page just under 2 GiB; the VMSA
 * carries the architecture's conventional invalid GPA. */
#define TINYCSNP_CMDLINE_GPA    0x00060000ull
#define TINYCSNP_BOOTPARAMS_GPA 0x00070000ull
#define TINYCSNP_KERNEL_GPA     0x00100000ull
#define TINYCSNP_RAMFS_GPA      0x02000000ull
#define TINYCSNP_CPUID_GPA      0x7FFFD000ull /* reserved, not in v1 */
#define TINYCSNP_SECRETS_GPA    0x7FFFE000ull
#define TINYCSNP_VMSA_GPA       0xFFFFFFFFF000ull

/* Inputs the page builders need.  Everything in here is part
 * of what the measurement pins: two boot items that differ in
 * any field measure differently. */
struct tinycsnp_boot_cfg {
    uint64_t mem_size;    /* guest RAM size, for the memory map */
    uint64_t entry_rip;   /* VMSA: initial instruction pointer  */
    uint64_t entry_rsp;   /* VMSA: initial stack pointer        */
    uint64_t entry_cr3;   /* VMSA: initial page-table root      */
    const char *cmdline;  /* NUL-terminated; NULL means empty   */
};

/* ---------------------------------------------------------- */
/* The digest itself                                           */
/* ---------------------------------------------------------- */

struct tinycsnp_ld {
    uint8_t cur[TINYCSHA384_DIGEST_SIZE];
};

void tinycsnp_ld_init(struct tinycsnp_ld *ld);

/* Fold one page into the digest.  contents is the full
 * 4096-byte page as loaded; pass NULL for an all-zero page.
 * The contents are hashed, never stored. */
void tinycsnp_ld_add(struct tinycsnp_ld *ld, unsigned page_type,
                     uint64_t gpa, const uint8_t *contents);

void tinycsnp_ld_final(const struct tinycsnp_ld *ld,
                       uint8_t out[TINYCSHA384_DIGEST_SIZE]);

/* ---------------------------------------------------------- */
/* Page builders (contents the layout defines, shared so the  */
/* tool and the VMM build byte-identical pages)                */
/* ---------------------------------------------------------- */

void tinycsnp_build_cmdline_page(const struct tinycsnp_boot_cfg *cfg,
                                 uint8_t page[TINYCSNP_PAGE_SIZE]);
void tinycsnp_build_bootparams_page(const struct tinycsnp_boot_cfg *cfg,
                                    uint8_t page[TINYCSNP_PAGE_SIZE]);
void tinycsnp_build_vmsa_page(const struct tinycsnp_boot_cfg *cfg,
                              uint8_t page[TINYCSNP_PAGE_SIZE]);

/* ---------------------------------------------------------- */
/* The layout: emit the boot item's page sequence            */
/* ---------------------------------------------------------- */

/* Called once per page, in layout order.  Returning nonzero
 * stops the walk and makes the caller fail with that value. */
typedef int (*tinycsnp_page_cb)(void *ctx, unsigned page_type,
                                uint64_t gpa,
                                const uint8_t page[TINYCSNP_PAGE_SIZE]);

/* Walk the pages of a boot item (kernel image bytes + ramfs
 * image bytes + cfg).  Image tails are zero-padded to whole
 * pages.  Returns 0, or the callback's first nonzero value. */
int tinycsnp_layout_emit(const uint8_t *kernel, size_t kernel_len,
                         const uint8_t *ramfs, size_t ramfs_len,
                         const struct tinycsnp_boot_cfg *cfg,
                         tinycsnp_page_cb cb, void *ctx);

/* The expected launch measurement of a boot item: the layout
 * walk with the digest as the consumer. */
int tinycsnp_measure(const uint8_t *kernel, size_t kernel_len,
                     const uint8_t *ramfs, size_t ramfs_len,
                     const struct tinycsnp_boot_cfg *cfg,
                     uint8_t out[TINYCSHA384_DIGEST_SIZE]);

#endif /* TINYCSNP_LD_H */
