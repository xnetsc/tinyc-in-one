/*
 * Acceleration tier selection and dispatch for the wasm32
 * mbedTLS side units. This file is not part of the vendored
 * library: the wasm unit build copies it into the scratch
 * library tree and compiles it into both unit variants with
 * MBEDTLS_TINYC_ACCEL defined. The merged variant also
 * defines TINYC_ACCEL_HAVE_SIMD and compiles the v128
 * sources in this directory; the portable variant does not,
 * so its dispatches always fall through to the library's
 * portable code.
 *
 * The dispatch points in aes.c / sha256.c / sha512.c (see
 * libs-config/patches/mbedtls-wasm-simd.patch) consult this
 * file on every block operation. The state is per module
 * instance, matching the native build's per-process state:
 * the pinned mode (default auto), a used latch set by the
 * first dispatched operation, and the rung the most recent
 * dispatch took — the last is exposed to tests through
 * tinyc_mbedtls_accel_executed_path() (0 = none yet,
 * 1 = simd, 2 = soft), which is deliberately not declared
 * in the public header.
 */

#include "common.h"

#if defined(MBEDTLS_TINYC_ACCEL) && defined(__wasm__)

#include <string.h>
#include <stdint.h>

#include "mbedtls/aes.h"
#include "mbedtls/sha256.h"
#include "mbedtls/sha512.h"
#include "tinyc_mbedtls_accel.h"

#define TINYC_ACCEL_MODE_AUTO 0
#define TINYC_ACCEL_MODE_SIMD 1
#define TINYC_ACCEL_MODE_SOFT 2

static int tinyc_accel_mode = TINYC_ACCEL_MODE_AUTO;
static int tinyc_accel_used = 0;
static int tinyc_accel_last_path = 0;

#if defined(TINYC_ACCEL_HAVE_SIMD)
int mbedtls_aes_wasm_crypt_ecb(mbedtls_aes_context *ctx, int mode,
                               const unsigned char input[16],
                               unsigned char output[16]);
int mbedtls_sha256_wasm_process(mbedtls_sha256_context *ctx,
                                const unsigned char data[64]);
int mbedtls_sha512_wasm_process(mbedtls_sha512_context *ctx,
                                const unsigned char data[128]);
uint32_t mbedtls_aes_wasm_subword(uint32_t word);
uint32_t mbedtls_aes_wasm_subword_norot(uint32_t word);
#endif

/* Record a dispatched operation and decide its rung. */
static int tinyc_accel_want_simd(void)
{
    tinyc_accel_used = 1;
#if defined(TINYC_ACCEL_HAVE_SIMD)
    if (tinyc_accel_mode != TINYC_ACCEL_MODE_SOFT) {
        tinyc_accel_last_path = 1;
        return 1;
    }
#endif
    tinyc_accel_last_path = 2;
    return 0;
}

int tinyc_mbedtls_set_accel(const char *mode)
{
    if (tinyc_accel_used) {
        return TINYC_ACCEL_ERR_TOO_LATE;
    }
    if (mode == NULL) {
        return TINYC_ACCEL_ERR_UNKNOWN_MODE;
    }
    if (!strcmp(mode, "auto")) {
        tinyc_accel_mode = TINYC_ACCEL_MODE_AUTO;
        return 0;
    }
    if (!strcmp(mode, "soft")) {
        tinyc_accel_mode = TINYC_ACCEL_MODE_SOFT;
        return 0;
    }
    if (!strcmp(mode, "simd")) {
#if defined(TINYC_ACCEL_HAVE_SIMD)
        tinyc_accel_mode = TINYC_ACCEL_MODE_SIMD;
        return 0;
#else
        return TINYC_ACCEL_ERR_UNAVAILABLE;
#endif
    }
    if (!strcmp(mode, "hw")) {
        /* WebAssembly has no dedicated crypto instructions:
           the hw rung does not exist on this platform. */
        return TINYC_ACCEL_ERR_UNAVAILABLE;
    }
    return TINYC_ACCEL_ERR_UNKNOWN_MODE;
}

int tinyc_mbedtls_accel_executed_path(void)
{
    return tinyc_accel_last_path;
}

/* The dispatch offers. Each returns 1 when it performed the
   operation (its mbedTLS return code is in *rc) and 0 when
   the caller should run the library's portable body. */

int tinyc_accel_aes_ecb(mbedtls_aes_context *ctx, int mode,
                        const unsigned char input[16],
                        unsigned char output[16], int *rc)
{
    if (!tinyc_accel_want_simd()) {
        return 0;
    }
#if defined(TINYC_ACCEL_HAVE_SIMD)
    *rc = mbedtls_aes_wasm_crypt_ecb(ctx, mode, input, output);
    return 1;
#else
    (void) ctx; (void) mode; (void) input; (void) output; (void) rc;
    return 0;
#endif
}

int tinyc_accel_sha256_process(mbedtls_sha256_context *ctx,
                               const unsigned char data[64], int *rc)
{
    if (!tinyc_accel_want_simd()) {
        return 0;
    }
#if defined(TINYC_ACCEL_HAVE_SIMD)
    *rc = mbedtls_sha256_wasm_process(ctx, data);
    return 1;
#else
    (void) ctx; (void) data; (void) rc;
    return 0;
#endif
}

int tinyc_accel_sha512_process(mbedtls_sha512_context *ctx,
                               const unsigned char data[128], int *rc)
{
    if (!tinyc_accel_want_simd()) {
        return 0;
    }
#if defined(TINYC_ACCEL_HAVE_SIMD)
    *rc = mbedtls_sha512_wasm_process(ctx, data);
    return 1;
#else
    (void) ctx; (void) data; (void) rc;
    return 0;
#endif
}

/* The key schedule's SubWord step, in its rotated and
   unrotated forms; fsb is the library's S-box table. */

uint32_t tinyc_accel_subword_rot(uint32_t word, const unsigned char *fsb)
{
    if (tinyc_accel_want_simd()) {
#if defined(TINYC_ACCEL_HAVE_SIMD)
        return mbedtls_aes_wasm_subword(word);
#endif
    }
    return ((uint32_t) fsb[(word >> 8) & 0xff]) ^
           ((uint32_t) fsb[(word >> 16) & 0xff] << 8) ^
           ((uint32_t) fsb[(word >> 24) & 0xff] << 16) ^
           ((uint32_t) fsb[word & 0xff] << 24);
}

uint32_t tinyc_accel_subword(uint32_t word, const unsigned char *fsb)
{
    if (tinyc_accel_want_simd()) {
#if defined(TINYC_ACCEL_HAVE_SIMD)
        return mbedtls_aes_wasm_subword_norot(word);
#endif
    }
    return ((uint32_t) fsb[word & 0xff]) ^
           ((uint32_t) fsb[(word >> 8) & 0xff] << 8) ^
           ((uint32_t) fsb[(word >> 16) & 0xff] << 16) ^
           ((uint32_t) fsb[(word >> 24) & 0xff] << 24);
}

#endif /* MBEDTLS_TINYC_ACCEL && __wasm__ */
