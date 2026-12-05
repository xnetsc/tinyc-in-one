/* Functional program for the cpu-only (flat) targets: exercises
   .data (initialised values read back), .bss (the start shim
   must find it zeroed even though the loader dirtied the memory
   first, then writes stick), the compiler runtime (64-bit
   division and modulo come from libtcc1), and the freestanding
   header set (stdint/limits values the program checks itself).
   The same source is built for all three cpu-only targets; the
   expected return value is architecture-independent:

     data_v 41 + bss_v 1 + (q + r) % 1000
     q = 1000000007 / 97 = 10309278, r = 1000000007 % 97 = 41
     (10309278 + 41) % 1000 = 319  ->  41 + 1 + 319 = 361        */
#include <stdint.h>
#include <limits.h>

static int data_v = 41;
static int bss_v;
static long big_bss[64];
volatile long divisor = 97;

int main(void)
{
    long q = 1000000007L / divisor;
    long r = 1000000007L % divisor;
    bss_v += 1;
    big_bss[63] = q + r;
    if (CHAR_BIT != 8 || INT32_MAX != 2147483647
        || UINT64_MAX != 18446744073709551615UL
        || sizeof(intptr_t) != 8 || sizeof(void *) != 8)
        return 5000;
    return (int)(data_v + bss_v + big_bss[63] % 1000);
}
