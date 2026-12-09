/* Platform library for cpu-only (flat) targets: the memory
 * surface - memory map registry and general-purpose heap.
 *
 * One portable C implementation for all three architectures;
 * nothing in this file is architecture code.  The only
 * architecture inputs are the default memory maps at the bottom
 * (the RAM window and reservations of the entry layouts the
 * boot stubs establish) and the interrupt face the IRQ lock
 * hooks build on.
 *
 * Block design (boundary tags, first fit, splitting, both-way
 * coalescing):
 *
 *   Every block is a multiple of 16 bytes with a 16-byte header
 *   and an 8-byte footer:
 *
 *     +0    uint64 size_flags: total block size in the high
 *           bits (low 4 bits are flags: bit0 in-use, bit1
 *           aligned-payload), 
 *     +8    uint64 check: size_flags ^ MAGIC ^ block address -
 *           the word an out-of-bounds write through the payload
 *           below is most likely to meet, and the word
 *           tinycplat_heap_check() verifies,
 *     +16   payload (a free block keeps its free-list links in
 *           its first 16 payload bytes),
 *     end-8 uint64 footer: a plain copy of size_flags, which is
 *           what makes backward coalescing possible.
 *
 *   A normal payload starts at block+16 and is therefore
 *   16-byte aligned.  An allocation asking for more alignment
 *   over-allocates: the payload is placed at the aligned address
 *   inside the block and the offset back to the block start is
 *   stored, tagged with low bits 2, in the word just below the
 *   payload (and once more at block+16, where the integrity
 *   walk reads it).  free() recovers the block start from that
 *   word; the tag, the bounded offset range and a full header
 *   validation keep a normal block's check word from ever being
 *   mistaken for an offset.
 *
 * The DMA coherent pool of the PCIe surface is deliberately not
 * in this file: it is a device-facing primitive pool with its
 * own static accounting (see tinycplat-pci.h).  The two pools
 * never share a span - that pool lives inside the library
 * image, and the image span is claimed in the default map.
 */

#include "tinycplat-heap.h"
#include "tinycplat.h"

struct tinycplat_mem_state tinycplat_mem_state;
struct tinycplat_heap_state tinycplat_heap_state;

struct tinycplat_mem_state *tinycplat_mem_get_state(void)
{
    return &tinycplat_mem_state;
}

struct tinycplat_heap_state *tinycplat_heap_get_state(void)
{
    return &tinycplat_heap_state;
}

/* ---------------------------------------------------------------- */
/* spans                                                             */
/* ---------------------------------------------------------------- */

static int span_overlaps(uintptr_t ab, size_t as, uintptr_t bb, size_t bs)
{
    if (as == 0 || bs == 0)
        return 0;
    return ab < bb + bs && bb < ab + as;
}

static int span_inside(uintptr_t ib, size_t is, uintptr_t ob, size_t os)
{
    return ib >= ob && ib + is <= ob + os;
}

/* ---------------------------------------------------------------- */
/* memory map registry                                               */
/* ---------------------------------------------------------------- */

int tinycplat_mem_declare_ram(const void *base, size_t size)
{
    struct tinycplat_mem_state *ms = &tinycplat_mem_state;
    uintptr_t b = (uintptr_t)base;
    int i;

    if (size == 0 || (b & 15) != 0 || (size & 15) != 0)
        return TINYCPLAT_HEAP_EINVAL;
    for (i = 0; i < ms->ram_count; i++) {
        if (ms->ram[i].base == b && ms->ram[i].size == size)
            return 0;                       /* identical: no-op */
        if (span_overlaps(b, size, ms->ram[i].base, ms->ram[i].size))
            return TINYCPLAT_HEAP_EOVERLAP;
    }
    if (ms->ram_count >= TINYCPLAT_MEM_MAX_RAM)
        return TINYCPLAT_HEAP_ENOSPACE;
    ms->ram[ms->ram_count].base = b;
    ms->ram[ms->ram_count].size = size;
    ms->ram[ms->ram_count].owner = 0;
    ms->ram_count++;
    return 0;
}

int tinycplat_mem_claim(const void *base, size_t size, const char *owner)
{
    struct tinycplat_mem_state *ms = &tinycplat_mem_state;
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    uintptr_t b = (uintptr_t)base;
    int i;

    if (size == 0)
        return TINYCPLAT_HEAP_EINVAL;
    for (i = 0; i < ms->claim_count; i++)
        if (span_overlaps(b, size, ms->claims[i].base, ms->claims[i].size))
            return TINYCPLAT_HEAP_EOVERLAP;
    for (i = 0; i < hs->region_count; i++)
        if (span_overlaps(b, size, hs->regions[i].base,
                          hs->regions[i].size))
            return TINYCPLAT_HEAP_EOVERLAP;
    if (ms->claim_count >= TINYCPLAT_MEM_MAX_CLAIMS)
        return TINYCPLAT_HEAP_ENOSPACE;
    ms->claims[ms->claim_count].base = b;
    ms->claims[ms->claim_count].size = size;
    ms->claims[ms->claim_count].owner = owner;
    ms->claim_count++;
    return 0;
}

int tinycplat_mem_is_claimed(const void *base, size_t size)
{
    struct tinycplat_mem_state *ms = &tinycplat_mem_state;
    uintptr_t b = (uintptr_t)base;
    int i;

    for (i = 0; i < ms->claim_count; i++)
        if (span_overlaps(b, size, ms->claims[i].base, ms->claims[i].size))
            return 1;
    return 0;
}

/* Collect every "cut" interval over the declared RAM: the
 * claims and the live heap regions.  largest_free walks each
 * RAM span and returns the widest gap between cuts. */
#define MEM_MAX_CUTS (TINYCPLAT_MEM_MAX_CLAIMS + TINYCPLAT_HEAP_MAX_REGIONS)

int tinycplat_mem_largest_free(uintptr_t *base_out, size_t *size_out)
{
    struct tinycplat_mem_state *ms = &tinycplat_mem_state;
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    uintptr_t cut_base[MEM_MAX_CUTS];
    size_t cut_size[MEM_MAX_CUTS];
    int ncuts = 0, i, r;
    uintptr_t best_base = 0;
    size_t best_size = 0;

    for (i = 0; i < ms->claim_count; i++) {
        cut_base[ncuts] = ms->claims[i].base;
        cut_size[ncuts] = ms->claims[i].size;
        ncuts++;
    }
    for (i = 0; i < hs->region_count; i++) {
        cut_base[ncuts] = hs->regions[i].base;
        cut_size[ncuts] = hs->regions[i].size;
        ncuts++;
    }

    for (r = 0; r < ms->ram_count; r++) {
        uintptr_t cur = ms->ram[r].base;
        uintptr_t end = cur + ms->ram[r].size;
        for (;;) {
            uintptr_t gap_end = end;
            uintptr_t next_cur = 0;
            int advanced = 0;
            for (i = 0; i < ncuts; i++) {
                uintptr_t cb = cut_base[i];
                uintptr_t ce = cb + cut_size[i];
                if (ce <= cur || cb >= end)
                    continue;               /* outside the rest */
                if (cb < gap_end)
                    gap_end = cb;           /* nearest cut ahead */
                if (ce > cur && (next_cur == 0 || ce < next_cur)) {
                    next_cur = ce;          /* where we resume   */
                    advanced = 1;
                }
            }
            if (gap_end > cur && gap_end - cur > best_size) {
                best_size = gap_end - cur;
                best_base = cur;
            }
            if (!advanced)
                break;
            cur = next_cur;
        }
    }

    if (best_size == 0)
        return TINYCPLAT_HEAP_ENOSPACE;
    if (base_out)
        *base_out = best_base;
    if (size_out)
        *size_out = best_size;
    return 0;
}

/* ---------------------------------------------------------------- */
/* allocator core                                                    */
/* ---------------------------------------------------------------- */

#define BLK_HDR   16              /* header bytes before payload   */
#define BLK_FTR   8               /* footer bytes after payload    */
#define BLK_OVH   (BLK_HDR + BLK_FTR)
#define BLK_MIN   48              /* smallest block, total         */
#define BLK_USED  0x1ULL
#define BLK_ALN   0x2ULL
#define BLK_FLAGS 0xFULL
#define HEAP_MAGIC 0x54494E5948454150ULL /* "TINYHEAP" */

struct blk {
    uint64_t sf;
    uint64_t check;
};

struct fl_node {
    struct fl_node *next;
    struct fl_node *prev;
};

static size_t blk_size(const struct blk *b)
{
    return (size_t)(b->sf & ~BLK_FLAGS);
}

static uint64_t *blk_footer(struct blk *b)
{
    return (uint64_t *)((char *)b + blk_size(b) - BLK_FTR);
}

static void blk_write(struct blk *b, size_t size, uint64_t flags)
{
    uint64_t sf = (uint64_t)size | flags;
    b->sf = sf;
    b->check = sf ^ HEAP_MAGIC ^ (uint64_t)(uintptr_t)b;
    *blk_footer(b) = sf;
}

static int blk_hdr_valid(const struct blk *b)
{
    size_t sz = blk_size(b);
    if (sz < BLK_MIN || (sz & 15) != 0)
        return 0;
    return b->check == (b->sf ^ HEAP_MAGIC ^ (uint64_t)(uintptr_t)b);
}

static int blk_footer_ok(struct blk *b)
{
    return *blk_footer(b) == b->sf;
}

static struct fl_node *blk_node(struct blk *b)
{
    return (struct fl_node *)((char *)b + BLK_HDR);
}

static struct blk *node_blk(struct fl_node *n)
{
    return (struct blk *)((char *)n - BLK_HDR);
}

static void fl_insert(struct blk *b)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    struct fl_node *n = blk_node(b);
    n->prev = 0;
    n->next = (struct fl_node *)hs->free_head;
    if (n->next)
        n->next->prev = n;
    hs->free_head = n;
}

static void fl_remove(struct blk *b)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    struct fl_node *n = blk_node(b);
    if (n->prev)
        n->prev->next = n->next;
    else
        hs->free_head = n->next;
    if (n->next)
        n->next->prev = n->prev;
    n->next = 0;
    n->prev = 0;
}

static int region_bounds(uintptr_t addr, uintptr_t *lo, uintptr_t *hi)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    int i;
    for (i = 0; i < hs->region_count; i++) {
        uintptr_t rb = hs->regions[i].base;
        uintptr_t re = rb + hs->regions[i].size;
        if (addr >= rb && addr < re) {
            *lo = rb;
            *hi = re;
            return 0;
        }
    }
    return -1;
}

static size_t round_up_16(size_t v)
{
    return (v + 15) & ~(size_t)15;
}

/* Recover the block header for a live payload pointer, through
 * the offset word when the block carries an aligned payload. */
static struct blk *blk_from_payload(const void *ptr)
{
    uintptr_t p = (uintptr_t)ptr;
    uint64_t w;
    struct blk *b;

    if (p < BLK_HDR)
        return 0;
    w = *(const uint64_t *)(p - 8);
    if ((w & 3) == 2) {
        uint64_t off = w & ~(uint64_t)7;
        if (off >= BLK_HDR + 8 && off <= TINYCPLAT_HEAP_MAX_ALIGN + BLK_HDR + 8) {
            b = (struct blk *)(p - (uintptr_t)off);
            if (blk_hdr_valid(b) && (b->sf & BLK_USED) &&
                (b->sf & BLK_ALN) && blk_footer_ok(b))
                return b;
        }
    }
    b = (struct blk *)(p - BLK_HDR);
    if (blk_hdr_valid(b) && (b->sf & BLK_USED) && !(b->sf & BLK_ALN) &&
        blk_footer_ok(b))
        return b;
    return 0;
}

static void heap_lock(void)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    if (hs->lock_fn)
        hs->lock_fn(hs->lock_ctx);
}

static void heap_unlock(void)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    if (hs->unlock_fn)
        hs->unlock_fn(hs->lock_ctx);
}

/* Split the tail of block b (currently being handed out or
 * shrunk) into a free block at newsize, coalescing it with the
 * physically next block when that one is free.  The caller has
 * already accounted b at its old size; this helper moves the
 * tail bytes from used-side accounting to free-side.  Used by
 * realloc's shrink path; the alloc path splits inline because
 * its block starts out free. */
static void release_tail(struct blk *b, size_t newsize)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    size_t oldsize = blk_size(b);
    size_t tsize = oldsize - newsize;
    struct blk *tail = (struct blk *)((char *)b + newsize);
    uintptr_t lo, hi, nxt;

    if (region_bounds((uintptr_t)b, &lo, &hi) == 0) {
        nxt = (uintptr_t)tail + tsize;
        if (nxt < hi) {
            struct blk *nb = (struct blk *)nxt;
            if (blk_hdr_valid(nb) && !(nb->sf & BLK_USED) &&
                blk_footer_ok(nb)) {
                fl_remove(nb);
                hs->free_bytes -= blk_size(nb);
                tsize += blk_size(nb);
            }
        }
    }
    blk_write(tail, tsize, 0);
    fl_insert(tail);
    hs->free_bytes += tsize;
    hs->used_bytes -= oldsize - newsize;
    blk_write(b, newsize, b->sf & (BLK_USED | BLK_ALN));
}

static void *alloc_locked(size_t size, size_t align)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    size_t need, bsz, kept;
    struct fl_node *n;
    struct blk *b = 0;
    uintptr_t p;
    uint64_t flags;

    if (size == 0)
        size = 1;
    if (align <= 16) {
        need = round_up_16(BLK_OVH + size);
        if (need < BLK_MIN)
            need = BLK_MIN;
    } else {
        need = round_up_16(size + align + BLK_OVH + 8);
        if (need < BLK_MIN)
            need = BLK_MIN;
    }

    for (n = (struct fl_node *)hs->free_head; n; n = n->next) {
        struct blk *cand = node_blk(n);
        if (blk_size(cand) >= need) {
            b = cand;
            break;
        }
    }
    if (!b)
        return 0;

    bsz = blk_size(b);
    fl_remove(b);
    hs->free_bytes -= bsz;
    kept = bsz;
    if (bsz - need >= BLK_MIN) {
        struct blk *tail = (struct blk *)((char *)b + need);
        blk_write(tail, bsz - need, 0);
        fl_insert(tail);
        hs->free_bytes += bsz - need;
        kept = need;
    }

    flags = BLK_USED;
    if (align > 16) {
        uintptr_t off;
        p = ((uintptr_t)b + BLK_HDR + 8 + align - 1) & ~(uintptr_t)(align - 1);
        off = p - (uintptr_t)b;
        *(uint64_t *)(p - 8) = (uint64_t)off | 2;
        *(uint64_t *)((char *)b + BLK_HDR) = (uint64_t)off | 2;
        flags |= BLK_ALN;
    } else {
        p = (uintptr_t)b + BLK_HDR;
    }
    blk_write(b, kept, flags);
    hs->used_bytes += kept;
    hs->n_allocs++;
    return (void *)p;
}

static void free_locked(void *ptr)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    struct blk *b;
    size_t size;
    uintptr_t lo, hi, nxt;

    b = blk_from_payload(ptr);
    if (!b)
        return;
    size = blk_size(b);
    hs->used_bytes -= size;
    hs->n_frees++;

    if (region_bounds((uintptr_t)b, &lo, &hi) != 0)
        return;                     /* cannot happen; stay safe */

    nxt = (uintptr_t)b + size;
    if (nxt < hi) {
        struct blk *nb = (struct blk *)nxt;
        if (blk_hdr_valid(nb) && !(nb->sf & BLK_USED) &&
            blk_footer_ok(nb)) {
            fl_remove(nb);
            hs->free_bytes -= blk_size(nb);
            size += blk_size(nb);
        }
    }
    if ((uintptr_t)b > lo) {
        uint64_t psf = *(uint64_t *)((uintptr_t)b - BLK_FTR);
        size_t psize = (size_t)(psf & ~BLK_FLAGS);
        if (psize >= BLK_MIN && (psize & 15) == 0 &&
            psize <= (uintptr_t)b - lo) {
            struct blk *pb = (struct blk *)((uintptr_t)b - psize);
            if (pb->sf == psf && blk_hdr_valid(pb) &&
                !(pb->sf & BLK_USED)) {
                fl_remove(pb);
                hs->free_bytes -= psize;
                b = pb;
                size += psize;
            }
        }
    }
    blk_write(b, size, 0);
    fl_insert(b);
    hs->free_bytes += size;
}

static void *realloc_locked(void *ptr, size_t size)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    struct blk *b;
    size_t bsz, capacity, newsize;
    uintptr_t p = (uintptr_t)ptr;
    uintptr_t lo, hi, nxt;

    if (size == 0) {
        free_locked(ptr);
        return 0;
    }
    b = blk_from_payload(ptr);
    if (!b)
        return 0;
    bsz = blk_size(b);
    capacity = bsz - (size_t)(p - (uintptr_t)b) - BLK_FTR;

    if (size <= capacity) {
        /* shrink (or same): split the tail when it can stand
         * as a block of its own */
        newsize = round_up_16((size_t)(p - (uintptr_t)b) + size + BLK_FTR);
        if (bsz - newsize >= BLK_MIN)
            release_tail(b, newsize);
        return ptr;
    }

    /* grow in place: absorb a free physical successor */
    if (!(b->sf & BLK_ALN) &&
        region_bounds((uintptr_t)b, &lo, &hi) == 0) {
        nxt = (uintptr_t)b + bsz;
        if (nxt < hi) {
            struct blk *nb = (struct blk *)nxt;
            size_t need = round_up_16(BLK_OVH + size);
            if (blk_hdr_valid(nb) && !(nb->sf & BLK_USED) &&
                blk_footer_ok(nb) && bsz + blk_size(nb) >= need) {
                size_t merged = bsz + blk_size(nb);
                fl_remove(nb);
                hs->free_bytes -= blk_size(nb);
                hs->used_bytes += blk_size(nb);
                blk_write(b, merged, BLK_USED);
                if (merged - need >= BLK_MIN)
                    release_tail(b, need);
                return ptr;
            }
        }
    }

    /* move */
    {
        void *np = alloc_locked(size, 16);
        size_t ncopy = capacity < size ? capacity : size;
        size_t i;
        if (!np)
            return 0;               /* original block untouched */
        for (i = 0; i < ncopy; i++)
            ((char *)np)[i] = ((const char *)ptr)[i];
        free_locked(ptr);
        return np;
    }
}

/* ---------------------------------------------------------------- */
/* layer 1 public surface                                            */
/* ---------------------------------------------------------------- */

int tinycplat_heap_add_region(void *base, size_t size)
{
    struct tinycplat_mem_state *ms = &tinycplat_mem_state;
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    uintptr_t b = (uintptr_t)base;
    uintptr_t e;
    int i, rc = 0;

    b = (b + 15) & ~(uintptr_t)15;
    e = ((uintptr_t)base + size) & ~(uintptr_t)15;
    if (e <= b || e - b < BLK_MIN)
        return TINYCPLAT_HEAP_EINVAL;
    size = (size_t)(e - b);

    heap_lock();
    if (ms->ram_count > 0) {
        int inside = 0;
        for (i = 0; i < ms->ram_count; i++)
            if (span_inside(b, size, ms->ram[i].base, ms->ram[i].size))
                inside = 1;
        if (!inside) {
            rc = TINYCPLAT_HEAP_EINVAL;
            goto out;
        }
    }
    for (i = 0; i < ms->claim_count; i++)
        if (span_overlaps(b, size, ms->claims[i].base, ms->claims[i].size)) {
            rc = TINYCPLAT_HEAP_EOVERLAP;
            goto out;
        }
    for (i = 0; i < hs->region_count; i++)
        if (span_overlaps(b, size, hs->regions[i].base,
                          hs->regions[i].size)) {
            rc = TINYCPLAT_HEAP_EOVERLAP;
            goto out;
        }
    if (hs->region_count >= TINYCPLAT_HEAP_MAX_REGIONS) {
        rc = TINYCPLAT_HEAP_ENOSPACE;
        goto out;
    }
    {
        struct blk *blk = (struct blk *)b;
        blk_write(blk, size, 0);
        fl_insert(blk);
        hs->free_bytes += size;
    }
    hs->regions[hs->region_count].base = b;
    hs->regions[hs->region_count].size = size;
    hs->region_count++;
out:
    heap_unlock();
    return rc;
}

void *malloc(size_t size)
{
    void *r;
    heap_lock();
    r = alloc_locked(size, 16);
    heap_unlock();
    return r;
}

void free(void *ptr)
{
    if (!ptr)
        return;
    heap_lock();
    free_locked(ptr);
    heap_unlock();
}

void *realloc(void *ptr, size_t size)
{
    void *r;
    if (!ptr)
        return malloc(size);
    heap_lock();
    r = realloc_locked(ptr, size);
    heap_unlock();
    return r;
}

void *calloc(size_t nmemb, size_t size)
{
    size_t total, i;
    char *p;

    if (nmemb != 0 && size > (size_t)-1 / nmemb)
        return 0;
    total = nmemb * size;
    p = (char *)malloc(total);
    if (!p)
        return 0;
    for (i = 0; i < total; i++)
        p[i] = 0;
    return p;
}

static int align_ok(size_t alignment)
{
    return alignment != 0 && (alignment & (alignment - 1)) == 0 &&
           alignment <= TINYCPLAT_HEAP_MAX_ALIGN;
}

void *memalign(size_t alignment, size_t size)
{
    void *r;
    if (!align_ok(alignment))
        return 0;
    heap_lock();
    r = alloc_locked(size, alignment);
    heap_unlock();
    return r;
}

void *aligned_alloc(size_t alignment, size_t size)
{
    return memalign(alignment, size);
}

int posix_memalign(void **memptr, size_t alignment, size_t size)
{
    void *r;
    if (alignment % sizeof(void *) != 0 || !align_ok(alignment))
        return 22;                              /* EINVAL */
    heap_lock();
    r = alloc_locked(size, alignment);
    heap_unlock();
    if (!r)
        return 12;                              /* ENOMEM */
    *memptr = r;
    return 0;
}

size_t tinycplat_heap_usable_size(const void *ptr)
{
    struct blk *b;
    size_t usable = 0;

    if (!ptr)
        return 0;
    heap_lock();
    b = blk_from_payload(ptr);
    if (b)
        usable = blk_size(b) - (size_t)((uintptr_t)ptr - (uintptr_t)b)
                 - BLK_FTR;
    heap_unlock();
    return usable;
}

int tinycplat_heap_check(void)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    int rc = 0, r;
    unsigned long free_in_walk = 0, free_in_list = 0, guard_max = 0;

    heap_lock();
    hs->check_fault = 0;
    for (r = 0; r < hs->region_count; r++)
        guard_max += hs->regions[r].size / BLK_MIN;

    for (r = 0; r < hs->region_count && rc == 0; r++) {
        uintptr_t addr = hs->regions[r].base;
        uintptr_t end = addr + hs->regions[r].size;
        while (addr < end) {
            struct blk *b = (struct blk *)addr;
            size_t sz = blk_size(b);
            if (sz < BLK_MIN || (sz & 15) != 0 || addr + sz > end) {
                hs->check_fault = addr;
                rc = -13;
                break;
            }
            if (!blk_hdr_valid(b)) {
                hs->check_fault = addr;
                rc = -11;
                break;
            }
            if (!blk_footer_ok(b)) {
                hs->check_fault = addr;
                rc = -12;
                break;
            }
            if (b->sf & BLK_ALN) {
                uint64_t w = *(uint64_t *)((char *)b + BLK_HDR);
                uint64_t off = w & ~(uint64_t)7;
                if ((w & 3) != 2 || off < BLK_HDR + 8 ||
                    off > TINYCPLAT_HEAP_MAX_ALIGN + BLK_HDR + 8 ||
                    addr + off + BLK_FTR > addr + sz ||
                    *(uint64_t *)(addr + off - 8) != w) {
                    hs->check_fault = addr;
                    rc = -15;
                    break;
                }
            }
            if (!(b->sf & BLK_USED))
                free_in_walk++;
            addr += sz;
        }
        if (rc == 0 && addr != end) {
            hs->check_fault = addr;
            rc = -13;
        }
    }

    if (rc == 0) {
        struct fl_node *n = (struct fl_node *)hs->free_head;
        unsigned long steps = 0;
        while (n) {
            struct blk *b = node_blk(n);
            uintptr_t lo, hi;
            if (++steps > guard_max ||
                region_bounds((uintptr_t)b, &lo, &hi) != 0 ||
                !blk_hdr_valid(b) || (b->sf & BLK_USED)) {
                hs->check_fault = (uintptr_t)b;
                rc = -14;
                break;
            }
            free_in_list++;
            n = n->next;
        }
        if (rc == 0 && free_in_list != free_in_walk) {
            hs->check_fault = 0;
            rc = -14;
        }
    }
    heap_unlock();
    return rc;
}

/* ---------------------------------------------------------------- */
/* lock hooks                                                        */
/* ---------------------------------------------------------------- */

int tinycplat_heap_set_lock(void (*lock_fn)(void *ctx),
                            void (*unlock_fn)(void *ctx), void *ctx)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    if ((lock_fn == 0) != (unlock_fn == 0))
        return TINYCPLAT_HEAP_EINVAL;
    hs->lock_fn = lock_fn;
    hs->unlock_fn = unlock_fn;
    hs->lock_ctx = ctx;
    hs->lock_depth = 0;
    return 0;
}

void tinycplat_heap_lock_irq(void *ctx)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    (void)ctx;
    if (hs->lock_depth == 0) {
        hs->lock_saved_irq = tinycplat_irq_is_enabled();
        tinycplat_irq_disable();
    }
    hs->lock_depth++;
}

void tinycplat_heap_unlock_irq(void *ctx)
{
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    (void)ctx;
    if (hs->lock_depth > 0)
        hs->lock_depth--;
    if (hs->lock_depth == 0 && hs->lock_saved_irq)
        tinycplat_irq_enable();
}

/* ---------------------------------------------------------------- */
/* layer 2: the default heap                                         */
/* ---------------------------------------------------------------- */

extern char _end[];             /* first byte past the image (.bss end) */

struct defmap {
    uintptr_t ram_base;
    size_t    ram_size;
    uintptr_t low_base;         /* firmware/stub reservation   */
    size_t    low_size;
    uintptr_t img_base;         /* conventional load base      */
    uintptr_t stack_base;       /* stack reservation           */
    size_t    stack_size;
};

#if defined(TINYCPLAT_ARCH_X86_64)
/* BIOS-stub layout: the stub identity-maps 0..8 MiB, loads the
 * image at 0x100000 and sets the stack top to 0x1F0000. */
static const struct defmap defmap = {
    0x0, 0x800000,
    0x0, 0x100000,
    0x100000,
    0x1E0000, 0x20000
};
#elif defined(TINYCPLAT_ARCH_AARCH64)
/* qemu virt -kernel layout: RAM at 0x40000000, the stub sits
 * below the image at 0x40100000, stack top 0x40200000.  The
 * window is the 128 MiB the reference harness boots with;
 * machines with more RAM declare it themselves at layer 1. */
static const struct defmap defmap = {
    0x40000000, 0x8000000,
    0x40000000, 0x100000,
    0x40100000,
    0x401F0000, 0x20000
};
#elif defined(TINYCPLAT_ARCH_RISCV64)
/* qemu virt layout: RAM at 0x80000000, firmware/stub below the
 * image at 0x80200000, stack top 0x80400000; same 128 MiB
 * reference window as aarch64. */
static const struct defmap defmap = {
    0x80000000, 0x8000000,
    0x80000000, 0x200000,
    0x80200000,
    0x803F0000, 0x20000
};
#endif

static int load_default_map(void)
{
    struct tinycplat_mem_state *ms = &tinycplat_mem_state;
    uintptr_t img_end;
    int rc;

    rc = tinycplat_mem_declare_ram((const void *)defmap.ram_base,
                                   defmap.ram_size);
    if (rc)
        return rc;
    /* The three default claims fill in what the program has not
     * registered itself: a claim the program already made wins
     * over the default claim it overlaps (EOVERLAP is success
     * here - the span is spoken for either way). */
    rc = tinycplat_mem_claim((const void *)defmap.low_base,
                             defmap.low_size, "firmware/stub");
    if (rc != 0 && rc != TINYCPLAT_HEAP_EOVERLAP)
        return rc;
    img_end = ((uintptr_t)_end + 15) & ~(uintptr_t)15;
    if (img_end > defmap.img_base) {
        rc = tinycplat_mem_claim((const void *)defmap.img_base,
                                 (size_t)(img_end - defmap.img_base),
                                 "image");
        if (rc != 0 && rc != TINYCPLAT_HEAP_EOVERLAP)
            return rc;
    }
    rc = tinycplat_mem_claim((const void *)defmap.stack_base,
                             defmap.stack_size, "stack");
    if (rc != 0 && rc != TINYCPLAT_HEAP_EOVERLAP)
        return rc;
    ms->defaults_loaded = 1;
    return 0;
}

int tinycplat_heap_init_default(const struct tinycplat_heap_options *opts)
{
    struct tinycplat_mem_state *ms = &tinycplat_mem_state;
    struct tinycplat_heap_state *hs = &tinycplat_heap_state;
    uintptr_t base;
    size_t size;
    int rc;

    if (hs->default_built)
        return 0;                   /* already built: no redo */
    if (ms->ram_count == 0) {
        /* no RAM declared yet: install the default map (claims
         * the program already registered are honoured - they
         * win over the default claims they overlap) */
        rc = load_default_map();
        if (rc)
            return rc;
    }
    rc = tinycplat_mem_largest_free(&base, &size);
    if (rc) {
        if (rc == TINYCPLAT_HEAP_ENOSPACE && hs->region_count > 0) {
            /* layer 1 already covers the map: the heap it built
             * stands as the default */
            hs->default_built = 1;
            return 0;
        }
        return rc;
    }
    if (opts && opts->min_size != 0 && size < opts->min_size)
        return TINYCPLAT_HEAP_ENOSPACE;
    rc = tinycplat_heap_add_region((void *)base, size);
    if (rc == 0)
        hs->default_built = 1;
    return rc;
}
