/* tinyc_mbedtls_entropy.c — the entropy source of the wasm32
 * Mbed TLS build.
 *
 * The configuration sets MBEDTLS_NO_PLATFORM_ENTROPY and
 * MBEDTLS_ENTROPY_HARDWARE_ALT: the platform sources of
 * entropy_poll.c read OS device files and syscalls the guest
 * does not have, so the library collects entropy through its
 * hardware-poll hook instead. The hook is served by the WASI
 * random_get import, which the host answers synchronously from
 * crypto.getRandomValues — the host CSPRNG, the same grade of
 * source the native build draws from the OS kernel.
 */
#include "common.h"

#if defined(MBEDTLS_ENTROPY_HARDWARE_ALT)

#include "mbedtls/entropy.h"

#include <stddef.h>

/* WASI random_get (module wasi_snapshot_preview1): fills buf
 * with len random bytes and returns a WASI errno, 0 on success.
 * The wasm backend routes the call to that import module. */
extern unsigned short random_get(unsigned char *buf, unsigned int len);

int mbedtls_hardware_poll(void *data, unsigned char *output,
                          size_t len, size_t *olen)
{
    size_t done = 0;

    (void) data;
    if (output == NULL || olen == NULL) {
        return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    }
    while (done < len) {
        size_t chunk = len - done;
        if (chunk > 65536) {
            chunk = 65536;
        }
        if (random_get(output + done, (unsigned int) chunk) != 0) {
            return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
        }
        done += chunk;
    }
    *olen = len;
    return 0;
}

#endif /* MBEDTLS_ENTROPY_HARDWARE_ALT */
