/* randombytes.h for the bundled post-quantum library.
 *
 * The vendored header (vendor-pqc/common/randombytes.h)
 * includes <unistd.h> — or <crtdefs.h> on Windows — for
 * size_t. Neither header exists in every shipped header set
 * (the wasm32 C library has no <unistd.h>; the win32 set has
 * no <crtdefs.h>, an MSVC-internal header); size_t comes
 * from <stddef.h> everywhere. This header is otherwise the
 * vendored declaration verbatim, including the rename to
 * PQCLEAN_randombytes, and every libpqc build (native and
 * wasm) puts this directory ahead of vendor-pqc/common on
 * the include path.
 */
#ifndef PQCLEAN_RANDOMBYTES_H
#define PQCLEAN_RANDOMBYTES_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>

/*
 * Write `n` bytes of high quality random bytes to `buf`
 */
#define randombytes     PQCLEAN_randombytes
int randombytes(uint8_t *output, size_t n);

#ifdef __cplusplus
}
#endif

#endif /* PQCLEAN_RANDOMBYTES_H */
