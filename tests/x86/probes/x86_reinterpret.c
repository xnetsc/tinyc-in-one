/* x86 differential probe: the 128/256-bit cast intrinsics
   over a patterned value, printed as raw bytes, so a leg
   that converts numerically instead of reinterpreting (or
   misplaces the zero fill / extracted lane) disagrees. */
#include <immintrin.h>
#include <stdio.h>
#include <string.h>
static const unsigned char pat[64] = {
  0x00,0x00,0x80,0xbf, 0x00,0x00,0xc0,0x3f, 0xff,0xff,0xff,0xff, 0x00,0x00,0x00,0x80,
  0x00,0x00,0x00,0x00, 0x00,0x00,0xf0,0xbf, 0x01,0x02,0x03,0x04, 0x05,0x06,0x07,0x08,
  0x00,0x00,0x80,0xbf, 0x00,0x00,0xc0,0x3f, 0xff,0xff,0xff,0xff, 0x00,0x00,0x00,0x80,
  0x00,0x00,0x00,0x00, 0x00,0x00,0xf0,0xbf, 0x01,0x02,0x03,0x04, 0x05,0x06,0x07,0x08 };
static void pr(const char *n, const void *p, int nb) {
  int i; printf("%s", n);
  for (i = 0; i < nb; i++) printf(" %02x", ((const unsigned char *)p)[i]);
  printf("\n"); }
int main(void) {
  { __m128d v; __m256d r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm256_castpd128_pd256(v);
    memcpy(o, &r, sizeof r); pr("_mm256_castpd128_pd256", o, (int)sizeof r); }
  { __m256d v; __m128d r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm256_castpd256_pd128(v);
    memcpy(o, &r, sizeof r); pr("_mm256_castpd256_pd128", o, (int)sizeof r); }
  { __m256d v; __m256 r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm256_castpd_ps(v);
    memcpy(o, &r, sizeof r); pr("_mm256_castpd_ps", o, (int)sizeof r); }
  { __m256d v; __m256i r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm256_castpd_si256(v);
    memcpy(o, &r, sizeof r); pr("_mm256_castpd_si256", o, (int)sizeof r); }
  { __m128 v; __m256 r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm256_castps128_ps256(v);
    memcpy(o, &r, sizeof r); pr("_mm256_castps128_ps256", o, (int)sizeof r); }
  { __m256 v; __m128 r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm256_castps256_ps128(v);
    memcpy(o, &r, sizeof r); pr("_mm256_castps256_ps128", o, (int)sizeof r); }
  { __m256 v; __m256d r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm256_castps_pd(v);
    memcpy(o, &r, sizeof r); pr("_mm256_castps_pd", o, (int)sizeof r); }
  { __m256 v; __m256i r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm256_castps_si256(v);
    memcpy(o, &r, sizeof r); pr("_mm256_castps_si256", o, (int)sizeof r); }
  { __m128i v; __m256i r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm256_castsi128_si256(v);
    memcpy(o, &r, sizeof r); pr("_mm256_castsi128_si256", o, (int)sizeof r); }
  { __m256i v; __m256d r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm256_castsi256_pd(v);
    memcpy(o, &r, sizeof r); pr("_mm256_castsi256_pd", o, (int)sizeof r); }
  { __m256i v; __m256 r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm256_castsi256_ps(v);
    memcpy(o, &r, sizeof r); pr("_mm256_castsi256_ps", o, (int)sizeof r); }
  { __m256i v; __m128i r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm256_castsi256_si128(v);
    memcpy(o, &r, sizeof r); pr("_mm256_castsi256_si128", o, (int)sizeof r); }
  { __m128d v; __m128 r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm_castpd_ps(v);
    memcpy(o, &r, sizeof r); pr("_mm_castpd_ps", o, (int)sizeof r); }
  { __m128d v; __m128i r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm_castpd_si128(v);
    memcpy(o, &r, sizeof r); pr("_mm_castpd_si128", o, (int)sizeof r); }
  { __m128 v; __m128d r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm_castps_pd(v);
    memcpy(o, &r, sizeof r); pr("_mm_castps_pd", o, (int)sizeof r); }
  { __m128 v; __m128i r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm_castps_si128(v);
    memcpy(o, &r, sizeof r); pr("_mm_castps_si128", o, (int)sizeof r); }
  { __m128i v; __m128d r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm_castsi128_pd(v);
    memcpy(o, &r, sizeof r); pr("_mm_castsi128_pd", o, (int)sizeof r); }
  { __m128i v; __m128 r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm_castsi128_ps(v);
    memcpy(o, &r, sizeof r); pr("_mm_castsi128_ps", o, (int)sizeof r); }
  return 0;
}
