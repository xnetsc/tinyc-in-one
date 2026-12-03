/*
 * mathx.c - math entry points the headers declare but
 * msvcrt.dll does not export, for the win32 target.
 *
 * erf, erfc, erff and erfcf are the fdlibm piecewise
 * rational approximations, over the exp the DLL does
 * export: a rational in x*x for |x| <= 0.84375, a
 * rational in |x|-1 around the value at 1 up to 1.25,
 * and rationals in 1/(x*x) feeding the exp tail beyond
 * that.  The long double spellings resolve to the
 * double ones because long double is the same type as
 * double in this target.
 *
 * fma, fmaf, remainder, remquo and their float and
 * long double spellings are exact: the product and the
 * quotient are formed with integer arithmetic on the
 * mantissas, so the only rounding is the final one.
 * nearbyint and its spellings round through the
 * hardware under the current rounding mode and restore
 * the caller's floating point exception flags.
 *
 * build.sh compiles this file with the win32 cross
 * compiler and merges the object into libtcc1.a, which
 * every program links.
 */
#include <math.h>
#include <errno.h>
#include <fenv.h>
#include <stdint.h>

static int32_t __hi(double x)
{
    union { double d; uint32_t u[2]; } v;
    v.d = x;
    return (int32_t) v.u[1];
}

static double __trunchi(double x)
{
    union { double d; uint64_t u; } v;
    v.d = x;
    v.u &= 0xffffffff00000000ULL;
    return v.d;
}

/* Rational pieces shared by erf and erfc.  In the
 * first, P and Q are polynomials in z = x*x; in the
 * second, in s = |x|-1; in the tails, in s = 1/(x*x),
 * where the result is the second chain divided by the
 * first. */
static double __erf_p1(double z)
{
    double p = -2.3763016656650163e-05;
    p = p * z - 0.005770270296489442;
    p = p * z - 0.02848174957559851;
    p = p * z - 0.3250421072470015;
    p = p * z + 0.12837916709551256;
    return p;
}

static double __erf_q1(double z)
{
    double q = -3.960228278775368e-06;
    q = q * z + 0.00013249473800432164;
    q = q * z + 0.005081306281875766;
    q = q * z + 0.0650222499887673;
    q = q * z + 0.39791722395915535;
    q = q * z + 1.0;
    return q;
}

static double __erf_p2(double s)
{
    double p = -0.002166375594868791;
    p = p * s + 0.035478304325618236;
    p = p * s - 0.11089469428239668;
    p = p * s + 0.31834661990116175;
    p = p * s - 0.3722078760357013;
    p = p * s + 0.41485611868374833;
    p = p * s - 0.0023621185607526594;
    return p;
}

static double __erf_q2(double s)
{
    double q = 0.011984499846799107;
    q = q * s + 0.01363708391202905;
    q = q * s + 0.12617121980876164;
    q = q * s + 0.07182865441419627;
    q = q * s + 0.540397917702171;
    q = q * s + 0.10642088040084423;
    return 1.0 + s * q;
}

static double __erf_pb(double s)
{
    double p = -0.0604244152148581;
    p = p * s + 6.570249770319282;
    p = p * s + 108.63500554177944;
    p = p * s + 429.00814002756783;
    p = p * s + 645.3872717332679;
    p = p * s + 434.56587747522923;
    p = p * s + 137.65775414351904;
    p = p * s + 19.651271667439257;
    p = p * s + 1.0;
    return p;
}

static double __erf_qb(double s)
{
    double q = -9.814329344169145;
    q = q * s - 81.2874355063066;
    q = q * s - 184.60509290671104;
    q = q * s - 162.39666946257347;
    q = q * s - 62.375332450326006;
    q = q * s - 10.558626225323291;
    q = q * s - 0.6938585727071818;
    q = q * s - 0.009864944034847148;
    return q;
}

static double __erf_pc(double s)
{
    double p = -22.44095244658582;
    p = p * s + 474.52854120695537;
    p = p * s + 2553.0504064331644;
    p = p * s + 3199.8582195085955;
    p = p * s + 1536.729586084437;
    p = p * s + 325.7925129965739;
    p = p * s + 30.33806074348246;
    p = p * s + 1.0;
    return p;
}

static double __erf_qc(double s)
{
    double q = -483.5191916086514;
    q = q * s - 1025.0951316110772;
    q = q * s - 637.5664433683896;
    q = q * s - 160.63638485582192;
    q = q * s - 17.757954917754752;
    q = q * s - 0.799283237680523;
    q = q * s - 0.0098649429247001;
    return q;
}

/* The exp tail shared by erf and erfc for |x| > 1.25:
 * erfc(|x|) before the sign is applied.  z is |x| with
 * the low mantissa word cleared, which makes z*z and
 * the correction (z-|x|)*(z+|x|) exact. */
static double __erfc_tail(double ax, double r)
{
    double z = __trunchi(ax);
    double e = exp(-z * z - 0.5625) * exp((z - ax) * (z + ax) + r);
    return e / ax;
}

double __cdecl erf(double x)
{
    int32_t hx = __hi(x) & 0x7fffffff;
    if (hx > 0x7fefffff)
        return (x < 0 ? -1.0 : 1.0) + 1.0 / x;
    if (hx <= 0x3feaffff) {
        double r;
        if (hx < 0x3e300000) {
            if ((__hi(x) & 0x7f800000) == 0)
                return (8.0 * x + 1.0270333367641007 * x) * 0.125;
            return x + 0.1283791670955126 * x;
        }
        r = __erf_p1(x * x) / __erf_q1(x * x);
        return x + x * r;
    }
    if (hx <= 0x3ff3ffff) {
        double s = fabs(x) - 1.0;
        double r = __erf_p2(s) / __erf_q2(s);
        if (x > 0)
            return 0.8450629115104675 + r;
        return -0.8450629115104675 - r;
    }
    if (hx >= 0x40180000)
        return x > 0 ? 1.0 : -1.0;
    {
        double ax = fabs(x);
        double s = 1.0 / (ax * ax);
        double r = (hx <= 0x4006db6d)
            ? __erf_qb(s) / __erf_pb(s)
            : __erf_qc(s) / __erf_pc(s);
        double e = __erfc_tail(ax, r);
        return x > 0 ? 1.0 - e : e - 1.0;
    }
}

double __cdecl erfc(double x)
{
    int32_t hx = __hi(x) & 0x7fffffff;
    if (hx > 0x7fefffff)
        return (x < 0 ? 2.0 : 0.0) + 1.0 / x;
    if (hx <= 0x3feaffff) {
        double r;
        if (hx <= 0x3c6fffff)
            return 1.0 - x;
        r = __erf_p1(x * x) / __erf_q1(x * x);
        if (__hi(x) > 0x3fcfffff)
            return 0.5 - ((x - 0.5) + x * r);
        return 1.0 - (x + x * r);
    }
    if (hx <= 0x3ff3ffff) {
        double s = fabs(x) - 1.0;
        double r = __erf_p2(s) / __erf_q2(s);
        if (x > 0)
            return 0.15493708848953247 - r;
        return 1.0 + (0.8450629115104675 + r);
    }
    if (hx >= 0x403c0000) {
        errno = ERANGE;
        return x > 0 ? 0.0 : 2.0;
    }
    {
        double ax = fabs(x);
        double s = 1.0 / (ax * ax);
        double r;
        if (hx <= 0x4006db6c) {
            r = __erf_qb(s) / __erf_pb(s);
        } else {
            if (x < 0 && hx >= 0x40180000)
                return 2.0;
            r = __erf_qc(s) / __erf_pc(s);
        }
        {
            double e = __erfc_tail(ax, r);
            return x > 0 ? e : 2.0 - e;
        }
    }
}

static uint32_t __hibitsf(float x)
{
    union { float f; uint32_t u; } v;
    v.f = x;
    return v.u;
}

static float __erf_p1f(float z)
{
    float p = -2.3763017452438362e-05f;
    p = p * z - 0.005770270247012377f;
    p = p * z - 0.028481749817728996f;
    p = p * z - 0.32504209876060486f;
    p = p * z + 0.12837916612625122f;
    return p;
}

static float __erf_q1f(float z)
{
    float q = -3.9602282413397916e-06f;
    q = q * z + 0.0001324947370449081f;
    q = q * z + 0.0050813062116503716f;
    q = q * z + 0.06502225250005722f;
    q = q * z + 0.3979172110557556f;
    q = q * z + 1.0f;
    return q;
}

static float __erf_p2f(float s)
{
    float p = -0.002166375517845154f;
    p = p * s + 0.03547830507159233f;
    p = p * s - 0.11089469492435455f;
    p = p * s + 0.31834661960601807f;
    p = p * s - 0.3722078800201416f;
    p = p * s + 0.41485610604286194f;
    p = p * s - 0.0023621185682713985f;
    return p;
}

static float __erf_q2f(float s)
{
    float q = 0.011984500102698803f;
    q = q * s + 0.01363708358258009f;
    q = q * s + 0.12617121636867523f;
    q = q * s + 0.07182865589857101f;
    q = q * s + 0.5403979420661926f;
    q = q * s + 0.10642088204622269f;
    return 1.0f + s * q;
}

static float __erf_pbf(float s)
{
    float p = -0.06042441353201866f;
    p = p * s + 6.570249557495117f;
    p = p * s + 108.63500213623047f;
    p = p * s + 429.0081481933594f;
    p = p * s + 645.3872680664062f;
    p = p * s + 434.5658874511719f;
    p = p * s + 137.6577606201172f;
    p = p * s + 19.65127182006836f;
    p = p * s + 1.0f;
    return p;
}

static float __erf_qbf(float s)
{
    float q = -9.814329147338867f;
    q = q * s - 81.28743743896484f;
    q = q * s - 184.60508728027344f;
    q = q * s - 162.39666748046875f;
    q = q * s - 62.37533187866211f;
    q = q * s - 10.558626174926758f;
    q = q * s - 0.6938585638999939f;
    q = q * s - 0.009864944033324718f;
    return q;
}

static float __erf_pcf(float s)
{
    float p = -22.44095230102539f;
    p = p * s + 474.5285339355469f;
    p = p * s + 2553.05029296875f;
    p = p * s + 3199.858154296875f;
    p = p * s + 1536.7296142578125f;
    p = p * s + 325.7925109863281f;
    p = p * s + 30.33806037902832f;
    p = p * s + 1.0f;
    return p;
}

static float __erf_qcf(float s)
{
    float q = -483.5191955566406f;
    q = q * s - 1025.0950927734375f;
    q = q * s - 637.5664672851562f;
    q = q * s - 160.63638305664062f;
    q = q * s - 17.75795555114746f;
    q = q * s - 0.7992832660675049f;
    q = q * s - 0.009864943102002144f;
    return q;
}

static float __erfc_tailf(float ax, float r)
{
    float a1 = -(ax * ax) - 0.5625f;
    float e = (float) exp((double) a1) * (float) exp((double) r);
    return e / ax;
}

float __cdecl erff(float x)
{
    uint32_t ix = __hibitsf(x) & 0x7fffffffU;
    if (ix > 0x7f7fffffU)
        return (x < 0 ? -1.0f : 1.0f) + 1.0f / x;
    if (ix <= 0x3f57ffffU) {
        float r;
        if (ix < 0x31800000U) {
            if ((__hibitsf(x) & 0x7c000000U) == 0)
                return (8.0f * x + 1.0270333290100098f * x) * 0.125f;
            return x + 0.12837916612625122f * x;
        }
        r = __erf_p1f(x * x) / __erf_q1f(x * x);
        return x + x * r;
    }
    if (ix <= 0x3f9fffffU) {
        float s = fabsf(x) - 1.0f;
        float r = __erf_p2f(s) / __erf_q2f(s);
        if (x > 0)
            return 0.8450629115104675f + r;
        return -0.8450629115104675f - r;
    }
    if (ix >= 0x40c00000U)
        return x > 0 ? 1.0f : -1.0f;
    {
        float ax = fabsf(x);
        float s = 1.0f / (ax * ax);
        float r = (ix <= 0x4036db6dU)
            ? __erf_qbf(s) / __erf_pbf(s)
            : __erf_qcf(s) / __erf_pcf(s);
        float e = __erfc_tailf(ax, r);
        return x > 0 ? 1.0f - e : e - 1.0f;
    }
}

float __cdecl erfcf(float x)
{
    uint32_t ix = __hibitsf(x) & 0x7fffffffU;
    if (ix > 0x7f7fffffU)
        return (x < 0 ? 2.0f : 0.0f) + 1.0f / x;
    if (ix <= 0x3f57ffffU) {
        float r;
        if (ix <= 0x237fffffU)
            return 1.0f - x;
        r = __erf_p1f(x * x) / __erf_q1f(x * x);
        if ((int32_t) __hibitsf(x) > 0x3e7fffff)
            return 0.5f - ((x - 0.5f) + x * r);
        return 1.0f - (x + x * r);
    }
    if (ix <= 0x3f9fffffU) {
        float s = fabsf(x) - 1.0f;
        float r = __erf_p2f(s) / __erf_q2f(s);
        if (x > 0)
            return 0.15493708848953247f - r;
        return 1.0f + (0.8450629115104675f + r);
    }
    if (ix >= 0x41e00000U) {
        errno = ERANGE;
        return x > 0 ? 0.0f : 2.0f;
    }
    {
        float ax = fabsf(x);
        float s = 1.0f / (ax * ax);
        float r;
        if (ix <= 0x4036db6cU) {
            r = __erf_qbf(s) / __erf_pbf(s);
        } else {
            if (x < 0 && ix >= 0x40c00000U)
                return 2.0f;
            r = __erf_qcf(s) / __erf_pcf(s);
        }
        {
            float e = __erfc_tailf(ax, r);
            return x > 0 ? e : 2.0f - e;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Exact integer machinery for fma and remainder.  A value is split  */
/* as sign, exponent and a normalized mantissa:                      */
/*     value = (-1)^sign * man * 2^exp,  2^(prec-1) <= man < 2^prec  */
/* Products and aligned sums are held in a 384-bit unsigned          */
/* magnitude, so the exact result is rounded exactly once.           */

typedef struct { uint64_t w[6]; } __big;

static int __big_is_zero(const __big *b)
{
    return (b->w[0] | b->w[1] | b->w[2] | b->w[3]
        | b->w[4] | b->w[5]) == 0;
}

static void __big_set_u64(__big *b, uint64_t v)
{
    b->w[0] = v;
    b->w[1] = b->w[2] = b->w[3] = b->w[4] = b->w[5] = 0;
}

static void __big_shl(__big *b, int k)
{
    int limb = k >> 6, bit = k & 63, i;
    uint64_t t[6] = { 0, 0, 0, 0, 0, 0 };
    for (i = 0; i < 6; i++) {
        if (i - limb >= 0) {
            uint64_t v = b->w[i - limb] << bit;
            if (bit && i - limb - 1 >= 0)
                v |= b->w[i - limb - 1] >> (64 - bit);
            t[i] = v;
        }
    }
    for (i = 0; i < 6; i++)
        b->w[i] = t[i];
}

static int __big_cmp(const __big *a, const __big *c)
{
    int i;
    for (i = 5; i >= 0; i--) {
        if (a->w[i] != c->w[i])
            return a->w[i] > c->w[i] ? 1 : -1;
    }
    return 0;
}

static void __big_add(__big *r, const __big *a)
{
    uint64_t carry = 0;
    int i;
    for (i = 0; i < 6; i++) {
        uint64_t s = r->w[i] + a->w[i];
        uint64_t c1 = (s < r->w[i]);
        uint64_t s2 = s + carry;
        carry = c1 | (s2 < s);
        r->w[i] = s2;
    }
}

static void __big_sub(__big *r, const __big *a)
{
    uint64_t borrow = 0;
    int i;
    for (i = 0; i < 6; i++) {
        uint64_t ri = r->w[i], ai = a->w[i];
        r->w[i] = ri - ai - borrow;
        borrow = borrow ? (ri <= ai) : (ri < ai);
    }
}

static int __big_topbit(const __big *b)
{
    int i, j;
    for (i = 5; i >= 0; i--) {
        if (b->w[i]) {
            uint64_t v = b->w[i];
            for (j = 63; j > 0; j--)
                if (v >> j)
                    break;
            return i * 64 + j;
        }
    }
    return -1;
}

static int __big_bit(const __big *b, int i)
{
    if (i < 0 || i >= 384)
        return 0;
    return (int) ((b->w[i >> 6] >> (i & 63)) & 1);
}

static int __big_any_below(const __big *b, int i)
{
    int l, j;
    if (i <= 0)
        return 0;
    if (i > 384)
        i = 384;
    l = i >> 6;
    for (j = 0; j < l; j++)
        if (b->w[j])
            return 1;
    if ((i & 63) && (b->w[l] & ((1ULL << (i & 63)) - 1)))
        return 1;
    return 0;
}

/* Round sign * M * 2^w (M a 384-bit magnitude; sticky marks a
 * nonzero contribution below M's lowest bit) to the format with
 * prec significand bits, minimum normal exponent emin and
 * maximum exponent emax, and return its bit pattern.  Round to
 * nearest, ties to even. */
static uint64_t __pack_round(int sign, const __big *M, int w,
    int sticky, int prec, int emin, int emax)
{
    __big m = *M;
    int mbits = prec - 1;
    int expbits = (prec == 53) ? 11 : 8;
    uint64_t signbit = 1ULL << (mbits + expbits);
    uint64_t kept = 0;
    int t, E, discard, Ef;
    if (__big_is_zero(&m))
        return sign ? signbit : 0;
    t = __big_topbit(&m);
    E = w + t;
    if (E >= emin)
        discard = t - (prec - 1);
    else
        discard = emin - (prec - 1) - w;
    if (discard <= 0) {
        kept = m.w[0] << (-discard);
    } else {
        int word = discard >> 6, bit = discard & 63;
        if (word < 6) {
            kept = m.w[word] >> bit;
            if (bit && word + 1 < 6)
                kept |= m.w[word + 1] << (64 - bit);
        }
        if (__big_bit(&m, discard - 1)
            && ((sticky || __big_any_below(&m, discard - 1))
                || (kept & 1)))
            kept++;
    }
    if (kept == 0)
        return sign ? signbit : 0;
    {
        int kt = 0;
        uint64_t kv = kept;
        while (kv >>= 1)
            kt++;
        Ef = w + discard + kt;
    }
    if (Ef > emax) {
        uint64_t bits = ((uint64_t) ((1 << expbits) - 1)) << mbits;
        return sign ? bits | signbit : bits;
    }
    if (Ef >= emin) {
        uint64_t bits = ((uint64_t) (Ef + emax)) << mbits
            | (kept & ((prec == 53) ? 0xfffffffffffffULL
                                    : 0x7fffffULL));
        return sign ? bits | signbit : bits;
    }
    return sign ? kept | signbit : kept;
}

static double __bits_double(uint64_t bits)
{
    union { uint64_t u; double d; } v;
    v.u = bits;
    return v.d;
}

static float __bits_float(uint64_t bits)
{
    union { uint32_t u; float f; } v;
    v.u = (uint32_t) bits;
    return v.f;
}

/* Split a double into sign, exponent and normalized mantissa.
 * Returns 0 for a zero mantissa, 1 for a finite nonzero value,
 * 2 for an infinity and 3 for a NaN. */
static int __split_d(double x, int *sign, int *exp, uint64_t *man)
{
    union { double d; uint64_t u; } v;
    int be;
    uint64_t frac;
    v.d = x;
    *sign = (int) (v.u >> 63);
    be = (int) ((v.u >> 52) & 0x7ff);
    frac = v.u & 0xfffffffffffffULL;
    if (be == 0x7ff)
        return frac ? 3 : 2;
    if (be == 0) {
        int e = -1074;
        if (frac == 0) {
            *man = 0;
            *exp = 0;
            return 0;
        }
        while (frac < (1ULL << 52)) {
            frac <<= 1;
            e--;
        }
        *man = frac;
        *exp = e;
        return 1;
    }
    *man = frac | (1ULL << 52);
    *exp = be - 1023 - 52;
    return 1;
}

static int __split_f(float x, int *sign, int *exp, uint64_t *man)
{
    union { float f; uint32_t u; } v;
    int be;
    uint32_t frac;
    v.f = x;
    *sign = (int) (v.u >> 31);
    be = (int) ((v.u >> 23) & 0xff);
    frac = v.u & 0x7fffffU;
    if (be == 0xff)
        return frac ? 3 : 2;
    if (be == 0) {
        int e = -149;
        if (frac == 0) {
            *man = 0;
            *exp = 0;
            return 0;
        }
        while (frac < (1U << 23)) {
            frac <<= 1;
            e--;
        }
        *man = frac;
        *exp = e;
        return 1;
    }
    *man = frac | (1ULL << 23);
    *exp = be - 127 - 23;
    return 1;
}

/* Exact product of two mantissas below 2^53, as a __big. */
static void __big_mul53(__big *r, uint64_t a, uint64_t b)
{
    uint64_t a0 = a & 0xffffffffULL, a1 = a >> 32;
    uint64_t b0 = b & 0xffffffffULL, b1 = b >> 32;
    uint64_t p0 = a0 * b0, p1 = a0 * b1, p2 = a1 * b0, p3 = a1 * b1;
    uint64_t mid = p1 + p2;
    uint64_t lo = p0 + (mid << 32);
    uint64_t hi = p3 + (mid >> 32) + (lo < p0 ? 1 : 0);
    __big_set_u64(r, lo);
    r->w[1] = hi;
}

static uint64_t __fma_core(int sx, int ex, uint64_t mx,
    int sy, int ey, uint64_t my, int sz, int ez, uint64_t mz,
    int prec, int emin, int emax)
{
    int sp = sx ^ sy;
    __big P, A, B;
    int ep = ex + ey;
    __big_mul53(&P, mx, my);
    if (mz == 0)
        return __pack_round(sp, &P, ep, 0, prec, emin, emax);
    {
        int D = ep - ez;
        if (D > 200) {
            if (sp == sz)
                return __pack_round(sp, &P, ep, 1, prec, emin, emax);
            /* the sum is P - 1 units of 2^ep plus a positive
             * remainder below one unit */
            {
                __big Pm1 = P;
                __big one;
                __big_set_u64(&one, 1);
                __big_sub(&Pm1, &one);
                return __pack_round(sp, &Pm1, ep, 1, prec, emin,
                    emax);
            }
        }
        if (D < -200) {
            __big Z;
            __big_set_u64(&Z, mz);
            return __pack_round(sz, &Z, ez, 0, prec, emin, emax);
        }
        {
            int w = ep < ez ? ep : ez;
            A = P;
            __big_shl(&A, ep - w);
            __big_set_u64(&B, mz);
            __big_shl(&B, ez - w);
            if (sp == sz) {
                __big_add(&A, &B);
                return __pack_round(sp, &A, w, 0, prec, emin, emax);
            }
            {
                int c = __big_cmp(&A, &B);
                if (c == 0)
                    return 0; /* exact zero, positive in round to nearest */
                if (c > 0) {
                    __big_sub(&A, &B);
                    return __pack_round(sp, &A, w, 0, prec, emin,
                        emax);
                }
                __big_sub(&B, &A);
                return __pack_round(sz, &B, w, 0, prec, emin, emax);
            }
        }
    }
}

double __cdecl fma(double x, double y, double z)
{
    int sx, ex, sy, ey, sz, ez;
    uint64_t mx, my, mz;
    int kx = __split_d(x, &sx, &ex, &mx);
    int ky = __split_d(y, &sy, &ey, &my);
    int kz = __split_d(z, &sz, &ez, &mz);
    if (kx == 3 || ky == 3 || kz == 3)
        return x + y + z;
    if (kx == 2 || ky == 2) {
        if ((kx == 2 && ky == 0) || (ky == 2 && kx == 0))
            return (x + y + z) - (x + y + z); /* NaN */
        if (kz == 2 && sz != (sx ^ sy))
            return (x + y + z) - (x + y + z); /* NaN */
        return __bits_double(((uint64_t) (sx ^ sy) << 63)
            | 0x7ff0000000000000ULL);
    }
    if (kz == 2)
        return z;
    if (kx == 0 || ky == 0) {
        if (kz == 0)
            return (sz == (sx ^ sy)) ? z : 0.0;
        return z;
    }
    return __bits_double(__fma_core(sx, ex, mx, sy, ey, my,
        sz, ez, mz, 53, -1022, 1023));
}

float __cdecl fmaf(float x, float y, float z)
{
    int sx, ex, sy, ey, sz, ez;
    uint64_t mx, my, mz;
    int kx = __split_f(x, &sx, &ex, &mx);
    int ky = __split_f(y, &sy, &ey, &my);
    int kz = __split_f(z, &sz, &ez, &mz);
    if (kx == 3 || ky == 3 || kz == 3)
        return x + y + z;
    if (kx == 2 || ky == 2) {
        if ((kx == 2 && ky == 0) || (ky == 2 && kx == 0))
            return (x + y + z) - (x + y + z);
        if (kz == 2 && sz != (sx ^ sy))
            return (x + y + z) - (x + y + z);
        return __bits_float(((uint64_t) (sx ^ sy) << 31)
            | 0x7f800000ULL);
    }
    if (kz == 2)
        return z;
    if (kx == 0 || ky == 0) {
        if (kz == 0)
            return (sz == (sx ^ sy)) ? z : 0.0f;
        return z;
    }
    return __bits_float(__fma_core(sx, ex, mx, sy, ey, my,
        sz, ez, mz, 24, -126, 127));
}

long double __cdecl fmal(long double x, long double y, long double z)
{
    return fma(x, y, z);
}

/* Exact remainder: the quotient x/y is formed bit by bit on the
 * mantissas, so the nearest-integer rounding (ties to even) and
 * the remainder x - n*y are both exact.  *quo receives the sign
 * and the low 31 bits of n. */
static double __rem_core(double x, double y, int *quo)
{
    int sx, ex, sy, ey;
    uint64_t mx, my;
    int kx = __split_d(x, &sx, &ex, &mx);
    int ky = __split_d(y, &sy, &ey, &my);
    *quo = 0;
    if (kx == 3 || ky == 3 || kx == 2 || ky == 0)
        return (x * y) / (x * y);
    if (kx == 0 || ky == 2)
        return x;
    {
        int d = ex - ey;
        int qsign = sx ^ sy;
        if (d < -1)
            return x;
        if (d == -1) {
            /* |x|/|y| = mx/(2*my) lies in (1/4, 1): the
             * quotient is 1 exactly when mx > my, and then
             * r = x - y has magnitude (2*my - mx) * 2^ex
             * and the opposite sign of x.  mx == my is the
             * exact half, which rounds to the even
             * quotient 0. */
            __big R;
            if (mx <= my)
                return x;
            *quo = qsign ? -1 : 1;
            __big_set_u64(&R, 2 * my - mx);
            return __bits_double(__pack_round(sx ^ 1, &R, ex, 0,
                53, -1022, 1023));
        }
        {
            uint64_t rem, qlow;
            int lastbit, i;
            if (mx >= my) {
                rem = mx - my;
                qlow = 1;
                lastbit = 1;
            } else {
                rem = mx;
                qlow = 0;
                lastbit = 0;
            }
            for (i = 0; i < d; i++) {
                int bit;
                rem <<= 1;
                if (rem >= my) {
                    rem -= my;
                    bit = 1;
                } else
                    bit = 0;
                qlow = ((qlow << 1) | (uint64_t) bit) & 0x7fffffffULL;
                lastbit = bit;
            }
            {
                uint64_t twice = rem << 1;
                int roundup = (twice > my)
                    || (twice == my && lastbit);
                __big R;
                if (roundup) {
                    uint64_t ql = (qlow + 1) & 0x7fffffffULL;
                    *quo = qsign ? -(int) ql : (int) ql;
                    __big_set_u64(&R, my - rem);
                    return __bits_double(__pack_round(sx ^ 1, &R,
                        ey, 0, 53, -1022, 1023));
                }
                *quo = qsign ? -(int) qlow : (int) qlow;
                __big_set_u64(&R, rem);
                return __bits_double(__pack_round(sx, &R, ey, 0,
                    53, -1022, 1023));
            }
        }
    }
}

double __cdecl remquo(double x, double y, int *quo)
{
    return __rem_core(x, y, quo);
}

double __cdecl remainder(double x, double y)
{
    int quo;
    return __rem_core(x, y, &quo);
}

float __cdecl remquof(float x, float y, int *quo)
{
    /* A float quotient and remainder are the same integers and
     * the same exact value as in the double computation. */
    return (float) __rem_core((double) x, (double) y, quo);
}

float __cdecl remainderf(float x, float y)
{
    int quo;
    return (float) __rem_core((double) x, (double) y, &quo);
}

long double __cdecl remquol(long double x, long double y, int *quo)
{
    return __rem_core(x, y, quo);
}

long double __cdecl remainderl(long double x, long double y)
{
    int quo;
    return __rem_core(x, y, &quo);
}

double __cdecl nearbyint(double x)
{
    fexcept_t flag;
    volatile double t, y;
    if ((__hi(x) & 0x7fffffff) >= 0x43300000)
        return x;
    fegetexceptflag(&flag, FE_ALL_EXCEPT);
    t = 4503599627370496.0; /* 2^52 */
    if (__hi(x) < 0)
        t = -t;
    y = (x + t) - t;
    if (y == 0)
        y = __hi(x) < 0 ? -0.0 : 0.0;
    fesetexceptflag(&flag, FE_ALL_EXCEPT);
    return y;
}

float __cdecl nearbyintf(float x)
{
    fexcept_t flag;
    volatile float t, y;
    if ((__hibitsf(x) & 0x7fffffffU) >= 0x4b000000U)
        return x;
    fegetexceptflag(&flag, FE_ALL_EXCEPT);
    t = 8388608.0f; /* 2^23 */
    if ((int32_t) __hibitsf(x) < 0)
        t = -t;
    y = (x + t) - t;
    if (y == 0)
        y = (int32_t) __hibitsf(x) < 0 ? -0.0f : 0.0f;
    fesetexceptflag(&flag, FE_ALL_EXCEPT);
    return y;
}

long double __cdecl nearbyintl(long double x)
{
    return nearbyint(x);
}

long double __cdecl atan2l(long double y, long double x)
{
    return atan2(y, x);
}

long double __cdecl copysignl(long double x, long double y)
{
    return _copysign(x, y);
}
