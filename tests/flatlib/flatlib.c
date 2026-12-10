/* flatlib.c - acceptance payload for the flat compiler
 * library (round 210).
 *
 * A flat program that links the shipped libtcc.a built for
 * ONE target and drives it through the hosted libtcc API,
 * unchanged: it creates a state, points the library path
 * at that target's sysroot on the service disk (the FAT
 * partition the peer seat's service Linux serves), compiles
 * the benchmark source (bench.c, embedded by the suite as
 * bench_src.h) and writes the product out through
 * tcc_output_file.  The suite builds one such payload per
 * (architecture, target) pair - the hosted shape, where
 * each target's compiler library belongs to one program -
 * and compares every product byte for byte against the
 * hosted compiler's product for the same target.
 *
 * The payload for the architecture's own none target
 * additionally runs the in-memory path: compile, relocate,
 * resolve bench_main, call it, and check the value - the
 * literal probes inside bench_main make the value a check
 * of the in-flat compiler's own literal parsing, not just
 * of the call machinery.
 *
 * Configuration (which target, which paths) is generated
 * by the suite into flatlib_cfg_<target>.h and selected
 * with -DFLATLIB_CFG_H=... at payload build time.
 */

#include <stdio.h>
#include <stdint.h>
#include <tinycplat.h>
#include <tinycplat-heap.h>
#include <tinycsvc-peer.h>
#include <tinycvirt-svc.h>

#include "libtcc.h"
#include "bench_src.h"
#include FLATLIB_CFG_H

#define EXPECTED_BENCH 10420

static int contains(const char *s, const char *needle)
{
    size_t n = 0, m = 0;
    while (needle[n]) n++;
    while (s[m]) {
        size_t k = 0;
        while (k < n && s[m + k] && s[m + k] == needle[k]) k++;
        if (k == n) return 1;
        m++;
    }
    return 0;
}

static void err_cb(void *opaque, const char *msg)
{
    (void)opaque;
    /* the callback hears warnings as well as errors (the
     * wasm headers redefine TMP_MAX, for one): keep the two
     * apart so the suite judges errors, not warnings */
    if (contains(msg, "warning"))
        printf("FLATLIB WARN %s\n", msg);
    else
        printf("FLATLIB ERR %s\n", msg);
}

static int compile_to_file(void)
{
    TCCState *s = tcc_new();
    if (!s) {
        printf("FLATLIB FAIL %s: tcc_new\n", FL_TNAME);
        return -1;
    }
    tcc_set_error_func(s, NULL, err_cb);
    tcc_set_lib_path(s, FL_LIBPATH);
    if (FL_OPTS[0])
        tcc_set_options(s, FL_OPTS);
    if (tcc_set_output_type(s, TCC_OUTPUT_EXE) != 0) {
        printf("FLATLIB FAIL %s: set_output_type\n", FL_TNAME);
        tcc_delete(s);
        return -1;
    }
    if (tcc_compile_string(s, bench_src) != 0) {
        printf("FLATLIB FAIL %s: compile\n", FL_TNAME);
        tcc_delete(s);
        return -1;
    }
    if (tcc_output_file(s, FL_OUTPATH) != 0) {
        printf("FLATLIB FAIL %s: output_file %s\n",
               FL_TNAME, FL_OUTPATH);
        tcc_delete(s);
        return -1;
    }
    tcc_delete(s);
    printf("FLATLIB COMPILED %s\n", FL_TNAME);
    return 0;
}

/* The self target's run leg, in the flat loading
 * contract's own shape: a cpu-only target has no
 * in-memory relocate step - the flat writer relocates
 * fully at link time, and tcc_relocate answers with that
 * named refusal (checked first, below).  Running the
 * compiled code means what the contract says: place the
 * image's bytes at its link base and enter the base the
 * way a function is called; the start shim clears .bss,
 * calls main and returns its result.  The image is
 * linked at the address of the payload's own reserved
 * buffer, written out, read back into that buffer, and
 * entered there.  The buffer carries an initializer so
 * it is part of the payload's file bytes, not its .bss:
 * the entry stub allocates the payload's file span as
 * loader code, and that span is the memory a flat
 * program in this seat may execute from - a .bss buffer
 * is data memory, and on aarch64 the firmware's tables
 * leave data memory non-executable (measured: an
 * instruction abort at the buffer's first byte, ESR
 * permission fault, when the buffer was in .bss). */
static unsigned char guest_img[2 * 1024 * 1024]
    __attribute__((aligned(4096))) = { 1 };

static int self_run(void)
{
    TCCState *s;
    char opts[64];
    FILE *f;
    long size;
    size_t got;
    int v;

    /* the memory path's relocate step is refused by name
     * for a cpu-only target - that refusal is part of the
     * API's flat behaviour and is checked, not worked
     * around */
    s = tcc_new();
    if (!s) {
        printf("FLATLIB FAIL self: tcc_new (memory state)\n");
        return -1;
    }
    tcc_set_error_func(s, NULL, err_cb);
    tcc_set_lib_path(s, FL_LIBPATH);
    if (tcc_set_output_type(s, TCC_OUTPUT_MEMORY) != 0) {
        printf("FLATLIB FAIL self: set_output_type (memory)\n");
        tcc_delete(s);
        return -1;
    }
    if (tcc_compile_string(s, bench_src) != 0) {
        printf("FLATLIB FAIL self: compile (memory)\n");
        tcc_delete(s);
        return -1;
    }
    if (tcc_relocate(s) >= 0) {
        printf("FLATLIB FAIL self: tcc_relocate not refused\n");
        tcc_delete(s);
        return -1;
    }
    tcc_delete(s);
    printf("FLATLIB SELF RELOCATE NAMED-REFUSAL OK\n");

    /* the run itself: link the image at the buffer's
     * address, write it out, read it back there, enter it */
    s = tcc_new();
    if (!s) {
        printf("FLATLIB FAIL self: tcc_new\n");
        return -1;
    }
    tcc_set_error_func(s, NULL, err_cb);
    tcc_set_lib_path(s, FL_LIBPATH);
    snprintf(opts, sizeof opts, "-Wl,-Ttext=0x%lx",
             (unsigned long)(uintptr_t)guest_img);
    tcc_set_options(s, opts);
    if (tcc_set_output_type(s, TCC_OUTPUT_EXE) != 0) {
        printf("FLATLIB FAIL self: set_output_type\n");
        tcc_delete(s);
        return -1;
    }
    if (tcc_compile_string(s, bench_src) != 0) {
        printf("FLATLIB FAIL self: compile\n");
        tcc_delete(s);
        return -1;
    }
    if (tcc_output_file(s, "/SELF.BIN") != 0) {
        printf("FLATLIB FAIL self: output_file\n");
        tcc_delete(s);
        return -1;
    }
    tcc_delete(s);

    f = fopen("/SELF.BIN", "rb");
    if (!f) {
        printf("FLATLIB FAIL self: reopen image\n");
        return -1;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0 || size > (long)sizeof guest_img) {
        printf("FLATLIB FAIL self: image size %ld\n", size);
        fclose(f);
        return -1;
    }
    got = fread(guest_img, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        printf("FLATLIB FAIL self: short read %zu of %ld\n",
               got, size);
        return -1;
    }
    printf("FLATLIB SELF IMAGE READ %ld\n", size);
    {
        typedef int (*entry_fn)(unsigned long);
        entry_fn enter = (entry_fn)(void *)guest_img;
        printf("FLATLIB SELF ENTERING\n");
        v = enter(0);
        printf("FLATLIB SELF RETURNED %d\n", v);
    }
    if (v != EXPECTED_BENCH) {
        printf("FLATLIB FAIL self: entry returned %d, want %d\n",
               v, EXPECTED_BENCH);
        return -1;
    }
    printf("FLATLIB SELF RUN OK %d\n", v);
    return 0;
}

int main(void)
{
    int fails = 0;
    int hrc;
    printf("FLATLIB START %s %s\n", FLATLIB_ARCH, FL_TNAME);
    /* Memory bring-up.  The heap's layer-2 default map is
     * written for the entry stubs' -kernel layouts; this
     * suite boots through the peer seat, whose partition
     * the entry stub published in the boot descriptor.
     * The heap header's own contract for that case: the
     * program declares its map at layer 1 - the flat
     * partition as RAM, everything up to the image end
     * (the descriptor page, the image itself) claimed -
     * and the layer-2 call then builds the heap on the
     * largest free span without touching the declared
     * map.  The channel window, ledger and frame pool
     * sit outside the flat partition, as does the stack
     * (the entry stub's own), so the free span is the
     * partition's tail. */
    {
        const struct tinycplat_bootinfo *bi = tinycplat_bootinfo();
        if (bi && bi->peer_desc) {
            const struct tinycplat_peer_desc *d =
                (const struct tinycplat_peer_desc *)
                (uintptr_t)bi->peer_desc;
            if (d->magic == TINYCPLAT_PEER_DESC_MAGIC
                && d->flat_mem_size != 0) {
                extern char _end[];
                uintptr_t lo = (uintptr_t)d->flat_mem_base;
                uintptr_t img_end =
                    ((uintptr_t)_end + 15) & ~(uintptr_t)15;
                hrc = tinycplat_mem_declare_ram(
                    (const void *)lo, (size_t)d->flat_mem_size);
                if (hrc == 0 && img_end > lo)
                    hrc = tinycplat_mem_claim(
                        (const void *)lo, (size_t)(img_end - lo),
                        "flatlib image");
                if (hrc != 0) {
                    printf("FLATLIB FAIL mem declare rc=%d\n",
                           hrc);
                    return 1;
                }
            }
        }
    }
    /* the heap's layer-2 bring-up call: without it the
     * platform heap has no region and every allocation
     * fails - a compiler cannot run on that */
    hrc = tinycplat_heap_init_default(NULL);
    if (hrc != 0) {
        printf("FLATLIB FAIL heap init rc=%d\n", hrc);
        return 1;
    }
    /* the sysroots and the products live on the service
     * disk: arm the service channel and drive it to READY
     * before the first compile.  (The binding would arm
     * lazily at the first file call, but a compiler whose
     * first file call races a still-booting service reads
     * the failure as a missing file.) */
    hrc = tinycvirt_svc_enable(NULL);
    if (hrc != 0) {
        printf("FLATLIB FAIL svc enable rc=%d\n", hrc);
        return 1;
    }
    tinycvirt_svc_bind_stdio();
    if (compile_to_file() != 0)
        fails++;
#if FL_SELF
    if (self_run() != 0)
        fails++;
#endif
    if (fails)
        printf("FLATLIB ONE FAILURES %d\n", fails);
    else
        printf("FLATLIB ONE DONE\n");
    return fails != 0;
}
