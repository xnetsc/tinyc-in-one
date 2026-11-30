/*
 * AES acceleration for the wasm32 target: the block cipher core
 * on v128, in the shape of the library's own aesni/aesce paths.
 *
 * This file is not part of the vendored library. The bundled
 * build copies it into the library directory of a scratch copy
 * of mbedTLS when it builds the wasm32 side unit with
 * MBEDTLS_AES_WASM_SIMD defined; library/aes.c then dispatches
 * mbedtls_aes_crypt_ecb() to mbedtls_aes_wasm_crypt_ecb() and
 * routes the key schedule's SubWord step through
 * mbedtls_aes_wasm_subword(). The cipher modes in aes.c call
 * the ECB entry point per block, so CBC, CFB128, CFB8, OFB and
 * CTR use this core at the same per-block granularity as the
 * aesni/aesce paths. The whole file is inert unless
 * MBEDTLS_AES_WASM_SIMD is defined for a wasm build.
 *
 * The state is one v128 holding the four state columns as
 * little-endian 32-bit lanes, the layout mbedtls_aes_context
 * round keys already use. SubBytes is a swizzle gather: the
 * 256-entry S-box is sixteen 16-byte chunks, and each output
 * byte selects its chunk by the input byte's high nibble.
 * ShiftRows is one byte shuffle. MixColumns works on all four
 * columns at once with 32-bit lane arithmetic: a byte rotation
 * inside a lane is a pair of lane shifts, and the GF(2^8)
 * doubling of every byte in a lane is a shift, a mask and a
 * conditional reduction, again per lane. The inverse cipher
 * follows the library's own key layout: the decryption round
 * keys past the first are stored already passed through
 * InvMixColumns, so a round here is InvShiftRows/InvSubBytes,
 * InvMixColumns, then the stored key (InvMixColumns is linear,
 * so InvMix(state ^ key) equals InvMix(state) ^ stored key).
 */

#include "common.h"

#if defined(MBEDTLS_AES_C) && defined(MBEDTLS_AES_WASM_SIMD) && defined(__wasm__)

#include <string.h>
#include <wasm_simd128.h>

#include "mbedtls/aes.h"
#include "mbedtls/platform_util.h"

static const unsigned char aes_wasm_fsb[256] =
{
    0x63, 0x7C, 0x77, 0x7B, 0xF2, 0x6B, 0x6F, 0xC5,
    0x30, 0x01, 0x67, 0x2B, 0xFE, 0xD7, 0xAB, 0x76,
    0xCA, 0x82, 0xC9, 0x7D, 0xFA, 0x59, 0x47, 0xF0,
    0xAD, 0xD4, 0xA2, 0xAF, 0x9C, 0xA4, 0x72, 0xC0,
    0xB7, 0xFD, 0x93, 0x26, 0x36, 0x3F, 0xF7, 0xCC,
    0x34, 0xA5, 0xE5, 0xF1, 0x71, 0xD8, 0x31, 0x15,
    0x04, 0xC7, 0x23, 0xC3, 0x18, 0x96, 0x05, 0x9A,
    0x07, 0x12, 0x80, 0xE2, 0xEB, 0x27, 0xB2, 0x75,
    0x09, 0x83, 0x2C, 0x1A, 0x1B, 0x6E, 0x5A, 0xA0,
    0x52, 0x3B, 0xD6, 0xB3, 0x29, 0xE3, 0x2F, 0x84,
    0x53, 0xD1, 0x00, 0xED, 0x20, 0xFC, 0xB1, 0x5B,
    0x6A, 0xCB, 0xBE, 0x39, 0x4A, 0x4C, 0x58, 0xCF,
    0xD0, 0xEF, 0xAA, 0xFB, 0x43, 0x4D, 0x33, 0x85,
    0x45, 0xF9, 0x02, 0x7F, 0x50, 0x3C, 0x9F, 0xA8,
    0x51, 0xA3, 0x40, 0x8F, 0x92, 0x9D, 0x38, 0xF5,
    0xBC, 0xB6, 0xDA, 0x21, 0x10, 0xFF, 0xF3, 0xD2,
    0xCD, 0x0C, 0x13, 0xEC, 0x5F, 0x97, 0x44, 0x17,
    0xC4, 0xA7, 0x7E, 0x3D, 0x64, 0x5D, 0x19, 0x73,
    0x60, 0x81, 0x4F, 0xDC, 0x22, 0x2A, 0x90, 0x88,
    0x46, 0xEE, 0xB8, 0x14, 0xDE, 0x5E, 0x0B, 0xDB,
    0xE0, 0x32, 0x3A, 0x0A, 0x49, 0x06, 0x24, 0x5C,
    0xC2, 0xD3, 0xAC, 0x62, 0x91, 0x95, 0xE4, 0x79,
    0xE7, 0xC8, 0x37, 0x6D, 0x8D, 0xD5, 0x4E, 0xA9,
    0x6C, 0x56, 0xF4, 0xEA, 0x65, 0x7A, 0xAE, 0x08,
    0xBA, 0x78, 0x25, 0x2E, 0x1C, 0xA6, 0xB4, 0xC6,
    0xE8, 0xDD, 0x74, 0x1F, 0x4B, 0xBD, 0x8B, 0x8A,
    0x70, 0x3E, 0xB5, 0x66, 0x48, 0x03, 0xF6, 0x0E,
    0x61, 0x35, 0x57, 0xB9, 0x86, 0xC1, 0x1D, 0x9E,
    0xE1, 0xF8, 0x98, 0x11, 0x69, 0xD9, 0x8E, 0x94,
    0x9B, 0x1E, 0x87, 0xE9, 0xCE, 0x55, 0x28, 0xDF,
    0x8C, 0xA1, 0x89, 0x0D, 0xBF, 0xE6, 0x42, 0x68,
    0x41, 0x99, 0x2D, 0x0F, 0xB0, 0x54, 0xBB, 0x16,
};

static const unsigned char aes_wasm_rsb[256] =
{
    0x52, 0x09, 0x6A, 0xD5, 0x30, 0x36, 0xA5, 0x38,
    0xBF, 0x40, 0xA3, 0x9E, 0x81, 0xF3, 0xD7, 0xFB,
    0x7C, 0xE3, 0x39, 0x82, 0x9B, 0x2F, 0xFF, 0x87,
    0x34, 0x8E, 0x43, 0x44, 0xC4, 0xDE, 0xE9, 0xCB,
    0x54, 0x7B, 0x94, 0x32, 0xA6, 0xC2, 0x23, 0x3D,
    0xEE, 0x4C, 0x95, 0x0B, 0x42, 0xFA, 0xC3, 0x4E,
    0x08, 0x2E, 0xA1, 0x66, 0x28, 0xD9, 0x24, 0xB2,
    0x76, 0x5B, 0xA2, 0x49, 0x6D, 0x8B, 0xD1, 0x25,
    0x72, 0xF8, 0xF6, 0x64, 0x86, 0x68, 0x98, 0x16,
    0xD4, 0xA4, 0x5C, 0xCC, 0x5D, 0x65, 0xB6, 0x92,
    0x6C, 0x70, 0x48, 0x50, 0xFD, 0xED, 0xB9, 0xDA,
    0x5E, 0x15, 0x46, 0x57, 0xA7, 0x8D, 0x9D, 0x84,
    0x90, 0xD8, 0xAB, 0x00, 0x8C, 0xBC, 0xD3, 0x0A,
    0xF7, 0xE4, 0x58, 0x05, 0xB8, 0xB3, 0x45, 0x06,
    0xD0, 0x2C, 0x1E, 0x8F, 0xCA, 0x3F, 0x0F, 0x02,
    0xC1, 0xAF, 0xBD, 0x03, 0x01, 0x13, 0x8A, 0x6B,
    0x3A, 0x91, 0x11, 0x41, 0x4F, 0x67, 0xDC, 0xEA,
    0x97, 0xF2, 0xCF, 0xCE, 0xF0, 0xB4, 0xE6, 0x73,
    0x96, 0xAC, 0x74, 0x22, 0xE7, 0xAD, 0x35, 0x85,
    0xE2, 0xF9, 0x37, 0xE8, 0x1C, 0x75, 0xDF, 0x6E,
    0x47, 0xF1, 0x1A, 0x71, 0x1D, 0x29, 0xC5, 0x89,
    0x6F, 0xB7, 0x62, 0x0E, 0xAA, 0x18, 0xBE, 0x1B,
    0xFC, 0x56, 0x3E, 0x4B, 0xC6, 0xD2, 0x79, 0x20,
    0x9A, 0xDB, 0xC0, 0xFE, 0x78, 0xCD, 0x5A, 0xF4,
    0x1F, 0xDD, 0xA8, 0x33, 0x88, 0x07, 0xC7, 0x31,
    0xB1, 0x12, 0x10, 0x59, 0x27, 0x80, 0xEC, 0x5F,
    0x60, 0x51, 0x7F, 0xA9, 0x19, 0xB5, 0x4A, 0x0D,
    0x2D, 0xE5, 0x7A, 0x9F, 0x93, 0xC9, 0x9C, 0xEF,
    0xA0, 0xE0, 0x3B, 0x4D, 0xAE, 0x2A, 0xF5, 0xB0,
    0xC8, 0xEB, 0xBB, 0x3C, 0x83, 0x53, 0x99, 0x61,
    0x17, 0x2B, 0x04, 0x7E, 0xBA, 0x77, 0xD6, 0x26,
    0xE1, 0x69, 0x14, 0x63, 0x55, 0x21, 0x0C, 0x7D,
};

/* One 16-byte S-box chunk per high nibble, as vectors. */
static v128_t aes_wasm_sbox_chunk(const unsigned char *box, int hi)
{
    return wasm_v128_load(box + hi * 16);
}

static v128_t aes_wasm_subbytes(v128_t x, const unsigned char *box)
{
    v128_t idx = x;
    v128_t hi = wasm_i8x16_shr_u(idx, 4);
    v128_t lo = wasm_v128_and(idx, wasm_i8x16_splat(0x0f));
    v128_t out = wasm_v128_zero();
    for (int n = 0; n < 16; n++) {
        v128_t gathered = wasm_i8x16_swizzle(aes_wasm_sbox_chunk(box, n), lo);
        v128_t mask = wasm_i8x16_eq(hi, wasm_i8x16_splat((signed char) n));
        out = wasm_v128_or(out, wasm_v128_and(gathered, mask));
    }
    return out;
}

/* SubWord with the preceding RotWord, the key schedule form:
 * FSb on the rotated word, byte 0 of the result from byte 1 of
 * the input, and so on. The four bytes go through the same
 * vector S-box as a block, in a splat-free 4-byte lane. */
uint32_t mbedtls_aes_wasm_subword(uint32_t word)
{
    v128_t v = wasm_i32x4_const((int) word, 0, 0, 0);
    v128_t s = aes_wasm_subbytes(v, aes_wasm_fsb);
    uint32_t b = (uint32_t) wasm_i32x4_extract_lane(s, 0);
    /* s now holds S-box(word bytes 0..3) in lane 0; rotate the
     * byte order to match SubWord(RotWord(word)). */
    return (b >> 8) | (b << 24);
}

/* SubWord without rotation, the AES-256 key schedule form. */
uint32_t mbedtls_aes_wasm_subword_norot(uint32_t word)
{
    v128_t v = wasm_i32x4_const((int) word, 0, 0, 0);
    v128_t s = aes_wasm_subbytes(v, aes_wasm_fsb);
    return (uint32_t) wasm_i32x4_extract_lane(s, 0);
}

/* Byte rotations inside each 32-bit lane. */
static v128_t aes_wasm_rotl8(v128_t x)
{
    return wasm_v128_or(wasm_i32x4_shl(x, 8), wasm_i32x4_shr_u(x, 24));
}
static v128_t aes_wasm_rotl16(v128_t x)
{
    return wasm_v128_or(wasm_i32x4_shl(x, 16), wasm_i32x4_shr_u(x, 16));
}
static v128_t aes_wasm_rotl24(v128_t x)
{
    return wasm_v128_or(wasm_i32x4_shl(x, 24), wasm_i32x4_shr_u(x, 8));
}

/* Multiply every byte of every lane by x in GF(2^8). */
static v128_t aes_wasm_xtime(v128_t x)
{
    v128_t shifted = wasm_i32x4_shl(x, 1);
    v128_t masked = wasm_v128_and(shifted, wasm_i32x4_splat(0xfefefefe));
    v128_t flags = wasm_v128_and(wasm_i32x4_shr_u(x, 7),
                                 wasm_i32x4_splat(0x01010101));
    v128_t reduced = wasm_i32x4_mul(flags, wasm_i32x4_splat(0x1b));
    return wasm_v128_xor(masked, (v128_t) reduced);
}

static v128_t aes_wasm_gmul(v128_t x, int coef)
{
    v128_t out = wasm_v128_zero();
    v128_t cur = x;
    while (coef) {
        if (coef & 1) {
            out = wasm_v128_xor(out, cur);
        }
        cur = aes_wasm_xtime(cur);
        coef >>= 1;
    }
    return out;
}

static v128_t aes_wasm_mix_columns(v128_t x)
{
    v128_t x2 = aes_wasm_xtime(x);
    v128_t x3 = wasm_v128_xor(x2, x);
    return wasm_v128_xor(
        wasm_v128_xor(x2, aes_wasm_rotl24(x3)),
        wasm_v128_xor(aes_wasm_rotl16(x), aes_wasm_rotl8(x)));
}

static v128_t aes_wasm_inv_mix_columns(v128_t x)
{
    return wasm_v128_xor(
        wasm_v128_xor(aes_wasm_gmul(x, 14), aes_wasm_gmul(aes_wasm_rotl24(x), 11)),
        wasm_v128_xor(aes_wasm_gmul(aes_wasm_rotl16(x), 13),
                      aes_wasm_gmul(aes_wasm_rotl8(x), 9)));
}

static v128_t aes_wasm_shift_rows(v128_t x)
{
    return wasm_i8x16_shuffle(x, x,
                              0, 5, 10, 15, 4, 9, 14, 3,
                              8, 13, 2, 7, 12, 1, 6, 11);
}

static v128_t aes_wasm_inv_shift_rows(v128_t x)
{
    return wasm_i8x16_shuffle(x, x,
                              0, 13, 10, 7, 4, 1, 14, 11,
                              8, 5, 2, 15, 12, 9, 6, 3);
}

static v128_t aes_wasm_rk(const uint32_t *rk, int round)
{
    return wasm_v128_load((const unsigned char *) (rk + round * 4));
}

int mbedtls_aes_wasm_crypt_ecb(mbedtls_aes_context *ctx,
                               int mode,
                               const unsigned char input[16],
                               unsigned char output[16])
{
    const uint32_t *rk = ctx->buf + ctx->rk_offset;
    const int nr = ctx->nr;
    unsigned char block[16];
    memcpy(block, input, 16);
    v128_t x = wasm_v128_load(block);

    if (mode == MBEDTLS_AES_ENCRYPT) {
        x = wasm_v128_xor(x, aes_wasm_rk(rk, 0));
        for (int i = 1; i < nr; i++) {
            x = aes_wasm_subbytes(x, aes_wasm_fsb);
            x = aes_wasm_shift_rows(x);
            x = aes_wasm_mix_columns(x);
            x = wasm_v128_xor(x, aes_wasm_rk(rk, i));
        }
        x = aes_wasm_subbytes(x, aes_wasm_fsb);
        x = aes_wasm_shift_rows(x);
        x = wasm_v128_xor(x, aes_wasm_rk(rk, nr));
    } else {
        x = wasm_v128_xor(x, aes_wasm_rk(rk, 0));
        for (int i = 1; i < nr; i++) {
            x = aes_wasm_inv_shift_rows(x);
            x = aes_wasm_subbytes(x, aes_wasm_rsb);
            x = aes_wasm_inv_mix_columns(x);
            x = wasm_v128_xor(x, aes_wasm_rk(rk, i));
        }
        x = aes_wasm_inv_shift_rows(x);
        x = aes_wasm_subbytes(x, aes_wasm_rsb);
        x = wasm_v128_xor(x, aes_wasm_rk(rk, nr));
    }

    wasm_v128_store(block, x);
    memcpy(output, block, 16);
    mbedtls_platform_zeroize(block, sizeof(block));
    return 0;
}

#endif /* MBEDTLS_AES_C && MBEDTLS_AES_WASM_SIMD && __wasm__ */
