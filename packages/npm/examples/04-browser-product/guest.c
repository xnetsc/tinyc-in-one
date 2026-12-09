/* guest.c - compiled by tinyc-web (the compiler itself built
 * to WebAssembly) into a single-file JavaScript product.
 * The product runs in any page that includes it; this guest
 * just prints a small deterministic table.
 */
#include <stdio.h>

int main(void)
{
    int i;
    long a = 0, b = 1, sum = 0;
    printf("fibonacci, first 12 terms:\n");
    for (i = 0; i < 12; i++) {
        long next = a + b;
        printf("fib(%2d) = %ld\n", i, a);
        sum += a;
        a = b;
        b = next;
    }
    printf("sum = %ld\n", sum);
    return 0;
}
