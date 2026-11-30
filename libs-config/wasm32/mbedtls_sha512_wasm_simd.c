/*
 * SHA-512 acceleration for the wasm32 target, in the shape of
 * the library's own A64 crypto path: library/sha512.c
 * dispatches its internal block process to
 * mbedtls_sha512_wasm_process() when MBEDTLS_SHA512_WASM_SIMD
 * is defined for a wasm build. The whole file is inert
 * otherwise. SHA-384 shares this process through the library's
 * own starts/finish code, unchanged (in the shipped wasm
 * configuration SHA-384 stays off, and starts with is384 set
 * keeps the library's -0x7e00 rejection).
 *
 * What is vectorized: the message schedule, in u64x2 pairs.
 * Unlike SHA-256, every schedule term of a pair is already
 * complete when the pair is computed — W[i-2] of a pair is the
 * previous pair — so both transforms (s0 on W[i-15], s1 on
 * W[i-2]) and all three additions run as vector operations:
 * rotations are uniform-count lane shifts and ORs, and the
 * additions are i64x2 adds. The header provides no 64-bit lane
 * extract or splat, and none is needed here: pairs are built
 * with vector literals and read back by storing the pair.
 * The 80 rounds stay scalar: each round consumes the previous
 * round's two outputs, a strict dependency chain with no
 * lane-parallel form. That point is deliberate and stated
 * here rather than hidden behind a vectorized entry point.
 */

#include "common.h"

#if (defined(MBEDTLS_SHA512_C) || defined(MBEDTLS_SHA384_C)) && \
    defined(MBEDTLS_SHA512_WASM_SIMD) && defined(__wasm__)

#include <string.h>
#include <wasm_simd128.h>

#include "mbedtls/sha512.h"
#include "mbedtls/platform_util.h"

static const uint64_t sha512_wasm_k[80] =
{
    0x428A2F98D728AE22ULL, 0x7137449123EF65CDULL,
    0xB5C0FBCFEC4D3B2FULL, 0xE9B5DBA58189DBBCULL,
    0x3956C25BF348B538ULL, 0x59F111F1B605D019ULL,
    0x923F82A4AF194F9BULL, 0xAB1C5ED5DA6D8118ULL,
    0xD807AA98A3030242ULL, 0x12835B0145706FBEULL,
    0x243185BE4EE4B28CULL, 0x550C7DC3D5FFB4E2ULL,
    0x72BE5D74F27B896FULL, 0x80DEB1FE3B1696B1ULL,
    0x9BDC06A725C71235ULL, 0xC19BF174CF692694ULL,
    0xE49B69C19EF14AD2ULL, 0xEFBE4786384F25E3ULL,
    0x0FC19DC68B8CD5B5ULL, 0x240CA1CC77AC9C65ULL,
    0x2DE92C6F592B0275ULL, 0x4A7484AA6EA6E483ULL,
    0x5CB0A9DCBD41FBD4ULL, 0x76F988DA831153B5ULL,
    0x983E5152EE66DFABULL, 0xA831C66D2DB43210ULL,
    0xB00327C898FB213FULL, 0xBF597FC7BEEF0EE4ULL,
    0xC6E00BF33DA88FC2ULL, 0xD5A79147930AA725ULL,
    0x06CA6351E003826FULL, 0x142929670A0E6E70ULL,
    0x27B70A8546D22FFCULL, 0x2E1B21385C26C926ULL,
    0x4D2C6DFC5AC42AEDULL, 0x53380D139D95B3DFULL,
    0x650A73548BAF63DEULL, 0x766A0ABB3C77B2A8ULL,
    0x81C2C92E47EDAEE6ULL, 0x92722C851482353BULL,
    0xA2BFE8A14CF10364ULL, 0xA81A664BBC423001ULL,
    0xC24B8B70D0F89791ULL, 0xC76C51A30654BE30ULL,
    0xD192E819D6EF5218ULL, 0xD69906245565A910ULL,
    0xF40E35855771202AULL, 0x106AA07032BBD1B8ULL,
    0x19A4C116B8D2D0C8ULL, 0x1E376C085141AB53ULL,
    0x2748774CDF8EEB99ULL, 0x34B0BCB5E19B48A8ULL,
    0x391C0CB3C5C95A63ULL, 0x4ED8AA4AE3418ACBULL,
    0x5B9CCA4F7763E373ULL, 0x682E6FF3D6B2B8A3ULL,
    0x748F82EE5DEFB2FCULL, 0x78A5636F43172F60ULL,
    0x84C87814A1F0AB72ULL, 0x8CC702081A6439ECULL,
    0x90BEFFFA23631E28ULL, 0xA4506CEBDE82BDE9ULL,
    0xBEF9A3F7B2C67915ULL, 0xC67178F2E372532BULL,
    0xCA273ECEEA26619CULL, 0xD186B8C721C0C207ULL,
    0xEADA7DD6CDE0EB1EULL, 0xF57D4F7FEE6ED178ULL,
    0x06F067AA72176FBAULL, 0x0A637DC5A2C898A6ULL,
    0x113F9804BEF90DAEULL, 0x1B710B35131C471BULL,
    0x28DB77F523047D84ULL, 0x32CAAB7B40C72493ULL,
    0x3C9EBE0A15C9BEBCULL, 0x431D67C49C100D4CULL,
    0x4CC5D4BECB3E42B6ULL, 0x597F299CFC657E2AULL,
    0x5FCB6FAB3AD6FAECULL, 0x6C44198C4A475817ULL,
};

#define SHA512_WASM_SHR(x, n) ((x) >> (n))
#define SHA512_WASM_ROTR(x, n) (SHA512_WASM_SHR((x), (n)) | ((x) << (64 - (n))))
#define SHA512_WASM_S0(x) (SHA512_WASM_ROTR(x, 1) ^ SHA512_WASM_ROTR(x, 8) ^ \
                           SHA512_WASM_SHR(x, 7))
#define SHA512_WASM_S1(x) (SHA512_WASM_ROTR(x, 19) ^ SHA512_WASM_ROTR(x, 61) ^ \
                           SHA512_WASM_SHR(x, 6))
#define SHA512_WASM_S2(x) (SHA512_WASM_ROTR(x, 28) ^ SHA512_WASM_ROTR(x, 34) ^ \
                           SHA512_WASM_ROTR(x, 39))
#define SHA512_WASM_S3(x) (SHA512_WASM_ROTR(x, 14) ^ SHA512_WASM_ROTR(x, 18) ^ \
                           SHA512_WASM_ROTR(x, 41))
#define SHA512_WASM_F0(x, y, z) (((x) & (y)) | ((z) & ((x) | (y))))
#define SHA512_WASM_F1(x, y, z) ((z) ^ ((x) & ((y) ^ (z))))

static v128_t sha512_wasm_rotr(v128_t x, int n)
{
    return wasm_v128_or(wasm_i64x2_shr_u(x, n), wasm_i64x2_shl(x, 64 - n));
}

static v128_t sha512_wasm_s0_vec(v128_t x)
{
    return wasm_v128_xor(
        wasm_v128_xor(sha512_wasm_rotr(x, 1), sha512_wasm_rotr(x, 8)),
        wasm_i64x2_shr_u(x, 7));
}

static v128_t sha512_wasm_s1_vec(v128_t x)
{
    return wasm_v128_xor(
        wasm_v128_xor(sha512_wasm_rotr(x, 19), sha512_wasm_rotr(x, 61)),
        wasm_i64x2_shr_u(x, 6));
}

/* Pair terms with an odd word offset: lane 0 of the result is
 * lane 1 of a, lane 1 is lane 0 of b. */
static v128_t sha512_wasm_odd_pair(v128_t a, v128_t b)
{
    return wasm_i8x16_shuffle(a, b,
                              8, 9, 10, 11, 12, 13, 14, 15,
                              16, 17, 18, 19, 20, 21, 22, 23);
}

int mbedtls_sha512_wasm_process(mbedtls_sha512_context *ctx,
                                const unsigned char data[128])
{
    uint64_t W[80];
    v128_t wv[40];
    uint64_t A[8];
    int i, g;

    for (i = 0; i < 16; i++) {
        W[i] = MBEDTLS_GET_UINT64_BE(data, i << 3);
    }
    for (g = 0; g < 8; g++) {
        wv[g] = (v128_t) (__wasm_u64x2) { W[2 * g], W[2 * g + 1] };
    }
    for (g = 8; g < 40; g++) {
        v128_t w = wasm_i64x2_add(
            wasm_i64x2_add(
                sha512_wasm_s1_vec(wv[g - 1]),
                sha512_wasm_odd_pair(wv[g - 4], wv[g - 3])),
            wasm_i64x2_add(
                sha512_wasm_s0_vec(sha512_wasm_odd_pair(wv[g - 8], wv[g - 7])),
                wv[g - 8]));
        wv[g] = w;
        uint64_t pair[2];
        wasm_v128_store((unsigned char *) pair, w);
        W[2 * g] = pair[0];
        W[2 * g + 1] = pair[1];
    }

    for (i = 0; i < 8; i++) {
        A[i] = ctx->state[i];
    }

    for (i = 0; i < 80; i++) {
        uint64_t temp1 = A[7] + SHA512_WASM_S3(A[4]) +
                         SHA512_WASM_F1(A[4], A[5], A[6]) +
                         sha512_wasm_k[i] + W[i];
        uint64_t temp2 = SHA512_WASM_S2(A[0]) + SHA512_WASM_F0(A[0], A[1], A[2]);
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

#endif /* MBEDTLS_SHA512_C && MBEDTLS_SHA512_WASM_SIMD && __wasm__ */
