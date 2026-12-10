/* bench.c - the flatlib suite's benchmark source.
 *
 * One source, compiled by the in-flat compiler library for
 * all twelve targets and by the hosted compilers for the
 * same twelve; the products must agree byte for byte (the
 * project's cross-host identity rule), and on the payload's
 * own target the memory-compiled bench_main is also called
 * and its value checked.
 *
 * The source is self-contained (no headers, no library
 * calls beyond what the target's own runtime supplies for
 * an executable) and leans on the paths whose exactness the
 * byte identity depends on: decimal and hexadecimal float
 * literals (the compiler's own literal parsing), constant
 * folding, integer code generation, a string, a table.
 * bench_main's value folds several literal-parsing probes
 * whose results flip if a literal is parsed one ulp off,
 * so the in-memory run checks the parse, not just the call.
 * bench_main itself calls nothing (the in-memory leg must
 * resolve it standalone); main carries the stdio use, which
 * also makes every compile parse the target's header set.
 */

#include <stdio.h>

static int fib(int n)
{
    int a = 0, b = 1, i;
    for (i = 0; i < n; i++) {
        int t = a + b;
        a = b;
        b = t;
    }
    return a;
}

static const char digits[] = "0123456789abcdef";

static int table_sum(void)
{
    static const int t[8] = { 3, 1, 4, 1, 5, 9, 2, 6 };
    int s = 0, i;
    for (i = 0; i < 8; i++)
        s += t[i] * (int)(digits[i] & 7);
    return s;
}

int bench_main(void)
{
    int v = fib(20);                    /* 6765 */
    v += table_sum();
    /* literal probes: each term is exact only when the
     * literal was parsed to its correctly rounded value */
    v += (int)(0.29 * 100.0);           /* 28 (0.29 < 29/100) */
    v += (int)(0.57 * 100.0);           /* 56 */
    v += (int)(1.15 * 100.0);           /* 114 */
    v += (int)(0.1 + 0.2 == 0.3 ? 7 : 13); /* folded: false -> 13 */
    v += (int)(2.5f * 4.0f);            /* 10 */
    v += (int)(0x1.8p3);                /* 12 */
    v += (int)(3.141592653589793 * 1000.0); /* 3141 */
    v += (int)(1.5e-7 * 1.0e9);         /* 150 */
    return v;
}

int main(void)
{
    int v = bench_main();
    printf("bench %d\n", v);
    return v;
}
