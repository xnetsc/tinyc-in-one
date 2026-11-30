/* Hand-written probes for the composition surface: macros built
   from other intrinsics (struct transposes, pairwise-widening
   reductions, absolute comparisons, lane copies, multi-register
   loads and stores) across a spread of element types. */
#include "neon_probe.h"

static int8_t buf8[64];
static int16_t buf16[32];
static int32_t buf32[16];
static float bufF[16];
static double bufD[8];

static void fill_seq(void)
{
    int i;
    for (i = 0; i < 64; i++) buf8[i] = (int8_t)(i * 5 - 60);
    for (i = 0; i < 32; i++) buf16[i] = (int16_t)(i * 300 - 4000);
    for (i = 0; i < 16; i++) buf32[i] = i * 7000 - 50000;
    for (i = 0; i < 16; i++) bufF[i] = ftab[i & 7] * (i - 3);
    for (i = 0; i < 8; i++) bufD[i] = dtab[i & 7] * (i - 2);
}

static void case_struct_forms(void)
{
    int8x8x2_t t1 = vtrn_s8(vld1_s8(buf8), vld1_s8(buf8 + 8));
    int16x8x2_t t2 = vtrnq_s16(vld1q_s16(buf16), vld1q_s16(buf16 + 8));
    uint8x8x2_t z1 = vzip_u8(vld1_u8((const uint8_t *)buf8),
                             vld1_u8((const uint8_t *)buf8 + 16));
    int32x4x2_t z2 = vzipq_s32(vld1q_s32(buf32), vld1q_s32(buf32 + 4));
    int16x4x2_t u1 = vuzp_s16(vld1_s16(buf16), vld1_s16(buf16 + 4));
    float32x4x2_t u2 = vuzpq_f32(vld1q_f32(bufF), vld1q_f32(bufF + 4));
    print_hex(1, &t1, sizeof t1);
    print_hex(2, &t2, sizeof t2);
    print_hex(3, &z1, sizeof z1);
    print_hex(4, &z2, sizeof z2);
    print_hex(5, &u1, sizeof u1);
    print_hex(6, &u2, sizeof u2);
}

static void case_widen_reduce(void)
{
    printf("addlv %d %d %d %lld\n",
           (int)vaddlv_s8(vld1_s8(buf8)),
           (int)vaddlvq_u16(vld1q_u16((const uint16_t *)buf16)),
           (int)vaddlv_s32(vld1_s32(buf32)),
           (long long)vaddlvq_s32(vld1q_s32(buf32)));
    printf("addv %d %lld %g\n",
           (int)vaddv_s32(vld1_s32(buf32)),
           (long long)vaddvq_s64(vld1q_s64((const int64_t *)buf32)),
           (double)vaddvq_f32(vld1q_f32(bufF)));
    {
        int16x4_t p1 = vpaddl_s8(vld1_s8(buf8));
        uint32x4_t p2 = vpaddlq_u16(vld1q_u16((const uint16_t *)buf16));
        int16x4_t a1 = vpadal_s8(vdup_n_s16(3), vld1_s8(buf8));
        print_hex(7, &p1, sizeof p1);
        print_hex(8, &p2, sizeof p2);
        print_hex(9, &a1, sizeof a1);
    }
}

static void case_abs_cmp(void)
{
    float32x4_t a = vld1q_f32(bufF), b = vld1q_f32(bufF + 4);
    float64x2_t c = vld1q_f64(bufD), d = vld1q_f64(bufD + 2);
    uint32x4_t r1 = vcageq_f32(a, b);
    uint64x2_t r2 = vcagtq_f64(c, d);
    uint32x4_t r3 = vcaleq_f32(a, b);
    uint64x2_t r4 = vcaltq_f64(c, d);
    poly8x8_t p1 = vld1_p8((const poly8_t *)buf8);
    poly8x8_t p2 = vld1_p8((const poly8_t *)buf8 + 8);
    uint8x8_t e1 = vceq_p8(p1, p2);
    uint8x16_t e2 = vceqq_p8(vld1q_p8((const poly8_t *)buf8),
                             vld1q_p8((const poly8_t *)buf8 + 16));
    print_hex(10, &r1, sizeof r1);
    print_hex(11, &r2, sizeof r2);
    print_hex(12, &r3, sizeof r3);
    print_hex(13, &r4, sizeof r4);
    print_hex(14, &e1, sizeof e1);
    print_hex(15, &e2, sizeof e2);
}

static void case_lane_misc(void)
{
    int64_t bits = 0x0102030405060708LL;
    int64x1_t c1 = vcreate_s64(bits);
    float32x2_t c2 = vcreate_f32(0x3fc00000);
    int32x4_t cp1 = vcopyq_laneq_s32(vld1q_s32(buf32), 1,
                                     vld1q_s32(buf32 + 4), 3);
    uint8x8_t cp2 = vcopy_lane_u8(vld1_u8((const uint8_t *)buf8), 2,
                                  vld1_u8((const uint8_t *)buf8 + 8), 5);
    float64x2_t cp3 = vcopyq_lane_f64(vld1q_f64(bufD), 0,
                                      vld1_f64(bufD + 4), 0);
    int64x2_t dp1 = vdupq_lane_s64(vld1_s64((const int64_t *)buf32), 0);
    poly8x8_t dp2 = vdup_lane_p8(vld1_p8((const poly8_t *)buf8), 3);
    int16x8_t mv1 = vmovq_n_s16(-1234);
    float64x1_t mv2 = vmov_n_f64(2.5);
    poly16x4_t mv3 = vmov_n_p16(0xbeef);
    print_hex(16, &c1, sizeof c1);
    print_hex(17, &c2, sizeof c2);
    print_hex(18, &cp1, sizeof cp1);
    print_hex(19, &cp2, sizeof cp2);
    print_hex(20, &cp3, sizeof cp3);
    print_hex(21, &dp1, sizeof dp1);
    print_hex(22, &dp2, sizeof dp2);
    print_hex(23, &mv1, sizeof mv1);
    print_hex(24, &mv2, sizeof mv2);
    print_hex(25, &mv3, sizeof mv3);
}

static void case_multi_ldst(void)
{
    int8x8x3_t x3 = vld1_s8_x3(buf8);
    int16x8x4_t x4 = vld1q_s16_x4(buf16);
    int8x8x3_t l3 = vld3_lane_s8(buf8 + 32, x3, 2);
    int16x4x4_t l4 = vld4_lane_s16(buf16 + 16,
                                   vld4_s16(buf16), 1);
    print_hex(26, &x3, sizeof x3);
    print_hex(27, &x4, sizeof x4);
    print_hex(28, &l3, sizeof l3);
    print_hex(29, &l4, sizeof l4);
    vst1_s8_x3(buf8 + 40, x3);
    vst1q_s16_x4(buf16 + 8, x4);
    vst3_lane_s8(buf8 + 56, l3, 0);
    vst4_lane_s16(buf16 + 24, l4, 3);
    print_hex(30, buf8, 64);
    print_hex(31, buf16, sizeof buf16);
    {
        float32x2x2_t d2 = vld2_dup_f32(bufF);
        poly8x16x3_t d3 = vld3q_dup_p8((const poly8_t *)buf8);
        print_hex(32, &d2, sizeof d2);
        print_hex(33, &d3, sizeof d3);
    }
}

static void case_tables(void)
{
    /* index bytes hitting every member's range and beyond */
    static const uint8_t id8[8] = { 0, 8, 16, 24, 32, 40, 200, 3 };
    static const uint8_t id16[16] = { 0, 8, 16, 24, 32, 40, 48, 56,
                                      63, 100, 200, 255, 1, 17, 33, 49 };
    uint8x8_t i8 = vld1_u8(id8);
    uint8x16_t i16 = vld1q_u8(id16);
    int8x8_t si8 = vreinterpret_s8_u8(i8);
    uint8x8_t r8u;
    int8x8_t r8s;
    poly8x8_t r8p;
    uint8x16_t r16u;
    int8x16_t r16s;
    poly8x16_t r16p;
    int8x8x2_t t2s; int8x8x3_t t3s; int8x8x4_t t4s;
    uint8x8x2_t t2u; uint8x8x3_t t3u; uint8x8x4_t t4u;
    poly8x8x2_t t2p; poly8x8x3_t t3p; poly8x8x4_t t4p;
    int8x16x2_t q2s; int8x16x3_t q3s; int8x16x4_t q4s;
    uint8x16x2_t q2u; uint8x16x3_t q3u; uint8x16x4_t q4u;
    poly8x16x2_t q2p; poly8x16x3_t q3p; poly8x16x4_t q4p;
    int k;
    for (k = 0; k < 4; k++) {
        if (k < 2) {
            t2s.val[k] = vld1_s8(buf8 + 8 * k);
            t2u.val[k] = vld1_u8((const uint8_t *)buf8 + 8 * k);
            t2p.val[k] = vld1_p8((const poly8_t *)buf8 + 8 * k);
        }
        if (k < 3) {
            t3s.val[k] = vld1_s8(buf8 + 8 * k);
            t3u.val[k] = vld1_u8((const uint8_t *)buf8 + 8 * k);
            t3p.val[k] = vld1_p8((const poly8_t *)buf8 + 8 * k);
        }
        t4s.val[k] = vld1_s8(buf8 + 8 * k);
        t4u.val[k] = vld1_u8((const uint8_t *)buf8 + 8 * k);
        t4p.val[k] = vld1_p8((const poly8_t *)buf8 + 8 * k);
        if (k < 2) {
            q2s.val[k] = vld1q_s8(buf8 + 16 * k);
            q2u.val[k] = vld1q_u8((const uint8_t *)buf8 + 16 * k);
            q2p.val[k] = vld1q_p8((const poly8_t *)buf8 + 16 * k);
        }
        if (k < 3) {
            q3s.val[k] = vld1q_s8(buf8 + 16 * k);
            q3u.val[k] = vld1q_u8((const uint8_t *)buf8 + 16 * k);
            q3p.val[k] = vld1q_p8((const poly8_t *)buf8 + 16 * k);
        }
        q4s.val[k] = vld1q_s8(buf8 + 16 * k);
        q4u.val[k] = vld1q_u8((const uint8_t *)buf8 + 16 * k);
        q4p.val[k] = vld1q_p8((const poly8_t *)buf8 + 16 * k);
    }
    r8s = vtbl2_s8(t2s, si8); print_hex(40, &r8s, 8);
    r8u = vtbl2_u8(t2u, i8); print_hex(41, &r8u, 8);
    r8p = vtbl2_p8(t2p, i8); print_hex(42, &r8p, 8);
    r8s = vtbl3_s8(t3s, si8); print_hex(43, &r8s, 8);
    r8u = vtbl3_u8(t3u, i8); print_hex(44, &r8u, 8);
    r8p = vtbl3_p8(t3p, i8); print_hex(45, &r8p, 8);
    r8s = vtbl4_s8(t4s, si8); print_hex(46, &r8s, 8);
    r8u = vtbl4_u8(t4u, i8); print_hex(47, &r8u, 8);
    r8p = vtbl4_p8(t4p, i8); print_hex(48, &r8p, 8);
    r8s = vtbx2_s8(vld1_s8(buf8 + 40), t2s, si8); print_hex(49, &r8s, 8);
    r8u = vtbx2_u8(vld1_u8((const uint8_t *)buf8 + 40), t2u, i8);
    print_hex(50, &r8u, 8);
    r8p = vtbx2_p8(vld1_p8((const poly8_t *)buf8 + 40), t2p, i8);
    print_hex(51, &r8p, 8);
    r8s = vtbx3_s8(vld1_s8(buf8 + 40), t3s, si8); print_hex(52, &r8s, 8);
    r8u = vtbx3_u8(vld1_u8((const uint8_t *)buf8 + 40), t3u, i8);
    print_hex(53, &r8u, 8);
    r8p = vtbx3_p8(vld1_p8((const poly8_t *)buf8 + 40), t3p, i8);
    print_hex(54, &r8p, 8);
    r8s = vtbx4_s8(vld1_s8(buf8 + 40), t4s, si8); print_hex(55, &r8s, 8);
    r8u = vtbx4_u8(vld1_u8((const uint8_t *)buf8 + 40), t4u, i8);
    print_hex(56, &r8u, 8);
    r8p = vtbx4_p8(vld1_p8((const poly8_t *)buf8 + 40), t4p, i8);
    print_hex(57, &r8p, 8);
    r8s = vqtbl2_s8(q2s, i8); print_hex(58, &r8s, 8);
    r8u = vqtbl2_u8(q2u, i8); print_hex(59, &r8u, 8);
    r8p = vqtbl2_p8(q2p, i8); print_hex(60, &r8p, 8);
    r8s = vqtbl3_s8(q3s, i8); print_hex(61, &r8s, 8);
    r8u = vqtbl3_u8(q3u, i8); print_hex(62, &r8u, 8);
    r8p = vqtbl3_p8(q3p, i8); print_hex(63, &r8p, 8);
    r8s = vqtbl4_s8(q4s, i8); print_hex(64, &r8s, 8);
    r8u = vqtbl4_u8(q4u, i8); print_hex(65, &r8u, 8);
    r8p = vqtbl4_p8(q4p, i8); print_hex(66, &r8p, 8);
    r16s = vqtbl2q_s8(q2s, i16); print_hex(67, &r16s, 16);
    r16u = vqtbl2q_u8(q2u, i16); print_hex(68, &r16u, 16);
    r16p = vqtbl2q_p8(q2p, i16); print_hex(69, &r16p, 16);
    r16s = vqtbl3q_s8(q3s, i16); print_hex(70, &r16s, 16);
    r16u = vqtbl3q_u8(q3u, i16); print_hex(71, &r16u, 16);
    r16p = vqtbl3q_p8(q3p, i16); print_hex(72, &r16p, 16);
    r16s = vqtbl4q_s8(q4s, i16); print_hex(73, &r16s, 16);
    r16u = vqtbl4q_u8(q4u, i16); print_hex(74, &r16u, 16);
    r16p = vqtbl4q_p8(q4p, i16); print_hex(75, &r16p, 16);
    r8s = vqtbx2_s8(vld1_s8(buf8 + 40), q2s, i8); print_hex(76, &r8s, 8);
    r8u = vqtbx2_u8(vld1_u8((const uint8_t *)buf8 + 40), q2u, i8);
    print_hex(77, &r8u, 8);
    r8p = vqtbx2_p8(vld1_p8((const poly8_t *)buf8 + 40), q2p, i8);
    print_hex(78, &r8p, 8);
    r8s = vqtbx3_s8(vld1_s8(buf8 + 40), q3s, i8); print_hex(79, &r8s, 8);
    r8u = vqtbx3_u8(vld1_u8((const uint8_t *)buf8 + 40), q3u, i8);
    print_hex(80, &r8u, 8);
    r8p = vqtbx3_p8(vld1_p8((const poly8_t *)buf8 + 40), q3p, i8);
    print_hex(81, &r8p, 8);
    r8s = vqtbx4_s8(vld1_s8(buf8 + 40), q4s, i8); print_hex(82, &r8s, 8);
    r8u = vqtbx4_u8(vld1_u8((const uint8_t *)buf8 + 40), q4u, i8);
    print_hex(83, &r8u, 8);
    r8p = vqtbx4_p8(vld1_p8((const poly8_t *)buf8 + 40), q4p, i8);
    print_hex(84, &r8p, 8);
    r16s = vqtbx2q_s8(vld1q_s8(buf8 + 40), q2s, i16);
    print_hex(85, &r16s, 16);
    r16u = vqtbx2q_u8(vld1q_u8((const uint8_t *)buf8 + 40), q2u, i16);
    print_hex(86, &r16u, 16);
    r16p = vqtbx2q_p8(vld1q_p8((const poly8_t *)buf8 + 40), q2p, i16);
    print_hex(87, &r16p, 16);
    r16s = vqtbx3q_s8(vld1q_s8(buf8 + 40), q3s, i16);
    print_hex(88, &r16s, 16);
    r16u = vqtbx3q_u8(vld1q_u8((const uint8_t *)buf8 + 40), q3u, i16);
    print_hex(89, &r16u, 16);
    r16p = vqtbx3q_p8(vld1q_p8((const poly8_t *)buf8 + 40), q3p, i16);
    print_hex(90, &r16p, 16);
    r16s = vqtbx4q_s8(vld1q_s8(buf8 + 40), q4s, i16);
    print_hex(91, &r16s, 16);
    r16u = vqtbx4q_u8(vld1q_u8((const uint8_t *)buf8 + 40), q4u, i16);
    print_hex(92, &r16u, 16);
    r16p = vqtbx4q_p8(vld1q_p8((const poly8_t *)buf8 + 40), q4p, i16);
    print_hex(93, &r16p, 16);
}

static void case_dup_lane_scalar(void)
{
    int8_t e8s = vdupb_lane_s8(vld1_s8(buf8), 5);
    uint8_t e8u = vdupb_lane_u8(vld1_u8((const uint8_t *)buf8), 5);
    poly8_t e8p = vdupb_lane_p8(vld1_p8((const poly8_t *)buf8), 5);
    int8_t e8sq = vdupb_laneq_s8(vld1q_s8(buf8), 13);
    uint8_t e8uq = vdupb_laneq_u8(vld1q_u8((const uint8_t *)buf8), 13);
    poly8_t e8pq = vdupb_laneq_p8(vld1q_p8((const poly8_t *)buf8), 13);
    int16_t e16s = vduph_lane_s16(vld1_s16(buf16), 3);
    uint16_t e16u = vduph_lane_u16(vld1_u16((const uint16_t *)buf16), 3);
    poly16_t e16p = vduph_lane_p16(vld1_p16((const poly16_t *)buf16), 3);
    int16_t e16sq = vduph_laneq_s16(vld1q_s16(buf16), 7);
    uint16_t e16uq = vduph_laneq_u16(vld1q_u16((const uint16_t *)buf16), 7);
    poly16_t e16pq = vduph_laneq_p16(vld1q_p16((const poly16_t *)buf16), 7);
    int32_t e32s = vdups_lane_s32(vld1_s32(buf32), 1);
    uint32_t e32u = vdups_lane_u32(vld1_u32((const uint32_t *)buf32), 1);
    float e32f = vdups_lane_f32(vld1_f32(bufF), 1);
    int32_t e32sq = vdups_laneq_s32(vld1q_s32(buf32), 3);
    uint32_t e32uq = vdups_laneq_u32(vld1q_u32((const uint32_t *)buf32), 3);
    float e32fq = vdups_laneq_f32(vld1q_f32(bufF), 3);
    int64_t e64s = vdupd_lane_s64(vld1_s64((const int64_t *)buf32), 0);
    uint64_t e64u = vdupd_lane_u64(vld1_u64((const uint64_t *)buf32), 0);
    double e64f = vdupd_lane_f64(vld1_f64(bufD), 0);
    int64_t e64sq = vdupd_laneq_s64(vld1q_s64((const int64_t *)buf32), 1);
    uint64_t e64uq = vdupd_laneq_u64(vld1q_u64((const uint64_t *)buf32), 1);
    double e64fq = vdupd_laneq_f64(vld1q_f64(bufD), 1);
    print_hex(100, &e8s, sizeof e8s); print_hex(101, &e8u, sizeof e8u);
    print_hex(102, &e8p, sizeof e8p); print_hex(103, &e8sq, sizeof e8sq);
    print_hex(104, &e8uq, sizeof e8uq); print_hex(105, &e8pq, sizeof e8pq);
    print_hex(106, &e16s, sizeof e16s); print_hex(107, &e16u, sizeof e16u);
    print_hex(108, &e16p, sizeof e16p); print_hex(109, &e16sq, sizeof e16sq);
    print_hex(110, &e16uq, sizeof e16uq);
    print_hex(111, &e16pq, sizeof e16pq);
    print_hex(112, &e32s, sizeof e32s); print_hex(113, &e32u, sizeof e32u);
    print_hex(114, &e32f, sizeof e32f); print_hex(115, &e32sq, sizeof e32sq);
    print_hex(116, &e32uq, sizeof e32uq);
    print_hex(117, &e32fq, sizeof e32fq);
    print_hex(118, &e64s, sizeof e64s); print_hex(119, &e64u, sizeof e64u);
    print_hex(120, &e64f, sizeof e64f); print_hex(121, &e64sq, sizeof e64sq);
    print_hex(122, &e64uq, sizeof e64uq);
    print_hex(123, &e64fq, sizeof e64fq);
}

static void case_poly64_cmp(void)
{
    poly64x1_t a = vld1_p64((const poly64_t *)buf32);
    poly64x1_t b = vld1_p64((const poly64_t *)buf32 + 1);
    poly64x2_t aq = vld1q_p64((const poly64_t *)buf32);
    poly64x2_t bq = vld1q_p64((const poly64_t *)buf32 + 2);
    uint64x1_t r1 = vceq_p64(a, a);
    uint64x2_t r2 = vceqq_p64(aq, bq);
    uint64x1_t r3 = vceqz_p64(a);
    uint64x2_t r4 = vceqzq_p64(bq);
    print_hex(130, &r1, sizeof r1);
    print_hex(131, &r2, sizeof r2);
    print_hex(132, &r3, sizeof r3);
    print_hex(133, &r4, sizeof r4);
}

int main(void)
{
    fill_seq();
    case_struct_forms();
    fill_seq();
    case_widen_reduce();
    fill_seq();
    case_abs_cmp();
    fill_seq();
    case_lane_misc();
    fill_seq();
    case_multi_ldst();
    fill_seq();
    case_tables();
    fill_seq();
    case_dup_lane_scalar();
    fill_seq();
    case_poly64_cmp();
    return fails != 0;
}
