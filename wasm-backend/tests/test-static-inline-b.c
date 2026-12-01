/* test-static-inline-b.c - translation unit B: the same static
 * names as unit A with different bodies, a static that shadows
 * unit A's global shared_fn, and a plain static called through a
 * prototype ahead of its definition at the bottom of the unit. */
#define SI_ADJ 200
#include "test-static-inline.h"

static int plain(int);
static inline int helper(int x) { int r = x + 3; r *= 100; return r; }
static int shared_fn(int x) { int r = x + 4; r *= 100; return r; }
static int counter;
int (*fp_b)(int) = helper;

int call_helper_b(int x) { return helper(x); }
int call_plain_fwd_b(int x) { return plain(x); }
int call_shared_b(int x) { return shared_fn(x); }
int call_hdr_b(int x) { return hdr_helper(x); }
int call_fp_b(int x) { return fp_b(x); }
int fp_ok_b(void) { return fp_b == helper; }
int bump_b(void) { return ++counter; }

static int plain(int x) { int r = x + 5; r *= 100; return r; }
