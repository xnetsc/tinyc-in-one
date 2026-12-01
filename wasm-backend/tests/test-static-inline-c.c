/* test-static-inline-c.c - translation unit C: a third set of
 * same-named statics, plus a call to the global shared_fn that
 * unit A defines and unit B shadows. */
#define SI_ADJ 300
#include "test-static-inline.h"

extern int shared_fn(int x);
static inline int helper(int x) { int r = x + 6; r *= 1000; return r; }
static int plain(int x) { int r = x + 7; r *= 1000; return r; }
static int counter;
int (*fp_c)(int) = helper;

int call_helper_c(int x) { return helper(x); }
int call_plain_c(int x) { return plain(x); }
int call_shared_c(int x) { return shared_fn(x); }
int call_hdr_c(int x) { return hdr_helper(x); }
int call_fp_c(int x) { return fp_c(x); }
int fp_ok_c(void) { return fp_c == helper; }
int bump_c(void) { return ++counter; }
