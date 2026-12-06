/* test-ld.c - host-side acceptance harness for the shared
 * launch-digest code (round 159, acceptance level 1).
 *
 * Two modes:
 *   test-ld seq <seqfile>
 *       Fold a page sequence file (same format ld-model.py
 *       reads) through the C implementation and print the
 *       digest.  The acceptance script diffs this against the
 *       independent Python model over identical sequences,
 *       including randomized ones.
 *   test-ld measure <kernel> <ramfs> <mem_size> <entry_rip>
 *               <entry_rsp> <entry_cr3> <cmdline>
 *       Print tinycsnp_measure() of a boot item.  The script
 *       rebuilds the same page sequence from the layout
 *       definition (extracting builder pages through
 *       test-ld page) and checks the model agrees.
 *   test-ld page <cmdline|bootparams|vmsa> <mem_size>
 *               <entry_rip> <entry_rsp> <entry_cr3> <cmdline>
 *               <outfile>
 *       Write one builder page to a file, so the model can
 *       fold the exact bytes the C builders produce.
 *
 * Also runs the SHA-384 known-answer checks from FIPS 180-4
 * examples ("abc" and the 112-byte message) before anything
 * else; a failure there fails the whole run.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tinycsha384.h"
#include "tinycsnp-ld.h"

static void hexout(const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        printf("%02x", p[i]);
    putchar('\n');
}

static int kat(void)
{
    static const char *msg2 =
        "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmn"
        "hijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
    uint8_t out[48];
    static const uint8_t want1[48] = {
        0xcb, 0x00, 0x75, 0x3f, 0x45, 0xa3, 0x5e, 0x8b,
        0xb5, 0xa0, 0x3d, 0x69, 0x9a, 0xc6, 0x50, 0x07,
        0x27, 0x2c, 0x32, 0xab, 0x0e, 0xde, 0xd1, 0x63,
        0x1a, 0x8b, 0x60, 0x5a, 0x43, 0xff, 0x5b, 0xed,
        0x80, 0x86, 0x07, 0x2b, 0xa1, 0xe7, 0xcc, 0x23,
        0x58, 0xba, 0xec, 0xa1, 0x34, 0xc8, 0x25, 0xa7
    };
    static const uint8_t want2[48] = {
        0x09, 0x33, 0x0c, 0x33, 0xf7, 0x11, 0x47, 0xe8,
        0x3d, 0x19, 0x2f, 0xc7, 0x82, 0xcd, 0x1b, 0x47,
        0x53, 0x11, 0x1b, 0x17, 0x3b, 0x3b, 0x05, 0xd2,
        0x2f, 0xa0, 0x80, 0x86, 0xe3, 0xb0, 0xf7, 0x12,
        0xfc, 0xc7, 0xc7, 0x1a, 0x55, 0x7e, 0x2d, 0xb9,
        0x66, 0xc3, 0xe9, 0xfa, 0x91, 0x74, 0x60, 0x39
    };

    tinycsha384("abc", 3, out);
    if (memcmp(out, want1, 48)) {
        fprintf(stderr, "KAT fail: sha384(\"abc\")\n");
        return 1;
    }
    tinycsha384(msg2, strlen(msg2), out);
    if (memcmp(out, want2, 48)) {
        fprintf(stderr, "KAT fail: sha384(112-byte message)\n");
        return 1;
    }
    return 0;
}

static uint8_t *readfile(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long n;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = malloc(n > 0 ? (size_t)n : 1);
    if (n > 0 && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(buf);
        return NULL;
    }
    fclose(f);
    *len = (size_t)n;
    return buf;
}

static int mode_seq(const char *path)
{
    FILE *f = fopen(path, "r");
    struct tinycsnp_ld ld;
    char line[1024];
    uint8_t out[48];

    if (!f) {
        perror(path);
        return 1;
    }
    tinycsnp_ld_init(&ld);
    while (fgets(line, sizeof line, f)) {
        unsigned type;
        unsigned long long gpa;
        char src[768];
        uint8_t page[4096];
        if (line[0] == '#' || line[0] == '\n')
            continue;
        if (sscanf(line, "%u %llx %767s", &type, &gpa, src) != 3) {
            fprintf(stderr, "bad seq line: %s", line);
            fclose(f);
            return 1;
        }
        if (!strcmp(src, "ZERO")) {
            tinycsnp_ld_add(&ld, type, gpa, NULL);
        } else {
            FILE *pf = fopen(src, "rb");
            size_t got;
            if (!pf) {
                perror(src);
                fclose(f);
                return 1;
            }
            got = fread(page, 1, sizeof page, pf);
            fclose(pf);
            if (got != sizeof page) {
                fprintf(stderr, "%s: short page (%zu)\n", src, got);
                fclose(f);
                return 1;
            }
            tinycsnp_ld_add(&ld, type, gpa, page);
        }
    }
    fclose(f);
    tinycsnp_ld_final(&ld, out);
    hexout(out, 48);
    return 0;
}

static void fill_cfg(struct tinycsnp_boot_cfg *cfg, char **argv)
{
    cfg->mem_size = strtoull(argv[0], NULL, 0);
    cfg->entry_rip = strtoull(argv[1], NULL, 0);
    cfg->entry_rsp = strtoull(argv[2], NULL, 0);
    cfg->entry_cr3 = strtoull(argv[3], NULL, 0);
    cfg->cmdline = argv[4];
}

int main(int argc, char **argv)
{
    if (kat())
        return 1;
    if (argc >= 2 && !strcmp(argv[1], "seq") && argc == 3)
        return mode_seq(argv[2]);
    if (argc >= 2 && !strcmp(argv[1], "measure") && argc == 9) {
        size_t klen, rlen;
        uint8_t *k = readfile(argv[2], &klen);
        uint8_t *r = readfile(argv[3], &rlen);
        struct tinycsnp_boot_cfg cfg;
        uint8_t out[48];
        if (!k || !r) {
            fprintf(stderr, "cannot read boot item files\n");
            return 1;
        }
        fill_cfg(&cfg, argv + 4);
        if (tinycsnp_measure(k, klen, r, rlen, &cfg, out)) {
            fprintf(stderr, "measure failed\n");
            return 1;
        }
        hexout(out, 48);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "page") && argc == 9) {
        struct tinycsnp_boot_cfg cfg;
        uint8_t page[4096];
        FILE *f;
        fill_cfg(&cfg, argv + 3);
        if (!strcmp(argv[2], "cmdline"))
            tinycsnp_build_cmdline_page(&cfg, page);
        else if (!strcmp(argv[2], "bootparams"))
            tinycsnp_build_bootparams_page(&cfg, page);
        else if (!strcmp(argv[2], "vmsa"))
            tinycsnp_build_vmsa_page(&cfg, page);
        else {
            fprintf(stderr, "unknown page kind %s\n", argv[2]);
            return 1;
        }
        f = fopen(argv[8], "wb");
        if (!f) {
            perror(argv[8]);
            return 1;
        }
        fwrite(page, 1, sizeof page, f);
        fclose(f);
        return 0;
    }
    fprintf(stderr, "usage: test-ld seq|measure|page ...\n");
    return 2;
}
