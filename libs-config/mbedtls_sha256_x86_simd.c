/*
 * SHA-256 acceleration for the native x86_64 builds, in the
 * shape of the library's own Armv8 crypto path:
 * library/sha256.c offers its internal block process to
 * mbedtls_sha256_ssse3_process() when the acceleration
 * dispatcher (libs-config/tinyc_mbedtls_accel.c) allows the
 * SIMD rung and the CPU has SSSE3. This file is the SIMD
 * rung's SHA-256 for x86_64; it is empty unless the target
 * is x86_64 and the compiler provides SSSE3.
 *
 * This file is not part of the vendored library. The
 * bundled build copies it into the library directory of a
 * scratch copy of mbedTLS and compiles it into
 * libmbedcrypto with the crypto group.
 *
 * What is vectorized: the message schedule. The sixteen
 * input words are loaded as four __m128i vectors (one byte
 * shuffle per vector converts the big-endian input). Each
 * later group of four words is computed as one vector: the
 * s0 transform (ROTR 7 / ROTR 18 / SHR 3) applies to the
 * whole W[i-15] group at once with uniform-count lane
 * shifts, and the three remaining schedule terms add in as
 * vectors. The s1 transform of W[i-2] stays scalar, word by
 * word: its inputs for the group's last two words are the
 * group's own first two words, a recurrence inside the
 * group that a lane-parallel form cannot express. The 64
 * rounds stay scalar: each round consumes the previous
 * round's two outputs, a strict dependency chain with no
 * lane-parallel form. Wider vectors do not change either
 * point for a single message: the blocks of one message
 * chain (each block's input state is the previous block's
 * output), so the multi-block-parallel AVX2 form, which
 * needs independent messages, has nothing to engage here.
 * Both points are deliberate and stated here rather than
 * hidden behind a vectorized entry point.
 */

#include "common.h"

#if (defined(MBEDTLS_SHA256_C) || defined(MBEDTLS_SHA224_C)) && \
    defined(MBEDTLS_TINYC_ACCEL_NATIVE) && \
    defined(__x86_64__) && defined(__SSSE3__) && !defined(__TINYC__)

#include <string.h>
#include <emmintrin.h>
#include <tmmintrin.h>

#include "mbedtls/sha256.h"
#include "mbedtls/platform_util.h"

static const uint32_t sha256_x86_k[64] =
{
    0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5,
    0x3956C25B, 0x59F111F1, 0x923F82A4, 0xAB1C5ED5,
    0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3,
    0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174,
    0xE49B69C1, 0xEFBE4786, 0x0FC19DC6, 0x240CA1CC,
    0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA,
    0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7,
    0xC6E00BF3, 0xD5A79147, 0x06CA6351, 0x14292967,
    0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13,
    0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85,
    0xA2BFE8A1, 0xA81A664B, 0xC24B8B70, 0xC76C51A3,
    0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070,
    0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5,
    0x391C0CB3, 0x4ED8AA4A, 0x5B9CCA4F, 0x682E6FF3,
    0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208,
    0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2,
};

#define SHA256_X86_SHR(x, n) (((x) & 0xFFFFFFFFu) >> (n))
#define SHA256_X86_ROTR(x, n) (SHA256_X86_SHR(x, n) | ((x) << (32 - (n))))
#define SHA256_X86_S0(x) (SHA256_X86_ROTR(x, 7) ^ SHA256_X86_ROTR(x, 18) ^ \
                          SHA256_X86_SHR(x, 3))
#define SHA256_X86_S1(x) (SHA256_X86_ROTR(x, 17) ^ SHA256_X86_ROTR(x, 19) ^ \
                          SHA256_X86_SHR(x, 10))
#define SHA256_X86_S2(x) (SHA256_X86_ROTR(x, 2) ^ SHA256_X86_ROTR(x, 13) ^ \
                          SHA256_X86_ROTR(x, 22))
#define SHA256_X86_S3(x) (SHA256_X86_ROTR(x, 6) ^ SHA256_X86_ROTR(x, 11) ^ \
                          SHA256_X86_ROTR(x, 25))
#define SHA256_X86_F0(x, y, z) (((x) & (y)) | ((z) & ((x) | (y))))
#define SHA256_X86_F1(x, y, z) ((z) ^ ((x) & ((y) ^ (z))))

/* A macro, not a function: the lane shifts take immediate
 * counts, and every call site passes a literal. */
#define sha256_x86_rotr(x, n) \
    _mm_or_si128(_mm_srli_epi32((x), (n)), _mm_slli_epi32((x), 32 - (n)))

static __m128i sha256_x86_s0_vec(__m128i x)
{
    return _mm_xor_si128(
        _mm_xor_si128(sha256_x86_rotr(x, 7), sha256_x86_rotr(x, 18)),
        _mm_srli_epi32(x, 3));
}

/* W[i-15] group for the group starting at word 4*g: lanes
 * are W[4g-15 .. 4g-12], drawn from groups g-4 (lanes 1..3)
 * and g-3 (lane 0) - a byte align of the two vectors. */
static __m128i sha256_x86_shifted15(const __m128i *wv, int g)
{
    return _mm_alignr_epi8(wv[g - 3], wv[g - 4], 4);
}

/* W[i-7] group: lanes are W[4g-7 .. 4g-4], drawn from
 * groups g-2 (lanes 1..3) and g-1 (lane 0). */
static __m128i sha256_x86_shifted7(const __m128i *wv, int g)
{
    return _mm_alignr_epi8(wv[g - 1], wv[g - 2], 4);
}

int mbedtls_sha256_ssse3_process(mbedtls_sha256_context *ctx,
                                 const unsigned char data[64])
{
    static const __m128i bswap_mask = {
        0x0405060700010203ULL, 0x0c0d0e0f08090a0bULL
    };
    uint32_t W[64];
    __m128i wv[16];
    uint32_t A[8];
    int i, g;

    for (g = 0; g < 4; g++) {
        wv[g] = _mm_shuffle_epi8(
            _mm_loadu_si128((const __m128i *) (data + 16 * g)),
            bswap_mask);
        _mm_storeu_si128((__m128i *) (W + 4 * g), wv[g]);
    }
    for (g = 4; g < 16; g++) {
        __m128i base = _mm_add_epi32(
            _mm_add_epi32(sha256_x86_s0_vec(sha256_x86_shifted15(wv, g)),
                          sha256_x86_shifted7(wv, g)),
            wv[g - 4]);
        uint32_t b[4];
        _mm_storeu_si128((__m128i *) b, base);
        uint32_t w0 = b[0] + SHA256_X86_S1(W[4 * g - 2]);
        uint32_t w1 = b[1] + SHA256_X86_S1(W[4 * g - 1]);
        uint32_t w2 = b[2] + SHA256_X86_S1(w0);
        uint32_t w3 = b[3] + SHA256_X86_S1(w1);
        wv[g] = _mm_set_epi32((int) w3, (int) w2, (int) w1, (int) w0);
        W[4 * g] = w0; W[4 * g + 1] = w1; W[4 * g + 2] = w2; W[4 * g + 3] = w3;
    }

    for (i = 0; i < 8; i++) {
        A[i] = ctx->state[i];
    }

    for (i = 0; i < 64; i++) {
        uint32_t temp1 = A[7] + SHA256_X86_S3(A[4]) +
                         SHA256_X86_F1(A[4], A[5], A[6]) +
                         sha256_x86_k[i] + W[i];
        uint32_t temp2 = SHA256_X86_S2(A[0]) + SHA256_X86_F0(A[0], A[1], A[2]);
        A[7] = A[6]; A[6] = A[5]; A[5] = A[4];
        A[4] = A[3] + temp1;
        A[3] = A[2]; A[2] = A[1]; A[1] = A[0];
        A[0] = temp1 + temp2;
    }

    for (i = 0; i < 8; i++) {
        ctx->state[i] += A[i];
    }

    mbedtls_platform_zeroize(W, sizeof(W));
    return 0;
}

#endif /* SHA256 && MBEDTLS_TINYC_ACCEL_NATIVE && x86_64 SSSE3 */
