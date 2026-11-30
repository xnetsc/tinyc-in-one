/* NEON differential probe: every shipped vreinterpret and
   vreinterpretq name over a patterned value, printed as
   raw bytes, so a leg that converts numerically instead
   of reinterpreting the bits disagrees.  The two pinned
   cases use -1.0 and -1, whose numeric conversion and
   bit pattern differ in both directions. */
#include <arm_neon.h>
#include <stdio.h>
#include <string.h>
static const unsigned char pat[32] = {
  0x00,0x00,0x80,0xbf, 0x00,0x00,0xc0,0x3f,
  0xff,0xff,0xff,0xff, 0x00,0x00,0x00,0x80,
  0x00,0x00,0x00,0x00, 0x00,0x00,0xf0,0xbf,
  0x01,0x02,0x03,0x04, 0x05,0x06,0x07,0x08 };
static void pr(const char *n, const void *p, int nb) {
  int i; printf("%s", n);
  for (i = 0; i < nb; i++) printf(" %02x", ((const unsigned char *)p)[i]);
  printf("\n"); }
int main(void) {
  { double d = -1.0; float64x1_t a; int64x1_t r; long long o;
    memcpy(&a, &d, sizeof a); r = vreinterpret_s64_f64(a);
    memcpy(&o, &r, sizeof o);
    printf("pin f64_to_s64 %016llx\n", (unsigned long long)o); }
  { long long v = -1; int64x1_t a; float64x1_t r; long long o;
    memcpy(&a, &v, sizeof a); r = vreinterpret_f64_s64(a);
    memcpy(&o, &r, sizeof o);
    printf("pin s64_to_f64 %016llx\n", (unsigned long long)o); }
  { float64x1_t v; float32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f32_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f32_f64", o, (int)sizeof r); }
  { poly16x4_t v; float32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f32_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f32_p16", o, (int)sizeof r); }
  { poly64x1_t v; float32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f32_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f32_p64", o, (int)sizeof r); }
  { poly8x8_t v; float32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f32_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f32_p8", o, (int)sizeof r); }
  { int16x4_t v; float32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f32_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f32_s16", o, (int)sizeof r); }
  { int32x2_t v; float32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f32_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f32_s32", o, (int)sizeof r); }
  { int64x1_t v; float32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f32_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f32_s64", o, (int)sizeof r); }
  { int8x8_t v; float32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f32_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f32_s8", o, (int)sizeof r); }
  { uint16x4_t v; float32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f32_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f32_u16", o, (int)sizeof r); }
  { uint32x2_t v; float32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f32_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f32_u32", o, (int)sizeof r); }
  { uint64x1_t v; float32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f32_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f32_u64", o, (int)sizeof r); }
  { uint8x8_t v; float32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f32_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f32_u8", o, (int)sizeof r); }
  { float32x2_t v; float64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f64_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f64_f32", o, (int)sizeof r); }
  { poly16x4_t v; float64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f64_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f64_p16", o, (int)sizeof r); }
  { poly64x1_t v; float64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f64_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f64_p64", o, (int)sizeof r); }
  { poly8x8_t v; float64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f64_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f64_p8", o, (int)sizeof r); }
  { int16x4_t v; float64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f64_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f64_s16", o, (int)sizeof r); }
  { int32x2_t v; float64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f64_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f64_s32", o, (int)sizeof r); }
  { int64x1_t v; float64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f64_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f64_s64", o, (int)sizeof r); }
  { int8x8_t v; float64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f64_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f64_s8", o, (int)sizeof r); }
  { uint16x4_t v; float64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f64_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f64_u16", o, (int)sizeof r); }
  { uint32x2_t v; float64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f64_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f64_u32", o, (int)sizeof r); }
  { uint64x1_t v; float64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f64_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f64_u64", o, (int)sizeof r); }
  { uint8x8_t v; float64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_f64_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_f64_u8", o, (int)sizeof r); }
  { float32x2_t v; poly16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p16_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p16_f32", o, (int)sizeof r); }
  { float64x1_t v; poly16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p16_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p16_f64", o, (int)sizeof r); }
  { poly64x1_t v; poly16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p16_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p16_p64", o, (int)sizeof r); }
  { poly8x8_t v; poly16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p16_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p16_p8", o, (int)sizeof r); }
  { int16x4_t v; poly16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p16_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p16_s16", o, (int)sizeof r); }
  { int32x2_t v; poly16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p16_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p16_s32", o, (int)sizeof r); }
  { int64x1_t v; poly16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p16_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p16_s64", o, (int)sizeof r); }
  { int8x8_t v; poly16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p16_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p16_s8", o, (int)sizeof r); }
  { uint16x4_t v; poly16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p16_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p16_u16", o, (int)sizeof r); }
  { uint32x2_t v; poly16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p16_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p16_u32", o, (int)sizeof r); }
  { uint64x1_t v; poly16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p16_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p16_u64", o, (int)sizeof r); }
  { uint8x8_t v; poly16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p16_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p16_u8", o, (int)sizeof r); }
  { float32x2_t v; poly64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p64_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p64_f32", o, (int)sizeof r); }
  { float64x1_t v; poly64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p64_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p64_f64", o, (int)sizeof r); }
  { poly16x4_t v; poly64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p64_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p64_p16", o, (int)sizeof r); }
  { poly8x8_t v; poly64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p64_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p64_p8", o, (int)sizeof r); }
  { int16x4_t v; poly64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p64_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p64_s16", o, (int)sizeof r); }
  { int32x2_t v; poly64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p64_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p64_s32", o, (int)sizeof r); }
  { int64x1_t v; poly64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p64_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p64_s64", o, (int)sizeof r); }
  { int8x8_t v; poly64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p64_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p64_s8", o, (int)sizeof r); }
  { uint16x4_t v; poly64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p64_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p64_u16", o, (int)sizeof r); }
  { uint32x2_t v; poly64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p64_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p64_u32", o, (int)sizeof r); }
  { uint64x1_t v; poly64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p64_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p64_u64", o, (int)sizeof r); }
  { uint8x8_t v; poly64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p64_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p64_u8", o, (int)sizeof r); }
  { float32x2_t v; poly8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p8_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p8_f32", o, (int)sizeof r); }
  { float64x1_t v; poly8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p8_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p8_f64", o, (int)sizeof r); }
  { poly16x4_t v; poly8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p8_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p8_p16", o, (int)sizeof r); }
  { poly64x1_t v; poly8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p8_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p8_p64", o, (int)sizeof r); }
  { int16x4_t v; poly8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p8_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p8_s16", o, (int)sizeof r); }
  { int32x2_t v; poly8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p8_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p8_s32", o, (int)sizeof r); }
  { int64x1_t v; poly8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p8_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p8_s64", o, (int)sizeof r); }
  { int8x8_t v; poly8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p8_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p8_s8", o, (int)sizeof r); }
  { uint16x4_t v; poly8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p8_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p8_u16", o, (int)sizeof r); }
  { uint32x2_t v; poly8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p8_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p8_u32", o, (int)sizeof r); }
  { uint64x1_t v; poly8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p8_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p8_u64", o, (int)sizeof r); }
  { uint8x8_t v; poly8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_p8_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_p8_u8", o, (int)sizeof r); }
  { float32x2_t v; int16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s16_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s16_f32", o, (int)sizeof r); }
  { float64x1_t v; int16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s16_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s16_f64", o, (int)sizeof r); }
  { poly16x4_t v; int16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s16_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s16_p16", o, (int)sizeof r); }
  { poly64x1_t v; int16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s16_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s16_p64", o, (int)sizeof r); }
  { poly8x8_t v; int16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s16_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s16_p8", o, (int)sizeof r); }
  { int32x2_t v; int16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s16_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s16_s32", o, (int)sizeof r); }
  { int64x1_t v; int16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s16_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s16_s64", o, (int)sizeof r); }
  { int8x8_t v; int16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s16_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s16_s8", o, (int)sizeof r); }
  { uint16x4_t v; int16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s16_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s16_u16", o, (int)sizeof r); }
  { uint32x2_t v; int16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s16_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s16_u32", o, (int)sizeof r); }
  { uint64x1_t v; int16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s16_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s16_u64", o, (int)sizeof r); }
  { uint8x8_t v; int16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s16_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s16_u8", o, (int)sizeof r); }
  { float32x2_t v; int32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s32_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s32_f32", o, (int)sizeof r); }
  { float64x1_t v; int32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s32_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s32_f64", o, (int)sizeof r); }
  { poly16x4_t v; int32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s32_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s32_p16", o, (int)sizeof r); }
  { poly64x1_t v; int32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s32_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s32_p64", o, (int)sizeof r); }
  { poly8x8_t v; int32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s32_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s32_p8", o, (int)sizeof r); }
  { int16x4_t v; int32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s32_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s32_s16", o, (int)sizeof r); }
  { int64x1_t v; int32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s32_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s32_s64", o, (int)sizeof r); }
  { int8x8_t v; int32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s32_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s32_s8", o, (int)sizeof r); }
  { uint16x4_t v; int32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s32_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s32_u16", o, (int)sizeof r); }
  { uint32x2_t v; int32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s32_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s32_u32", o, (int)sizeof r); }
  { uint64x1_t v; int32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s32_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s32_u64", o, (int)sizeof r); }
  { uint8x8_t v; int32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s32_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s32_u8", o, (int)sizeof r); }
  { float32x2_t v; int64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s64_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s64_f32", o, (int)sizeof r); }
  { float64x1_t v; int64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s64_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s64_f64", o, (int)sizeof r); }
  { poly16x4_t v; int64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s64_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s64_p16", o, (int)sizeof r); }
  { poly64x1_t v; int64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s64_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s64_p64", o, (int)sizeof r); }
  { poly8x8_t v; int64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s64_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s64_p8", o, (int)sizeof r); }
  { int16x4_t v; int64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s64_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s64_s16", o, (int)sizeof r); }
  { int32x2_t v; int64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s64_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s64_s32", o, (int)sizeof r); }
  { int8x8_t v; int64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s64_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s64_s8", o, (int)sizeof r); }
  { uint16x4_t v; int64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s64_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s64_u16", o, (int)sizeof r); }
  { uint32x2_t v; int64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s64_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s64_u32", o, (int)sizeof r); }
  { uint64x1_t v; int64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s64_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s64_u64", o, (int)sizeof r); }
  { uint8x8_t v; int64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s64_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s64_u8", o, (int)sizeof r); }
  { float32x2_t v; int8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s8_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s8_f32", o, (int)sizeof r); }
  { float64x1_t v; int8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s8_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s8_f64", o, (int)sizeof r); }
  { poly16x4_t v; int8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s8_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s8_p16", o, (int)sizeof r); }
  { poly64x1_t v; int8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s8_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s8_p64", o, (int)sizeof r); }
  { poly8x8_t v; int8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s8_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s8_p8", o, (int)sizeof r); }
  { int16x4_t v; int8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s8_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s8_s16", o, (int)sizeof r); }
  { int32x2_t v; int8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s8_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s8_s32", o, (int)sizeof r); }
  { int64x1_t v; int8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s8_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s8_s64", o, (int)sizeof r); }
  { uint16x4_t v; int8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s8_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s8_u16", o, (int)sizeof r); }
  { uint32x2_t v; int8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s8_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s8_u32", o, (int)sizeof r); }
  { uint64x1_t v; int8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s8_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s8_u64", o, (int)sizeof r); }
  { uint8x8_t v; int8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_s8_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_s8_u8", o, (int)sizeof r); }
  { float32x2_t v; uint16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u16_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u16_f32", o, (int)sizeof r); }
  { float64x1_t v; uint16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u16_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u16_f64", o, (int)sizeof r); }
  { poly16x4_t v; uint16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u16_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u16_p16", o, (int)sizeof r); }
  { poly64x1_t v; uint16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u16_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u16_p64", o, (int)sizeof r); }
  { poly8x8_t v; uint16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u16_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u16_p8", o, (int)sizeof r); }
  { int16x4_t v; uint16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u16_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u16_s16", o, (int)sizeof r); }
  { int32x2_t v; uint16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u16_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u16_s32", o, (int)sizeof r); }
  { int64x1_t v; uint16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u16_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u16_s64", o, (int)sizeof r); }
  { int8x8_t v; uint16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u16_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u16_s8", o, (int)sizeof r); }
  { uint32x2_t v; uint16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u16_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u16_u32", o, (int)sizeof r); }
  { uint64x1_t v; uint16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u16_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u16_u64", o, (int)sizeof r); }
  { uint8x8_t v; uint16x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u16_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u16_u8", o, (int)sizeof r); }
  { float32x2_t v; uint32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u32_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u32_f32", o, (int)sizeof r); }
  { float64x1_t v; uint32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u32_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u32_f64", o, (int)sizeof r); }
  { poly16x4_t v; uint32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u32_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u32_p16", o, (int)sizeof r); }
  { poly64x1_t v; uint32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u32_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u32_p64", o, (int)sizeof r); }
  { poly8x8_t v; uint32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u32_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u32_p8", o, (int)sizeof r); }
  { int16x4_t v; uint32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u32_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u32_s16", o, (int)sizeof r); }
  { int32x2_t v; uint32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u32_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u32_s32", o, (int)sizeof r); }
  { int64x1_t v; uint32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u32_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u32_s64", o, (int)sizeof r); }
  { int8x8_t v; uint32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u32_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u32_s8", o, (int)sizeof r); }
  { uint16x4_t v; uint32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u32_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u32_u16", o, (int)sizeof r); }
  { uint64x1_t v; uint32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u32_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u32_u64", o, (int)sizeof r); }
  { uint8x8_t v; uint32x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u32_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u32_u8", o, (int)sizeof r); }
  { float32x2_t v; uint64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u64_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u64_f32", o, (int)sizeof r); }
  { float64x1_t v; uint64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u64_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u64_f64", o, (int)sizeof r); }
  { poly16x4_t v; uint64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u64_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u64_p16", o, (int)sizeof r); }
  { poly64x1_t v; uint64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u64_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u64_p64", o, (int)sizeof r); }
  { poly8x8_t v; uint64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u64_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u64_p8", o, (int)sizeof r); }
  { int16x4_t v; uint64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u64_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u64_s16", o, (int)sizeof r); }
  { int32x2_t v; uint64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u64_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u64_s32", o, (int)sizeof r); }
  { int64x1_t v; uint64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u64_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u64_s64", o, (int)sizeof r); }
  { int8x8_t v; uint64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u64_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u64_s8", o, (int)sizeof r); }
  { uint16x4_t v; uint64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u64_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u64_u16", o, (int)sizeof r); }
  { uint32x2_t v; uint64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u64_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u64_u32", o, (int)sizeof r); }
  { uint8x8_t v; uint64x1_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u64_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u64_u8", o, (int)sizeof r); }
  { float32x2_t v; uint8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u8_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u8_f32", o, (int)sizeof r); }
  { float64x1_t v; uint8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u8_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u8_f64", o, (int)sizeof r); }
  { poly16x4_t v; uint8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u8_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u8_p16", o, (int)sizeof r); }
  { poly64x1_t v; uint8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u8_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u8_p64", o, (int)sizeof r); }
  { poly8x8_t v; uint8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u8_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u8_p8", o, (int)sizeof r); }
  { int16x4_t v; uint8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u8_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u8_s16", o, (int)sizeof r); }
  { int32x2_t v; uint8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u8_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u8_s32", o, (int)sizeof r); }
  { int64x1_t v; uint8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u8_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u8_s64", o, (int)sizeof r); }
  { int8x8_t v; uint8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u8_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u8_s8", o, (int)sizeof r); }
  { uint16x4_t v; uint8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u8_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u8_u16", o, (int)sizeof r); }
  { uint32x2_t v; uint8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u8_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u8_u32", o, (int)sizeof r); }
  { uint64x1_t v; uint8x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpret_u8_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpret_u8_u64", o, (int)sizeof r); }
  { float64x2_t v; float32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f32_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f32_f64", o, (int)sizeof r); }
  { poly16x8_t v; float32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f32_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f32_p16", o, (int)sizeof r); }
  { poly64x2_t v; float32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f32_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f32_p64", o, (int)sizeof r); }
  { poly8x16_t v; float32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f32_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f32_p8", o, (int)sizeof r); }
  { int16x8_t v; float32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f32_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f32_s16", o, (int)sizeof r); }
  { int32x4_t v; float32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f32_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f32_s32", o, (int)sizeof r); }
  { int64x2_t v; float32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f32_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f32_s64", o, (int)sizeof r); }
  { int8x16_t v; float32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f32_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f32_s8", o, (int)sizeof r); }
  { uint16x8_t v; float32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f32_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f32_u16", o, (int)sizeof r); }
  { uint32x4_t v; float32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f32_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f32_u32", o, (int)sizeof r); }
  { uint64x2_t v; float32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f32_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f32_u64", o, (int)sizeof r); }
  { uint8x16_t v; float32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f32_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f32_u8", o, (int)sizeof r); }
  { float32x4_t v; float64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f64_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f64_f32", o, (int)sizeof r); }
  { poly16x8_t v; float64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f64_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f64_p16", o, (int)sizeof r); }
  { poly64x2_t v; float64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f64_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f64_p64", o, (int)sizeof r); }
  { poly8x16_t v; float64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f64_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f64_p8", o, (int)sizeof r); }
  { int16x8_t v; float64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f64_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f64_s16", o, (int)sizeof r); }
  { int32x4_t v; float64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f64_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f64_s32", o, (int)sizeof r); }
  { int64x2_t v; float64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f64_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f64_s64", o, (int)sizeof r); }
  { int8x16_t v; float64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f64_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f64_s8", o, (int)sizeof r); }
  { uint16x8_t v; float64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f64_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f64_u16", o, (int)sizeof r); }
  { uint32x4_t v; float64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f64_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f64_u32", o, (int)sizeof r); }
  { uint64x2_t v; float64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f64_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f64_u64", o, (int)sizeof r); }
  { uint8x16_t v; float64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_f64_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_f64_u8", o, (int)sizeof r); }
  { float32x4_t v; poly16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p16_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p16_f32", o, (int)sizeof r); }
  { float64x2_t v; poly16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p16_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p16_f64", o, (int)sizeof r); }
  { poly64x2_t v; poly16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p16_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p16_p64", o, (int)sizeof r); }
  { poly8x16_t v; poly16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p16_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p16_p8", o, (int)sizeof r); }
  { int16x8_t v; poly16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p16_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p16_s16", o, (int)sizeof r); }
  { int32x4_t v; poly16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p16_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p16_s32", o, (int)sizeof r); }
  { int64x2_t v; poly16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p16_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p16_s64", o, (int)sizeof r); }
  { int8x16_t v; poly16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p16_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p16_s8", o, (int)sizeof r); }
  { uint16x8_t v; poly16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p16_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p16_u16", o, (int)sizeof r); }
  { uint32x4_t v; poly16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p16_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p16_u32", o, (int)sizeof r); }
  { uint64x2_t v; poly16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p16_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p16_u64", o, (int)sizeof r); }
  { uint8x16_t v; poly16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p16_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p16_u8", o, (int)sizeof r); }
  { float32x4_t v; poly64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p64_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p64_f32", o, (int)sizeof r); }
  { float64x2_t v; poly64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p64_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p64_f64", o, (int)sizeof r); }
  { poly16x8_t v; poly64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p64_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p64_p16", o, (int)sizeof r); }
  { poly8x16_t v; poly64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p64_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p64_p8", o, (int)sizeof r); }
  { int16x8_t v; poly64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p64_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p64_s16", o, (int)sizeof r); }
  { int32x4_t v; poly64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p64_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p64_s32", o, (int)sizeof r); }
  { int64x2_t v; poly64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p64_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p64_s64", o, (int)sizeof r); }
  { int8x16_t v; poly64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p64_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p64_s8", o, (int)sizeof r); }
  { uint16x8_t v; poly64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p64_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p64_u16", o, (int)sizeof r); }
  { uint32x4_t v; poly64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p64_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p64_u32", o, (int)sizeof r); }
  { uint64x2_t v; poly64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p64_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p64_u64", o, (int)sizeof r); }
  { uint8x16_t v; poly64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p64_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p64_u8", o, (int)sizeof r); }
  { float32x4_t v; poly8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p8_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p8_f32", o, (int)sizeof r); }
  { float64x2_t v; poly8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p8_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p8_f64", o, (int)sizeof r); }
  { poly16x8_t v; poly8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p8_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p8_p16", o, (int)sizeof r); }
  { poly64x2_t v; poly8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p8_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p8_p64", o, (int)sizeof r); }
  { int16x8_t v; poly8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p8_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p8_s16", o, (int)sizeof r); }
  { int32x4_t v; poly8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p8_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p8_s32", o, (int)sizeof r); }
  { int64x2_t v; poly8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p8_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p8_s64", o, (int)sizeof r); }
  { int8x16_t v; poly8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p8_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p8_s8", o, (int)sizeof r); }
  { uint16x8_t v; poly8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p8_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p8_u16", o, (int)sizeof r); }
  { uint32x4_t v; poly8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p8_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p8_u32", o, (int)sizeof r); }
  { uint64x2_t v; poly8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p8_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p8_u64", o, (int)sizeof r); }
  { uint8x16_t v; poly8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_p8_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_p8_u8", o, (int)sizeof r); }
  { float32x4_t v; int16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s16_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s16_f32", o, (int)sizeof r); }
  { float64x2_t v; int16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s16_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s16_f64", o, (int)sizeof r); }
  { poly16x8_t v; int16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s16_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s16_p16", o, (int)sizeof r); }
  { poly64x2_t v; int16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s16_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s16_p64", o, (int)sizeof r); }
  { poly8x16_t v; int16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s16_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s16_p8", o, (int)sizeof r); }
  { int32x4_t v; int16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s16_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s16_s32", o, (int)sizeof r); }
  { int64x2_t v; int16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s16_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s16_s64", o, (int)sizeof r); }
  { int8x16_t v; int16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s16_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s16_s8", o, (int)sizeof r); }
  { uint16x8_t v; int16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s16_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s16_u16", o, (int)sizeof r); }
  { uint32x4_t v; int16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s16_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s16_u32", o, (int)sizeof r); }
  { uint64x2_t v; int16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s16_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s16_u64", o, (int)sizeof r); }
  { uint8x16_t v; int16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s16_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s16_u8", o, (int)sizeof r); }
  { float32x4_t v; int32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s32_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s32_f32", o, (int)sizeof r); }
  { float64x2_t v; int32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s32_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s32_f64", o, (int)sizeof r); }
  { poly16x8_t v; int32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s32_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s32_p16", o, (int)sizeof r); }
  { poly64x2_t v; int32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s32_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s32_p64", o, (int)sizeof r); }
  { poly8x16_t v; int32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s32_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s32_p8", o, (int)sizeof r); }
  { int16x8_t v; int32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s32_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s32_s16", o, (int)sizeof r); }
  { int64x2_t v; int32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s32_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s32_s64", o, (int)sizeof r); }
  { int8x16_t v; int32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s32_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s32_s8", o, (int)sizeof r); }
  { uint16x8_t v; int32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s32_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s32_u16", o, (int)sizeof r); }
  { uint32x4_t v; int32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s32_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s32_u32", o, (int)sizeof r); }
  { uint64x2_t v; int32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s32_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s32_u64", o, (int)sizeof r); }
  { uint8x16_t v; int32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s32_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s32_u8", o, (int)sizeof r); }
  { float32x4_t v; int64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s64_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s64_f32", o, (int)sizeof r); }
  { float64x2_t v; int64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s64_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s64_f64", o, (int)sizeof r); }
  { poly16x8_t v; int64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s64_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s64_p16", o, (int)sizeof r); }
  { poly64x2_t v; int64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s64_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s64_p64", o, (int)sizeof r); }
  { poly8x16_t v; int64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s64_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s64_p8", o, (int)sizeof r); }
  { int16x8_t v; int64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s64_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s64_s16", o, (int)sizeof r); }
  { int32x4_t v; int64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s64_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s64_s32", o, (int)sizeof r); }
  { int8x16_t v; int64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s64_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s64_s8", o, (int)sizeof r); }
  { uint16x8_t v; int64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s64_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s64_u16", o, (int)sizeof r); }
  { uint32x4_t v; int64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s64_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s64_u32", o, (int)sizeof r); }
  { uint64x2_t v; int64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s64_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s64_u64", o, (int)sizeof r); }
  { uint8x16_t v; int64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s64_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s64_u8", o, (int)sizeof r); }
  { float32x4_t v; int8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s8_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s8_f32", o, (int)sizeof r); }
  { float64x2_t v; int8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s8_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s8_f64", o, (int)sizeof r); }
  { poly16x8_t v; int8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s8_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s8_p16", o, (int)sizeof r); }
  { poly64x2_t v; int8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s8_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s8_p64", o, (int)sizeof r); }
  { poly8x16_t v; int8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s8_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s8_p8", o, (int)sizeof r); }
  { int16x8_t v; int8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s8_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s8_s16", o, (int)sizeof r); }
  { int32x4_t v; int8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s8_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s8_s32", o, (int)sizeof r); }
  { int64x2_t v; int8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s8_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s8_s64", o, (int)sizeof r); }
  { uint16x8_t v; int8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s8_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s8_u16", o, (int)sizeof r); }
  { uint32x4_t v; int8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s8_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s8_u32", o, (int)sizeof r); }
  { uint64x2_t v; int8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s8_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s8_u64", o, (int)sizeof r); }
  { uint8x16_t v; int8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_s8_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_s8_u8", o, (int)sizeof r); }
  { float32x4_t v; uint16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u16_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u16_f32", o, (int)sizeof r); }
  { float64x2_t v; uint16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u16_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u16_f64", o, (int)sizeof r); }
  { poly16x8_t v; uint16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u16_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u16_p16", o, (int)sizeof r); }
  { poly64x2_t v; uint16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u16_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u16_p64", o, (int)sizeof r); }
  { poly8x16_t v; uint16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u16_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u16_p8", o, (int)sizeof r); }
  { int16x8_t v; uint16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u16_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u16_s16", o, (int)sizeof r); }
  { int32x4_t v; uint16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u16_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u16_s32", o, (int)sizeof r); }
  { int64x2_t v; uint16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u16_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u16_s64", o, (int)sizeof r); }
  { int8x16_t v; uint16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u16_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u16_s8", o, (int)sizeof r); }
  { uint32x4_t v; uint16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u16_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u16_u32", o, (int)sizeof r); }
  { uint64x2_t v; uint16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u16_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u16_u64", o, (int)sizeof r); }
  { uint8x16_t v; uint16x8_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u16_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u16_u8", o, (int)sizeof r); }
  { float32x4_t v; uint32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u32_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u32_f32", o, (int)sizeof r); }
  { float64x2_t v; uint32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u32_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u32_f64", o, (int)sizeof r); }
  { poly16x8_t v; uint32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u32_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u32_p16", o, (int)sizeof r); }
  { poly64x2_t v; uint32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u32_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u32_p64", o, (int)sizeof r); }
  { poly8x16_t v; uint32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u32_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u32_p8", o, (int)sizeof r); }
  { int16x8_t v; uint32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u32_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u32_s16", o, (int)sizeof r); }
  { int32x4_t v; uint32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u32_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u32_s32", o, (int)sizeof r); }
  { int64x2_t v; uint32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u32_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u32_s64", o, (int)sizeof r); }
  { int8x16_t v; uint32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u32_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u32_s8", o, (int)sizeof r); }
  { uint16x8_t v; uint32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u32_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u32_u16", o, (int)sizeof r); }
  { uint64x2_t v; uint32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u32_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u32_u64", o, (int)sizeof r); }
  { uint8x16_t v; uint32x4_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u32_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u32_u8", o, (int)sizeof r); }
  { float32x4_t v; uint64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u64_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u64_f32", o, (int)sizeof r); }
  { float64x2_t v; uint64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u64_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u64_f64", o, (int)sizeof r); }
  { poly16x8_t v; uint64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u64_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u64_p16", o, (int)sizeof r); }
  { poly64x2_t v; uint64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u64_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u64_p64", o, (int)sizeof r); }
  { poly8x16_t v; uint64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u64_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u64_p8", o, (int)sizeof r); }
  { int16x8_t v; uint64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u64_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u64_s16", o, (int)sizeof r); }
  { int32x4_t v; uint64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u64_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u64_s32", o, (int)sizeof r); }
  { int64x2_t v; uint64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u64_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u64_s64", o, (int)sizeof r); }
  { int8x16_t v; uint64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u64_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u64_s8", o, (int)sizeof r); }
  { uint16x8_t v; uint64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u64_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u64_u16", o, (int)sizeof r); }
  { uint32x4_t v; uint64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u64_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u64_u32", o, (int)sizeof r); }
  { uint8x16_t v; uint64x2_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u64_u8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u64_u8", o, (int)sizeof r); }
  { float32x4_t v; uint8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u8_f32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u8_f32", o, (int)sizeof r); }
  { float64x2_t v; uint8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u8_f64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u8_f64", o, (int)sizeof r); }
  { poly16x8_t v; uint8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u8_p16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u8_p16", o, (int)sizeof r); }
  { poly64x2_t v; uint8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u8_p64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u8_p64", o, (int)sizeof r); }
  { poly8x16_t v; uint8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u8_p8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u8_p8", o, (int)sizeof r); }
  { int16x8_t v; uint8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u8_s16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u8_s16", o, (int)sizeof r); }
  { int32x4_t v; uint8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u8_s32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u8_s32", o, (int)sizeof r); }
  { int64x2_t v; uint8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u8_s64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u8_s64", o, (int)sizeof r); }
  { int8x16_t v; uint8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u8_s8(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u8_s8", o, (int)sizeof r); }
  { uint16x8_t v; uint8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u8_u16(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u8_u16", o, (int)sizeof r); }
  { uint32x4_t v; uint8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u8_u32(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u8_u32", o, (int)sizeof r); }
  { uint64x2_t v; uint8x16_t r; unsigned char o[16];
    memcpy(&v, pat, sizeof v); r = vreinterpretq_u8_u64(v);
    memcpy(o, &r, sizeof r); pr("vreinterpretq_u8_u64", o, (int)sizeof r); }
  return 0;
}
