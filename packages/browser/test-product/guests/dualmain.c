/* The dual-identity case's program: a main, an exported
 * function, an exported variable, and a flag only main sets.
 * Built three ways by the builder: as a plain executable
 * (a pure exe), as an executable linked -rdynamic (a dual
 * identity), and as a -shared library linked -rdynamic
 * (a dual identity in the library posture, main included).
 * Loaded as a library it must answer dual_value() == 42 with
 * dual_main_ran() == 0 — a load runs initializers only;
 * run as a program its main runs and returns 7. The dlopen
 * call in main is never reached on the library path; in the
 * program it only keeps the executable in the dylink form. */
#include <stdio.h>
#include <dlfcn.h>

static int ran = 0;
int dual_counter = 5;

int dual_value(void) { return 42; }
int dual_main_ran(void) { return ran; }

int main(void) {
  ran = 1;
  (void)dlopen("libnosuch", 0);
  printf("dualmain main ran\n");
  return 7;
}
