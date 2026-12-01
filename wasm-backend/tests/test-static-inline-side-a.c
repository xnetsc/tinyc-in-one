/* test-static-inline-side-a.c - dylink side module, unit A: its
 * own static inline helper under the same name as unit B's, a
 * function-pointer variable initialised to it, and exported
 * callers the main module checks through dlsym. */
static inline int helper(int x) { int r = x + 1; r *= 10; return r; }
int (*fp_a)(int) = helper;

int si_side_a(int x) { return helper(x); }
int si_side_fp_a(int x) { return fp_a(x); }
int si_side_fp_ok_a(void) { return fp_a == helper; }
