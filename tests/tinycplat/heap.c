/* Heap test: the memory surface of the platform library
 * (tinycplat-heap.h) - memory map registry, the general
 * allocator and the one-call default heap.
 *
 * Phase 1 runs the allocator behaviour suite against one
 * explicit layer-1 region: alignment, write/read patterns,
 * free-then-reuse at the same address, realloc growing in
 * place (into a freed neighbour) and by moving, calloc zeroing
 * over dirtied blocks, fragmentation (holes that must NOT
 * satisfy a big request, then full coalescing that must),
 * metadata integrity (a word written one past a block's usable
 * payload lands on its footer and tinycplat_heap_check() must
 * catch it; same for a damaged header check word), overlap
 * refusal in both directions, and the lock hooks.
 *
 * Phase 2 exercises the registry and the convenience layer:
 * the phase-1 region is consumed whole, a claim is registered
 * inside the architecture's default RAM window, and
 * tinycplat_heap_init_default() must build the default heap on
 * the largest remaining free span - allocations then have to
 * land inside that span, provably outside the claim and
 * outside the phase-1 region.
 *
 * Prints HEAP-OK and returns 0 when every observation holds;
 * otherwise prints HEAP-FAIL <code> and returns the code.
 */
#include "tinycplat.h"
#include "tinycplat-heap.h"

#if defined(__x86_64__)
/* identity-mapped window is 0..8 MiB; the explicit region sits
 * above the stub's stack reservation */
static const uintptr_t R1_BASE = 0x400000;
static const size_t    R1_SIZE = 0x400000;
static const uintptr_t CLAIM_BASE = 0x200000;
static const size_t    CLAIM_SIZE = 0x100000;
static const uintptr_t DEF_MIN = 0x300000;   /* claim end        */
static const uintptr_t DEF_MAX = 0x400000;   /* R1 base          */
#elif defined(__aarch64__)
static const uintptr_t R1_BASE = 0x42000000;
static const size_t    R1_SIZE = 0x2000000;
static const uintptr_t CLAIM_BASE = 0x40210000;
static const size_t    CLAIM_SIZE = 0x1000000;
static const uintptr_t DEF_MIN = 0x44000000; /* past R1's end: the
    largest free span is the one above the explicit region   */
static const uintptr_t DEF_MAX = 0x48000000;
#elif defined(__riscv) && __riscv_xlen == 64
static const uintptr_t R1_BASE = 0x82000000;
static const size_t    R1_SIZE = 0x2000000;
static const uintptr_t CLAIM_BASE = 0x80410000;
static const size_t    CLAIM_SIZE = 0x1000000;
static const uintptr_t DEF_MIN = 0x84000000;
static const uintptr_t DEF_MAX = 0x88000000;
#endif

static int fail(int code)
{
    tinycplat_puts("HEAP-FAIL ");
    tinycplat_print_dec(code);
    tinycplat_puts("\n");
    return code;
}

static void fill_pat(char *p, size_t n, unsigned seed)
{
    size_t i;
    for (i = 0; i < n; i++)
        p[i] = (char)(seed + (unsigned)i * 31u + ((unsigned)i >> 4));
}

static int check_pat(const char *p, size_t n, unsigned seed)
{
    size_t i;
    for (i = 0; i < n; i++)
        if (p[i] != (char)(seed + (unsigned)i * 31u + ((unsigned)i >> 4)))
            return -1;
    return 0;
}

static unsigned long lock_calls, unlock_calls;

static void counting_lock(void *ctx)
{
    (void)ctx;
    lock_calls++;
}

static void counting_unlock(void *ctx)
{
    (void)ctx;
    unlock_calls++;
}

static void *blocks[96];
static void *guards[128];

int main(void)
{
    struct tinycplat_heap_state *hs = tinycplat_heap_get_state();
    char *p, *q;
    int i, rc;

    tinycplat_console_bringup(0);

    /* ---- phase 0: no heap before one is built ---------------- */
    if (malloc(8) != 0)
        return fail(10);

    /* ---- phase 1: explicit layer-1 region -------------------- */
    if (tinycplat_heap_add_region((void *)R1_BASE, R1_SIZE) != 0)
        return fail(11);
    if (hs->region_count != 1)
        return fail(12);

    /* basic allocation: alignment, usable size, pattern */
    p = (char *)malloc(100);
    if (!p)
        return fail(13);
    if (((uintptr_t)p & 15) != 0)
        return fail(15);
    if (tinycplat_heap_usable_size(p) < 100)
        return fail(16);
    fill_pat(p, 100, 3);
    if (check_pat(p, 100, 3) != 0)
        return fail(14);
    free(p);

    /* aligned allocation family */
    p = (char *)aligned_alloc(256, 1000);
    if (!p)
        return fail(20);
    if (((uintptr_t)p & 255) != 0)
        return fail(21);
    fill_pat(p, 1000, 9);
    if (check_pat(p, 1000, 9) != 0)
        return fail(21);
    q = (char *)realloc(p, 500);        /* shrink keeps the block */
    if (q != p || check_pat(q, 500, 9) != 0)
        return fail(22);
    free(q);
    {
        void *sentinel = (void *)(uintptr_t)0x1234;
        void *out = sentinel;
        if (posix_memalign(&out, 24, 100) != 22 || out != sentinel)
            return fail(24);
        if (posix_memalign(&out, 4096, 100) != 0)
            return fail(22);
        if (((uintptr_t)out & 4095) != 0)
            return fail(23);
        free(out);
    }
    p = (char *)memalign(64, 50);
    if (!p || ((uintptr_t)p & 63) != 0)
        return fail(25);
    free(p);

    /* free really recovers: same size, same address back */
    p = (char *)malloc(1000);
    if (!p)
        return fail(30);
    free(p);
    q = (char *)malloc(1000);
    if (q != p)
        return fail(30);
    free(q);

    /* realloc: grow in place into a freed neighbour */
    {
        char *a = (char *)malloc(200);
        char *b = (char *)malloc(200);
        char *a2;
        if (!a || !b)
            return fail(40);
        fill_pat(a, 200, 5);
        free(b);
        a2 = (char *)realloc(a, 300);
        if (a2 != a)
            return fail(40);
        if (check_pat(a2, 200, 5) != 0)
            return fail(41);
        a2 = (char *)realloc(a2, 64);   /* shrink in place */
        if (a2 != a || check_pat(a2, 64, 5) != 0)
            return fail(42);
        free(a2);
    }
    /* realloc: grow by moving when the neighbour is live */
    {
        char *x = (char *)malloc(128);
        char *y = (char *)malloc(128);
        char *x2;
        if (!x || !y)
            return fail(43);
        fill_pat(x, 128, 11);
        x2 = (char *)realloc(x, R1_SIZE / 2);
        if (!x2 || x2 == x)
            return fail(43);
        if (check_pat(x2, 128, 11) != 0)
            return fail(43);
        free(x2);
        free(y);
    }

    /* calloc zeroes: dirty 32 same-size blocks, free them all,
     * then calloc the same total - it must not see the dirt */
    {
        void *d[32];
        char *c;
        size_t j;
        for (i = 0; i < 32; i++) {
            d[i] = malloc(512);
            if (!d[i])
                return fail(31);
            for (j = 0; j < 512; j++)
                ((char *)d[i])[j] = (char)0xA5;
        }
        for (i = 0; i < 32; i++)
            free(d[i]);
        c = (char *)calloc(64, 8);
        if (!c)
            return fail(31);
        for (j = 0; j < 512; j++)
            if (c[j] != 0)
                return fail(31);
        free(c);
    }

    /* fragmentation: 96 blocks, free every other one; the holes
     * are one block each and separated, so an 8192 request must
     * fail - after the tail is consumed by a guard block sized
     * from the live free_bytes accounting - while a 4096
     * request still fits a hole.  Free everything and a 1 MiB
     * request must succeed again: full coalescing. */
    {
        size_t tail;
        void *guard_blk, *hole, *big;
        for (i = 0; i < 96; i++) {
            blocks[i] = malloc(4096);
            if (!blocks[i])
                return fail(52);
        }
        tail = hs->free_bytes;
        if (tail < 16384)
            return fail(52);
        guard_blk = malloc(tail - 8192);
        if (!guard_blk)
            return fail(52);
        for (i = 1; i < 96; i += 2)
            free(blocks[i]);
        if (malloc(8192) != 0)
            return fail(50);
        hole = malloc(4096);
        if (!hole)
            return fail(51);
        free(hole);
        for (i = 0; i < 96; i += 2)
            free(blocks[i]);
        free(guard_blk);
        big = malloc(1024 * 1024);
        if (!big)
            return fail(52);
        free(big);
        if (tinycplat_heap_check() != 0)
            return fail(53);
    }

    /* metadata integrity: one word past the usable payload is
     * the block's footer; damaging it - or a header check word -
     * must be caught by tinycplat_heap_check() */
    {
        char *u = (char *)malloc(64);
        char *v = (char *)malloc(64);
        uint64_t *ftr, *chk;
        uint64_t saved;
        if (!u || !v)
            return fail(60);
        if (tinycplat_heap_check() != 0)
            return fail(60);
        ftr = (uint64_t *)(u + tinycplat_heap_usable_size(u));
        saved = *ftr;
        *ftr = saved ^ 0xFF;
        if (tinycplat_heap_check() == 0)
            return fail(61);
        *ftr = saved;
        if (tinycplat_heap_check() != 0)
            return fail(62);
        chk = (uint64_t *)v - 1;        /* header check word */
        saved = *chk;
        *chk = saved ^ 1;
        if (tinycplat_heap_check() == 0)
            return fail(63);
        *chk = saved;
        if (tinycplat_heap_check() != 0)
            return fail(64);
        free(u);
        free(v);
    }

    /* overlap refusal in both directions */
    if (tinycplat_heap_add_region((void *)R1_BASE, 4096) !=
        TINYCPLAT_HEAP_EOVERLAP)
        return fail(70);
    if (tinycplat_mem_claim((const void *)R1_BASE, 4096, "test") !=
        TINYCPLAT_HEAP_EOVERLAP)
        return fail(71);

    /* lock hooks are really taken; the IRQ pair balances */
    lock_calls = 0;
    unlock_calls = 0;
    if (tinycplat_heap_set_lock(counting_lock, counting_unlock, 0) != 0)
        return fail(80);
    p = (char *)malloc(32);
    if (!p)
        return fail(80);
    free(p);
    if (lock_calls == 0 || lock_calls != unlock_calls)
        return fail(80);
    if (tinycplat_heap_set_lock(tinycplat_heap_lock_irq,
                                tinycplat_heap_unlock_irq, 0) != 0)
        return fail(81);
    p = (char *)malloc(32);
    if (!p)
        return fail(81);
    free(p);
    tinycplat_heap_set_lock(0, 0, 0);

    /* ---- phase 2: registry + default heap -------------------- */

    /* consume the explicit region whole */
    {
        int n = 0;
        void *g;
        while (n < 128 && (g = malloc(1024 * 1024)) != 0)
            guards[n++] = g;
        if (n == 0)
            return fail(82);
        /* guards stay allocated across init_default */
        rc = tinycplat_mem_claim((const void *)CLAIM_BASE, CLAIM_SIZE,
                                  "test-reserve");
        if (rc != 0)
            return fail(83);
        if (tinycplat_heap_init_default(0) != 0)
            return fail(84);
        if (hs->region_count != 2)
            return fail(85);
        p = (char *)malloc(12345);
        if (!p)
            return fail(86);
        if ((uintptr_t)p < DEF_MIN || (uintptr_t)p >= DEF_MAX)
            return fail(87);
        fill_pat(p, 12345, 17);
        if (check_pat(p, 12345, 17) != 0)
            return fail(87);
        free(p);
        /* a second convenience call redoes nothing */
        if (tinycplat_heap_init_default(0) != 0 || hs->region_count != 2)
            return fail(88);
        while (n > 0)
            free(guards[--n]);
        if (tinycplat_heap_check() != 0)
            return fail(89);
    }

    tinycplat_puts("HEAP-OK\n");
    return 0;
}
