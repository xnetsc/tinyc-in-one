/* tinycsha384.h - SHA-384 (FIPS 180-4) in plain C, with no
 * platform dependencies beyond <stdint.h>/<stddef.h>.
 *
 * One implementation, three consumers in this tree: the
 * SEV-SNP launch-digest code (tinycsnp-ld.h), the shipped
 * ramfs tool (tools/sevramfs.c), and the measured-boot
 * checker, which hashes files against its manifest with it.
 * Sharing the source is deliberate: the three places must
 * agree bit for bit on what a hash is, and there is exactly
 * one place to be wrong.
 */
#ifndef TINYCSHA384_H
#define TINYCSHA384_H

#include <stddef.h>
#include <stdint.h>

#define TINYCSHA384_DIGEST_SIZE 48
#define TINYCSHA384_BLOCK_SIZE  128

struct tinycsha384 {
    uint64_t h[8];
    uint64_t total;              /* bytes fed so far (low word) */
    uint8_t  block[TINYCSHA384_BLOCK_SIZE];
    unsigned used;               /* bytes buffered in block     */
};

void tinycsha384_init(struct tinycsha384 *s);
void tinycsha384_update(struct tinycsha384 *s, const void *data,
                        size_t len);
void tinycsha384_final(struct tinycsha384 *s,
                       uint8_t out[TINYCSHA384_DIGEST_SIZE]);

/* One-shot convenience. */
void tinycsha384(const void *data, size_t len,
                 uint8_t out[TINYCSHA384_DIGEST_SIZE]);

#endif /* TINYCSHA384_H */
