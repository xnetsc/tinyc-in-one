/* Compiler-runtime helpers, carried by libtcc1.a.
 *
 * On riscv64 the base ISA has no byte-swap or bit-counting
 * instructions, so the optimizing compiler turns
 * __builtin_bswap32/64 and the __builtin_clz/ctz/popcount
 * families into calls to __bswapsi2/__bswapdi2 and
 * __clzsi2/__clzdi2/__ctzsi2/__ctzdi2/__popcountsi2/
 * __popcountdi2 - names neither the target libc nor the
 * upstream libtcc1 provides (TCC compiles those builtins
 * inline, so nothing in the shipped sysroot carries them).
 * libtcc1_add_compat in tools/opt-cc.sh
 * compiles this file with the target's optimizing compiler
 * and appends the object to the target's libtcc1.a - the
 * archive every link includes unconditionally - so the
 * bundled libraries resolve the calls with no extra -l, no
 * extra file and no change to how user programs are built.
 * The implementations use plain byte moves and must not
 * call the builtins they implement.
 */

unsigned int __bswapsi2(unsigned int x)
{
    union {
        unsigned int v;
        unsigned char b[4];
    } in, out;
    in.v = x;
    out.b[0] = in.b[3];
    out.b[1] = in.b[2];
    out.b[2] = in.b[1];
    out.b[3] = in.b[0];
    return out.v;
}

unsigned long long __bswapdi2(unsigned long long x)
{
    union {
        unsigned long long v;
        unsigned char b[8];
    } in, out;
    in.v = x;
    out.b[0] = in.b[7];
    out.b[1] = in.b[6];
    out.b[2] = in.b[5];
    out.b[3] = in.b[4];
    out.b[4] = in.b[3];
    out.b[5] = in.b[2];
    out.b[6] = in.b[1];
    out.b[7] = in.b[0];
    return out.v;
}

/* The bit-counting helpers are plain loops: the shift/mask
 * tree forms are patterns the compiler recognizes and
 * would turn back into calls to these very functions. */

unsigned int __clzsi2(unsigned int x)
{
    unsigned int n = 0;
    unsigned int bit;
    if (x == 0)
        return 32;
    for (bit = 1u << 31; (x & bit) == 0; bit >>= 1)
        n++;
    return n;
}

unsigned int __clzdi2(unsigned long long x)
{
    unsigned int n = 0;
    unsigned long long bit;
    if (x == 0)
        return 64;
    for (bit = 1ull << 63; (x & bit) == 0; bit >>= 1)
        n++;
    return n;
}

unsigned int __ctzsi2(unsigned int x)
{
    unsigned int n = 0;
    if (x == 0)
        return 32;
    while ((x & 1u) == 0) {
        n++;
        x >>= 1;
    }
    return n;
}

unsigned int __ctzdi2(unsigned long long x)
{
    unsigned int n = 0;
    if (x == 0)
        return 64;
    while ((x & 1ull) == 0) {
        n++;
        x >>= 1;
    }
    return n;
}

unsigned int __popcountsi2(unsigned int x)
{
    unsigned int n = 0;
    while (x) {
        n += x & 1u;
        x >>= 1;
    }
    return n;
}

unsigned int __popcountdi2(unsigned long long x)
{
    unsigned int n = 0;
    while (x) {
        n += (unsigned int)(x & 1ull);
        x >>= 1;
    }
    return n;
}
