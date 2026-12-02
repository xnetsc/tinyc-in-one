/* Standalone product using 64-bit division, whose helpers live
 * in the libtcc1 unit: the runnable export must declare
 * libtcc1.tinyc.js in the product's needed list. */
#include <stdio.h>

int main(void) {
  long long a = 1234567890123LL;
  printf("div: %lld\n", a / 97);
  return 0;
}
