/* ucontext_darwin.c - the darwin targets' ucontext surface.
 *
 * The four functions are this package's own on both darwin
 * targets, not libSystem's (declarations: vendor-darwin/
 * include/ucontext.h).  It is compiled with the target's
 * optimizing clang like the other bundled libraries and
 * shipped inside libtcc1.a (and in libtinycoro.a), so a
 * program using <ucontext.h> links with no extra flag.
 *
 * Why not the system's implementation: the system routines
 * (libplatform's, on current macOS) keep the machine
 * context in storage that trails the public fields of
 * ucontext_t, the __mcontext_data member the platform
 * header only exposes under _XOPEN_SOURCE, and they
 * address that storage unconditionally: getcontext and
 * makecontext both set uc_mcontext to point at it, and the
 * register save and restore then read and write the full
 * machine context there.  A program compiled in the
 * ordinary way with this package's headers, which define
 * ucontext_t as the 56-byte prefix alone, gives them no
 * such storage: every context object it allocates is
 * overwritten past its end by the routines themselves,
 * neighbouring contexts and data with it, and the first
 * switch restores an incoherent machine state (the CI
 * signatures: Bus error 10 on arm64 in round 62,
 * Segmentation fault 11 on x86_64 in round 63).  The
 * surface therefore stands on the package's own code, in
 * the same register-level shape as the android
 * implementation (libs-config/coro/ucontext_android.c).
 *
 * Where the register image lives: not in the context
 * object.  The bundled header is pinned to the 56-byte
 * prefix by the SDK-free battery, which diffs the header's
 * ABI values against the SDK reference compiled without
 * feature macros, so the layout cannot grow trailing
 * storage (round 272's arm64 header did, and the battery
 * rejected it in CI round 63).  Instead each context
 * object, on its first initialization, is given a block
 * the implementation allocates, the size of the platform's
 * machine-context struct, and the block is anchored in the
 * object's uc_mcontext field with uc_mcsize set to its
 * size: the platform's own convention for a context the
 * routines have initialized.  A registry of the blocks
 * this process has handed out tells ours apart from a
 * foreign pointer (a signal-delivered context, garbage in
 * an uninitialized object) without ever dereferencing a
 * pointer the implementation did not allocate.  A magic
 * word at the head of the image is the second line: a
 * context whose image was never armed fails cleanly with
 * EINVAL instead of jumping to garbage.
 *
 * Storage lifecycle: one block per context object,
 * allocated by whichever of getcontext, makecontext or a
 * swapcontext outgoing call initializes the object first,
 * and reused by every later initialization of the same
 * object, which simply overwrites or re-arms the image.
 * The surface has no context-destroy call, so a block is
 * held for the rest of the process's life; that is the
 * named cost of keeping the storage out of the header
 * layout.  Two consequences of the anchoring are part of
 * the contract, not accidents: an object the program
 * zeroes, or whose uc_mcontext it overwrites, strands its
 * block (bounded at one block per such object), and an
 * object copied by the program aliases the original's
 * image, so the chain model's stale marking below applies
 * to the copy through the shared image, as it should.
 *
 * Model: every context denotes one execution chain, with an
 * identity minted per chain.  getcontext and swapcontext's
 * outgoing context adopt the running chain's identity;
 * makecontext mints a fresh one.  Two uses are refused with
 * a named error, matching the surface's documented boundary:
 * switching to a context of the chain that is already
 * running, and resuming a context object its chain has since
 * been entered through another object for (the stale, or
 * copied, capture).  The supported pattern is makecontext
 * plus swapcontext, with uc_link naming the context to enter
 * when a prepared function returns. */
#include <ucontext.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>

#define CORO_MAGIC 0x74696e79636f726fULL /* "tinycoro" */

#define CORO_EMPTY    0
#define CORO_ARMED    1
#define CORO_FINISHED 2
#define CORO_STALE    3

/* The running chain's record (its identity and the object
 * it was entered through) is per-thread state, kept on
 * pthread specific data, as in the android implementation. */
struct coro_rec {
    uint64_t chain;
    ucontext_t *entry;
};
static pthread_key_t coro_key;
static pthread_once_t coro_key_once = PTHREAD_ONCE_INIT;
static uint64_t coro_next_chain = 1;

static void coro_key_make(void)
{
    pthread_key_create(&coro_key, free);
}

static struct coro_rec *coro_rec(void)
{
    struct coro_rec *r;
    pthread_once(&coro_key_once, coro_key_make);
    r = (struct coro_rec *)pthread_getspecific(coro_key);
    if (r == NULL) {
        r = (struct coro_rec *)calloc(1, sizeof(*r));
        if (r != NULL)
            pthread_setspecific(coro_key, r);
    }
    return r;
}

#define coro_cur_chain (coro_rec()->chain)
#define coro_cur_entry (coro_rec()->entry)

static uint64_t coro_mint_chain(void)
{
    return __sync_add_and_fetch(&coro_next_chain, 1);
}

static void coro_misuse(const char *what)
{
    fprintf(stderr,
        "tinyc: ucontext: %s is not supported (a captured context "
        "is a live call chain: it cannot be copied or re-entered; "
        "use makecontext with swapcontext)\n", what);
    abort();
}

#if defined(__aarch64__)

struct coro_ext {
    uint64_t magic;    /* 0 */
    uint64_t chain;    /* 8 */
    uint64_t state;    /* 16 */
    uint64_t entry;    /* 24: ucontext_t* of the entry object */
    uint64_t func;     /* 32 */
    int64_t  argc;     /* 40 */
    int64_t  args[8];  /* 48..112 */
    uint64_t x19;      /* 112 */
    uint64_t x20;      /* 120 */
    uint64_t x21;      /* 128 */
    uint64_t x22;      /* 136 */
    uint64_t x23;      /* 144 */
    uint64_t x24;      /* 152 */
    uint64_t x25;      /* 160 */
    uint64_t x26;      /* 168 */
    uint64_t x27;      /* 176 */
    uint64_t x28;      /* 184 */
    uint64_t x29;      /* 192 */
    uint64_t x30;      /* 200 */
    uint64_t sp;       /* 208 */
    uint64_t pc;       /* 216 */
    uint64_t retv;     /* 224: x0 delivered on resume */
    uint64_t d8;       /* 232 */
    uint64_t d9;       /* 240 */
    uint64_t d10;      /* 248 */
    uint64_t d11;      /* 256 */
    uint64_t d12;      /* 264 */
    uint64_t d13;      /* 272 */
    uint64_t d14;      /* 280 */
    uint64_t d15;      /* 288 */
};                     /* 296 total */

_Static_assert(offsetof(struct coro_ext, x19) == 112, "coro_ext layout");
_Static_assert(offsetof(struct coro_ext, sp) == 208, "coro_ext layout");
_Static_assert(offsetof(struct coro_ext, pc) == 216, "coro_ext layout");
_Static_assert(offsetof(struct coro_ext, retv) == 224, "coro_ext layout");
_Static_assert(offsetof(struct coro_ext, d8) == 232, "coro_ext layout");
_Static_assert(sizeof(struct coro_ext) == 296, "coro_ext layout");

#elif defined(__x86_64__)

struct coro_ext {
    uint64_t magic;    /* 0 */
    uint64_t chain;    /* 8 */
    uint64_t state;    /* 16 */
    uint64_t entry;    /* 24: ucontext_t* of the entry object */
    uint64_t func;     /* 32 */
    int64_t  argc;     /* 40 */
    int64_t  args[8];  /* 48..112 */
    uint64_t rbx;      /* 112 */
    uint64_t rbp;      /* 120 */
    uint64_t r12;      /* 128 */
    uint64_t r13;      /* 136 */
    uint64_t r14;      /* 144 */
    uint64_t r15;      /* 152 */
    uint64_t rsp;      /* 160 */
    uint64_t rip;      /* 168 */
    uint64_t retv;     /* 176: rax delivered on resume */
    uint64_t argreg;   /* 184: rdi delivered on resume */
};                     /* 192 total */

_Static_assert(offsetof(struct coro_ext, rbx) == 112, "coro_ext layout");
_Static_assert(offsetof(struct coro_ext, rsp) == 160, "coro_ext layout");
_Static_assert(offsetof(struct coro_ext, rip) == 168, "coro_ext layout");
_Static_assert(offsetof(struct coro_ext, retv) == 176, "coro_ext layout");
_Static_assert(offsetof(struct coro_ext, argreg) == 184, "coro_ext layout");
_Static_assert(sizeof(struct coro_ext) == 192, "coro_ext layout");

#else
#error "ucontext_darwin.c: no register primitive for this architecture"
#endif

_Static_assert(sizeof(struct coro_ext)
                   <= sizeof(struct __darwin_mcontext64),
               "coro_ext must fit the machine-context block");

/* The registry of storage blocks this process has handed
 * out (see the head comment).  Membership is tested on the
 * pointer value alone; a block's contents are read only
 * once the registry has vouched for the pointer. */
static pthread_mutex_t coro_store_lock = PTHREAD_MUTEX_INITIALIZER;
static void **coro_store_tab;
static size_t coro_store_len;
static size_t coro_store_cap;

static int coro_store_owns(const void *p)
{
    size_t i;
    int found = 0;
    if (p == NULL)
        return 0;
    pthread_mutex_lock(&coro_store_lock);
    for (i = 0; i < coro_store_len; i++) {
        if (coro_store_tab[i] == p) {
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&coro_store_lock);
    return found;
}

/* The register image of ucp, or NULL when the object does
 * not own one (never initialized here, or its uc_mcontext
 * was overwritten with a foreign pointer). */
static struct coro_ext *coro_ext_of(ucontext_t *ucp)
{
    if (!coro_store_owns(ucp->uc_mcontext))
        return NULL;
    return (struct coro_ext *)ucp->uc_mcontext;
}

static const struct coro_ext *coro_ext_of_c(const ucontext_t *ucp)
{
    if (!coro_store_owns(ucp->uc_mcontext))
        return NULL;
    return (const struct coro_ext *)ucp->uc_mcontext;
}

/* The register image of ucp, allocating and anchoring its
 * storage block first when the object has none.  Returns
 * NULL only when the allocation fails. */
static struct coro_ext *coro_ext_ensure(ucontext_t *ucp)
{
    struct coro_ext *e = coro_ext_of(ucp);
    void **tab;
    if (e != NULL)
        return e;
    e = (struct coro_ext *)calloc(1, sizeof(struct __darwin_mcontext64));
    if (e == NULL)
        return NULL;
    pthread_mutex_lock(&coro_store_lock);
    if (coro_store_len == coro_store_cap) {
        size_t ncap = coro_store_cap ? coro_store_cap * 2 : 16;
        tab = (void **)realloc(coro_store_tab, ncap * sizeof(void *));
        if (tab == NULL) {
            pthread_mutex_unlock(&coro_store_lock);
            free(e);
            return NULL;
        }
        coro_store_tab = tab;
        coro_store_cap = ncap;
    }
    coro_store_tab[coro_store_len++] = (void *)e;
    pthread_mutex_unlock(&coro_store_lock);
    ucp->uc_mcontext = (mcontext_t)e;
    ucp->uc_mcsize = sizeof(struct __darwin_mcontext64);
    return e;
}

/* The register primitives (assembly, below).  capture saves
 * the running chain's registers into the image and returns
 * 0; a later resume through swap/restore makes the same call
 * "return" the image's saved return value (0), so the C
 * wrappers below read identically on both passes.  The asm
 * labels pin the references to the spellings the assembly
 * defines: the x86_64 target's compiler prefixes C symbols
 * with an underscore (-fleading-underscore) but emits asm
 * text verbatim, so an unpinned reference would name a
 * symbol one underscore away from the definition.  The
 * labels are internal glue either way; the arm64 compiler
 * wrapper's rename pass prefixes definitions and references
 * together. */
extern int tinyc_coro_capture(struct coro_ext *e)
    __asm__("tinyc_coro_capture");
extern int tinyc_coro_swap(struct coro_ext *oe, struct coro_ext *te)
    __asm__("tinyc_coro_swap");
extern void tinyc_coro_restore(struct coro_ext *te)
    __asm__("tinyc_coro_restore");

static void coro_tramp(ucontext_t *ucp);
static void coro_trap(void)
{
    fprintf(stderr,
        "tinyc: ucontext: internal error: a coroutine entry "
        "point returned\n");
    abort();
}

static void coro_cur_init(void)
{
    if (coro_cur_chain == 0)
        coro_cur_chain = coro_mint_chain();
}

/* Validate a switch target.  Returns 0 when the switch may
 * proceed; the named-misuse cases abort inside. */
static int coro_check_target(const ucontext_t *ucp)
{
    const struct coro_ext *e;
    if (ucp == NULL) { errno = EINVAL; return -1; }
    e = coro_ext_of_c(ucp);
    if (e == NULL || e->magic != CORO_MAGIC) { errno = EINVAL; return -1; }
    if (e->state == CORO_STALE)
        coro_misuse("setcontext/swapcontext to a stale "
                    "captured context");
    if (e->state != CORO_ARMED) { errno = EINVAL; return -1; }
    coro_cur_init();
    if (e->chain == coro_cur_chain)
        coro_misuse("setcontext/swapcontext to the context "
                    "of the chain that is already running");
    return 0;
}

/* Record that the running chain is being left through oucp
 * (NULL for setcontext): the object the chain was entered
 * through, if it is not oucp, goes stale. */
static void coro_note_departure(ucontext_t *oucp)
{
    if (coro_cur_entry != NULL && coro_cur_entry != oucp) {
        struct coro_ext *ee = coro_ext_of(coro_cur_entry);
        if (ee != NULL && ee->magic == CORO_MAGIC && ee->state == CORO_ARMED)
            ee->state = CORO_STALE;
    }
}

int getcontext(ucontext_t *ucp)
{
    struct coro_ext *e;
    if (ucp == NULL) { errno = EINVAL; return -1; }
    coro_cur_init();
    e = coro_ext_ensure(ucp);
    if (e == NULL) { errno = ENOMEM; return -1; }
    sigprocmask(SIG_SETMASK, NULL, &ucp->uc_sigmask);
    e->magic = CORO_MAGIC;
    e->chain = coro_cur_chain;
    e->state = CORO_ARMED;
    e->entry = (uint64_t)(uintptr_t)coro_cur_entry;
    return tinyc_coro_capture(e);
}

int setcontext(const ucontext_t *ucp)
{
    struct coro_ext *e;
    if (coro_check_target(ucp) != 0) return -1;
    e = coro_ext_of((ucontext_t *)ucp);
    coro_note_departure(NULL);
    coro_cur_chain = e->chain;
    coro_cur_entry = (ucontext_t *)ucp;
    sigprocmask(SIG_SETMASK, &ucp->uc_sigmask, NULL);
    tinyc_coro_restore(e);
    /* The restore primitive never returns. */
    abort();
}

int swapcontext(ucontext_t *oucp, const ucontext_t *ucp)
{
    struct coro_ext *oe, *te;
    if (oucp == NULL) { errno = EINVAL; return -1; }
    if (coro_check_target(ucp) != 0) return -1;
    coro_cur_init();
    oe = coro_ext_ensure(oucp);
    if (oe == NULL) { errno = ENOMEM; return -1; }
    te = coro_ext_of((ucontext_t *)ucp);
    coro_note_departure(oucp);
    sigprocmask(SIG_SETMASK, NULL, &oucp->uc_sigmask);
    oe->magic = CORO_MAGIC;
    oe->chain = coro_cur_chain;
    oe->state = CORO_ARMED;
    oe->entry = (uint64_t)(uintptr_t)coro_cur_entry;
    coro_cur_chain = te->chain;
    coro_cur_entry = (ucontext_t *)ucp;
    sigprocmask(SIG_SETMASK, &ucp->uc_sigmask, NULL);
    return tinyc_coro_swap(oe, te);
}

void makecontext(ucontext_t *ucp, void (*func)(void), int argc, ...)
{
    struct coro_ext *e;
    va_list ap;
    int i;
    uintptr_t top;

    if (ucp == NULL || func == NULL) return;
    coro_cur_init();
    e = coro_ext_ensure(ucp);
    if (e == NULL) return;  /* no storage, the context stays unarmed */
    memset(e, 0, sizeof(*e));
    e->magic = CORO_MAGIC;
    e->chain = coro_mint_chain();
    e->state = CORO_ARMED;
    e->entry = (uint64_t)(uintptr_t)ucp;
    e->func = (uint64_t)(uintptr_t)func;
    if (argc < 0) argc = 0;
    if (argc > 8) argc = 8;
    e->argc = argc;
    va_start(ap, argc);
    for (i = 0; i < argc; i++)
        e->args[i] = va_arg(ap, int);
    va_end(ap);
    top = (uintptr_t)ucp->uc_stack.ss_sp + ucp->uc_stack.ss_size;
#if defined(__aarch64__)
    e->sp = top & ~(uintptr_t)15;
    e->pc = (uint64_t)(uintptr_t)coro_tramp;
    e->x30 = (uint64_t)(uintptr_t)coro_trap;
    e->retv = (uint64_t)(uintptr_t)ucp;
#else
    e->rsp = (top & ~(uintptr_t)15) - 8;
    *(uint64_t *)e->rsp = (uint64_t)(uintptr_t)coro_trap;
    e->rip = (uint64_t)(uintptr_t)coro_tramp;
    e->retv = 0;
    e->argreg = (uint64_t)(uintptr_t)ucp;
#endif
}

static void coro_tramp(ucontext_t *ucp)
{
    struct coro_ext *e = coro_ext_of(ucp);
    void (*func)(void) = (void (*)(void))(uintptr_t)e->func;
    int argc = (int)e->argc;
    int a[8];
    int i;
    for (i = 0; i < 8; i++) a[i] = (int)e->args[i];
    switch (argc) {
    case 0: func(); break;
    case 1: ((void (*)(int))func)(a[0]); break;
    case 2: ((void (*)(int, int))func)(a[0], a[1]); break;
    case 3: ((void (*)(int, int, int))func)(a[0], a[1], a[2]); break;
    case 4: ((void (*)(int, int, int, int))func)
                (a[0], a[1], a[2], a[3]); break;
    case 5: ((void (*)(int, int, int, int, int))func)
                (a[0], a[1], a[2], a[3], a[4]); break;
    case 6: ((void (*)(int, int, int, int, int, int))func)
                (a[0], a[1], a[2], a[3], a[4], a[5]); break;
    case 7: ((void (*)(int, int, int, int, int, int, int))func)
                (a[0], a[1], a[2], a[3], a[4], a[5], a[6]); break;
    default: ((void (*)(int, int, int, int, int, int, int, int))func)
                (a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]); break;
    }
    e->state = CORO_FINISHED;
    if (ucp->uc_link != NULL)
        setcontext(ucp->uc_link);
    exit(0);
}

#if defined(__aarch64__)
__asm__(
".text\n"
".globl tinyc_coro_capture\n"
".type tinyc_coro_capture, %function\n"
"tinyc_coro_capture:\n"
"    stp x19, x20, [x0, #112]\n"
"    stp x21, x22, [x0, #128]\n"
"    stp x23, x24, [x0, #144]\n"
"    stp x25, x26, [x0, #160]\n"
"    stp x27, x28, [x0, #176]\n"
"    stp x29, x30, [x0, #192]\n"
"    mov x9, sp\n"
"    str x9, [x0, #208]\n"
"    str x30, [x0, #216]\n"
"    stp d8, d9, [x0, #232]\n"
"    stp d10, d11, [x0, #248]\n"
"    stp d12, d13, [x0, #264]\n"
"    stp d14, d15, [x0, #280]\n"
"    str xzr, [x0, #224]\n"
"    mov x0, #0\n"
"    ret\n"
".globl tinyc_coro_swap\n"
".type tinyc_coro_swap, %function\n"
"tinyc_coro_swap:\n"
"    stp x19, x20, [x0, #112]\n"
"    stp x21, x22, [x0, #128]\n"
"    stp x23, x24, [x0, #144]\n"
"    stp x25, x26, [x0, #160]\n"
"    stp x27, x28, [x0, #176]\n"
"    stp x29, x30, [x0, #192]\n"
"    mov x9, sp\n"
"    str x9, [x0, #208]\n"
"    str x30, [x0, #216]\n"
"    stp d8, d9, [x0, #232]\n"
"    stp d10, d11, [x0, #248]\n"
"    stp d12, d13, [x0, #264]\n"
"    stp d14, d15, [x0, #280]\n"
"    str xzr, [x0, #224]\n"
"    ldp x19, x20, [x1, #112]\n"
"    ldp x21, x22, [x1, #128]\n"
"    ldp x23, x24, [x1, #144]\n"
"    ldp x25, x26, [x1, #160]\n"
"    ldp x27, x28, [x1, #176]\n"
"    ldp x29, x30, [x1, #192]\n"
"    ldr x9, [x1, #208]\n"
"    mov sp, x9\n"
"    ldp d8, d9, [x1, #232]\n"
"    ldp d10, d11, [x1, #248]\n"
"    ldp d12, d13, [x1, #264]\n"
"    ldp d14, d15, [x1, #280]\n"
"    ldr x16, [x1, #216]\n"
"    ldr x0, [x1, #224]\n"
"    br x16\n"
".globl tinyc_coro_restore\n"
".type tinyc_coro_restore, %function\n"
"tinyc_coro_restore:\n"
"    ldp x19, x20, [x0, #112]\n"
"    ldp x21, x22, [x0, #128]\n"
"    ldp x23, x24, [x0, #144]\n"
"    ldp x25, x26, [x0, #160]\n"
"    ldp x27, x28, [x0, #176]\n"
"    ldp x29, x30, [x0, #192]\n"
"    ldr x9, [x0, #208]\n"
"    mov sp, x9\n"
"    ldp d8, d9, [x0, #232]\n"
"    ldp d10, d11, [x0, #248]\n"
"    ldp d12, d13, [x0, #264]\n"
"    ldp d14, d15, [x0, #280]\n"
"    ldr x16, [x0, #216]\n"
"    ldr x0, [x0, #224]\n"
"    br x16\n"
);
#else /* __x86_64__ */
__asm__(
".text\n"
".globl tinyc_coro_capture\n"
".type tinyc_coro_capture, @function\n"
"tinyc_coro_capture:\n"
"    movq %rbx, 112(%rdi)\n"
"    movq %rbp, 120(%rdi)\n"
"    movq %r12, 128(%rdi)\n"
"    movq %r13, 136(%rdi)\n"
"    movq %r14, 144(%rdi)\n"
"    movq %r15, 152(%rdi)\n"
"    leaq 8(%rsp), %rax\n"
"    movq %rax, 160(%rdi)\n"
"    movq (%rsp), %rax\n"
"    movq %rax, 168(%rdi)\n"
"    movq $0, 176(%rdi)\n"
"    movq %rdi, 184(%rdi)\n"
"    xorl %eax, %eax\n"
"    ret\n"
".globl tinyc_coro_swap\n"
".type tinyc_coro_swap, @function\n"
"tinyc_coro_swap:\n"
"    movq %rbx, 112(%rdi)\n"
"    movq %rbp, 120(%rdi)\n"
"    movq %r12, 128(%rdi)\n"
"    movq %r13, 136(%rdi)\n"
"    movq %r14, 144(%rdi)\n"
"    movq %r15, 152(%rdi)\n"
"    leaq 8(%rsp), %rax\n"
"    movq %rax, 160(%rdi)\n"
"    movq (%rsp), %rax\n"
"    movq %rax, 168(%rdi)\n"
"    movq $0, 176(%rdi)\n"
"    movq %rdi, 184(%rdi)\n"
"    movq 112(%rsi), %rbx\n"
"    movq 120(%rsi), %rbp\n"
"    movq 128(%rsi), %r12\n"
"    movq 136(%rsi), %r13\n"
"    movq 144(%rsi), %r14\n"
"    movq 152(%rsi), %r15\n"
"    movq 176(%rsi), %rax\n"
"    movq 184(%rsi), %rdx\n"
"    movq 168(%rsi), %rcx\n"
"    movq 160(%rsi), %rsp\n"
"    movq %rdx, %rdi\n"
"    jmp *%rcx\n"
".globl tinyc_coro_restore\n"
".type tinyc_coro_restore, @function\n"
"tinyc_coro_restore:\n"
"    movq 112(%rdi), %rbx\n"
"    movq 120(%rdi), %rbp\n"
"    movq 128(%rdi), %r12\n"
"    movq 136(%rdi), %r13\n"
"    movq 144(%rdi), %r14\n"
"    movq 152(%rdi), %r15\n"
"    movq 176(%rdi), %rax\n"
"    movq 184(%rdi), %rdx\n"
"    movq 168(%rdi), %rcx\n"
"    movq 160(%rdi), %rsp\n"
"    movq %rdx, %rdi\n"
"    jmp *%rcx\n"
);
#endif
