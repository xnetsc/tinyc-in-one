#include <stdio.h>
#include <string.h>

int main(void) {
  char buf[32];
  strcpy(buf, "hosted");
  printf("callmain-%s %d\n", buf, 42);
  return 42;
}
