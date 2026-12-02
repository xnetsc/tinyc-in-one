/* Chain head: an executable product whose needed list declares
 * liba.tinyc.js, which in turn declares libb.tinyc.js. */
#include <stdio.h>

extern int a_value(void);

int main(void) {
  printf("chain: %d\n", a_value());
  return 0;
}
