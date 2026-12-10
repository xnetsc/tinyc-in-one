/* tccflatsup.c - the support unit of the compiler library
 * built for the flat (none) environment (build.sh's flatlib
 * step archives this unit, the flat TCCIO unit and the
 * architecture's setjmp unit into every flat libtcc.a).
 *
 * The compiler core is ordinary hosted C: compiled for the
 * flat environment it references the part of the C library
 * surface the platform library does not carry - the string
 * family, the string-to-number conversions, qsort, the
 * compile lock's semaphores, and a tail of process-shaped
 * calls that exist in the core because the same sources also
 * build the hosted compiler. This unit provides that surface
 * for the flat environment, in three kinds:
 *
 *   - Real implementations of everything the flat model can
 *     mean: the string functions, the integer conversions,
 *     an exactly-rounded strtod/strtof (integer-only
 *     arithmetic, so a literal converts to the same bits on
 *     every architecture - the cross-host byte-identity rule
 *     depends on it), ldexpl (exact power-of-two scaling in
 *     the execution architecture's long double format), qsort,
 *     and the semaphores, built on the platform's event
 *     objects so a contended compile lock blocks the flow,
 *     never spins.
 *   - Adapters onto the platform's own faces: __errno_location
 *     onto the platform's errno cell, realpath/getcwd in the
 *     binding's root-anchored path model, freopen over the
 *     platform stdio, mprotect as a no-op success (flat memory
 *     carries no page protections to change: the loading
 *     contract places code in memory that is executable by
 *     construction, which is all the relocate path asks for).
 *   - Named failures for what the flat model cannot mean:
 *     the process family (fork / waitpid / signals) returns
 *     the standard failure with errno ENOSYS - there are no
 *     processes - and is unreachable behind the flat build's
 *     named refusal of tcc_run / tcc_run_mode; unlink returns
 *     ENOSYS because the platform file face has no deletion
 *     operation (its only caller in the core is the cleanup
 *     of a failed tcc_output_file, whose original error is
 *     the one reported); exit/_exit/_Exit end the flat
 *     program through the platform's abort, the only program
 *     termination the flat model has (the core calls exit
 *     only on fatal allocation failure); time() reports
 *     failure ((time_t)-1) because the platform has no
 *     wall-clock face, and localtime/gmtime convert the
 *     value they are given in UTC, so __DATE__/__TIME__
 *     expand deterministically from the reported value.
 *
 * The tinyc_image_* loader functions are also named failures
 * here (the flat build leaves tccload.c out of the core):
 * the loader's mechanism - mapping a hosted image into a
 * running OS process, resolving its imports against that
 * process - has no flat counterpart.
 * tinyc_mirror_child_check needs no counterpart: tccrun.c's
 * own non-Windows definition ("not a mirror child") is
 * already the true answer here.
 *
 * setjmp/longjmp live in the per-architecture companion
 * units (tccflatsup-<arch>.s): the core's error recovery
 * needs real ones and no flat library carries them.
 */
/* the same feature set the core itself compiles under
 * (tcc.h defines _GNU_SOURCE before its own includes): the
 * C library declarations below are read with it */
#define _GNU_SOURCE 1
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <sys/types.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <signal.h>
#include <semaphore.h>
#include <errno.h>      /* the platform set: extern int errno */
#include <sys/stat.h>   /* the platform set: struct stat */
#include <unistd.h>     /* the platform set: read/write/close/lseek */

#include "tinycplat-heap.h"  /* malloc / free / realloc / calloc */
#include "tinycplat-ev.h"    /* the compile lock's event objects */
#include "libtcc.h"          /* the tinyc_image_* prototypes */

/* Error numbers the platform errno.h does not carry; the
 * values are the Linux numbers, as in that header. */
#ifndef EINTR
#define EINTR 4
#endif
#ifndef ECHILD
#define ECHILD 10
#endif
#ifndef EAGAIN
#define EAGAIN 11
#endif
#ifndef ERANGE
#define ERANGE 34
#endif

void abort(void); /* the platform library's, declared by no header here */

/* ------------------------------------------------------------------ */
/* the string family                                                   */

size_t strlen(const char *s)
{
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

char *strcpy(char *d, const char *s)
{
    char *r = d;
    while ((*d++ = *s++) != 0) { }
    return r;
}

char *strncpy(char *d, const char *s, size_t n)
{
    char *r = d;
    size_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return r;
}

char *strcat(char *d, const char *s)
{
    strcpy(d + strlen(d), s);
    return d;
}

char *strncat(char *d, const char *s, size_t n)
{
    char *e = d + strlen(d);
    size_t i = 0;
    for (; i < n && s[i]; i++) e[i] = s[i];
    e[i] = 0;
    return d;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        if (a[i] != b[i] || !a[i])
            return (int)(unsigned char)a[i] - (int)(unsigned char)b[i];
    }
    return 0;
}

char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c) return (char *)s;
        if (!*s) return NULL;
    }
}

void *memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t i;
    for (i = 0; i < n; i++)
        if (p[i] == (unsigned char)c) return (void *)(p + i);
    return NULL;
}

char *strrchr(const char *s, int c)
{
    const char *hit = NULL;
    for (;; s++) {
        if (*s == (char)c) hit = s;
        if (!*s) return (char *)hit;
    }
}

char *strstr(const char *h, const char *needle)
{
    size_t nl = strlen(needle);
    if (!nl) return (char *)h;
    for (; *h; h++) {
        if (*h == *needle && strncmp(h, needle, nl) == 0)
            return (char *)h;
    }
    return NULL;
}

size_t strspn(const char *s, const char *set)
{
    size_t n = 0;
    while (s[n] && strchr(set, s[n])) n++;
    return n;
}

size_t strcspn(const char *s, const char *set)
{
    size_t n = 0;
    while (s[n] && !strchr(set, s[n])) n++;
    return n;
}

char *strpbrk(const char *s, const char *set)
{
    for (; *s; s++) if (strchr(set, *s)) return (char *)s;
    return NULL;
}

static char *g_strtok_next;
char *strtok(char *s, const char *delim)
{
    if (!s) s = g_strtok_next;
    if (!s) return NULL;
    s += strspn(s, delim);
    if (!*s) { g_strtok_next = NULL; return NULL; }
    char *tok = s;
    s += strcspn(s, delim);
    if (*s) *s++ = 0;
    g_strtok_next = s;
    return tok;
}

char *strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

int strcasecmp(const char *a, const char *b)
{
    for (;;) {
        int ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if (ca != cb || !ca) return ca - cb;
        a++; b++;
    }
}

int strncasecmp(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        int ca = (unsigned char)a[i], cb = (unsigned char)b[i];
        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if (ca != cb || !ca) return ca - cb;
    }
    return 0;
}

static const char *const g_errstr[] = {
    /* 0 */ "Success",
    /* 1 */ "Operation not permitted",
    /* 2 */ "No such file or directory",
    /* 3 */ "No such process",
    /* 4 */ "Interrupted system call",
    /* 5 */ "Input/output error",
    /* 6 */ "No such device or address",
    /* 7 */ "Argument list too long",
    /* 8 */ "Exec format error",
    /* 9 */ "Bad file descriptor",
    /* 10 */ "No child processes",
    /* 11 */ "Resource temporarily unavailable",
    /* 12 */ "Cannot allocate memory",
    /* 13 */ "Permission denied",
    /* 14 */ "Bad address",
    /* 15 */ "Block device required",
    /* 16 */ "Device or resource busy",
    /* 17 */ "File exists",
    /* 18 */ "Invalid cross-device link",
    /* 19 */ "No such device",
    /* 20 */ "Not a directory",
    /* 21 */ "Is a directory",
    /* 22 */ "Invalid argument",
    /* 23 */ "Too many open files in system",
    /* 24 */ "Too many open files",
    /* 25 */ "Inappropriate ioctl for device",
    /* 26 */ "Text file busy",
    /* 27 */ "File too large",
    /* 28 */ "No space left on device",
    /* 29 */ "Illegal seek",
    /* 30 */ "Read-only file system",
    /* 31 */ "Too many links",
    /* 32 */ "Broken pipe",
    /* 33 */ "Numerical argument out of domain",
    /* 34 */ "Numerical result out of range",
    /* 35 */ "Resource deadlock avoided",
    /* 36 */ "File name too long",
    /* 38 */ "Function not implemented",
};

char *strerror(int errnum)
{
    static char unk[48];
    if (errnum == 37) return (char *)"No locks available";
    if (errnum >= 0 && errnum <= 36 && g_errstr[errnum])
        return (char *)g_errstr[errnum];
    if (errnum == 38) return (char *)"Function not implemented";
    /* "Unknown error %d" written by hand: this unit is what
     * the rest of the library's formatting rests on. */
    const char *pre = "Unknown error ";
    char *p = unk;
    while (*pre) *p++ = *pre++;
    char dig[12];
    int nd = 0;
    unsigned u = errnum < 0 ? 0u - (unsigned)errnum : (unsigned)errnum;
    if (errnum < 0) *p++ = '-';
    do { dig[nd++] = (char)('0' + (int)(u % 10)); u /= 10; } while (u);
    while (nd) *p++ = dig[--nd];
    *p = 0;
    return unk;
}

/* ------------------------------------------------------------------ */
/* errno                                                               */

/* The C library headers the core is compiled with address
 * errno through __errno_location(); the flat environment's
 * errno is the platform library's plain int cell, so the
 * location function is that cell's address. */
int *__errno_location(void)
{
    return &errno;
}

void __assert_fail(const char *assertion, const char *file,
                   unsigned int line, const char *function)
{
    fprintf(stderr, "%s:%u: %s: Assertion `%s' failed.\n",
            file, line, function, assertion);
    abort();
}

/* ------------------------------------------------------------------ */
/* integer conversions                                                 */

static const char *skip_space(const char *s)
{
    while (*s == ' ' || (*s >= '\t' && *s <= '\r')) s++;
    return s;
}

static int digit_val(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return -1;
}

/* Shared body of the strtol family: returns the value clamped
 * to [minv, maxv] in the caller's signedness, with the usual
 * endptr and ERANGE behaviour. */
static unsigned long long strto_impl(const char *s, char **endptr,
                                       int base, int is_signed,
                                       unsigned long long pos_limit,
                                       unsigned long long neg_limit,
                                       int *overflow)
{
    const char *p = skip_space(s);
    int neg = 0;
    if (*p == '+' || *p == '-') { neg = (*p == '-'); p++; }
    if ((base == 0 || base == 16) && p[0] == '0' &&
        (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
        base = 16;
    } else if (base == 0) {
        base = (*p == '0') ? 8 : 10;
    }
    unsigned long long limit = neg ? neg_limit : pos_limit;
    unsigned long long acc = 0;
    int any = 0, ovf = 0;
    for (;;) {
        int d = digit_val((unsigned char)*p);
        if (d < 0 || d >= base) break;
        any = 1;
        if (!ovf) {
            if (acc > (limit - (unsigned)d) / (unsigned)base) ovf = 1;
            else acc = acc * (unsigned)base + (unsigned)d;
        }
        p++;
    }
    if (!any) {
        if (endptr) *endptr = (char *)s;
        *overflow = 0;
        return 0;
    }
    if (endptr) *endptr = (char *)p;
    *overflow = ovf;
    if (ovf) {
        errno = ERANGE;
        acc = limit;
    }
    (void)is_signed;
    if (neg) acc = 0 - acc;
    return acc;
}

/* The C library headers this unit (and the core) is compiled
 * with redirect the strtol family to its __isoc23_ spellings,
 * so the definitions below carry those symbol names in this
 * build - the same names every caller in the library was
 * compiled to reference. */
long strtol(const char *s, char **endptr, int base)
{
    int ovf;
    return (long)strto_impl(s, endptr, base, 1,
                            9223372036854775807ULL,
                            9223372036854775808ULL, &ovf);
}
long long strtoll(const char *s, char **endptr, int base)
{
    int ovf;
    return (long long)strto_impl(s, endptr, base, 1,
                                 9223372036854775807ULL,
                                 9223372036854775808ULL, &ovf);
}
unsigned long strtoul(const char *s, char **endptr, int base)
{
    int ovf;
    return (unsigned long)strto_impl(s, endptr, base, 0,
                                     18446744073709551615ULL,
                                     18446744073709551615ULL, &ovf);
}
unsigned long long strtoull(const char *s, char **endptr, int base)
{
    int ovf;
    return strto_impl(s, endptr, base, 0,
                      18446744073709551615ULL,
                      18446744073709551615ULL, &ovf);
}

int atoi(const char *s) { return (int)strtol(s, NULL, 10); }
long atol(const char *s) { return strtol(s, NULL, 10); }
long long atoll(const char *s) { return strtoll(s, NULL, 10); }

/* ------------------------------------------------------------------ */
/* qsort                                                               */

static void memswap(char *a, char *b, size_t n)
{
    while (n--) { char t = *a; *a++ = *b; *b++ = t; }
}

/* Introsort-free quicksort with median-of-three pivoting and
 * an insertion-sort finish for short runs; recursion depth is
 * bounded by always recursing into the smaller side. */
static void qs_run(char *base, size_t n, size_t size,
                   int (*cmp)(const void *, const void *))
{
    while (n > 12) {
        char *mid = base + (n / 2) * size;
        char *last = base + (n - 1) * size;
        if (cmp(mid, base) < 0) memswap(mid, base, size);
        if (cmp(last, mid) < 0) memswap(last, mid, size);
        if (cmp(mid, base) < 0) memswap(mid, base, size);
        /* pivot = *mid, moved to base+size; partition the rest */
        memswap(mid, base + size, size);
        char *pivot = base + size;
        size_t lo = 2, hi = n - 1; /* index 1 holds the pivot */
        for (;;) {
            while (cmp(base + lo * size, pivot) < 0) lo++;
            while (cmp(base + hi * size, pivot) > 0) hi--;
            if (lo > hi) break;
            memswap(base + lo * size, base + hi * size, size);
            lo++; hi--;
        }
        memswap(pivot, base + hi * size, size);
        /* recurse on the smaller side, loop on the larger */
        if (hi < n - 1 - hi) {
            qs_run(base, hi, size, cmp);
            base += (hi + 1) * size;
            n -= hi + 1;
        } else {
            qs_run(base + (hi + 1) * size, n - 1 - hi, size, cmp);
            n = hi;
        }
    }
    size_t i, j;
    for (i = 1; i < n; i++) {
        for (j = i; j > 0 && cmp(base + (j - 1) * size, base + j * size) > 0; j--)
            memswap(base + (j - 1) * size, base + j * size, size);
    }
}

void qsort(void *base, size_t nmemb, size_t size,
           int (*cmp)(const void *, const void *))
{
    if (nmemb > 1 && size > 0)
        qs_run((char *)base, nmemb, size, cmp);
}

/* ------------------------------------------------------------------ */
/* exactly-rounded strtod / strtof                                     */
/*                                                                     */
/* The conversion is integer-only: the decimal input becomes a         */
/* bignum M with a decimal exponent (value = M x 10^E), the power        */
/* of ten is folded in exactly (x 5^E on one side, a division by         */
/* 5^-E on the other, the quotient taken to the top 57 bits with         */
/* the remainder as sticky), and a single round-to-nearest-even          */
/* lands the result on the target format's grid, subnormals              */
/* included. No floating-point arithmetic is involved, so the            */
/* result is the correctly rounded value on every architecture -         */
/* the property the cross-host byte-identity rule needs of the           */
/* compiler's own literal parsing, which runs through strtod /           */
/* strtof in tccpp.                                                    */

#define BN_WORDS 160 /* 5120 bits: 1200 absorbed digits + 5^1540 fit */

typedef struct {
    uint32_t w[BN_WORDS];
    int n; /* significant words; 0 = zero */
} bignum;

static void bn_zero(bignum *b) { b->n = 0; }

static int bn_bitlen(const bignum *b)
{
    if (!b->n) return 0;
    uint32_t top = b->w[b->n - 1];
    int bits = (b->n - 1) * 32;
    while (top) { bits++; top >>= 1; }
    return bits;
}

static void bn_norm(bignum *b)
{
    while (b->n > 0 && b->w[b->n - 1] == 0) b->n--;
}

static void bn_mul_small(bignum *b, uint32_t m)
{
    if (!b->n) return;
    uint64_t carry = 0;
    int i;
    for (i = 0; i < b->n; i++) {
        uint64_t cur = (uint64_t)b->w[i] * m + carry;
        b->w[i] = (uint32_t)cur;
        carry = cur >> 32;
    }
    if (carry && b->n < BN_WORDS) b->w[b->n++] = (uint32_t)carry;
}

static void bn_add_small(bignum *b, uint32_t a)
{
    uint64_t carry = a;
    int i = 0;
    while (carry) {
        if (i == b->n) {
            if (b->n >= BN_WORDS) return;
            b->w[b->n++] = 0;
        }
        uint64_t cur = (uint64_t)b->w[i] + carry;
        b->w[i] = (uint32_t)cur;
        carry = cur >> 32;
        i++;
    }
}

static void bn_from_u64(bignum *b, uint64_t v)
{
    b->w[0] = (uint32_t)v;
    b->w[1] = (uint32_t)(v >> 32);
    b->n = (v >> 32) ? 2 : (v ? 1 : 0);
}

static int bn_getbit(const bignum *b, long i)
{
    if (i < 0 || i / 32 >= b->n) return 0;
    return (int)((b->w[i / 32] >> (i % 32)) & 1u);
}

/* any set bit in positions [0, i) */
static int bn_any_below(const bignum *b, long i)
{
    if (i <= 0) return 0;
    long full = i / 32;
    int w;
    for (w = 0; w < full && w < b->n; w++)
        if (b->w[w]) return 1;
    if (full < b->n) {
        uint32_t mask = (i % 32) ? ((1u << (i % 32)) - 1u) : 0;
        if (b->w[full] & mask) return 1;
    }
    return 0;
}

/* bits [pos, pos+64) of b as a uint64 (missing bits read 0) */
static uint64_t bn_extract(const bignum *b, long pos)
{
    uint64_t lo = 0, hi = 0;
    long w = pos / 32;
    int off = (int)(pos % 32);
    if (w < b->n) lo = b->w[w];
    if (w + 1 < b->n) hi = b->w[w + 1];
    uint64_t r = (lo >> off) | (hi << (32 - off));
    if (off == 0) r = lo | (hi << 32);
    if (pos + 32 < (long)bn_bitlen(b) && off) {
        /* the top word of the window may reach one word further */
        uint64_t hi2 = (w + 2 < b->n) ? b->w[w + 2] : 0;
        r |= hi2 << (64 - off);
    }
    return r;
}

/* round b / 2^shift to a uint64, round-to-nearest-even;
 * sticky_in covers any fraction below b's least significant bit */
static uint64_t bn_round_shift(const bignum *b, long shift, int sticky_in)
{
    if (shift <= 0) {
        uint64_t v = bn_extract(b, 0);
        return v << (int)(-shift);
    }
    uint64_t keep = bn_extract(b, shift);
    int rbit = bn_getbit(b, shift - 1);
    int sbit = sticky_in || bn_any_below(b, shift - 1);
    if (rbit && (sbit || (keep & 1))) keep++;
    return keep;
}

static int bn_cmp(const bignum *a, const bignum *b)
{
    if (a->n != b->n) return a->n < b->n ? -1 : 1;
    int i;
    for (i = a->n - 1; i >= 0; i--)
        if (a->w[i] != b->w[i]) return a->w[i] < b->w[i] ? -1 : 1;
    return 0;
}

/* a -= b; requires a >= b */
static void bn_sub(bignum *a, const bignum *b)
{
    int borrow = 0;
    int i;
    for (i = 0; i < a->n; i++) {
        uint32_t bv = i < b->n ? b->w[i] : 0;
        uint32_t av = a->w[i];
        uint32_t need = bv + (uint32_t)borrow;
        borrow = (av < need) ? 1 : 0;
        a->w[i] = av - need;
    }
    bn_norm(a);
}

static void bn_shl(bignum *b, long bits)
{
    if (!b->n || bits == 0) return;
    long wsh = bits / 32;
    int bsh = (int)(bits % 32);
    int i;
    int oldn = b->n;
    int newn = oldn + (int)wsh + (bsh ? 1 : 0);
    if (newn > BN_WORDS) newn = BN_WORDS;
    /* descending: a source word is read (as the main word at
     * iteration src + wsh, as the carry word at src + wsh + 1)
     * before the iteration that writes it, so the shift is
     * safe in place. The carry term must be taken even when
     * the main source index reaches oldn - the top word of
     * the result is exactly that carry. */
    for (i = newn - 1; i >= 0; i--) {
        uint32_t v = 0;
        long src = (long)i - wsh;
        if (src >= 0 && src < oldn) v = b->w[src] << bsh;
        if (bsh && src > 0 && src - 1 < oldn)
            v |= b->w[src - 1] >> (32 - bsh);
        b->w[i] = v;
    }
    b->n = newn;
    bn_norm(b);
}

static void bn_shr1(bignum *b)
{
    int i;
    for (i = 0; i < b->n; i++) {
        uint32_t v = b->w[i] >> 1;
        if (i + 1 < b->n) v |= b->w[i + 1] << 31;
        b->w[i] = v;
    }
    bn_norm(b);
}

/* Pack value = N x 2^e (+ sticky below N) into the target
 * format: p significand bits, normal exponent range
 * [emin, emax], the given exponent bias, mbits stored
 * fraction bits. Returns the bit pattern (mbits+1 exponent
 * bits wide formats fit a uint64 for both float and double).
 * Sets *erange on overflow, underflow to zero, and subnormal
 * results, as strtod reports them. */
static uint64_t fp_pack(int sign, const bignum *N, long e, int sticky,
                        int p, int emin, int emax, int bias, int mbits,
                        int *erange)
{
    int L = bn_bitlen(N);
    long etop = e + L - 1; /* exponent of the highest set bit */
    uint64_t exp_bits, frac;
    *erange = 0;
    if (etop >= emin) {
        long shift = (long)L - p;
        uint64_t mant = bn_round_shift(N, shift, sticky);
        if (mant >> p) { /* rounded up to a power of two */
            mant >>= 1;
            etop++;
        }
        if (etop > emax) {
            *erange = 1;
            exp_bits = (uint64_t)(2 * bias + 1);
            frac = 0;
        } else {
            exp_bits = (uint64_t)(etop + bias);
            frac = mant - (1ull << (p - 1));
        }
    } else {
        /* subnormal grid: the unit is 2^(emin-(p-1)) */
        long unit = (long)emin - (p - 1);
        long shift = unit - e;
        uint64_t mant = bn_round_shift(N, shift, sticky);
        *erange = 1;
        if (mant == 0) {
            (void)sign;
            return 0;
        }
        if (mant >> (p - 1)) { /* rounded up to the smallest normal */
            exp_bits = 1;
            frac = 0;
        } else {
            exp_bits = 0;
            frac = mant;
        }
    }
    (void)sign; /* the wrappers apply the sign at the type's width */
    return frac | (exp_bits << mbits);
}

/* Assemble the final value of the given C type from fp_pack's
 * fields: fp_pack returns fraction | exponent<<mbits with the
 * sign applied at the type's own sign position by these
 * wrappers (the generic shift above cannot know the width). */
static double make_double(int sign, const bignum *N, long e,
                          int sticky, int *erange)
{
    uint64_t bits = fp_pack(sign, N, e, sticky, 53, -1022, 1023,
                            1023, 52, erange);
    if (sign) bits |= 1ull << 63; else bits &= ~(1ull << 63);
    double d;
    memcpy(&d, &bits, 8);
    return d;
}

static float make_float(int sign, const bignum *N, long e,
                        int sticky, int *erange)
{
    uint64_t bits = fp_pack(sign, N, e, sticky, 24, -126, 127,
                            127, 23, erange);
    uint32_t b32 = (uint32_t)(bits & 0x7FFFFFFFull);
    if (sign) b32 |= 1u << 31;
    float f;
    memcpy(&f, &b32, 4);
    return f;
}

/* Convert M x 10^E (M > 0) through the exact path. sticky0
 * covers a nonzero digit tail dropped while parsing. */
static void decimal_to_fp(int sign, const bignum *M, long E, int sticky0,
                          int is_float, double *dout, float *fout,
                          int *erange)
{
    if (E >= 0) {
        bignum N = *M;
        long i;
        for (i = 0; i < E; i++) bn_mul_small(&N, 5);
        if (is_float) *fout = make_float(sign, &N, E, sticky0, erange);
        else *dout = make_double(sign, &N, E, sticky0, erange);
    } else {
        /* value = M / 5^-E x 2^E. Take the quotient's top
         * 57 bits: divide M x 2^s by D = 5^-E with s chosen so
         * the quotient lands in [2^56, 2^58). */
        bignum D;
        bn_from_u64(&D, 1);
        long i;
        for (i = 0; i < -E; i++) bn_mul_small(&D, 5);
        long s = (long)bn_bitlen(&D) - bn_bitlen(M) + 57;
        bignum num = *M, den = D;
        if (s >= 0) bn_shl(&num, s);
        else bn_shl(&den, -s);
        /* binary long division over the top quotient bits;
         * the quotient has at most 58 bits by the choice of s,
         * so it accumulates in a uint64 */
        bignum rem = num, q;
        uint64_t q64 = 0;
        long shift = (long)bn_bitlen(&rem) - bn_bitlen(&den);
        bignum dsh = den;
        if (shift > 0) bn_shl(&dsh, shift);
        long qi;
        for (qi = shift; qi >= 0; qi--) {
            if (bn_cmp(&rem, &dsh) >= 0) {
                bn_sub(&rem, &dsh);
                if (qi < 64) q64 |= 1ull << qi;
            }
            bn_shr1(&dsh);
        }
        bn_from_u64(&q, q64);
        int sticky = sticky0 || (rem.n != 0);
        long e2 = E - s;
        if (is_float) *fout = make_float(sign, &q, e2, sticky, erange);
        else *dout = make_double(sign, &q, e2, sticky, erange);
    }
}

static double d_inf(int sign)
{
    uint64_t b = 0x7FF0000000000000ull |
                 (sign ? 0x8000000000000000ull : 0);
    double d;
    memcpy(&d, &b, 8);
    return d;
}

static float f_inf(int sign)
{
    uint32_t b = 0x7F800000u | (sign ? 0x80000000u : 0);
    float f;
    memcpy(&f, &b, 4);
    return f;
}

static int hex_val(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int lower_c(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

/* Shared parser: returns 0 and fills the outputs for a valid
 * numeric input, -1 for no conversion. */
static int fp_parse(const char *s, char **endptr, int is_float,
                    double *dout, float *fout)
{
    const char *p = skip_space(s);
    int sign = 0;
    if (*p == '+' || *p == '-') { sign = (*p == '-'); p++; }

    /* inf / nan words */
    if (lower_c((unsigned char)p[0]) == 'i' &&
        lower_c((unsigned char)p[1]) == 'n' &&
        lower_c((unsigned char)p[2]) == 'f') {
        p += 3;
        if (lower_c((unsigned char)p[0]) == 'i' &&
            lower_c((unsigned char)p[1]) == 'n' &&
            lower_c((unsigned char)p[2]) == 'i' &&
            lower_c((unsigned char)p[3]) == 't' &&
            lower_c((unsigned char)p[4]) == 'y')
            p += 5;
        if (endptr) *endptr = (char *)p;
        if (is_float) {
            uint32_t b = 0x7F800000u | (sign ? 0x80000000u : 0);
            memcpy(fout, &b, 4);
        } else {
            uint64_t b = 0x7FF0000000000000ull |
                         (sign ? 0x8000000000000000ull : 0);
            memcpy(dout, &b, 8);
        }
        return 0;
    }
    if (lower_c((unsigned char)p[0]) == 'n' &&
        lower_c((unsigned char)p[1]) == 'a' &&
        lower_c((unsigned char)p[2]) == 'n') {
        p += 3;
        if (endptr) *endptr = (char *)p;
        if (is_float) {
            uint32_t b = 0x7FC00000u | (sign ? 0x80000000u : 0);
            memcpy(fout, &b, 4);
        } else {
            uint64_t b = 0x7FF8000000000000ull |
                         (sign ? 0x8000000000000000ull : 0);
            memcpy(dout, &b, 8);
        }
        return 0;
    }

    int erange = 0;

    /* hexadecimal floating point */
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        const char *q = p + 2;
        bignum M;
        bn_zero(&M);
        long eadjust = 0; /* +4 per skipped integer digit,
                             -4 per absorbed fraction digit */
        int any = 0, absorbed = 0, sticky0 = 0;
        while (hex_val((unsigned char)*q) >= 0) {
            int d = hex_val((unsigned char)*q);
            any = 1;
            if (absorbed < 1200) {
                bn_mul_small(&M, 16);
                bn_add_small(&M, (uint32_t)d);
                absorbed++;
            } else {
                eadjust += 4;
                if (d) sticky0 = 1;
            }
            q++;
        }
        if (*q == '.') {
            q++;
            while (hex_val((unsigned char)*q) >= 0) {
                int d = hex_val((unsigned char)*q);
                any = 1;
                if (absorbed < 1200) {
                    bn_mul_small(&M, 16);
                    bn_add_small(&M, (uint32_t)d);
                    absorbed++;
                    eadjust -= 4;
                } else {
                    if (d) sticky0 = 1;
                }
                q++;
            }
        }
        if (!any) goto no_conv;
        long pexp = 0;
        if (*q == 'p' || *q == 'P') {
            const char *r = q + 1;
            int esign = 0;
            if (*r == '+' || *r == '-') { esign = (*r == '-'); r++; }
            if (*r >= '0' && *r <= '9') {
                long v = 0;
                while (*r >= '0' && *r <= '9') {
                    if (v < 100000) v = v * 10 + (*r - '0');
                    r++;
                }
                pexp = esign ? -v : v;
                q = r;
            }
        }
        if (endptr) *endptr = (char *)q;
        if (!M.n) {
            if (is_float) *fout = sign ? -0.0f : 0.0f;
            else *dout = sign ? -0.0 : 0.0;
            return 0;
        }
        long e2 = pexp + eadjust;
        /* magnitude shortcuts */
        long etop = e2 + bn_bitlen(&M) - 1;
        if (is_float) {
            if (etop > 127) { *fout = f_inf(sign); errno = ERANGE; return 0; }
            *fout = make_float(sign, &M, e2, sticky0, &erange);
        } else {
            if (etop > 1023) { *dout = d_inf(sign); errno = ERANGE; return 0; }
            *dout = make_double(sign, &M, e2, sticky0, &erange);
        }
        if (erange) errno = ERANGE;
        return 0;
    }

    /* decimal */
    {
        bignum M;
        bn_zero(&M);
        long e10 = 0;       /* value = digits x 10^(exp - frac) */
        long frac = 0;
        long skipped = 0;   /* digits dropped past the absorb cap */
        int sticky0 = 0;
        int any = 0, absorbed = 0, seen_nonzero = 0;
        const char *q = p;
        while (*q >= '0' && *q <= '9') {
            int d = *q - '0';
            any = 1;
            if (d || seen_nonzero) {
                seen_nonzero = 1;
                if (absorbed < 1200) {
                    bn_mul_small(&M, 10);
                    bn_add_small(&M, (uint32_t)d);
                    absorbed++;
                } else {
                    skipped++;
                    if (d) sticky0 = 1;
                }
            }
            q++;
        }
        if (*q == '.') {
            q++;
            while (*q >= '0' && *q <= '9') {
                int d = *q - '0';
                any = 1;
                frac++;
                if (d || seen_nonzero) {
                    seen_nonzero = 1;
                    if (absorbed < 1200) {
                        bn_mul_small(&M, 10);
                        bn_add_small(&M, (uint32_t)d);
                        absorbed++;
                    } else {
                        skipped++;
                        if (d) sticky0 = 1;
                    }
                }
                q++;
            }
        }
        if (!any) goto no_conv;
        if (*q == 'e' || *q == 'E') {
            const char *r = q + 1;
            int esign = 0;
            if (*r == '+' || *r == '-') { esign = (*r == '-'); r++; }
            if (*r >= '0' && *r <= '9') {
                long v = 0;
                while (*r >= '0' && *r <= '9') {
                    if (v < 100000) v = v * 10 + (*r - '0');
                    r++;
                }
                e10 = esign ? -v : v;
                q = r;
            }
        }
        if (endptr) *endptr = (char *)q;
        if (!M.n) {
            if (is_float) *fout = sign ? -0.0f : 0.0f;
            else *dout = sign ? -0.0 : 0.0;
            return 0;
        }
        long E = e10 - frac + skipped;
        /* decimal magnitude: value in [10^(mag-1), 10^mag) */
        long mag = E + (bn_bitlen(&M) * 1233) / 4096 + 1;
        /* (log10(2) ~= 1233/4096; the +1 and the wide margins
         * below keep the shortcuts conservative) */
        if (is_float) {
            if (mag > 50) { *fout = f_inf(sign); errno = ERANGE; return 0; }
            if (mag < -60) { *fout = sign ? -0.0f : 0.0f; errno = ERANGE; return 0; }
        } else {
            if (mag > 320) { *dout = d_inf(sign); errno = ERANGE; return 0; }
            if (mag < -350) { *dout = sign ? -0.0 : 0.0; errno = ERANGE; return 0; }
        }
        decimal_to_fp(sign, &M, E, sticky0, is_float, dout, fout, &erange);
        if (erange) errno = ERANGE;
        return 0;
    }

no_conv:
    if (endptr) *endptr = (char *)s;
    if (is_float) *fout = 0.0f;
    else *dout = 0.0;
    return -1;
}

double strtod(const char *s, char **endptr)
{
    double d = 0.0;
    fp_parse(s, endptr, 0, &d, NULL);
    return d;
}

float strtof(const char *s, char **endptr)
{
    float f = 0.0f;
    fp_parse(s, endptr, 1, NULL, &f);
    return f;
}

/* ------------------------------------------------------------------ */
/* ldexpl: exact scaling by a power of two, in the execution         */
/* architecture's long double format. The value is manipulated         */
/* as bits throughout - sign, exponent and significand are             */
/* extracted, the exponent adjusted, and a result that lands           */
/* subnormal is shifted onto the subnormal grid with one               */
/* round-to-nearest-even - so the result is exact, as the hex           */
/* float path of the core's own long double parser (tccld.h via        */
/* tccpp) requires of it.                                              */

#if defined(__x86_64__)

/* 80-bit extended: 64-bit significand with an explicit integer
 * bit, 15-bit exponent, bias 16383, in a 16-byte slot. */
static uint64_t shr_rne_u64(uint64_t m, long shift)
{
    if (shift <= 0) return m;
    if (shift > 64) return 0;
    if (shift == 64) {
        int rbit = (int)(m >> 63);
        int sticky = (m & 0x7FFFFFFFFFFFFFFFull) != 0;
        return (rbit && sticky) ? 1 : 0;
    }
    uint64_t keep = m >> shift;
    int rbit = (int)((m >> (shift - 1)) & 1);
    uint64_t mask = (shift >= 2) ? ((1ull << (shift - 1)) - 1) : 0;
    int sticky = (m & mask) != 0;
    if (rbit && (sticky || (keep & 1))) keep++;
    return keep;
}

long double ldexpl(long double x, int e)
{
    struct { uint64_t m; uint16_t se; uint16_t pad[3]; } v;
    memcpy(&v, &x, sizeof v);
    int sign = (v.se >> 15) & 1;
    long exp = v.se & 0x7FFF;
    uint64_t m = v.m;
    if (exp == 0x7FFF || m == 0) return x; /* inf / nan / zero */
    if (exp == 0) {
        /* subnormal: normalize the significand, tracking the
         * effective exponent (a subnormal's exponent is 1) */
        exp = 1;
        while (!(m >> 63)) { m <<= 1; exp--; }
    }
    long ne = exp + e;
    if (ne >= 0x7FFF) {
        errno = ERANGE;
        v.m = 0x8000000000000000ull;
        v.se = (uint16_t)((sign << 15) | 0x7FFF);
        memcpy(&x, &v, sizeof v);
        return x;
    }
    if (ne >= 1) {
        v.se = (uint16_t)((sign << 15) | (unsigned)ne);
        v.m = m;
    } else {
        /* onto the subnormal grid (unit 2^(1-16383-63)) */
        v.m = shr_rne_u64(m, 1 - ne);
        v.se = (uint16_t)(sign << 15);
        if (v.m >> 63) {
            /* rounded up to the smallest normal: exponent
             * field 1 with the same significand */
            v.se = (uint16_t)((sign << 15) | 1);
        }
        if (v.m == 0) errno = ERANGE;
    }
    memcpy(&x, &v, sizeof v);
    return x;
}

#elif defined(__aarch64__) || (defined(__riscv) && __riscv_xlen == 64)

/* IEEE binary128: 112 stored fraction bits plus the implicit
 * leading bit, 15-bit exponent, bias 16383. The significand
 * travels as a 128-bit integer in two words. */
typedef struct { uint64_t hi, lo; } u128v; /* hi: bits 127..64 */

static int u128_bit(const u128v *v, int i)
{
    if (i < 0 || i >= 128) return 0;
    return i >= 64 ? (int)((v->hi >> (i - 64)) & 1)
                   : (int)((v->lo >> i) & 1);
}

static int u128_any_below(const u128v *v, int i)
{
    if (i <= 0) return 0;
    if (i >= 64) {
        if (v->lo) return 1;
        uint64_t mask = (i - 64 >= 64) ? ~0ull : ((1ull << (i - 64)) - 1);
        if (i - 64 == 0) mask = 0;
        return (v->hi & mask) != 0;
    }
    uint64_t mask = (i >= 64) ? ~0ull : ((1ull << i) - 1);
    return (v->lo & mask) != 0;
}

static void u128_shl(u128v *v, int k)
{
    if (k <= 0) return;
    if (k >= 128) { v->hi = 0; v->lo = 0; return; }
    if (k >= 64) {
        v->hi = v->lo << (k - 64);
        v->lo = 0;
    } else {
        v->hi = (v->hi << k) | (v->lo >> (64 - k));
        v->lo <<= k;
    }
}

/* v / 2^k rounded to nearest even, as a 128-bit integer */
static u128v u128_shr_rne(const u128v *v, long k)
{
    u128v keep = { 0, 0 };
    if (k <= 0) {
        keep = *v;
        u128_shl(&keep, (int)(-k));
        return keep;
    }
    if (k < 128) {
        if (k >= 64) {
            keep.lo = v->hi >> (k - 64);
            keep.hi = 0;
        } else {
            keep.lo = (v->lo >> k) | (v->hi << (64 - k));
            keep.hi = v->hi >> k;
        }
    }
    int rbit = u128_bit(v, (int)(k - 1));
    int sticky = u128_any_below(v, (int)(k - 1));
    if (rbit && (sticky || (keep.lo & 1))) {
        keep.lo++;
        if (!keep.lo) keep.hi++;
    }
    return keep;
}

long double ldexpl(long double x, int e)
{
    struct { uint64_t lo, hi; } v; /* hi: sign|exp|frac top */
    memcpy(&v, &x, sizeof v);
    int sign = (int)(v.hi >> 63);
    long exp = (long)((v.hi >> 48) & 0x7FFF);
    u128v frac = { v.hi & 0x0000FFFFFFFFFFFFull, v.lo };
    if (exp == 0x7FFF) return x; /* inf / nan */
    if (exp == 0 && frac.hi == 0 && frac.lo == 0) return x; /* zero */
    u128v mant;
    long eexp;
    if (exp == 0) {
        /* subnormal: normalize onto the implicit-bit position
         * (bit 112), tracking the effective exponent */
        mant = frac;
        eexp = 1;
        while (!u128_bit(&mant, 112)) {
            u128_shl(&mant, 1);
            eexp--;
        }
    } else {
        mant.hi = frac.hi | 0x0001000000000000ull; /* implicit bit */
        mant.lo = frac.lo;
        eexp = exp;
    }
    long ne = eexp + e;
    struct { uint64_t lo, hi; } out;
    if (ne >= 0x7FFF) {
        errno = ERANGE;
        out.lo = 0;
        out.hi = ((uint64_t)sign << 63) | (0x7FFFull << 48);
    } else if (ne >= 1) {
        out.lo = mant.lo;
        out.hi = ((uint64_t)sign << 63) | ((uint64_t)ne << 48) |
                 (mant.hi & 0x0000FFFFFFFFFFFFull);
    } else {
        u128v sub = u128_shr_rne(&mant, 1 - ne);
        if (sub.hi == 0 && sub.lo == 0) errno = ERANGE;
        if (sub.hi & 0x0001000000000000ull) {
            /* rounded up to the smallest normal */
            out.lo = 0;
            out.hi = ((uint64_t)sign << 63) | (1ull << 48);
        } else {
            out.lo = sub.lo;
            out.hi = ((uint64_t)sign << 63) |
                     (sub.hi & 0x0000FFFFFFFFFFFFull);
        }
    }
    memcpy(&x, &out, sizeof out);
    return x;
}

#endif /* ldexpl formats */

/* ------------------------------------------------------------------ */
/* the compile lock's semaphores, on the platform event objects.     */
/* The core serializes concurrent compilations with a counting         */
/* semaphore (tcc.h's TCC_SEM). Ordinary flat code is never              */
/* preempted - flows switch only at waits - so the count updates         */
/* below are race-free by the platform's own scheduling rule,            */
/* and a waiter blocks its flow on the event instead of                  */
/* spinning. The state lives on the heap; the sem_t storage              */
/* carries the pointer.                                                */

typedef struct {
    volatile int count;
    struct tinycplat_ev ev;
} FlatSem;

static FlatSem *sem_state(sem_t *sem)
{
    FlatSem *s = NULL;
    memcpy(&s, sem, sizeof s);
    return s;
}

int sem_init(sem_t *sem, int pshared, unsigned value)
{
    (void)pshared; /* one address space: sharing is inherent */
    FlatSem *s = malloc(sizeof *s);
    if (!s) { errno = ENOMEM; return -1; }
    s->count = (int)value;
    tinycplat_ev_init(&s->ev, TINYCPLAT_EV_MANUAL);
    memset(sem, 0, sizeof *sem);
    memcpy(sem, &s, sizeof s);
    return 0;
}

int sem_wait(sem_t *sem)
{
    FlatSem *s = sem_state(sem);
    if (!s) { errno = EINVAL; return -1; }
    for (;;) {
        if (s->count > 0) {
            s->count--;
            if (s->count == 0) tinycplat_ev_clear(&s->ev);
            return 0;
        }
        int r = tinycplat_ev_wait(&s->ev, TINYCPLAT_EV_FOREVER);
        if (r == TINYCPLAT_EV_EINVAL || r == TINYCPLAT_EV_ECTX ||
            r == TINYCPLAT_EV_ESTATE) {
            /* the event layer cannot block here (not armed,
             * or interrupt context): report the failure; the
             * core's wait loop treats a non-EINTR failure as
             * "proceed", its own documented fallback */
            errno = EINVAL;
            return -1;
        }
    }
}

int sem_post(sem_t *sem)
{
    FlatSem *s = sem_state(sem);
    if (!s) { errno = EINVAL; return -1; }
    s->count++;
    tinycplat_ev_set(&s->ev);
    return 0;
}

int sem_destroy(sem_t *sem)
{
    FlatSem *s = sem_state(sem);
    if (s) free(s);
    memset(sem, 0, sizeof *sem);
    return 0;
}


/* ------------------------------------------------------------------ */
/* the ctype family, in the C locale (the only locale the flat        */
/* environment has): a class table in the C library's own layout       */
/* (entries for -128..255, the returned pointer offset by 128),        */
/* behind __ctype_b_loc as the headers' inline predicates expect,      */
/* plus the plain functions and the two case maps. The riscv64         */
/* assembler parser lowercases mnemonics through this.                 */

static const unsigned short flat_ctype_table[384] = {
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    512,512,512,512,512,512,512,512,
    512,544,544,544,544,544,512,512,
    512,512,512,512,512,512,512,512,
    512,512,512,512,512,512,512,512,
    352,1216,1216,1216,1216,1216,1216,1216,
    1216,1216,1216,1216,1216,1216,1216,1216,
    2264,2264,2264,2264,2264,2264,2264,2264,
    2264,2264,1216,1216,1216,1216,1216,1216,
    1216,2261,2261,2261,2261,2261,2261,2245,
    2245,2245,2245,2245,2245,2245,2245,2245,
    2245,2245,2245,2245,2245,2245,2245,2245,
    2245,2245,2245,1216,1216,1216,1216,1216,
    1216,2262,2262,2262,2262,2262,2262,2246,
    2246,2246,2246,2246,2246,2246,2246,2246,
    2246,2246,2246,2246,2246,2246,2246,2246,
    2246,2246,2246,1216,1216,1216,1216,512,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,
};

const unsigned short **__ctype_b_loc(void)
{
    static const unsigned short *mid = flat_ctype_table + 128;
    return &mid;
}

#define CT_BIT(c, bit) ((flat_ctype_table[128 + (c)] & (bit)) != 0)
int isupper(int c)  { return c >= 0 && c < 256 && CT_BIT(c, 0x001); }
int islower(int c)  { return c >= 0 && c < 256 && CT_BIT(c, 0x002); }
int isalpha(int c)  { return c >= 0 && c < 256 && CT_BIT(c, 0x004); }
int isdigit(int c)  { return c >= 0 && c < 256 && CT_BIT(c, 0x008); }
int isxdigit(int c) { return c >= 0 && c < 256 && CT_BIT(c, 0x010); }
int isspace(int c)  { return c >= 0 && c < 256 && CT_BIT(c, 0x020); }
int isprint(int c)  { return c >= 0 && c < 256 && CT_BIT(c, 0x040); }
int isgraph(int c)  { return c >= 0 && c < 256 && CT_BIT(c, 0x080); }
int isblank(int c)  { return c >= 0 && c < 256 && CT_BIT(c, 0x100); }
int iscntrl(int c)  { return c >= 0 && c < 256 && CT_BIT(c, 0x200); }
int ispunct(int c)  { return c >= 0 && c < 256 && CT_BIT(c, 0x400); }
int isalnum(int c)  { return c >= 0 && c < 256 && CT_BIT(c, 0x800); }
int tolower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
int toupper(int c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }

/* getenv walks the environment table this unit provides
 * (environ, below): the flat environment's table is empty,
 * so the honest answer is NULL - and the walk is the real
 * one, should a flat program put entries in the table. */
char *getenv(const char *name)
{
    size_t n = strlen(name);
    char **e;
    for (e = environ; *e; e++)
        if (!strncmp(*e, name, n) && (*e)[n] == '=')
            return *e + n + 1;
    return NULL;
}

/* chmod and system: named failures. The binding's file face
 * carries no permission bits for chmod to set (its one core
 * call site, the PE writer's post-write fix-up, ignores the
 * return), and there is no shell or process for system to
 * run - its one core call site is the PE writer's optional
 * external .pdb converter, which reports the failure through
 * the error callback. */
int chmod(const char *path, unsigned int mode)
{
    (void)path; (void)mode;
    errno = ENOSYS;
    return -1;
}

int system(const char *cmd)
{
    (void)cmd;
    errno = ENOSYS;
    return -1;
}

/* ------------------------------------------------------------------ */
/* the process family: named failures. The flat environment has      */
/* no processes, no signals and no fork; these returns are the         */
/* standard failure (ENOSYS), and in this build they are in any        */
/* case unreachable - tcc_run / tcc_run_mode refuse by name in         */
/* the flat library before any of this is touched.                     */

int fork(void)
{
    errno = ENOSYS;
    return -1;
}

int waitpid(int pid, int *status, int options)
{
    (void)pid; (void)status; (void)options;
    errno = ENOSYS;
    return -1;
}

void (*signal(int sig, void (*handler)(int)))(int)
{
    (void)sig; (void)handler;
    errno = ENOSYS;
    return (void (*)(int))SIG_ERR;
}

int sigaction(int sig, const struct sigaction *act,
              struct sigaction *oldact)
{
    (void)sig; (void)act; (void)oldact;
    errno = ENOSYS;
    return -1;
}

int sigprocmask(int how, const sigset_t *set, sigset_t *oldset)
{
    (void)how; (void)set; (void)oldset;
    errno = ENOSYS;
    return -1;
}

/* the sigset_t editors are pure bit work on the caller's set
 * and are implemented for real */
int sigemptyset(sigset_t *set)
{
    memset(set, 0, sizeof *set);
    return 0;
}

int sigfillset(sigset_t *set)
{
    memset(set, 0xFF, sizeof *set);
    return 0;
}

int sigaddset(sigset_t *set, int signo)
{
    if (signo < 1 || signo > 64) { errno = EINVAL; return -1; }
    unsigned long *w = (unsigned long *)set;
    w[(signo - 1) / 64] |= 1ul << ((signo - 1) % 64);
    return 0;
}

int sigdelset(sigset_t *set, int signo)
{
    if (signo < 1 || signo > 64) { errno = EINVAL; return -1; }
    unsigned long *w = (unsigned long *)set;
    w[(signo - 1) / 64] &= ~(1ul << ((signo - 1) % 64));
    return 0;
}

int sigismember(const sigset_t *set, int signo)
{
    if (signo < 1 || signo > 64) { errno = EINVAL; return -1; }
    const unsigned long *w = (const unsigned long *)set;
    return (int)((w[(signo - 1) / 64] >> ((signo - 1) % 64)) & 1);
}

long sysconf(int name)
{
    if (name == 30) /* _SC_PAGESIZE: the platform's page size */
        return 4096;
    errno = EINVAL;
    return -1;
}

int getpid(void)
{
    /* no processes; the one program is the first, in the
     * POSIX spelling - only diagnostic paths in the core ask */
    return 1;
}

/* The relocate path asks to make its output memory executable.
 * Flat memory carries no page protections: the loading
 * contract places the program in memory that is executable
 * by construction, so the request is already satisfied and
 * there is nothing to change. */
int mprotect(void *addr, size_t len, int prot)
{
    (void)addr; (void)len; (void)prot;
    return 0;
}

/* ------------------------------------------------------------------ */
/* program termination: the core calls exit() only on fatal          */
/* allocation failure. A hosted process would die; a flat            */
/* program ends the only way the flat model has - the                  */
/* platform's abort path.                                              */

static char *g_empty_env[] = { NULL };
char **environ = g_empty_env;

void exit(int status)
{
    (void)status;
    abort();
}

void _exit(int status)
{
    (void)status;
    abort();
}

void _Exit(int status)
{
    (void)status;
    abort();
}

/* ------------------------------------------------------------------ */
/* time: the platform has no wall-clock face, so time() reports      */
/* the standard failure; localtime / gmtime convert the value          */
/* they are given, in UTC (the flat model has no timezone              */
/* database), so the core's __DATE__ / __TIME__ expansion - the        */
/* only caller - produces the deterministic expansion of the           */
/* reported value instead of dereferencing a failure.                  */

time_t time(time_t *t)
{
    if (t) *t = (time_t)-1;
    return (time_t)-1;
}

static void tm_fill(time_t t, struct tm *tm)
{
    long long secs = (long long)t;
    long long days = secs / 86400;
    long long rem = secs % 86400;
    if (rem < 0) { rem += 86400; days--; }
    tm->tm_hour = (int)(rem / 3600);
    tm->tm_min = (int)((rem % 3600) / 60);
    tm->tm_sec = (int)(rem % 60);
    /* civil date from days since the epoch (the standard
     * era decomposition; exact over the whole time_t range
     * this build can hold) */
    long long z = days + 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned long long doe = (unsigned long long)(z - era * 146097);
    unsigned long long yoe =
        (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = (long long)yoe + era * 400;
    unsigned long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned long long mp = (5 * doy + 2) / 153;
    unsigned long long d = doy - (153 * mp + 2) / 5 + 1;
    unsigned long long m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) y++;
    tm->tm_mday = (int)d;
    tm->tm_mon = (int)m - 1;
    tm->tm_year = (int)(y - 1900);
    long long wday = (days + 4) % 7; /* 1970-01-01 was a Thursday */
    if (wday < 0) wday += 7;
    tm->tm_wday = (int)wday;
    static const int mdays[12] =
        { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int leap = (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
    int yday = tm->tm_mday - 1;
    int i;
    for (i = 0; i < tm->tm_mon; i++)
        yday += mdays[i] + (i == 1 && leap ? 1 : 0);
    tm->tm_yday = yday;
    tm->tm_isdst = 0;
    tm->tm_gmtoff = 0;
    tm->tm_zone = "UTC";
}

static struct tm g_tm;

struct tm *localtime(const time_t *tp)
{
    tm_fill(*tp, &g_tm);
    return &g_tm;
}

struct tm *gmtime(const time_t *tp)
{
    tm_fill(*tp, &g_tm);
    return &g_tm;
}

/* ------------------------------------------------------------------ */
/* file-face adapters                                                  */

/* The platform binding anchors paths at the service
 * filesystem's root; a flat program has no working directory
 * of its own to report, so the root is the answer - the same
 * anchor every relative path resolves against in practice
 * for the core's debug-path uses of getcwd. */
char *getcwd(char *buf, size_t size)
{
    if (!buf) {
        buf = malloc(2);
        if (!buf) { errno = ENOMEM; return NULL; }
        size = 2;
    }
    if (size < 2) { errno = ERANGE; return NULL; }
    buf[0] = '/';
    buf[1] = 0;
    return buf;
}

/* Lexical canonicalization against the root, with the
 * existence check the C library's realpath performs (through
 * the platform stat). The binding exposes no readlink, so
 * symbolic links inside the path are not resolved - the
 * core's use is file-identity comparison of paths it opened
 * itself, where the lexical form is the identity it needs. */
char *realpath(const char *path, char *buf)
{
    if (!path) { errno = EINVAL; return NULL; }
    char out[1024];
    size_t olen = 0;
    out[0] = 0;
    /* component stack offsets into out[] */
    size_t stack[128];
    int sp = 0;
    const char *p = path;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *comp = p;
        while (*p && *p != '/') p++;
        size_t clen = (size_t)(p - comp);
        if (clen == 1 && comp[0] == '.') continue;
        if (clen == 2 && comp[0] == '.' && comp[1] == '.') {
            if (sp > 0) {
                sp--;
                olen = stack[sp];
                out[olen] = 0;
            }
            continue;
        }
        if (sp >= 128 || olen + 1 + clen + 1 > sizeof out) {
            errno = ENAMETOOLONG;
            return NULL;
        }
        stack[sp++] = olen;
        out[olen++] = '/';
        memcpy(out + olen, comp, clen);
        olen += clen;
        out[olen] = 0;
    }
    if (olen == 0) {
        out[0] = '/';
        out[1] = 0;
        olen = 1;
    }
    struct stat st;
    if (stat(out, &st) != 0) return NULL; /* errno from stat */
    if (!buf) {
        buf = malloc(olen + 1);
        if (!buf) { errno = ENOMEM; return NULL; }
    }
    memcpy(buf, out, olen + 1);
    return buf;
}

/* freopen over the platform stdio: the old stream is closed
 * and the new one opened. The returned stream is the opened
 * one (the C rule that the stream object is reused cannot be
 * honoured - the binding owns its stream objects); the
 * core's only call is the run path's stdin reopen, behind
 * the flat build's named refusal of tcc_run. */
FILE *freopen(const char *path, const char *mode, FILE *stream)
{
    if (!path) { errno = EINVAL; return NULL; }
    if (stream) fclose(stream);
    return fopen(path, mode);
}

/* The platform file face has no deletion operation; the
 * core's only caller is the cleanup of a failed output
 * write, whose original error is the one that reaches the
 * user - the partial file remains, as it does on a hosted
 * filesystem whose unlink fails. */
int unlink(const char *path)
{
    (void)path;
    errno = ENOSYS;
    return -1;
}

/* ------------------------------------------------------------------ */
/* the hosted image loader: named failures. tccload.o is not         */
/* part of the flat archives: the loader maps a hosted image           */
/* into a running OS process and resolves its imports against          */
/* that process, and the flat environment has neither. The             */
/* error text travels through tinyc_image_last_error like the          */
/* hosted loader's own failures.                                       */

static char g_image_err[256];

static void image_fail(void)
{
    const char *msg =
        "the hosted image loader is not available in the flat "
        "(none) environment: it loads an image into a running "
        "OS process, and the flat environment has no process - "
        "a flat program runs code it compiled itself via "
        "tcc_relocate + tcc_get_symbol";
    size_t i;
    for (i = 0; msg[i] && i + 1 < sizeof g_image_err; i++)
        g_image_err[i] = msg[i];
    g_image_err[i] = 0;
}

TinycImage *tinyc_image_load_file(const char *path)
{
    (void)path;
    image_fail();
    return NULL;
}

TinycImage *tinyc_image_load_memory(const void *data,
                                    unsigned long size,
                                    const char *name)
{
    (void)data; (void)size; (void)name;
    image_fail();
    return NULL;
}

int tinyc_image_run(TinycImage *img, int mode, int argc,
                    char **argv, TCCRunStatus *status)
{
    (void)img; (void)mode; (void)argc; (void)argv; (void)status;
    image_fail();
    return -1;
}

void *tinyc_image_symbol(TinycImage *img, const char *name)
{
    (void)img; (void)name;
    image_fail();
    return NULL;
}

void tinyc_image_free(TinycImage *img)
{
    (void)img; /* nothing was ever loaded */
}

const char *tinyc_image_last_error(void)
{
    return g_image_err;
}

/* tinyc_mirror_child_check needs no counterpart here: it
 * lives in tccrun.c, whose non-Windows definition ("not a
 * mirror child", return 0) is already the true answer in
 * the flat environment - there is no parent process image
 * to take over. */
