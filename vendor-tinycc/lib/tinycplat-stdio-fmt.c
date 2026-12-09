/* tinycplat-stdio-fmt.c - the printf / scanf engines of the
 * platform library's stdio surface, built on the stream
 * core's byte paths (tinycplat-stdio.c).  No libc, and no
 * floating-point arithmetic in the formatter itself: float
 * conversions decompose the value into sign / mantissa /
 * exponent and generate its exact decimal expansion with
 * integer bignum work, so %f / %e / %g are correctly rounded
 * (round-half-even at the cut, the remainder compared
 * exactly) rather than approximated.  scanf's float input
 * goes the other way - digits into an integer mantissa, one
 * scaling in double - which is exact for the values that fit
 * the mantissa and correctly rounded in practice beyond it.
 *
 * The engines are not reentrant: the float workspace is one
 * static area.  A flat program's interrupt handlers do not
 * get to printf - the same rule every bare-metal printf
 * lives by, stated here rather than discovered.
 */

#include <stdio.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <float.h>
#include "tinycplat-stdio-internal.h"

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

static unsigned fmt_strlen(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}

static int fmt_isspace(int c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\v' ||
           c == '\f' || c == '\r';
}

static int fmt_isdigit(int c)
{
    return c >= '0' && c <= '9';
}

/* ------------------------------------------------------------------ */
/* printf: output abstraction                                          */
/* ------------------------------------------------------------------ */

struct fmt_out {
    long (*emit)(void *ctx, const char *buf, unsigned long n);
    void *ctx;
    unsigned long count;
    int error;
};

static void fmt_putc(struct fmt_out *o, char c)
{
    if (o->error)
        return;
    if (o->emit(o->ctx, &c, 1) != 1) {
        o->error = 1;
        return;
    }
    o->count++;
}

static void fmt_write(struct fmt_out *o, const char *s, unsigned long n)
{
    unsigned long i;
    for (i = 0; i < n; i++)
        fmt_putc(o, s[i]);
}

static void fmt_repeat(struct fmt_out *o, char c, long n)
{
    while (n-- > 0)
        fmt_putc(o, c);
}

static long fmt_file_emit(void *ctx, const char *buf, unsigned long n)
{
    return __tinycplat_sio_write((FILE *)ctx, buf, n);
}

struct fmt_str_ctx {
    char *s;
    unsigned long cap;          /* total size, NUL included */
    unsigned long len;          /* bytes stored so far */
};

static long fmt_str_emit(void *vctx, const char *buf, unsigned long n)
{
    struct fmt_str_ctx *c = (struct fmt_str_ctx *)vctx;
    unsigned long i;
    for (i = 0; i < n; i++) {
        if (c->cap && c->len < c->cap - 1)
            c->s[c->len++] = buf[i];
    }
    return (long)n;
}

/* ------------------------------------------------------------------ */
/* printf: exact decimal expansion of a binary float                   */
/* ------------------------------------------------------------------ */

/* The workspace: the value is held as an integer mantissa
 * (limbs, little-endian, 32-bit) times a power of two.  The
 * decimal digits are generated into dig[] most-significant
 * first, with `dpoint` the power of ten of the first digit's
 * place + 1: value = 0.dig[0]dig[1]... x 10^dpoint.  5600
 * digits and 520 limbs cover the full long double range
 * (max ~4932 integer digits, min subnormal ~ -16445 binary
 * exponent) with room to spare. */
#define FMT_NLIMB 520
#define FMT_NDIG  5700

static uint32_t fmt_num[FMT_NLIMB];   /* fraction remainder */
static uint32_t fmt_big[FMT_NLIMB];   /* integer mantissa, shifted */
static uint8_t  fmt_dig[FMT_NDIG];
static int      fmt_ndig;             /* digits generated */
static int      fmt_dpoint;           /* decimal point position */
static int      fmt_sticky;           /* nonzero tail past fmt_ndig */

static int fmt_big_iszero(const uint32_t *a, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (a[i])
            return 0;
    return 1;
}

/* a *= 10, returns new limb count */
static int fmt_big_mul10(uint32_t *a, int n)
{
    uint64_t carry = 0;
    int i;
    for (i = 0; i < n; i++) {
        uint64_t v = (uint64_t)a[i] * 10 + carry;
        a[i] = (uint32_t)v;
        carry = v >> 32;
    }
    if (carry && n < FMT_NLIMB)
        a[n++] = (uint32_t)carry;
    return n;
}

/* Decompose a double: returns 0 normally, 1 for inf/nan
 * (*special: 1 = inf, 2 = nan).  On 0, *sign is the sign bit
 * and the mantissa/exponent land in fmt_big as M with value
 * = M x 2^*e2 (M's limbs in fmt_big, count returned via
 * *mlimbs is not needed further - shifts work on FMT_NLIMB). */
static void fmt_load_mantissa(const uint32_t *m, int mlimbs,
                              int e2)
{
    int i;
    for (i = 0; i < FMT_NLIMB; i++) {
        fmt_big[i] = 0;
        fmt_num[i] = 0;
    }
    if (e2 >= 0) {
        /* integer part = M << e2, fraction = 0 */
        int limb_shift = e2 / 32, bit_shift = e2 % 32, n = 0;
        for (i = mlimbs - 1; i >= 0; i--) {
            int dst = i + limb_shift;
            uint64_t v = (uint64_t)m[i] << bit_shift;
            fmt_big[dst] |= (uint32_t)v;
            if (bit_shift && dst + 1 < FMT_NLIMB)
                fmt_big[dst + 1] |= (uint32_t)(v >> 32);
            if (fmt_big[dst] && dst + 1 > n)
                n = dst + 1;
            if (bit_shift && fmt_big[dst + 1] && dst + 2 > n)
                n = dst + 2;
        }
        (void)n;
    } else {
        int k = -e2;
        int limb_shift = k / 32, bit_shift = k % 32;
        /* integer part = M >> k into fmt_big; remainder
         * (the low k bits of M) into fmt_num */
        for (i = 0; i < mlimbs; i++) {
            int src;
            uint32_t lo = 0, hi = 0;
            src = i + limb_shift;
            if (src < mlimbs)
                lo = m[src];
            if (bit_shift && src + 1 < mlimbs)
                hi = m[src + 1];
            fmt_big[i] = bit_shift ? (lo >> bit_shift) |
                                     (hi << (32 - bit_shift))
                                   : lo;
            /* remainder: bits below k */
            if (i < limb_shift)
                fmt_num[i] = m[i];
            else if (i == limb_shift && bit_shift)
                fmt_num[i] = m[i] & ((1u << bit_shift) - 1);
        }
        /* remember k for the fraction digit step: it is
         * recomputed by the caller into fmt_frac_k */
    }
}

static int fmt_frac_k;  /* when the value had a fraction, the
                           binary exponent magnitude: fraction
                           = fmt_num / 2^fmt_frac_k */

/* generate one fraction digit: fmt_num *= 10, the digit is
 * fmt_num >> fmt_frac_k, and fmt_num keeps the rest */
static int fmt_frac_digit(void)
{
    int n = fmt_frac_k / 32 + 2, i, d;
    if (n > FMT_NLIMB)
        n = FMT_NLIMB;
    n = fmt_big_mul10(fmt_num, n);
    (void)n;
    {
        int limb_shift = fmt_frac_k / 32, bit_shift = fmt_frac_k % 32;
        uint32_t lo = 0, hi = 0;
        if (limb_shift < FMT_NLIMB)
            lo = fmt_num[limb_shift];
        if (bit_shift && limb_shift + 1 < FMT_NLIMB)
            hi = fmt_num[limb_shift + 1];
        d = bit_shift ? (int)((lo >> bit_shift) |
                              (hi << (32 - bit_shift)))
                      : (int)lo;
        /* clear the digit's bits: everything above the
         * masked limb goes, the masked limb keeps its low
         * bit_shift bits */
        if (bit_shift)
            fmt_num[limb_shift] &= (1u << bit_shift) - 1;
        else
            fmt_num[limb_shift] = 0;
        for (i = limb_shift + 1; i < FMT_NLIMB; i++)
            fmt_num[i] = 0;
    }
    return d;
}

static int fmt_num_iszero(void)
{
    int i;
    for (i = 0; i < FMT_NLIMB; i++)
        if (fmt_num[i])
            return 0;
    return 1;
}

static uint32_t fmt_work[FMT_NLIMB];
static uint8_t  fmt_rev[FMT_NDIG];

/* convert fmt_big (a binary integer) into decimal digits at
 * fmt_dig, most significant first; returns the digit count */
static int fmt_big_to_digits(void)
{
    uint32_t *work = fmt_work;
    uint8_t *rev = fmt_rev;
    int n = FMT_NLIMB, rn = 0, i, top;
    for (i = 0; i < n; i++)
        work[i] = fmt_big[i];
    while (n > 0 && work[n - 1] == 0)
        n--;
    if (n == 0)
        return 0;
    while (n > 0) {
        uint64_t rem = 0;
        for (i = n - 1; i >= 0; i--) {
            uint64_t cur = (rem << 32) | work[i];
            work[i] = (uint32_t)(cur / 1000000000u);
            rem = cur % 1000000000u;
        }
        while (n > 0 && work[n - 1] == 0)
            n--;
        /* rem is the next 9 digits, least significant first */
        for (i = 0; i < 9; i++) {
            rev[rn++] = (uint8_t)(rem % 10);
            rem /= 10;
        }
    }
    /* strip leading zeros of the most significant chunk */
    while (rn > 1 && rev[rn - 1] == 0)
        rn--;
    top = rn;
    for (i = 0; i < top; i++)
        fmt_dig[i] = rev[top - 1 - i];
    return top;
}

/* Build the digit string for a decomposed value: fills
 * fmt_dig / fmt_ndig / fmt_dpoint / fmt_sticky.  The value
 * must already be loaded (fmt_load_mantissa done, fmt_frac_k
 * set) and nonzero.  Generation stops at whichever limit
 * comes first:
 *   - `want_sig` significant digits (the %e / %g rule), or
 *   - the fraction place `frac_places` + one guard digit
 *     (the %f rule: digits past the rounding place cannot
 *     matter, and the guard digit is the rounding digit), or
 *   - the exact end of the expansion (the rest are zeros).
 * fmt_sticky records a nonzero tail past the generated
 * digits (the generated digits between the rounding digit
 * and the end are checked by fmt_round_digits itself). */
static void fmt_build_digits(int want_sig, int frac_places,
                             int has_frac)
{
    int intdigits = fmt_big_to_digits();
    fmt_sticky = 0;
    if (intdigits > 0) {
        int limit = want_sig;
        fmt_dpoint = intdigits;
        fmt_ndig = intdigits;
        if (frac_places >= 0 &&
            intdigits + frac_places + 1 < limit)
            limit = intdigits + frac_places + 1;
        while (fmt_ndig < limit && fmt_ndig < FMT_NDIG &&
               has_frac) {
            int d = fmt_frac_digit();
            fmt_dig[fmt_ndig++] = (uint8_t)d;
            if (fmt_num_iszero())
                break;
        }
        if (has_frac && !fmt_num_iszero())
            fmt_sticky = 1;
    } else {
        /* value < 1: skip leading fraction zeros to the
         * first significant digit */
        int zeros = 0;
        fmt_ndig = 0;
        if (!has_frac) {
            fmt_dig[0] = 0;
            fmt_ndig = 1;
            fmt_dpoint = 1;
            return;
        }
        for (;;) {
            int d = fmt_frac_digit();
            if (d != 0) {
                fmt_dig[0] = (uint8_t)d;
                fmt_ndig = 1;
                fmt_dpoint = -zeros;
                break;
            }
            zeros++;
            if (fmt_num_iszero()) {
                /* exactly zero after all (the caller screens
                 * zero out, but stay safe) */
                fmt_dig[0] = 0;
                fmt_ndig = 1;
                fmt_dpoint = 1;
                return;
            }
        }
        /* further digits: bounded by want_sig, and (for %f)
         * by the guard place - the significant index of the
         * digit at fraction place j is zeros + index + 1 */
        while (fmt_ndig < want_sig && fmt_ndig < FMT_NDIG) {
            int d;
            if (frac_places >= 0 &&
                zeros + fmt_ndig >= frac_places + 1)
                break;
            d = fmt_frac_digit();
            fmt_dig[fmt_ndig++] = (uint8_t)d;
            if (fmt_num_iszero())
                break;
        }
        if (!fmt_num_iszero())
            fmt_sticky = 1;
    }
}

/* Round the built digits to `keep` significant digits
 * (keep >= 1), round-half-even with the exact remainder.
 * May grow fmt_dpoint by one (999.. -> 1000..).  Digits past
 * the generated ones are zeros and do not affect rounding. */
static void fmt_round_digits(int keep)
{
    int i, up = 0, d;
    if (keep >= fmt_ndig) {
        /* nothing to round away, unless a sticky tail exists
         * exactly at the boundary - it cannot make the last
         * kept digit wrong at this precision unless keep ==
         * ndig and sticky: the tail is < 1 ulp of the last
         * generated digit, and keep == ndig means we keep
         * everything generated; the caller asked for `keep`
         * digits knowing generation stopped - pad zeros. */
        for (i = fmt_ndig; i < keep; i++)
            fmt_dig[i] = 0;
        fmt_ndig = keep;
        return;
    }
    d = fmt_dig[keep];
    if (d > 5)
        up = 1;
    else if (d == 5) {
        /* exactly half only when nothing nonzero follows,
         * in the generated digits or past them */
        int tail = fmt_sticky;
        for (i = keep + 1; i < fmt_ndig; i++)
            if (fmt_dig[i])
                tail = 1;
        if (tail)
            up = 1;
        else if (keep > 0 && (fmt_dig[keep - 1] & 1))
            up = 1;             /* half-even */
    }
    fmt_ndig = keep;
    if (up) {
        for (i = keep - 1; i >= 0; i--) {
            if (fmt_dig[i] == 9) {
                fmt_dig[i] = 0;
            } else {
                fmt_dig[i]++;
                break;
            }
        }
        if (i < 0) {
            /* carried out of the top: 999.. -> 1000.. */
            fmt_dig[0] = 1;
            fmt_dpoint++;
        }
    }
}

/* ------------------------------------------------------------------ */
/* printf: float decomposition                                         */
/* ------------------------------------------------------------------ */

/* Load a double into the workspace.  Returns 0 for a finite
 * value, 1 for inf, 2 for nan; *sign gets the sign bit. */
static int fmt_decomp_double(double v, int *sign)
{
    union { double d; uint64_t u; } cv;
    uint32_t m[2];
    unsigned exp;
    uint64_t frac;
    cv.d = v;
    *sign = (int)(cv.u >> 63);
    exp = (unsigned)((cv.u >> 52) & 0x7FF);
    frac = cv.u & ((1ULL << 52) - 1);
    if (exp == 0x7FF)
        return frac ? 2 : 1;
    if (exp == 0) {
        m[0] = (uint32_t)frac;
        m[1] = (uint32_t)(frac >> 32);
        fmt_frac_k = 1074;
        fmt_load_mantissa(m, 2, -1074);
        return 0;
    }
    frac |= 1ULL << 52;
    m[0] = (uint32_t)frac;
    m[1] = (uint32_t)(frac >> 32);
    {
        int e2 = (int)exp - 1075;
        fmt_frac_k = e2 < 0 ? -e2 : 0;
        fmt_load_mantissa(m, 2, e2);
    }
    return 0;
}

/* Load a long double.  The bit layout is the target's own:
 * 80-bit x87 (LDBL_MANT_DIG 64) or IEEE quad (113); when long
 * double is no wider than double the double path serves. */
static int fmt_decomp_long_double(long double v, int *sign)
{
#if LDBL_MANT_DIG == 64
    unsigned char b[16];
    uint32_t m[2];
    unsigned exp;
    int i;
    for (i = 0; i < 16; i++)
        b[i] = ((unsigned char *)&v)[i];
    *sign = (b[9] >> 7) & 1;
    exp = ((unsigned)(b[9] & 0x7F) << 8) | b[8];
    m[0] = (uint32_t)b[0] | ((uint32_t)b[1] << 8) |
           ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    m[1] = (uint32_t)b[4] | ((uint32_t)b[5] << 8) |
           ((uint32_t)b[6] << 16) | ((uint32_t)b[7] << 24);
    if (exp == 0x7FFF)
        return (m[0] | m[1]) & 0x7FFFFFFF ? 2 : 1;
    if (exp == 0) {
        fmt_frac_k = 16445;
        fmt_load_mantissa(m, 2, -16445);
        return 0;
    }
    {
        int e2 = (int)exp - 16383 - 63;
        fmt_frac_k = e2 < 0 ? -e2 : 0;
        fmt_load_mantissa(m, 2, e2);
    }
    return 0;
#elif LDBL_MANT_DIG == 113
    unsigned char b[16];
    uint32_t m[4];
    unsigned exp;
    int i;
    for (i = 0; i < 16; i++)
        b[i] = ((unsigned char *)&v)[i];
    *sign = (b[15] >> 7) & 1;
    exp = ((unsigned)(b[15] & 0x7F) << 8) | b[14];
    for (i = 0; i < 4; i++)
        m[i] = (uint32_t)b[4 * i] |
               ((uint32_t)b[4 * i + 1] << 8) |
               ((uint32_t)b[4 * i + 2] << 16) |
               ((uint32_t)b[4 * i + 3] << 24);
    m[3] &= 0xFFFF;             /* the fraction is 112 bits */
    if (exp == 0x7FFF)
        return (m[0] | m[1] | m[2] | m[3]) ? 2 : 1;
    if (exp == 0) {
        /* subnormal (or zero): no implicit integer bit */
        fmt_frac_k = 16494;
        fmt_load_mantissa(m, 4, -16494);
        return 0;
    }
    m[3] |= 1u << 16;           /* implicit integer bit (112) */
    {
        int e2 = (int)exp - 16383 - 112;
        fmt_frac_k = e2 < 0 ? -e2 : 0;
        fmt_load_mantissa(m, 4, e2);
    }
    return 0;
#else
    return fmt_decomp_double((double)v, sign);
#endif
}

/* ------------------------------------------------------------------ */
/* scanf: the stores                                                   */
/* ------------------------------------------------------------------ */

/* Store a scanned integer at the width its length modifier
 * names (the encoding is fmt_vscan's: 0 int, 1 hh, 2 h, 3 l,
 * 4 ll / L, 5 z).  The magnitude arrives saturated at the
 * unsigned 64-bit ceiling; signed stores saturate at their
 * own signed ceiling, like strtol. */
static void sc_store_int(int length, int is_unsigned,
                         unsigned long long mag, int negative,
                         void *dst)
{
    if (is_unsigned) {
        switch (length) {
        case 1: *(unsigned char *)dst = (unsigned char)mag; break;
        case 2: *(unsigned short *)dst = (unsigned short)mag; break;
        case 0: *(unsigned int *)dst = (unsigned int)mag; break;
        default: *(unsigned long long *)dst = mag; break;
        }
        return;
    }
    {
        long long sv;
        if (mag >= (1ULL << 63))
            sv = negative ? (-9223372036854775807LL - 1)
                          : 9223372036854775807LL;
        else
            sv = negative ? -(long long)mag : (long long)mag;
        switch (length) {
        case 1: *(signed char *)dst = (signed char)sv; break;
        case 2: *(short *)dst = (short)sv; break;
        case 0: *(int *)dst = (int)sv; break;
        default: *(long long *)dst = sv; break;
        }
    }
}

/* Store a double into a long double slot, bit by bit: the
 * engines do no floating-point arithmetic, and a plain
 * conversion would be a library call in this world.  `is_nan`
 * marks the nan word forms, whose value arrives as 0.0 (the
 * stored nan is positive; the token's sign is not carried
 * into it). */
static void sc_store_long_double(long double *dst, double v,
                                 int is_nan)
{
    union { double d; uint64_t u; } cv;
    unsigned sign, exp;
    uint64_t frac;
    cv.d = v;
    sign = (unsigned)(cv.u >> 63);
    exp = (unsigned)((cv.u >> 52) & 0x7FF);
    frac = cv.u & ((1ULL << 52) - 1);
#if LDBL_MANT_DIG == 64
    {
        unsigned char b[16];
        uint64_t m = 0;
        unsigned efield = 0;
        int i;
        for (i = 0; i < 16; i++)
            b[i] = 0;
        if (is_nan || (exp == 0x7FF && frac)) {
            efield = 0x7FFF;
            m = (1ULL << 63) | (1ULL << 62); /* integer + quiet */
        } else if (exp == 0x7FF) {
            efield = 0x7FFF;
            m = 1ULL << 63;                  /* inf */
        } else if (exp == 0 && frac == 0) {
            efield = 0;                      /* signed zero */
        } else if (exp == 0) {
            /* subnormal double: normalise the fraction so
             * its top bit lands on the integer bit */
            int top = 51;
            while (((frac >> top) & 1) == 0)
                top--;
            m = frac << (63 - top);
            efield = (unsigned)(15309 + top);
        } else {
            m = (frac << 11) | (1ULL << 63);
            efield = exp - 1023 + 16383;
        }
        for (i = 0; i < 8; i++)
            b[i] = (unsigned char)(m >> (8 * i));
        b[8] = (unsigned char)efield;
        b[9] = (unsigned char)((efield >> 8) | (sign << 7));
        for (i = 0; i < 16; i++)
            ((unsigned char *)dst)[i] = b[i];
    }
#elif LDBL_MANT_DIG == 113
    {
        unsigned char b[16];
        int i;
        for (i = 0; i < 16; i++)
            b[i] = 0;
        if (is_nan || (exp == 0x7FF && frac)) {
            b[14] = 0xFF;
            b[15] = 0x7F | (unsigned char)(sign << 7);
            b[13] = 0x80;       /* quiet bit at the mantissa top */
        } else if (exp == 0x7FF) {
            b[14] = 0xFF;
            b[15] = 0x7F | (unsigned char)(sign << 7);
        } else if (exp != 0 || frac != 0) {
            unsigned efield;
            uint64_t f52;
            if (exp == 0) {
                /* subnormal double: normalise first */
                int shift = 0;
                while ((frac & (1ULL << 52)) == 0) {
                    frac <<= 1;
                    shift++;
                }
                efield = 16383 - 1022 - shift;
                f52 = frac & ((1ULL << 52) - 1);
            } else {
                efield = exp - 1023 + 16383;
                f52 = frac;
            }
            /* the quad fraction is f52 at bits 60..111 */
            {
                uint64_t low = f52 << 60;
                uint64_t hi = f52 >> 4;
                for (i = 0; i < 8; i++)
                    b[i] = (unsigned char)(low >> (8 * i));
                for (i = 0; i < 6; i++)
                    b[8 + i] = (unsigned char)(hi >> (8 * i));
            }
            b[14] = (unsigned char)efield;
            b[15] = (unsigned char)((efield >> 8) & 0x7F) |
                    (unsigned char)(sign << 7);
        } else {
            b[15] = (unsigned char)(sign << 7);
        }
        for (i = 0; i < 16; i++)
            ((unsigned char *)dst)[i] = b[i];
    }
#else
    if (is_nan) {
        union { uint64_t u; double d; } nv;
        nv.u = 0x7FF8000000000000ULL | ((uint64_t)sign << 63);
        *dst = nv.d;
    } else {
        *dst = v;
    }
#endif
}

/* ------------------------------------------------------------------ */
/* printf: the conversion dispatcher                                   */
/* ------------------------------------------------------------------ */

/* length encodings (shared shape with the scanf side):
 * 0 default, 1 hh, 2 h, 3 l, 4 ll, 5 z, 6 L */
struct fmt_spec {
    int minus, plus, space, hash, zero;
    long width;                 /* -1 when absent */
    long prec;                  /* -1 when absent */
    int length;
};

static void fmt_pad(struct fmt_out *o, char c, long n)
{
    while (n > 0) {
        fmt_putc(o, c);
        n--;
    }
}

/* one field around a fixed body: [spaces][sign][prefix]
 * [zero pad][body][spaces]; zero padding only when zero_ok
 * (numbers without a precision, and floats) */
static void fmt_field(struct fmt_out *o, const struct fmt_spec *sp,
                      const char *sign, const char *prefix,
                      const char *body, unsigned long blen,
                      int zero_ok)
{
    unsigned long slen = fmt_strlen(sign);
    unsigned long plen = fmt_strlen(prefix);
    long total = (long)(slen + plen + blen);
    long pad = sp->width > total ? sp->width - total : 0;
    int zpad = zero_ok && sp->zero && !sp->minus;
    if (!sp->minus && !zpad)
        fmt_pad(o, ' ', pad);
    fmt_write(o, sign, slen);
    fmt_write(o, prefix, plen);
    if (zpad)
        fmt_pad(o, '0', pad);
    fmt_write(o, body, blen);
    if (sp->minus)
        fmt_pad(o, ' ', pad);
}

static void fmt_conv_int(struct fmt_out *o,
                         const struct fmt_spec *sp,
                         unsigned long long mag, int negative,
                         int base, int upper, int ptr_style)
{
    char rev[66];
    int nd = 0, i, zeros;
    const char *digs = upper ? "0123456789ABCDEF"
                             : "0123456789abcdef";
    const char *sign = "";
    const char *prefix = "";
    unsigned long long orig = mag;
    if (mag == 0) {
        if (sp->prec != 0)
            rev[nd++] = '0';
    } else {
        while (mag) {
            rev[nd++] = digs[mag % (unsigned)base];
            mag /= (unsigned)base;
        }
    }
    zeros = 0;
    if (sp->prec > nd)
        zeros = (int)(sp->prec - nd);
    if (sp->hash && base == 8) {
        /* '#' octal: the first digit must be a zero */
        if (nd == 0 && sp->prec == 0)
            rev[nd++] = '0';
        else if (zeros == 0 && !(nd == 1 && rev[0] == '0'))
            zeros = 1;
    }
    if (negative)
        sign = "-";
    else if (sp->plus)
        sign = "+";
    else if (sp->space)
        sign = " ";
    if (ptr_style)
        prefix = "0x";
    else if (sp->hash && base == 16 && orig != 0)
        prefix = upper ? "0X" : "0x";
    {
        long total = (long)(fmt_strlen(sign) +
                            fmt_strlen(prefix)) + zeros + nd;
        long pad = sp->width > total ? sp->width - total : 0;
        int zpad = sp->zero && !sp->minus && sp->prec < 0;
        if (!sp->minus && !zpad)
            fmt_pad(o, ' ', pad);
        fmt_write(o, sign, fmt_strlen(sign));
        fmt_write(o, prefix, fmt_strlen(prefix));
        if (zpad)
            fmt_pad(o, '0', pad);
        fmt_pad(o, '0', zeros);
        for (i = nd - 1; i >= 0; i--)
            fmt_putc(o, rev[i]);
        if (sp->minus)
            fmt_pad(o, ' ', pad);
    }
}

/* print the built digits (fmt_dig / fmt_ndig / fmt_dpoint)
 * in %f form with `prec` fraction digits */
static void fmt_print_f(struct fmt_out *o, long prec, int hash)
{
    long i;
    if (fmt_dpoint <= 0) {
        fmt_putc(o, '0');
    } else {
        for (i = 0; i < fmt_dpoint; i++)
            fmt_putc(o, i < fmt_ndig ? (char)('0' + fmt_dig[i])
                                     : '0');
    }
    if (prec > 0 || hash) {
        fmt_putc(o, '.');
        for (i = 0; i < prec; i++) {
            long di = fmt_dpoint + i;
            fmt_putc(o, (di >= 0 && di < fmt_ndig)
                        ? (char)('0' + fmt_dig[di]) : '0');
        }
    }
}

/* %e form of the built digits with `prec` fraction digits */
static void fmt_print_e(struct fmt_out *o, long prec, int hash,
                        int upper)
{
    long i;
    int exp10 = fmt_dpoint - 1;
    fmt_putc(o, (char)('0' + fmt_dig[0]));
    if (prec > 0 || hash) {
        fmt_putc(o, '.');
        for (i = 1; i <= prec; i++)
            fmt_putc(o, i < fmt_ndig ? (char)('0' + fmt_dig[i])
                                     : '0');
    }
    fmt_putc(o, upper ? 'E' : 'e');
    fmt_putc(o, exp10 < 0 ? '-' : '+');
    if (exp10 < 0)
        exp10 = -exp10;
    if (exp10 < 10)
        fmt_putc(o, '0');
    {
        char eb[8];
        int en = 0;
        if (exp10 == 0)
            eb[en++] = '0';
        while (exp10) {
            eb[en++] = (char)('0' + exp10 % 10);
            exp10 /= 10;
        }
        while (en > 0)
            fmt_putc(o, eb[--en]);
    }
}

/* the length of the %e body for the built digits, exponent
 * included */
static long fmt_elen(long prec, int hash)
{
    int exp10 = fmt_dpoint - 1;
    int ed = 2;
    if (exp10 < 0)
        exp10 = -exp10;
    while (exp10 >= 100) {
        ed++;
        exp10 /= 10;
    }
    return 1 + (prec > 0 || hash ? 1 + prec : 0) + 1 + ed;
}

/* emit one float field: sign and width padding around one of
 * the digit printers (form 0 = %f form, 1 = %e form) */
static void fmt_float_field(struct fmt_out *o,
                            const struct fmt_spec *sp,
                            const char *sign, int form,
                            long prec, int upper, long blen)
{
    long total = (long)fmt_strlen(sign) + blen;
    long pad = sp->width > total ? sp->width - total : 0;
    int zpad = sp->zero && !sp->minus;
    if (!sp->minus && !zpad)
        fmt_pad(o, ' ', pad);
    fmt_write(o, sign, fmt_strlen(sign));
    if (zpad)
        fmt_pad(o, '0', pad);
    if (form == 0)
        fmt_print_f(o, prec, sp->hash);
    else
        fmt_print_e(o, prec, sp->hash, upper);
    if (sp->minus)
        fmt_pad(o, ' ', pad);
}

static void fmt_conv_float(struct fmt_out *o,
                           const struct fmt_spec *sp,
                           int conv, int sign, int special)
{
    const char *signstr = sign ? "-"
                        : sp->plus ? "+"
                        : sp->space ? " " : "";
    int upper = conv == 'F' || conv == 'E' || conv == 'G';
    if (special) {
        const char *body = special == 1
            ? (upper ? "INF" : "inf")
            : (upper ? "NAN" : "nan");
        /* the zero flag does not pad specials */
        fmt_field(o, sp, signstr, "", body, 3, 0);
        return;
    }
    {
        int has_frac = !fmt_num_iszero();
        long prec = sp->prec;
        if (conv == 'f' || conv == 'F') {
            long keep, blen;
            if (prec < 0)
                prec = 6;
            if (prec > 100000)
                prec = 100000;
            fmt_build_digits(FMT_NDIG, (int)prec, has_frac);
            keep = (long)fmt_dpoint + prec;
            if (keep < 0) {
                fmt_dig[0] = 0;
                fmt_ndig = 1;
                fmt_dpoint = 1;
            } else if (keep == 0) {
                /* the rounding digit is the first digit and
                 * the kept part is zero (even): round up only
                 * past the exact half */
                int i, tail = fmt_sticky, up;
                for (i = 1; i < fmt_ndig; i++)
                    if (fmt_dig[i])
                        tail = 1;
                up = fmt_dig[0] > 5 ||
                     (fmt_dig[0] == 5 && tail);
                if (up) {
                    fmt_dig[0] = 1;
                    fmt_ndig = 1;
                    fmt_dpoint = 1 - (int)prec;
                } else {
                    fmt_dig[0] = 0;
                    fmt_ndig = 1;
                    fmt_dpoint = 1;
                }
            } else {
                fmt_round_digits((int)keep);
            }
            blen = (fmt_dpoint > 0 ? fmt_dpoint : 1) +
                   (prec > 0 || sp->hash ? 1 + prec : 0);
            fmt_float_field(o, sp, signstr, 0, prec, upper,
                            blen);
        } else if (conv == 'e' || conv == 'E') {
            if (prec < 0)
                prec = 6;
            if (prec > 100000)
                prec = 100000;
            fmt_build_digits((int)prec + 2, -1, has_frac);
            fmt_round_digits((int)prec + 1);
            fmt_float_field(o, sp, signstr, 1, prec, upper,
                            fmt_elen(prec, sp->hash));
        } else {                /* g / G */
            long P = prec < 0 ? 6 : prec == 0 ? 1 : prec;
            int X, lastnz = 0, i;
            if (P > 100000)
                P = 100000;
            fmt_build_digits((int)P + 1, -1, has_frac);
            fmt_round_digits((int)P);
            for (i = 0; i < fmt_ndig; i++)
                if (fmt_dig[i])
                    lastnz = i;
            X = fmt_dpoint - 1;
            if (P > X && X >= -4) {
                long want = P - 1 - X;
                long fout = sp->hash ? want
                    : (lastnz >= fmt_dpoint
                       ? (long)(lastnz - fmt_dpoint + 1) : 0);
                long blen = (fmt_dpoint > 0 ? fmt_dpoint : 1) +
                            (fout > 0 || sp->hash ? 1 + fout : 0);
                fmt_float_field(o, sp, signstr, 0, fout, upper,
                                blen);
            } else {
                long eout = sp->hash ? P - 1 : lastnz;
                fmt_float_field(o, sp, signstr, 1, eout, upper,
                                fmt_elen(eout, sp->hash));
            }
        }
    }
}

static int fmt_vformat(struct fmt_out *o, const char *fmt,
                       va_list ap)
{
    const char *p = fmt;
    while (*p) {
        struct fmt_spec sp;
        int conv;
        if (*p != '%') {
            fmt_putc(o, *p++);
            continue;
        }
        p++;
        if (*p == '%') {
            fmt_putc(o, '%');
            p++;
            continue;
        }
        sp.minus = sp.plus = sp.space = sp.hash = sp.zero = 0;
        sp.width = -1;
        sp.prec = -1;
        sp.length = 0;
        for (;;) {
            if (*p == '-')
                sp.minus = 1;
            else if (*p == '+')
                sp.plus = 1;
            else if (*p == ' ')
                sp.space = 1;
            else if (*p == '#')
                sp.hash = 1;
            else if (*p == '0')
                sp.zero = 1;
            else if (*p == '\'')
                ;               /* grouping: no locale here */
            else
                break;
            p++;
        }
        if (*p == '*') {
            int w = va_arg(ap, int);
            p++;
            if (w < 0) {
                sp.minus = 1;
                sp.width = -(long)w;
            } else {
                sp.width = w;
            }
        } else if (fmt_isdigit((unsigned char)*p)) {
            sp.width = 0;
            while (fmt_isdigit((unsigned char)*p)) {
                sp.width = sp.width * 10 + (*p - '0');
                p++;
            }
        }
        if (*p == '.') {
            p++;
            sp.prec = 0;
            if (*p == '*') {
                int v = va_arg(ap, int);
                p++;
                sp.prec = v < 0 ? -1 : v;
            } else {
                while (fmt_isdigit((unsigned char)*p)) {
                    sp.prec = sp.prec * 10 + (*p - '0');
                    p++;
                }
            }
        }
        if (p[0] == 'h' && p[1] == 'h') {
            sp.length = 1;
            p += 2;
        } else if (p[0] == 'l' && p[1] == 'l') {
            sp.length = 4;
            p += 2;
        } else if (*p == 'h') {
            sp.length = 2;
            p++;
        } else if (*p == 'l') {
            sp.length = 3;
            p++;
        } else if (*p == 'z' || *p == 't') {
            sp.length = 5;
            p++;
        } else if (*p == 'j' || *p == 'q') {
            sp.length = 4;
            p++;
        } else if (*p == 'L') {
            sp.length = 6;
            p++;
        }
        conv = *p ? *p++ : 0;
        switch (conv) {
        case 'd':
        case 'i': {
            long long v;
            unsigned long long mag;
            int negative;
            switch (sp.length) {
            case 1: v = (signed char)va_arg(ap, int); break;
            case 2: v = (short)va_arg(ap, int); break;
            case 3: v = va_arg(ap, long); break;
            case 4: v = va_arg(ap, long long); break;
            case 5: v = va_arg(ap, long); break;
            default: v = va_arg(ap, int); break;
            }
            negative = v < 0;
            mag = negative
                ? (unsigned long long)(-(v + 1)) + 1
                : (unsigned long long)v;
            fmt_conv_int(o, &sp, mag, negative, 10, 0, 0);
            break;
        }
        case 'u':
        case 'x':
        case 'X':
        case 'o': {
            unsigned long long v;
            switch (sp.length) {
            case 1: v = (unsigned char)va_arg(ap, unsigned int);
                break;
            case 2: v = (unsigned short)va_arg(ap, unsigned int);
                break;
            case 3: v = va_arg(ap, unsigned long); break;
            case 4: v = va_arg(ap, unsigned long long); break;
            case 5: v = va_arg(ap, size_t); break;
            default: v = va_arg(ap, unsigned int); break;
            }
            fmt_conv_int(o, &sp, v, 0,
                         conv == 'u' ? 10 : conv == 'o' ? 8 : 16,
                         conv == 'X', 0);
            break;
        }
        case 'c': {
            char ch = (char)va_arg(ap, int);
            fmt_field(o, &sp, "", "", &ch, 1, 0);
            break;
        }
        case 's': {
            const char *s = va_arg(ap, const char *);
            unsigned long len;
            if (!s)
                s = "(null)";
            len = fmt_strlen(s);
            if (sp.prec >= 0 && (unsigned long)sp.prec < len)
                len = (unsigned long)sp.prec;
            fmt_field(o, &sp, "", "", s, len, 0);
            break;
        }
        case 'p': {
            void *ptr = va_arg(ap, void *);
            if (!ptr) {
                fmt_field(o, &sp, "", "", "(nil)", 5, 0);
            } else {
                struct fmt_spec nsp = sp;
                nsp.plus = nsp.space = 0;
                fmt_conv_int(o, &nsp, (unsigned long long)
                             (uintptr_t)ptr, 0, 16, 0, 1);
            }
            break;
        }
        case 'n': {
            void *dst = va_arg(ap, void *);
            if (dst) {
                switch (sp.length) {
                case 1: *(signed char *)dst = (signed char)o->count;
                    break;
                case 2: *(short *)dst = (short)o->count; break;
                case 3: *(long *)dst = (long)o->count; break;
                case 4: *(long long *)dst = (long long)o->count;
                    break;
                case 5: *(long *)dst = (long)o->count; break;
                default: *(int *)dst = (int)o->count; break;
                }
            }
            break;
        }
        case 'f':
        case 'F':
        case 'e':
        case 'E':
        case 'g':
        case 'G': {
            int sign = 0, special;
            if (sp.length == 6) {
                long double v = va_arg(ap, long double);
                special = fmt_decomp_long_double(v, &sign);
            } else {
                double v = va_arg(ap, double);
                special = fmt_decomp_double(v, &sign);
            }
            fmt_conv_float(o, &sp, conv, sign, special);
            break;
        }
        case 0:
            fmt_putc(o, '%');
            break;
        default:
            /* an unknown conversion is printed as written */
            fmt_putc(o, '%');
            fmt_putc(o, (char)conv);
            break;
        }
    }
    return o->error ? -1 : (int)o->count;
}

int vfprintf(FILE *f, const char *fmt, va_list ap)
{
    struct fmt_out o;
    o.emit = fmt_file_emit;
    o.ctx = f;
    o.count = 0;
    o.error = 0;
    return fmt_vformat(&o, fmt, ap);
}

int fprintf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vfprintf(f, fmt, ap);
    va_end(ap);
    return r;
}

int vprintf(const char *fmt, va_list ap)
{
    return vfprintf(stdout, fmt, ap);
}

int printf(const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vfprintf(stdout, fmt, ap);
    va_end(ap);
    return r;
}

int vsnprintf(char *s, size_t n, const char *fmt, va_list ap)
{
    struct fmt_str_ctx c;
    struct fmt_out o;
    int r;
    c.s = s;
    c.cap = n;
    c.len = 0;
    o.emit = fmt_str_emit;
    o.ctx = &c;
    o.count = 0;
    o.error = 0;
    r = fmt_vformat(&o, fmt, ap);
    if (n)
        s[c.len] = 0;
    return r;
}

int vsprintf(char *s, const char *fmt, va_list ap)
{
    return vsnprintf(s, ~(size_t)0, fmt, ap);
}

int snprintf(char *s, size_t n, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsnprintf(s, n, fmt, ap);
    va_end(ap);
    return r;
}

int sprintf(char *s, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsprintf(s, fmt, ap);
    va_end(ap);
    return r;
}

/* parse a float from a collected token: [sign] digits [. digits]
 * [(e|E) [sign] digits], or inf / nan words (flagged by the
 * caller through *special: 1 = inf, 2 = nan).  The value is
 * built as an integer mantissa (up to 19 digits) scaled by a
 * power of ten in double arithmetic. */
static double sc_float_value(const char *tok, int *special)
{
    int i = 0, negative = 0, exp10 = 0, any = 0;
    unsigned long long mant = 0;
    int mant_digits = 0;
    double v;
    *special = 0;
    if (tok[i] == '+' || tok[i] == '-') {
        negative = tok[i] == '-';
        i++;
    }
    if (tok[i] == 'i' || tok[i] == 'I') {
        union { uint64_t u; double d; } iv;
        *special = 1;
        iv.u = 0x7FF0000000000000ULL | ((uint64_t)negative << 63);
        return iv.d;
    }
    if (tok[i] == 'n' || tok[i] == 'N') {
        *special = 2;
        return 0.0;
    }
    while (fmt_isdigit((unsigned char)tok[i])) {
        if (mant_digits < 19) {
            mant = mant * 10 + (unsigned)(tok[i] - '0');
            mant_digits++;
        } else {
            exp10++;
        }
        any = 1;
        i++;
    }
    if (tok[i] == '.') {
        i++;
        while (fmt_isdigit((unsigned char)tok[i])) {
            if (mant_digits < 19) {
                mant = mant * 10 + (unsigned)(tok[i] - '0');
                mant_digits++;
                exp10--;
            }
            any = 1;
            i++;
        }
    }
    if (!any)
        return 0.0;
    if (tok[i] == 'e' || tok[i] == 'E') {
        int eneg = 0, ev = 0;
        i++;
        if (tok[i] == '+' || tok[i] == '-') {
            eneg = tok[i] == '-';
            i++;
        }
        while (fmt_isdigit((unsigned char)tok[i])) {
            if (ev < 100000)
                ev = ev * 10 + (tok[i] - '0');
            i++;
        }
        exp10 += eneg ? -ev : ev;
    }
    v = (double)mant;
    while (exp10 > 0) {
        int step = exp10 > 22 ? 22 : exp10;
        double p = 1.0;
        int j;
        for (j = 0; j < step; j++)
            p *= 10.0;
        v *= p;
        exp10 -= step;
        if (v == 0.0)
            break;
    }
    while (exp10 < 0) {
        int step = -exp10 > 22 ? 22 : -exp10;
        double p = 1.0;
        int j;
        for (j = 0; j < step; j++)
            p *= 10.0;
        v /= p;
        exp10 += step;
        if (v == 0.0)
            break;
    }
    return negative ? -v : v;
}

/* ------------------------------------------------------------------ */
/* scanf: the engine                                                   */
/* ------------------------------------------------------------------ */

/* Input abstraction: the engine reads through two function
 * pointers, one for streams (the stream core's byte path,
 * which carries ungetc, indicators and the one position
 * ledger) and one for strings (sscanf).  sc_getc counts the
 * bytes consumed (that count is what %n reports) and records
 * end of input; at most one byte is ever pushed back, which
 * is all the parsers below need. */
struct fmt_in {
    int (*getc)(void *ctx);
    int (*ungetc)(void *ctx, int c);
    void *ctx;
    unsigned long count;
    int eof;
};

struct fmt_str_src {
    const char *p;
};

static int sc_file_getc(void *ctx)
{
    return __tinycplat_sio_getc((FILE *)ctx);
}

static int sc_file_ungetc(void *ctx, int c)
{
    return __tinycplat_sio_ungetc(c, (FILE *)ctx);
}

static int sc_str_getc(void *ctx)
{
    struct fmt_str_src *s = (struct fmt_str_src *)ctx;
    unsigned char c = (unsigned char)*s->p;
    if (!c)
        return -1;
    s->p++;
    return c;
}

static int sc_str_ungetc(void *ctx, int c)
{
    struct fmt_str_src *s = (struct fmt_str_src *)ctx;
    (void)c;
    s->p--;
    return c;
}

static int sc_getc(struct fmt_in *in)
{
    int c = in->getc(in->ctx);
    if (c < 0) {
        in->eof = 1;
        return -1;
    }
    in->count++;
    return c;
}

static void sc_ungetc(struct fmt_in *in, int c)
{
    if (c < 0)
        return;
    if (in->ungetc(in->ctx, c) >= 0 && in->count > 0)
        in->count--;
}

static int sc_skip_ws(struct fmt_in *in)
{
    int c;
    do {
        c = sc_getc(in);
    } while (c >= 0 && fmt_isspace(c));
    return c;
}

/* read one numeric item.  Returns 1 when a value was parsed,
 * 0 on matching failure, -1 on input failure (end of input
 * before any digit).  The item's characters are consumed one
 * peek at a time, so at most one character is ever pushed
 * back - the stream layer's ungetc guarantee. */
static int sc_read_int(struct fmt_in *in, long width, int base0,
                       int is_unsigned, int length, void *dst,
                       int suppress)
{
    long w = width > 0 ? width : 0x7FFFFFFF;
    int c, negative = 0, any = 0, base = base0;
    unsigned long long mag = 0;

    c = sc_skip_ws(in);
    if (c < 0)
        return -1;
    if ((c == '+' || c == '-') && w > 0) {
        negative = (c == '-');
        w--;
        c = sc_getc(in);
        if (c < 0)
            return any ? 1 : -1;
    }
    if (base0 == 0 || base0 == 16) {
        if (c == '0') {
            int c2 = sc_getc(in);
            if (c2 == 'x' || c2 == 'X') {
                /* the '0' alone is already a valid item, so
                 * what follows decides only whether more
                 * digits join it; if none do, the value is 0
                 * and the 'x' stays consumed (a named edge of
                 * this engine) */
                base = 16;
                any = 1;
                mag = 0;
                w -= 2;
                c = sc_getc(in);
            } else {
                base = base0 == 0 ? 8 : 16;
                any = 1;        /* the '0' itself */
                mag = 0;
                w -= 1;
                c = c2;         /* continue with the peeked char */
            }
        } else {
            base = base0 == 0 ? 10 : 16;
        }
    }
    for (;;) {
        int d;
        if (c < 0)
            break;
        if (c >= '0' && c <= '9')
            d = c - '0';
        else if (c >= 'a' && c <= 'f')
            d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            d = c - 'A' + 10;
        else
            break;
        if (d >= base)
            break;
        if (mag > (~0ULL - (unsigned)d) / (unsigned)base)
            mag = ~0ULL;        /* saturate, like strtol */
        else
            mag = mag * (unsigned)base + (unsigned)d;
        any = 1;
        if (--w <= 0) {
            c = -2;             /* width exhausted: no peek owed */
            break;
        }
        c = sc_getc(in);
    }
    if (c >= 0)
        sc_ungetc(in, c);
    if (!any)
        return in->eof ? -1 : 0;
    if (!suppress)
        sc_store_int(length, is_unsigned, mag, negative, dst);
    return 1;
}

/* read one float item into a token, then convert.  Same
 * return convention as sc_read_int. */
static int sc_read_float(struct fmt_in *in, long width, int length,
                         void *dst, int suppress)
{
    char tok[64];
    int ti = 0;
    long w = width > 0 ? width : 0x7FFFFFFF;
    int c, special = 0;
    double v;

    c = sc_skip_ws(in);
    if (c < 0)
        return -1;
    /* word forms: inf / infinity / nan */
    if (c == 'i' || c == 'I' || c == 'n' || c == 'N' ||
        ((c == '+' || c == '-') )) {
        /* collect a run of letters (and a leading sign) */
        int start = ti;
        if (c == '+' || c == '-') {
            if (ti < 62)
                tok[ti++] = (char)c;
            w--;
            c = sc_getc(in);
            if (c < 0)
                return -1;
        }
        if (c == 'i' || c == 'I' || c == 'n' || c == 'N') {
            int want_nan = (c == 'n' || c == 'N');
            const char *word = want_nan ? "nan" : "inf";
            int wi = 0, ok = 1;
            while (word[wi]) {
                if (c < 0 || (c != word[wi] &&
                              c != word[wi] - 'a' + 'A')) {
                    ok = 0;
                    break;
                }
                if (ti < 62)
                    tok[ti++] = (char)c;
                wi++;
                if (--w <= 0)
                    break;
                c = sc_getc(in);
            }
            if (ok && !want_nan && w > 0) {
                /* maybe "infinity": keep eating letters of it */
                const char *rest = "inity";
                int ri = 0;
                while (rest[ri] && c >= 0 &&
                       (c == rest[ri] || c == rest[ri] - 'a' + 'A')) {
                    if (ti < 62)
                        tok[ti++] = (char)c;
                    ri++;
                    c = sc_getc(in);
                }
                /* if the tail does not complete "inity", the
                 * extra letters stay consumed (a named edge
                 * of this engine) and the value is still inf */
            }
            if (c >= 0)
                sc_ungetc(in, c);
            if (!ok) {
                tok[ti] = 0;
                /* letters that spell neither word: matching
                 * failure */
                (void)start;
                return 0;
            }
            tok[ti] = 0;
            v = sc_float_value(tok, &special);
            if (!suppress) {
                if (length == 4) {
                    sc_store_long_double((long double *)dst, v,
                                         special == 2);
                } else if (length == 3) {
                    *(double *)dst = v;
                } else {
                    *(float *)dst = (float)v;
                }
            }
            return 1;
        }
        /* a sign not followed by a word: fall through to the
         * numeric collection with c as the first digit char;
         * the sign is already in the token */
        if (ti == 0)
            return 0;
    }
    /* numeric form */
    {
        int seen_digit = 0, seen_point = 0, seen_exp = 0;
        for (;;) {
            if (c < 0)
                break;
            if (fmt_isdigit(c)) {
                seen_digit = 1;
                if (ti < 62)
                    tok[ti++] = (char)c;
            } else if (c == '.' && !seen_point && !seen_exp) {
                seen_point = 1;
                if (ti < 62)
                    tok[ti++] = (char)c;
            } else if ((c == 'e' || c == 'E') && seen_digit &&
                       !seen_exp) {
                /* exponent: needs at least one digit after an
                 * optional sign, else the e is left unread
                 * conceptually - it stays consumed (named
                 * edge), the value is the mantissa part */
                int c2, c3;
                seen_exp = 1;
                c2 = sc_getc(in);
                if (c2 == '+' || c2 == '-') {
                    c3 = sc_getc(in);
                    if (c3 >= 0 && fmt_isdigit(c3)) {
                        if (ti < 62)
                            tok[ti++] = (char)c;
                        if (ti < 62)
                            tok[ti++] = (char)c2;
                        if (ti < 62)
                            tok[ti++] = (char)c3;
                        w -= 3;
                        c = sc_getc(in);
                        continue;
                    }
                    if (c3 >= 0)
                        sc_ungetc(in, c3);
                    break;
                }
                if (c2 >= 0 && fmt_isdigit(c2)) {
                    if (ti < 62)
                        tok[ti++] = (char)c;
                    if (ti < 62)
                        tok[ti++] = (char)c2;
                    w -= 2;
                    c = sc_getc(in);
                    continue;
                }
                if (c2 >= 0)
                    sc_ungetc(in, c2);
                break;
            } else {
                break;
            }
            if (--w <= 0) {
                c = -2;
                break;
            }
            c = sc_getc(in);
        }
        if (c >= 0)
            sc_ungetc(in, c);
        if (!seen_digit)
            return in->eof && ti == 0 ? -1 : 0;
    }
    tok[ti] = 0;
    v = sc_float_value(tok, &special);
    if (!suppress) {
        if (length == 4) {
            sc_store_long_double((long double *)dst, v, special == 2);
        } else if (length == 3) {
            *(double *)dst = v;
        } else {
            *(float *)dst = (float)v;
        }
    }
    return 1;
}

static int fmt_vscan(struct fmt_in *in, const char *fmt, va_list ap)
{
    int assigned = 0;
    int completed = 0;          /* any conversion finished */
    const char *p = fmt;

    while (*p) {
        if (fmt_isspace((unsigned char)*p)) {
            int c;
            p++;
            c = sc_skip_ws(in);
            if (c < 0)
                return (completed || assigned) ? assigned : EOF;
            sc_ungetc(in, c);
            continue;
        }
        if (*p != '%') {
            int c = sc_getc(in);
            if (c < 0)
                return (completed || assigned) ? assigned : EOF;
            if (c != *p) {
                sc_ungetc(in, c);
                return assigned;
            }
            p++;
            continue;
        }
        p++;
        {
            int suppress = 0, length = 0;
            long width = -1;
            int conv, r;
            void *dst = 0;
            if (*p == '*') {
                suppress = 1;
                p++;
            }
            if (fmt_isdigit((unsigned char)*p)) {
                width = 0;
                while (fmt_isdigit((unsigned char)*p)) {
                    width = width * 10 + (*p - '0');
                    p++;
                }
            }
            if (p[0] == 'h' && p[1] == 'h') {
                length = 1;
                p += 2;
            } else if (p[0] == 'l' && p[1] == 'l') {
                length = 4;
                p += 2;
            } else if (*p == 'h') {
                length = 2;
                p++;
            } else if (*p == 'l') {
                length = 3;
                p++;
            } else if (*p == 'z') {
                length = 5;
                p++;
            } else if (*p == 'L') {
                length = 4;
                p++;
            }
            conv = *p ? *p++ : 0;
            if (!suppress && conv != 'n' && conv != '%')
                dst = va_arg(ap, void *);

            switch (conv) {
            case 'd':
            case 'i':
                r = sc_read_int(in, width, conv == 'i' ? 0 : 10,
                                0, length, dst, suppress);
                break;
            case 'u':
                r = sc_read_int(in, width, 10, 1, length, dst,
                                suppress);
                break;
            case 'x':
            case 'X':
                r = sc_read_int(in, width, 16, 1, length, dst,
                                suppress);
                break;
            case 'o':
                r = sc_read_int(in, width, 8, 1, length, dst,
                                suppress);
                break;
            case 'p': {
                void **pp = (void **)dst;
                uintptr_t val = 0;
                r = sc_read_int(in, width, 16, 1, 4,
                                &val, suppress);
                if (r == 1 && !suppress)
                    *pp = (void *)val;
                break;
            }
            case 'f':
            case 'e':
            case 'E':
            case 'g':
            case 'G':
                r = sc_read_float(in, width, length, dst, suppress);
                break;
            case 'c': {
                long want = width > 0 ? width : 1;
                long got = 0;
                char *cp = (char *)dst;
                while (got < want) {
                    int c = sc_getc(in);
                    if (c < 0)
                        break;
                    if (!suppress)
                        cp[got] = (char)c;
                    got++;
                }
                if (got == 0)
                    return (completed || assigned) ? assigned : EOF;
                r = 1;
                break;
            }
            case 's': {
                long w = width > 0 ? width : 0x7FFFFFFF;
                long got = 0;
                char *cp = (char *)dst;
                int c = sc_skip_ws(in);
                if (c < 0)
                    return (completed || assigned) ? assigned : EOF;
                while (c >= 0 && !fmt_isspace(c) && got < w) {
                    if (!suppress)
                        cp[got] = (char)c;
                    got++;
                    if (got >= w)
                        break;
                    c = sc_getc(in);
                }
                if (c >= 0 && got < w)
                    sc_ungetc(in, c);
                if (!suppress)
                    cp[got] = 0;
                r = 1;
                break;
            }
            case '[': {
                unsigned char set[32];
                int negate = 0, i, c;
                long w = width > 0 ? width : 0x7FFFFFFF;
                long got = 0;
                char *cp = (char *)dst;
                for (i = 0; i < 32; i++)
                    set[i] = 0;
                if (*p == '^') {
                    negate = 1;
                    p++;
                }
                if (*p == ']') {
                    set[']' >> 3] |= 1 << (']' & 7);
                    p++;
                }
                while (*p && *p != ']') {
                    if (p[1] == '-' && p[2] && p[2] != ']') {
                        int lo = (unsigned char)p[0];
                        int hi = (unsigned char)p[2];
                        int k;
                        for (k = lo; k <= hi; k++)
                            set[k >> 3] |= 1 << (k & 7);
                        p += 3;
                    } else {
                        int k = (unsigned char)*p;
                        set[k >> 3] |= 1 << (k & 7);
                        p++;
                    }
                }
                if (*p == ']')
                    p++;
                c = sc_getc(in);
                if (c < 0)
                    return (completed || assigned) ? assigned : EOF;
                while (c >= 0 && got < w) {
                    int in_set = (set[c >> 3] >> (c & 7)) & 1;
                    if (negate)
                        in_set = !in_set;
                    if (!in_set)
                        break;
                    if (!suppress)
                        cp[got] = (char)c;
                    got++;
                    if (got >= w)
                        break;
                    c = sc_getc(in);
                }
                if (c >= 0 && got < w)
                    sc_ungetc(in, c);
                if (got == 0)
                    return assigned;    /* matching failure */
                if (!suppress)
                    cp[got] = 0;
                r = 1;
                break;
            }
            case 'n': {
                /* the argument was not fetched by the common
                 * path above ('n' is exempt there); fetch here */
                void *np = suppress ? 0 : va_arg(ap, void *);
                if (np)
                    sc_store_int(length, 0,
                                 (unsigned long long)in->count,
                                 0, np);
                r = 2;          /* completed, never assigned */
                break;
            }
            case '%': {
                int c = sc_getc(in);
                if (c < 0)
                    return (completed || assigned) ? assigned : EOF;
                if (c != '%') {
                    sc_ungetc(in, c);
                    return assigned;
                }
                r = 2;
                break;
            }
            case 0:
                return assigned;
            default:
                return assigned;
            }
            if (r == -1)
                return (completed || assigned) ? assigned : EOF;
            if (r == 0)
                return assigned;
            completed = 1;
            if (r == 1 && !suppress)
                assigned++;
        }
    }
    return assigned;
}

int vfscanf(FILE *f, const char *fmt, va_list ap)
{
    struct fmt_in in;
    in.getc = sc_file_getc;
    in.ungetc = sc_file_ungetc;
    in.ctx = f;
    in.count = 0;
    in.eof = 0;
    return fmt_vscan(&in, fmt, ap);
}

int fscanf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vfscanf(f, fmt, ap);
    va_end(ap);
    return r;
}

int vscanf(const char *fmt, va_list ap)
{
    return vfscanf(stdin, fmt, ap);
}

int scanf(const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vfscanf(stdin, fmt, ap);
    va_end(ap);
    return r;
}

int vsscanf(const char *s, const char *fmt, va_list ap)
{
    struct fmt_str_src src;
    struct fmt_in in;
    src.p = s;
    in.getc = sc_str_getc;
    in.ungetc = sc_str_ungetc;
    in.ctx = &src;
    in.count = 0;
    in.eof = 0;
    return fmt_vscan(&in, fmt, ap);
}

int sscanf(const char *s, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = vsscanf(s, fmt, ap);
    va_end(ap);
    return r;
}
