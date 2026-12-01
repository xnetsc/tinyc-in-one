/* test-static-inline-a.c - translation unit A of the multi-unit
 * same-name statics test.  Units A, B and C each define their own
 * static inline helper, plain static function, static counter and
 * header helper copy under the same names; the linker must keep
 * them apart.  This unit also defines the global shared_fn that
 * unit B shadows with a static of the same name and unit C calls. */
#define SI_ADJ 100
#include "test-static-inline.h"

static inline int helper(int x) { int r = x + 1; r *= 10; return r; }
static int plain(int x) { int r = x + 2; r *= 10; return r; }
static int counter;
int (*fp_a)(int) = helper;
int shared_fn(int x) { return x + 1000; }

int call_helper_a(int x) { return helper(x); }
int call_plain_a(int x) { return plain(x); }
int call_hdr_a(int x) { return hdr_helper(x); }
int call_fp_a(int x) { return fp_a(x); }
int fp_ok_a(void) { return fp_a == helper; }
int bump_a(void) { return ++counter; }
