/* tinycplat-heap.h - memory surface of the platform library for
 * cpu-only (flat) targets: the memory map registry and the
 * general-purpose heap.
 *
 * A flat program has no operating system under it, so the RAM it
 * may use has to be declared, the parts already spoken for have
 * to be registered, and the heap has to be built on what is
 * left.  This header is that surface.  It follows the platform
 * library layering rule:
 *
 *   Layer 1 is the explicit machinery: declare usable RAM spans,
 *   claim occupied spans (the loaded image, the stack, a DMA
 *   pool, firmware reservations), hand one exact span to the
 *   heap, and the allocator itself - malloc / free / realloc /
 *   calloc with standard semantics and the aligned-allocation
 *   family.  free() really recovers memory: freed blocks return
 *   to a free list, adjacent free blocks coalesce, and a later
 *   allocation reuses them.  There is no bump-only mode.
 *
 *   Layer 2 is one bring-up call, tinycplat_heap_init_default(),
 *   built on layer 1 only: if the memory map is still empty it
 *   installs the architecture's default map (the RAM window and
 *   reservations of the entry layouts the boot stubs establish),
 *   then builds the heap on the largest free span of the map.
 *   It does nothing when a heap region already exists, and it
 *   never overrides a map the program declared itself.
 *
 *   The two layers interleave through the two public state
 *   objects (struct tinycplat_mem_state, struct
 *   tinycplat_heap_state): no shadow state anywhere.  A heap
 *   region built through layer 1 is visible to - and respected
 *   by - every later registry or convenience call, and a claim
 *   registered at any time before a heap is built over the span
 *   keeps the heap out of it.  Claims and heap regions refuse to
 *   overlap each other in both directions.
 *
 * The DMA coherent pool of the PCIe surface (tinycplat-pci.h,
 * tinycplat_pci_dma_alloc) is a separate, device-facing pool
 * with its own accounting; it is not part of this heap and the
 * two never share a span - the pool lives inside the library
 * image, which the default map claims as the image span, and a
 * pool placed anywhere else is kept out of the heap by claiming
 * its span here.
 *
 * Concurrency: a flat program enters on one core.  The allocator
 * takes no lock by default (single-core mode).  Before memory
 * is allocated from more than one core, or from interrupt
 * context, the program must install lock hooks with
 * tinycplat_heap_set_lock(); the library provides one ready-made
 * pair, tinycplat_heap_lock_irq()/tinycplat_heap_unlock_irq(),
 * which masks interrupts on the local core.  Allocating without
 * hooks while another core (or an interrupt handler) can enter
 * the allocator concurrently is a programming error, and the
 * library says so here rather than pretending otherwise.
 */
#ifndef TINYCPLAT_HEAP_H
#define TINYCPLAT_HEAP_H

#include <stddef.h>
#include <stdint.h>

/* Named negative results of the registry / heap layer-1 calls.
 * (posix_memalign is the exception: it returns the positive
 * POSIX codes EINVAL / ENOMEM, as its contract requires.) */
#define TINYCPLAT_HEAP_EINVAL   (-1) /* bad argument                  */
#define TINYCPLAT_HEAP_EOVERLAP (-2) /* span collides with a claim,
                                        a RAM declaration or a heap
                                        region                      */
#define TINYCPLAT_HEAP_ENOSPACE (-3) /* registry table full, or no
                                        free span to build on       */
#define TINYCPLAT_HEAP_ESTATE   (-4) /* heap already has regions and
                                        the call needed an empty one */

/* ------------------------------------------------------------------ */
/* Memory map registry (layer 1)                                       */
/* ------------------------------------------------------------------ */

#define TINYCPLAT_MEM_MAX_RAM    8
#define TINYCPLAT_MEM_MAX_CLAIMS 32

struct tinycplat_mem_span {
    uintptr_t base;
    size_t    size;
    const char *owner;          /* claims only; NULL for RAM */
};

struct tinycplat_mem_state {
    struct tinycplat_mem_span ram[TINYCPLAT_MEM_MAX_RAM];
    int ram_count;
    struct tinycplat_mem_span claims[TINYCPLAT_MEM_MAX_CLAIMS];
    int claim_count;
    int defaults_loaded;        /* convenience defaults installed */
};

extern struct tinycplat_mem_state tinycplat_mem_state;
struct tinycplat_mem_state *tinycplat_mem_get_state(void);

/* Declare a usable RAM span.  Spans must be 16-byte aligned in
 * base and size and must not overlap another RAM declaration
 * (re-declaring the identical span is a no-op success). */
int tinycplat_mem_declare_ram(const void *base, size_t size);

/* Register an occupied span: the loaded image, the stack, a DMA
 * pool, a firmware reservation - anything the heap must keep
 * out of.  owner is a static string naming the claimant.  A
 * claim that overlaps an existing claim or a live heap region
 * is refused with TINYCPLAT_HEAP_EOVERLAP. */
int tinycplat_mem_claim(const void *base, size_t size,
                        const char *owner);

/* The largest span of declared RAM covered by no claim and no
 * heap region.  Returns 0 and stores base/size, or
 * TINYCPLAT_HEAP_ENOSPACE when nothing is free. */
int tinycplat_mem_largest_free(uintptr_t *base_out, size_t *size_out);

/* 1 when [base, base+size) intersects any registered claim. */
int tinycplat_mem_is_claimed(const void *base, size_t size);

/* ------------------------------------------------------------------ */
/* The heap (layer 1): explicit regions + the allocator                */
/* ------------------------------------------------------------------ */

#define TINYCPLAT_HEAP_MAX_REGIONS 8
#define TINYCPLAT_HEAP_MAX_ALIGN   4096 /* largest honoured alignment */

struct tinycplat_heap_region {
    uintptr_t base;
    size_t    size;
};

struct tinycplat_heap_state {
    struct tinycplat_heap_region regions[TINYCPLAT_HEAP_MAX_REGIONS];
    int region_count;
    int default_built;          /* init_default has done its work */
    void *free_head;            /* the free list (internal nodes) */
    size_t free_bytes;          /* sum of free block sizes        */
    size_t used_bytes;          /* sum of live block sizes        */
    unsigned long n_allocs;     /* successful allocations         */
    unsigned long n_frees;      /* frees of live blocks           */
    /* lock hooks; both NULL = single-core mode, no locking */
    void (*lock_fn)(void *ctx);
    void (*unlock_fn)(void *ctx);
    void *lock_ctx;
    int lock_depth;             /* nesting of the IRQ hook pair   */
    int lock_saved_irq;         /* IRQ state the pair restores    */
    /* last tinycplat_heap_check() fault, 0 when the walk passed */
    uintptr_t check_fault;
};

extern struct tinycplat_heap_state tinycplat_heap_state;
struct tinycplat_heap_state *tinycplat_heap_get_state(void);

/* Hand one exact span to the heap: it becomes one free block
 * (plus one block per later call).  The span is 16-byte aligned
 * inward.  When any RAM is declared, the span must lie inside a
 * declared RAM span; it must not overlap a claim or an existing
 * heap region.  Returns 0 or a TINYCPLAT_HEAP_E* code. */
int tinycplat_heap_add_region(void *base, size_t size);

/* Standard allocation semantics.  Every returned pointer is at
 * least 16-byte aligned.  malloc returns NULL before any heap
 * region exists and when no block fits - a flat program builds
 * its heap explicitly (layer 1) or with one convenience call. */
void *malloc(size_t size);
void  free(void *ptr);
void *realloc(void *ptr, size_t size);
void *calloc(size_t nmemb, size_t size);

/* Aligned allocation.  alignment must be a power of two;
 * aligned_alloc and memalign behave alike here, and
 * posix_memalign follows its POSIX contract: it returns 0 on
 * success, EINVAL (22) for a bad alignment, ENOMEM (12) when no
 * block fits, and does not touch *memptr on failure.
 * Alignments above TINYCPLAT_HEAP_MAX_ALIGN are refused. */
void *memalign(size_t alignment, size_t size);
void *aligned_alloc(size_t alignment, size_t size);
int   posix_memalign(void **memptr, size_t alignment, size_t size);

/* Payload bytes usable through ptr (the requested size rounded
 * up to what the block actually offers).  0 for NULL or a
 * pointer that is not a live block of this heap. */
size_t tinycplat_heap_usable_size(const void *ptr);

/* Walk every block of every region and verify the allocator's
 * own metadata: header check words, footer copies, size sanity,
 * free-list membership.  This is the check that catches a block
 * whose header or footer was overwritten by an out-of-bounds
 * write through a neighbouring block.  Returns 0 when the heap
 * is sound, or a negative code naming the damage:
 *   -11 header check word mismatch   -12 footer copy mismatch
 *   -13 insane block size            -14 free list out of sync
 *   -15 aligned-block offset damaged
 * The faulting block address is left in state.check_fault. */
int tinycplat_heap_check(void);

/* ------------------------------------------------------------------ */
/* Lock hooks                                                          */
/* ------------------------------------------------------------------ */

/* Install (or, with both NULL, remove) the allocator lock.
 * Hooks are called around every allocator operation; they must
 * be installed before the first concurrent use, and may be
 * replaced only while no allocation is in flight. */
int tinycplat_heap_set_lock(void (*lock_fn)(void *ctx),
                            void (*unlock_fn)(void *ctx), void *ctx);

/* Ready-made hook pair on the platform layer-1 interrupt face:
 * masking interrupts on this core around the operation, with
 * nesting, restoring the state found on entry.  Suitable while
 * the other allocators are interrupt handlers on the same core;
 * it does not synchronise between cores. */
void tinycplat_heap_lock_irq(void *ctx);
void tinycplat_heap_unlock_irq(void *ctx);

/* ------------------------------------------------------------------ */
/* Layer 2: one-call default heap                                      */
/* ------------------------------------------------------------------ */

struct tinycplat_heap_options {
    size_t min_size;    /* 0 = accept the largest free span as
                           is; otherwise require at least this
                           many bytes and fail with ENOSPACE   */
};

/* Build the default heap on the largest free span of the
 * memory map, alongside any regions layer 1 already built -
 * those are neither redone nor disturbed, and the map's largest
 * free span already excludes them.  When the map is empty, the
 * architecture defaults are installed first: the RAM window of
 * the entry layout the boot stubs establish, with the
 * firmware/stub area, the loaded image (its end taken from the
 * linker symbol _end) and a stack reservation claimed.
 * Defaults are installed when no RAM has been declared yet;
 * claims the program already registered win over the default
 * claims they overlap, and a RAM map the program declared
 * itself is used exactly as declared and is never rewritten.
 * The call is idempotent: once the default
 * heap exists (state.default_built), later calls change
 * nothing; when layer-1 regions already cover the map and no
 * free span remains, the existing heap stands as the default.
 * Returns 0 or a TINYCPLAT_HEAP_E* code. */
int tinycplat_heap_init_default(const struct tinycplat_heap_options *opts);

#endif /* TINYCPLAT_HEAP_H */
