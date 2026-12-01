/*
 * Acceleration tier selection for the bundled mbedTLS in
 * the native builds. This file is not part of the vendored
 * library: tools/build_default_libs.sh copies it into the
 * scratch library tree and compiles it into libmbedcrypto
 * with MBEDTLS_TINYC_ACCEL_NATIVE defined, together with
 * the dispatch-point patch in
 * libs-config/patches/mbedtls-native-accel.patch.
 *
 * The ladder on the native targets has three rungs: the
 * dedicated-instruction paths the library itself carries
 * (AES-NI on x86_64, the ARMv8 crypto extensions on
 * Aarch64 Linux/Android), the SIMD paths bundled with
 * this build (SSE2/SSSE3 on x86_64, NEON on Aarch64; the
 * mbedtls_*_simd sources next to this file), and the
 * portable C code. A build with no SIMD source for its
 * architecture (riscv64, the windows family's TCC build)
 * has no SIMD rung, and "simd" there answers
 * TINYC_ACCEL_ERR_UNAVAILABLE, as does an x86_64 CPU
 * without SSSE3. The state is per process: the pinned
 * mode (default auto), a used latch set by the first
 * dispatched operation, and the rung the most recent
 * dispatch took — the last is exposed to tests through
 * tinyc_mbedtls_accel_executed_path() (0 = none yet,
 * 1 = simd, 2 = soft, 3 = hw; the simd and soft numbers
 * are the wasm dispatcher's, hw is the rung only the
 * native builds have), which is deliberately not declared
 * in the public header.
 *
 * The library's own CPU probes are the hw dispatch: the
 * patch makes mbedtls_aesni_has_support(),
 * mbedtls_aesce_has_support_impl() and the A64 SHA
 * dispatch conditions consult tinyc_accel_hw_allowed(),
 * which answers only for "auto" and "hw", so a pinned
 * "simd" or "soft" turns every dedicated-instruction
 * entry point (AES, GCM, SHA) off at once. The SIMD
 * dispatch points (the AES ECB entry and the SHA-256
 * block process) consult tinyc_accel_simd_allowed() and
 * offer the block to the SIMD implementation before the
 * portable body runs. The setter validates "hw" against
 * the library probes with the mode gate bypassed, and
 * "simd" against this file's own CPU probe, so re-pinning
 * before first use reads the raw detection. The SIMD rung
 * covers AES and SHA-256; SHA-512 has no SIMD
 * implementation in the native builds and takes the
 * portable code under every mode.
 */

#include "common.h"

#if defined(MBEDTLS_TINYC_ACCEL_NATIVE)

#include <string.h>

#include "mbedtls/aes.h"
#include "mbedtls/sha256.h"
#include "tinyc_mbedtls_accel.h"

#if defined(MBEDTLS_AESNI_C)
#include "aesni.h"
#endif
#if defined(MBEDTLS_AESCE_C)
#include "aesce.h"
#endif

/* The SIMD rung is compiled in when a SIMD source exists
 * for this architecture and compiler: SSE2/SSSE3 on
 * x86_64 from an optimizing compiler (the windows family's
 * target TCC defines __TINYC__ and provides no SSSE3
 * intrinsics), NEON on Aarch64, which the architecture
 * mandates. The implementations live in the
 * mbedtls_aes_*_simd.c / mbedtls_sha256_*_simd.c sources
 * the bundled build compiles into libmbedcrypto next to
 * this file, under the same conditions. */
#if (defined(__x86_64__) && defined(__SSSE3__) && !defined(__TINYC__)) || \
    (defined(__aarch64__) && defined(__ARM_NEON))
#define TINYC_ACCEL_HAVE_SIMD 1
#endif

#if defined(TINYC_ACCEL_HAVE_SIMD)
#if defined(__x86_64__)
int mbedtls_aes_ssse3_crypt_ecb(mbedtls_aes_context *ctx, int mode,
                                const unsigned char input[16],
                                unsigned char output[16]);
int mbedtls_sha256_ssse3_process(mbedtls_sha256_context *ctx,
                                 const unsigned char data[64]);
#define tinyc_accel_aes_simd_ecb    mbedtls_aes_ssse3_crypt_ecb
#define tinyc_accel_sha256_simd_process mbedtls_sha256_ssse3_process
#else
int mbedtls_aes_neon_crypt_ecb(mbedtls_aes_context *ctx, int mode,
                               const unsigned char input[16],
                               unsigned char output[16]);
int mbedtls_sha256_neon_process(mbedtls_sha256_context *ctx,
                                const unsigned char data[64]);
#define tinyc_accel_aes_simd_ecb    mbedtls_aes_neon_crypt_ecb
#define tinyc_accel_sha256_simd_process mbedtls_sha256_neon_process
#endif
#endif /* TINYC_ACCEL_HAVE_SIMD */

#if defined(__x86_64__) && defined(__SSSE3__) && !defined(__TINYC__)
#include <cpuid.h>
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
    return tinyc_accel_mode == TINYC_ACCEL_MODE_AUTO ||
           tinyc_accel_mode == TINYC_ACCEL_MODE_HW;
}

/* Whether the SIMD rung exists on this CPU. Aarch64 needs
 * no probe: NEON is part of the baseline architecture.
 * x86_64 probes SSSE3 with the compiler's header-only
 * CPUID wrapper, the way the library's own aesni.c probes
 * (no compiler-runtime symbol reaches the guest link). */
static int tinyc_accel_simd_cpu_ok(void)
{
#if defined(__x86_64__) && defined(__SSSE3__) && !defined(__TINYC__)
    static int cached = -1;

    if (cached < 0) {
        unsigned int eax, ebx, ecx, edx;
        cached = (__get_cpuid(1, &eax, &ebx, &ecx, &edx) &&
                  (ecx & bit_SSSE3)) ? 1 : 0;
    }
    return cached;
#elif defined(__aarch64__) && defined(__ARM_NEON)
    return 1;
#else
    return 0;
#endif
}

/* Whether the pinned mode lets a dispatch point take the
 * SIMD rung: "auto" and an explicit "simd" pin do, "hw"
 * and "soft" pins do not. */
int tinyc_accel_simd_allowed(void)
{
    return (tinyc_accel_mode == TINYC_ACCEL_MODE_AUTO ||
            tinyc_accel_mode == TINYC_ACCEL_MODE_SIMD) &&
           tinyc_accel_simd_cpu_ok();
}

/* Record a dispatched operation and the rung it took. */
void tinyc_accel_note(int path)
{
    tinyc_accel_used = 1;
    tinyc_accel_last_path = path;
}

/* The SIMD dispatch offers, called from the patch's AES
 * ECB and SHA-256 block-process points. Each returns 1
 * when it performed the operation (its mbedTLS return
 * code is in *rc) and 0 when the caller should run the
 * library's portable body. */

int tinyc_accel_aes_ecb_simd(mbedtls_aes_context *ctx, int mode,
                             const unsigned char input[16],
                             unsigned char output[16], int *rc)
{
#if defined(TINYC_ACCEL_HAVE_SIMD)
    if (tinyc_accel_simd_allowed()) {
        tinyc_accel_note(TINYC_ACCEL_PATH_SIMD);
        *rc = tinyc_accel_aes_simd_ecb(ctx, mode, input, output);
        return 1;
    }
#else
    (void) ctx; (void) mode; (void) input; (void) output; (void) rc;
#endif
    return 0;
}

int tinyc_accel_sha256_process_simd(mbedtls_sha256_context *ctx,
                                    const unsigned char data[64],
                                    int *rc)
{
#if defined(TINYC_ACCEL_HAVE_SIMD)
    if (tinyc_accel_simd_allowed()) {
        tinyc_accel_note(TINYC_ACCEL_PATH_SIMD);
        *rc = tinyc_accel_sha256_simd_process(ctx, data);
        return 1;
    }
#else
    (void) ctx; (void) data; (void) rc;
#endif
    return 0;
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
        if (!tinyc_accel_simd_cpu_ok()) {
            return TINYC_ACCEL_ERR_UNAVAILABLE;
        }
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
