/* test-static-inline-main.c - probe for the multi-unit same-name
 * statics test: every unit must call its own bodies, reach its own
 * function-pointer targets and advance its own counter.
 * probe() returns a bitmask of failures (0 = all good):
 *   bit0-2:   helper bodies A/B/C        bit6-8:  header helper A/B/C
 *   bit3-5:   plain bodies A/B/C         bit9:    shared_fn static vs global
 *   bit10-12: fp-initialised calls A/B/C bit13:   fp == &helper per unit
 *   bit14:    per-unit counters                                        */
int si_base(int x) { return x * 2; }

int call_helper_a(int), call_helper_b(int), call_helper_c(int);
int call_plain_a(int), call_plain_fwd_b(int), call_plain_c(int);
int call_hdr_a(int), call_hdr_b(int), call_hdr_c(int);
int call_shared_b(int), call_shared_c(int);
int call_fp_a(int), call_fp_b(int), call_fp_c(int);
int fp_ok_a(void), fp_ok_b(void), fp_ok_c(void);
int bump_a(void), bump_b(void), bump_c(void);

int probe(void)
{
    int bad = 0;
    if (call_helper_a(1) != 20) bad |= 1;        /* (1+1)*10   */
    if (call_helper_b(1) != 400) bad |= 2;       /* (1+3)*100  */
    if (call_helper_c(1) != 7000) bad |= 4;      /* (1+6)*1000 */
    if (call_plain_a(1) != 30) bad |= 8;         /* (1+2)*10   */
    if (call_plain_fwd_b(1) != 600) bad |= 16;   /* (1+5)*100  */
    if (call_plain_c(1) != 8000) bad |= 32;      /* (1+7)*1000 */
    if (call_hdr_a(1) != 102) bad |= 64;         /* 2*1 + 100  */
    if (call_hdr_b(1) != 202) bad |= 128;        /* 2*1 + 200  */
    if (call_hdr_c(1) != 302) bad |= 256;        /* 2*1 + 300  */
    if (call_shared_b(1) != 500 || call_shared_c(1) != 1001) bad |= 512;
    if (call_fp_a(1) != 20) bad |= 1024;
    if (call_fp_b(1) != 400) bad |= 2048;
    if (call_fp_c(1) != 7000) bad |= 4096;
    if (!fp_ok_a() || !fp_ok_b() || !fp_ok_c()) bad |= 8192;
    if (bump_a() != 1 || bump_a() != 2 || bump_b() != 1 ||
        bump_c() != 1 || bump_b() != 2 || bump_c() != 2)
        bad |= 16384;
    return bad;
}
