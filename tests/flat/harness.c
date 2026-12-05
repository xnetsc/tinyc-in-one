/* Loader harness for flat images, implementing the loading
   contract the cpu-only targets document: the image's bytes are
   placed at the link base, the memory covering the whole memory
   image (file bytes plus the .bss tail past the end of the
   file) is writable RAM, a valid stack exists (this process's
   own), and the image base is entered the way a function is
   called - the return address is in place and the entry
   returns here with the user entry's result.
 *
 * The harness deliberately dirties the whole region with 0xA5
 * before copying the file bytes in: only the file's own bytes
 * overwrite the dirt, so a .bss that reads as zero afterwards
 * was zeroed by the image's start shim, as the contract says.
 *
 *   harness <image> <base-hex> <expected-return>
 *
 * Exit status 0 iff the entry returns the expected value.
 * The harness is an ordinary hosted program of the image's own
 * architecture: built with the system compiler for x86_64 and
 * with the cross compilers (statically) for aarch64/riscv64,
 * where it runs under qemu user-mode emulation. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

int main(int argc, char **argv)
{
    FILE *f;
    long sz;
    unsigned char *buf;
    size_t memsz;
    void *base, *p;
    int rc, expected;

    if (argc != 4) {
        fprintf(stderr, "usage: harness <image> <base-hex> <expected>\n");
        return 2;
    }
    base = (void *)strtoul(argv[2], NULL, 0);
    expected = atoi(argv[3]);

    f = fopen(argv[1], "rb");
    if (!f) { perror("open image"); return 2; }
    fseek(f, 0, SEEK_END);
    sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = malloc(sz);
    if (!buf || fread(buf, 1, sz, f) != (size_t)sz) return 2;
    fclose(f);

    memsz = (size_t)sz + 0x2000; /* file bytes + .bss tail room */
    p = mmap(base, memsz, PROT_READ | PROT_WRITE | PROT_EXEC,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (p == MAP_FAILED) { perror("mmap"); return 2; }
    memset(p, 0xA5, memsz);
    memcpy(p, buf, sz);

    {
        typedef int (*entry_t)(void);
        rc = ((entry_t)p)();
    }
    printf("entry returned %d (expected %d)\n", rc, expected);
    return rc == expected ? 0 : 1;
}
