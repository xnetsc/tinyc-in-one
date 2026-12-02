/* tinyc_mbedtls_rt.c — the compiler runtime helpers of the
 * wasm32 Mbed TLS unit.
 *
 * The library's 64-bit division, remainder and shift code
 * makes the wasm compiler emit calls to the __*di3 helpers.
 * A side module carries its own copies (the wasm curl unit's
 * compatibility source does the same): the helpers are pure
 * computations, identical to the ones libtcc1 provides for
 * main modules, so the unit needs nothing from the process
 * registry to load.
 */

unsigned long long __udivdi3(unsigned long long n, unsigned long long d)
{
    unsigned long long q = 0, r = 0;
    int i;

    if (d == 0) {
        return 0;
    }
    for (i = 63; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1ULL);
        if (r >= d) {
            r -= d;
            q |= 1ULL << i;
        }
    }
    return q;
}

unsigned long long __umoddi3(unsigned long long n, unsigned long long d)
{
    unsigned long long r = 0;
    int i;

    if (d == 0) {
        return 0;
    }
    for (i = 63; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1ULL);
        if (r >= d) {
            r -= d;
        }
    }
    return r;
}

long long __divdi3(long long n, long long d)
{
    int neg = 0;
    unsigned long long un, ud, q;

    if (n < 0) {
        un = (unsigned long long) (-(n + 1)) + 1;
        neg = !neg;
    } else {
        un = (unsigned long long) n;
    }
    if (d < 0) {
        ud = (unsigned long long) (-(d + 1)) + 1;
        neg = !neg;
    } else {
        ud = (unsigned long long) d;
    }
    q = __udivdi3(un, ud);
    return neg ? -(long long) q : (long long) q;
}

long long __moddi3(long long n, long long d)
{
    unsigned long long un, ud, r;

    if (n < 0) {
        un = (unsigned long long) (-(n + 1)) + 1;
    } else {
        un = (unsigned long long) n;
    }
    if (d < 0) {
        ud = (unsigned long long) (-(d + 1)) + 1;
    } else {
        ud = (unsigned long long) d;
    }
    r = __umoddi3(un, ud);
    return n < 0 ? -(long long) r : (long long) r;
}

long long __ashldi3(long long v, int count)
{
    unsigned int lo, hi;

    if (count <= 0) {
        return v;
    }
    lo = (unsigned int) v;
    hi = (unsigned int) ((unsigned long long) v >> 32);
    if (count >= 64) {
        return 0;
    }
    if (count >= 32) {
        return (long long) ((unsigned long long) (lo << (count - 32)) << 32);
    }
    return (long long) (((unsigned long long)
                         ((hi << count) | (lo >> (32 - count))) << 32) |
                        (unsigned int) (lo << count));
}

long long __lshrdi3(long long v, int count)
{
    unsigned int lo, hi;

    if (count <= 0) {
        return v;
    }
    lo = (unsigned int) v;
    hi = (unsigned int) ((unsigned long long) v >> 32);
    if (count >= 64) {
        return 0;
    }
    if (count >= 32) {
        return (long long) (hi >> (count - 32));
    }
    return (long long) (((unsigned long long) (hi >> count) << 32) |
                        (unsigned int) ((lo >> count) | (hi << (32 - count))));
}
