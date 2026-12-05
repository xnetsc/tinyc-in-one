/* A user translation unit in the shape of a crypto library's
   AES-NI module (the mbedTLS aesni.c pattern): a runtime CPUID
   check guards block functions written directly on the
   intrinsics.  Compiled and run by run_crypto_tests.sh. */
#include <immintrin.h>
#include <stdio.h>
#include <string.h>

static int have_aesni(void)
{
    unsigned eax, ebx, ecx, edx;
    __asm__ __volatile__("cpuid"
                         : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                         : "a"(1));
    return (ecx >> 25) & 1; /* ECX bit 25: AES-NI */
}

static __m128i key_step(__m128i k, __m128i assist)
{
    assist = _mm_shuffle_epi32(assist, 0xff);
    k = _mm_xor_si128(k, _mm_slli_si128(k, 4));
    k = _mm_xor_si128(k, _mm_slli_si128(k, 4));
    k = _mm_xor_si128(k, _mm_slli_si128(k, 4));
    return _mm_xor_si128(k, assist);
}

static void aesni_setkey_enc(const unsigned char *key, __m128i *rk)
{
    rk[0] = _mm_loadu_si128((const __m128i *)key);
#define STEP(i, rc) \
    rk[i] = key_step(rk[i - 1], _mm_aeskeygenassist_si128(rk[i - 1], rc))
    STEP(1, 0x01);
    STEP(2, 0x02);
    STEP(3, 0x04);
    STEP(4, 0x08);
    STEP(5, 0x10);
    STEP(6, 0x20);
    STEP(7, 0x40);
    STEP(8, 0x80);
    STEP(9, 0x1b);
    STEP(10, 0x36);
#undef STEP
}

static void aesni_encrypt(const __m128i *rk,
                          const unsigned char in[16],
                          unsigned char out[16])
{
    __m128i s = _mm_xor_si128(_mm_loadu_si128((const __m128i *)in),
                              rk[0]);
    for (int i = 1; i < 10; i++)
        s = _mm_aesenc_si128(s, rk[i]);
    s = _mm_aesenclast_si128(s, rk[10]);
    _mm_storeu_si128((__m128i *)out, s);
}

int main(void)
{
    static const unsigned char key[16] = {
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
        0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f
    };
    static const unsigned char pt[16] = {
        0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
        0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff
    };
    static const unsigned char want[16] = {
        0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30,
        0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a
    };
    __m128i rk[11];
    unsigned char out[16];

    if (!have_aesni()) {
        printf("aesni user TU: host has no AES-NI, runtime leg "
               "skipped\n");
        return 0;
    }
    aesni_setkey_enc(key, rk);
    aesni_encrypt(rk, pt, out);
    if (memcmp(out, want, 16)) {
        printf("aesni user TU: FAIL (ciphertext mismatch)\n");
        return 1;
    }
    printf("aesni user TU: PASS\n");
    return 0;
}
