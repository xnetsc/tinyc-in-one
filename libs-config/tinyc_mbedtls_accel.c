/*
 * Acceleration tier selection for the bundled mbedTLS in
 * the native builds. This file is not part of the vendored
 * library: tools/build_default_libs.sh copies it into the
 * scratch library tree and compiles it into libmbedcrypto
 * with MBEDTLS_TINYC_ACCEL_NATIVE defined, together with
 * the dispatch-point patch in
 * libs-config/patches/mbedtls-native-accel.patch.
 *
 * The ladder on the native targets has two rungs today:
 * the dedicated-instruction paths the library itself
 * carries (AES-NI on x86_64, the ARMv8 crypto extensions
 * on Aarch64 Linux/Android) and the portable C code. No
 * SIMD rung exists in the native builds yet, so "simd"
 * answers TINYC_ACCEL_ERR_UNAVAILABLE. The state is per
 * process: the pinned mode (default auto), a used latch
 * set by the first dispatched operation, and the rung the
 * most recent dispatch took — the last is exposed to
 * tests through tinyc_mbedtls_accel_executed_path()
 * (0 = none yet, 1 = simd, 2 = soft, 3 = hw; the simd and
 * soft numbers are the wasm dispatcher's, hw is the rung
 * only the native builds have), which is deliberately not
 * declared in the public header.
 *
 * The library's own CPU probes are the dispatch: the
 * patch makes mbedtls_aesni_has_support(),
 * mbedtls_aesce_has_support_impl() and the A64 SHA
 * dispatch conditions consult tinyc_accel_hw_allowed(),
 * so a pinned "soft" turns every accelerated entry point
 * (AES, GCM, SHA) to the portable code at once. The
 * setter validates "hw" against the same probes with the
 * mode gate bypassed, so re-pinning before first use
 * reads the raw detection.
 */

#include "common.h"

#if defined(MBEDTLS_TINYC_ACCEL_NATIVE)

#include <string.h>

#include "tinyc_mbedtls_accel.h"

#if defined(MBEDTLS_AESNI_C)
#include "aesni.h"
#endif
#if defined(MBEDTLS_AESCE_C)
#include "aesce.h"
#endif

#define TINYC_ACCEL_MODE_AUTO 0
#define TINYC_ACCEL_MODE_SIMD 1
#define TINYC_ACCEL_MODE_SOFT 2
#define TINYC_ACCEL_MODE_HW   3

#define TINYC_ACCEL_PATH_SIMD 1
#define TINYC_ACCEL_PATH_SOFT 2
#define TINYC_ACCEL_PATH_HW   3

static int tinyc_accel_mode = TINYC_ACCEL_MODE_AUTO;
static int tinyc_accel_used = 0;
static int tinyc_accel_last_path = 0;

/* Nonzero while the setter probes the CPU for its "hw"
 * availability check: the library probes answer with the
 * raw detection while it is set. */
int tinyc_accel_probe_bypass = 0;

int tinyc_accel_hw_allowed(void)
{
    return tinyc_accel_mode != TINYC_ACCEL_MODE_SOFT;
}

/* Record a dispatched operation and the rung it took. */
void tinyc_accel_note(int path)
{
    tinyc_accel_used = 1;
    tinyc_accel_last_path = path;
}

/* Whether the dedicated-instruction rung exists in this
 * build and on this CPU, by the library's own detection.
 * The rung is carried by the AES path: AES-NI where
 * MBEDTLS_AESNI_C is compiled in, the ARMv8 crypto
 * extensions where MBEDTLS_AESCE_C is (the A64 SHA paths
 * are enabled in the same configurations and are gated
 * by the same mode); a build with neither (riscv64,
 * arm64-apple-darwin) has no hw rung to pin. */
static int tinyc_accel_hw_available(void)
{
    int ok = 0;

    tinyc_accel_probe_bypass = 1;
#if defined(MBEDTLS_AESNI_C) && defined(MBEDTLS_AESNI_HAVE_CODE)
    ok = mbedtls_aesni_has_support(MBEDTLS_AESNI_AES);
#elif defined(MBEDTLS_AESCE_C) && defined(__aarch64__) && \
    defined(__linux__) && !defined(MBEDTLS_AES_USE_HARDWARE_ONLY)
    /* The family configurations enable MBEDTLS_AESCE_C per
     * family, not per architecture: on a non-Aarch64 target
     * of an Aarch64-capable family (riscv64-linux-gnu)
     * aesce.c compiles empty and the probe does not exist,
     * so the architecture is part of the condition. */
    ok = mbedtls_aesce_has_support_impl();
#endif
    tinyc_accel_probe_bypass = 0;
    return ok;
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
        if (!tinyc_accel_hw_available()) {
            return TINYC_ACCEL_ERR_UNAVAILABLE;
        }
        tinyc_accel_mode = TINYC_ACCEL_MODE_HW;
        return 0;
    }
    return TINYC_ACCEL_ERR_UNKNOWN_MODE;
}

int tinyc_mbedtls_accel_executed_path(void)
{
    return tinyc_accel_last_path;
}

#endif /* MBEDTLS_TINYC_ACCEL_NATIVE */
