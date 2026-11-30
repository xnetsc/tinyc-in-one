/*
 * Acceleration tier selection for the bundled mbedTLS.
 *
 * The bundled library's accelerated operations (AES, SHA-256,
 * SHA-512) run on a three-rung ladder — dedicated instructions
 * ("hw"), SIMD ("simd"), portable C ("soft") — with "auto"
 * taking the best rung the build and the machine offer. A
 * guest may pin the rung with tinyc_mbedtls_set_accel() before
 * the library is first used; the call changes nothing about
 * how the mbedTLS API itself is called.
 *
 * Return values:
 *   0                          the setting took effect
 *   TINYC_ACCEL_ERR_UNKNOWN_MODE  mode is not one of the four
 *                              strings below (or is NULL)
 *   TINYC_ACCEL_ERR_UNAVAILABLE   the named rung is not
 *                              available in this build on
 *                              this platform (on wasm32 "hw"
 *                              never is: WebAssembly has no
 *                              dedicated crypto instructions)
 *   TINYC_ACCEL_ERR_TOO_LATE      the library has already
 *                              been used (an AES block, a
 *                              SHA-256/512 block, or an AES
 *                              key-schedule expansion has
 *                              executed); the setting can no
 *                              longer be changed
 *
 * Setting the tier more than once before first use is
 * allowed; the last call wins. The setting is per process
 * (per library instance on wasm32), like the native build's.
 */
#ifndef TINYC_MBEDTLS_ACCEL_H
#define TINYC_MBEDTLS_ACCEL_H

#define TINYC_ACCEL_ERR_UNKNOWN_MODE  (-1)
#define TINYC_ACCEL_ERR_UNAVAILABLE   (-2)
#define TINYC_ACCEL_ERR_TOO_LATE      (-3)

/* mode: "auto", "hw", "simd" or "soft". Default is "auto". */
int tinyc_mbedtls_set_accel(const char *mode);

#endif /* TINYC_MBEDTLS_ACCEL_H */
