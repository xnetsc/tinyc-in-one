/* x86 differential probe: the 512-bit cast intrinsics over
   a patterned value, printed as raw bytes, so a leg that
   converts numerically instead of reinterpreting (or
   misplaces the zero fill / extracted lane) disagrees.
   The runtime leg needs an AVX-512 host. */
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
  { __m128d v; __m512d r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castpd128_pd512(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castpd128_pd512", o, (int)sizeof r); }
  { __m256d v; __m512d r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castpd256_pd512(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castpd256_pd512", o, (int)sizeof r); }
  { __m512d v; __m128d r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castpd512_pd128(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castpd512_pd128", o, (int)sizeof r); }
  { __m512d v; __m256d r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castpd512_pd256(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castpd512_pd256", o, (int)sizeof r); }
  { __m512d v; __m512 r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castpd_ps(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castpd_ps", o, (int)sizeof r); }
  { __m512d v; __m512i r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castpd_si512(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castpd_si512", o, (int)sizeof r); }
  { __m128 v; __m512 r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castps128_ps512(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castps128_ps512", o, (int)sizeof r); }
  { __m256 v; __m512 r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castps256_ps512(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castps256_ps512", o, (int)sizeof r); }
  { __m512 v; __m128 r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castps512_ps128(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castps512_ps128", o, (int)sizeof r); }
  { __m512 v; __m256 r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castps512_ps256(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castps512_ps256", o, (int)sizeof r); }
  { __m512 v; __m512d r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castps_pd(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castps_pd", o, (int)sizeof r); }
  { __m512 v; __m512i r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castps_si512(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castps_si512", o, (int)sizeof r); }
  { __m128i v; __m512i r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castsi128_si512(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castsi128_si512", o, (int)sizeof r); }
  { __m256i v; __m512i r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castsi256_si512(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castsi256_si512", o, (int)sizeof r); }
  { __m512i v; __m512d r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castsi512_pd(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castsi512_pd", o, (int)sizeof r); }
  { __m512i v; __m512 r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castsi512_ps(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castsi512_ps", o, (int)sizeof r); }
  { __m512i v; __m128i r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castsi512_si128(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castsi512_si128", o, (int)sizeof r); }
  { __m512i v; __m256i r; unsigned char o[64];
    memcpy(&v, pat, sizeof v); r = _mm512_castsi512_si256(v);
    memcpy(o, &r, sizeof r); pr("_mm512_castsi512_si256", o, (int)sizeof r); }
  return 0;
}
