/* test-static-inline-side-b.c - dylink side module, unit B: the
 * same static inline name as unit A with a different body. */
static inline int helper(int x) { int r = x + 3; r *= 100; return r; }
int (*fp_b)(int) = helper;

int si_side_b(int x) { return helper(x); }
int si_side_fp_b(int x) { return fp_b(x); }
int si_side_fp_ok_b(void) { return fp_b == helper; }
