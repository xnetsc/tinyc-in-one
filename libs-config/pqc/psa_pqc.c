/* PSA Crypto API slice for the bundled post-quantum library:
 * ML-KEM (FIPS 203) and ML-DSA (FIPS 204) behind the standard
 * PSA key management, signature and key encapsulation entry
 * points declared in psa/crypto.h.
 *
 * This file is the core of the slice: a volatile in-memory
 * key store, the platform-seeded CTR-DRBG, and the entry
 * points that only manipulate stored material (init, import,
 * generate, destroy, attributes, export of the stored form).
 * The family entry points live in their own translation
 * units — psa_pqc_kem.c (encapsulate/decapsulate),
 * psa_pqc_dsa.c (sign/verify), psa_pqc_export.c
 * (psa_export_public_key, which expands either family) — so
 * archive linking pulls a family's vendored implementation
 * only when a program uses that family's operations. The
 * parameter tables here carry sizes only, no code
 * references, for the same reason.
 *
 * Randomness comes from the platform entropy source that the
 * bundled Mbed TLS entropy pool itself collects from, feeding
 * the bundled CTR-DRBG directly. (Going through the entropy
 * pool's own object would drag the Mbed TLS PSA core object
 * into every program that links this library; the DRBG is
 * the same one, seeded from the same source.)
 * The vendored code draws through the randombytes() source
 * defined here; key expansion and deterministic signing arm
 * that source with a one-shot script (the key seed, or zero
 * coins) for the duration of the call, the integration form
 * the vendored test harness itself uses.
 *
 * Scope of this slice: volatile keys only. Multi-part
 * operations, psa_copy_key() and HashML-DSA (PSA_ALG_HASH_ML_DSA
 * and PSA_ALG_DETERMINISTIC_HASH_ML_DSA) are not provided;
 * the identifiers for all of these are declared in the headers.
 */

/* The vendored parameter sets are compiled with the MSVC
 * face of their compat.h presented (-D_MSC_VER; see
 * tools/build_default_libs.sh and
 * packages/browser/build-wasm-pqc.mjs). The Mbed TLS headers
 * below must not see that define — they would include MSVC's
 * sal.h — so remove it for this translation unit. A no-op in
 * every build that does not present it. */
#undef _MSC_VER

#include "psa/crypto.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"

#include "psa_pqc_internal.h"
#include "randombytes.h"

#include <stdatomic.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Parameter size tables (FIPS 203 / FIPS 204)                         */

const struct pqc_kem_sizes pqc_kem_sizes_table[] = {
    { 512, 800, 1632, 768 },
    { 768, 1184, 2400, 1088 },
    { 1024, 1568, 3168, 1568 },
};
const size_t pqc_kem_sizes_count =
    sizeof(pqc_kem_sizes_table) / sizeof(pqc_kem_sizes_table[0]);

const struct pqc_dsa_sizes pqc_dsa_sizes_table[] = {
    { 128, 1312, 2560, 2420 },
    { 192, 1952, 4032, 3309 },
    { 256, 2592, 4896, 4627 },
};
const size_t pqc_dsa_sizes_count =
    sizeof(pqc_dsa_sizes_table) / sizeof(pqc_dsa_sizes_table[0]);

const struct pqc_kem_sizes *pqc_kem_sizes_for_bits(size_t bits)
{
    size_t i;
    for (i = 0; i < pqc_kem_sizes_count; i++) {
        if (pqc_kem_sizes_table[i].bits == bits) {
            return &pqc_kem_sizes_table[i];
        }
    }
    return NULL;
}

const struct pqc_dsa_sizes *pqc_dsa_sizes_for_bits(size_t bits)
{
    size_t i;
    for (i = 0; i < pqc_dsa_sizes_count; i++) {
        if (pqc_dsa_sizes_table[i].bits == bits) {
            return &pqc_dsa_sizes_table[i];
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Lock, RNG state, one-shot randombytes script                        */

static atomic_flag pqc_lock = ATOMIC_FLAG_INIT;

void pqc_lock_acquire(void)
{
    while (atomic_flag_test_and_set_explicit(&pqc_lock,
                                             memory_order_acquire)) {
    }
}

void pqc_lock_release(void)
{
    atomic_flag_clear_explicit(&pqc_lock, memory_order_release);
}

static mbedtls_ctr_drbg_context pqc_drbg;
static int pqc_ready;

/* The entropy poll the platform provides: the OS platform poll
 * in the native builds; in the wasm32 build, whose Mbed TLS
 * configuration sets MBEDTLS_ENTROPY_HARDWARE_ALT and
 * MBEDTLS_NO_PLATFORM_ENTROPY, the hardware poll hook, which
 * the host serves from its CSPRNG. */
#if defined(MBEDTLS_ENTROPY_HARDWARE_ALT)
#define PQC_ENTROPY_POLL mbedtls_hardware_poll
#else
#define PQC_ENTROPY_POLL mbedtls_platform_entropy_poll
#endif

/* Entropy callback for the CTR-DRBG: fill the request from the
 * platform entropy poll, the source the bundled Mbed TLS
 * entropy pool collects from. */
static int pqc_entropy_func(void *p, unsigned char *output, size_t len)
{
    size_t done = 0;
    (void) p;
    while (done < len) {
        size_t olen = 0;
        if (PQC_ENTROPY_POLL(NULL, output + done,
                             len - done, &olen) != 0 ||
            olen == 0) {
            return MBEDTLS_ERR_CTR_DRBG_ENTROPY_SOURCE_FAILED;
        }
        done += olen;
    }
    return 0;
}

static const uint8_t *pqc_script;
static size_t pqc_script_len;
static size_t pqc_script_pos;
static int pqc_script_failed;

/* The randombytes source the vendored code links against
 * (the vendored randombytes.h names the symbol
 * PQCLEAN_randombytes; including it above renames this
 * definition the same way). Normally serves the CTR-DRBG;
 * while a script is armed it serves the script instead.
 * Only called with pqc_lock held. */
int randombytes(uint8_t *out, size_t outlen)
{
    if (pqc_script != NULL) {
        if (outlen > pqc_script_len - pqc_script_pos) {
            pqc_script_failed = 1;
            memset(out, 0, outlen);
            return -1;
        }
        memcpy(out, pqc_script + pqc_script_pos, outlen);
        pqc_script_pos += outlen;
        return 0;
    }
    if (!pqc_ready) {
        memset(out, 0, outlen);
        return -1;
    }
    return mbedtls_ctr_drbg_random(&pqc_drbg, out, outlen) == 0 ? 0 : -1;
}

/* Draw from the DRBG with the lock held. */
psa_status_t pqc_random_locked(uint8_t *out, size_t len)
{
    if (mbedtls_ctr_drbg_random(&pqc_drbg, out, len) != 0) {
        return PSA_ERROR_HARDWARE_FAILURE;
    }
    return PSA_SUCCESS;
}

/* Arm the one-shot script; the lock must be held. Returns 1 if
 * the script was consumed exactly and without failure. */
void pqc_script_arm(const uint8_t *data, size_t len)
{
    pqc_script = data;
    pqc_script_len = len;
    pqc_script_pos = 0;
    pqc_script_failed = 0;
}

int pqc_script_disarm(void)
{
    int ok = !pqc_script_failed && pqc_script_pos == pqc_script_len;
    pqc_script = NULL;
    pqc_script_len = 0;
    pqc_script_pos = 0;
    return ok;
}

void pqc_zeroize(void *buf, size_t len)
{
    volatile uint8_t *p = (volatile uint8_t *) buf;
    while (len-- > 0) {
        *p++ = 0;
    }
}

/* ------------------------------------------------------------------ */
/* Key store                                                           */

static pqc_slot pqc_slots[PQC_MAX_KEYS];

psa_status_t pqc_check_init(void)
{
    return pqc_ready ? PSA_SUCCESS : PSA_ERROR_BAD_STATE;
}

/* Find a slot by key identifier. Caller holds the lock.
 * Key identifiers do not encode an owner in this build
 * (MBEDTLS_PSA_CRYPTO_KEY_ID_ENCODES_OWNER is never set), so
 * mbedtls_svc_key_id_t is the plain psa_key_id_t value. */
static pqc_slot *pqc_find_locked(mbedtls_svc_key_id_t key)
{
    psa_key_id_t id = (psa_key_id_t) key;
    if (id == 0 || id > PQC_MAX_KEYS) {
        return NULL;
    }
    if (!pqc_slots[id - 1].in_use) {
        return NULL;
    }
    return &pqc_slots[id - 1];
}

/* Create a slot. Caller holds the lock. */
psa_status_t pqc_create_locked(psa_key_type_t type, size_t bits,
                               psa_key_usage_t usage,
                               psa_algorithm_t alg,
                               const uint8_t *material,
                               size_t material_len,
                               mbedtls_svc_key_id_t *key)
{
    size_t i;
    for (i = 0; i < PQC_MAX_KEYS; i++) {
        if (!pqc_slots[i].in_use) {
            pqc_slot *s = &pqc_slots[i];
            s->in_use = 1;
            s->type = type;
            s->bits = bits;
            s->usage = usage;
            s->alg = alg;
            s->material_len = material_len;
            memcpy(s->material, material, material_len);
            *key = (mbedtls_svc_key_id_t) (i + 1);
            return PSA_SUCCESS;
        }
    }
    *key = PSA_KEY_ID_NULL;
    return PSA_ERROR_INSUFFICIENT_MEMORY;
}

/* Snapshot a slot's fields under the lock. */
psa_status_t pqc_snapshot(mbedtls_svc_key_id_t key, pqc_slot *out)
{
    psa_status_t status = pqc_check_init();
    if (status != PSA_SUCCESS) {
        return status;
    }
    pqc_lock_acquire();
    {
        pqc_slot *slot = pqc_find_locked(key);
        if (slot == NULL) {
            pqc_lock_release();
            return PSA_ERROR_INVALID_HANDLE;
        }
        *out = *slot;
    }
    pqc_lock_release();
    return PSA_SUCCESS;
}

/* Validate the non-key fields shared by import and the key
 * creation inside encapsulate/decapsulate. */
psa_status_t pqc_check_creation_attributes(
    const psa_key_attributes_t *attributes)
{
    if (psa_get_key_lifetime(attributes) != PSA_KEY_LIFETIME_VOLATILE) {
        return PSA_ERROR_NOT_SUPPORTED;
    }
    if ((psa_key_id_t) psa_get_key_id(attributes) != PSA_KEY_ID_NULL) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    return PSA_SUCCESS;
}

/* Whether a policy algorithm permits performing alg. */
int pqc_alg_permits(psa_algorithm_t policy, psa_algorithm_t alg,
                    int is_verify)
{
    if (policy == alg) {
        return 1;
    }
    if (is_verify) {
        /* A policy of PSA_ALG_ML_DSA permits verification with
         * either ML-DSA variant, and vice versa (PSA Crypto API,
         * key policy rules for ML-DSA). */
        if ((policy == PSA_ALG_ML_DSA ||
             policy == PSA_ALG_DETERMINISTIC_ML_DSA) &&
            (alg == PSA_ALG_ML_DSA ||
             alg == PSA_ALG_DETERMINISTIC_ML_DSA)) {
            return 1;
        }
    } else {
        /* Signing with the deterministic variant is permitted by
         * a policy naming the hedged one, and vice versa. */
        if ((policy == PSA_ALG_ML_DSA &&
             alg == PSA_ALG_DETERMINISTIC_ML_DSA) ||
            (policy == PSA_ALG_DETERMINISTIC_ML_DSA &&
             alg == PSA_ALG_ML_DSA)) {
            return 1;
        }
    }
    return 0;
}

int pqc_is_hash_mldsa(psa_algorithm_t alg)
{
    return (alg & ~((psa_algorithm_t) 0x000000ff)) ==
           (PSA_ALG_HASH_ML_DSA(PSA_ALG_SHA_256) &
            ~((psa_algorithm_t) 0x000000ff)) ||
           (alg & ~((psa_algorithm_t) 0x000000ff)) ==
           (PSA_ALG_DETERMINISTIC_HASH_ML_DSA(PSA_ALG_SHA_256) &
            ~((psa_algorithm_t) 0x000000ff));
}

/* ------------------------------------------------------------------ */
/* Library entry points                                                */

psa_status_t psa_crypto_init(void)
{
    psa_status_t status = PSA_SUCCESS;
    pqc_lock_acquire();
    if (!pqc_ready) {
        mbedtls_ctr_drbg_init(&pqc_drbg);
        if (mbedtls_ctr_drbg_seed(&pqc_drbg, pqc_entropy_func, NULL,
                                  (const unsigned char *) "tinyc libpqc",
                                  sizeof("tinyc libpqc") - 1) != 0) {
            status = PSA_ERROR_HARDWARE_FAILURE;
        } else {
            memset(pqc_slots, 0, sizeof(pqc_slots));
            pqc_ready = 1;
        }
    }
    pqc_lock_release();
    return status;
}

/* Validate the algorithm in key attributes against the key type. */
static psa_status_t pqc_check_policy_alg(psa_key_type_t type,
                                         psa_algorithm_t alg)
{
    if (alg == PSA_ALG_NONE) {
        return PSA_SUCCESS;
    }
    if (PSA_KEY_TYPE_IS_ML_KEM(type)) {
        return alg == PSA_ALG_ML_KEM ? PSA_SUCCESS
                                     : PSA_ERROR_INVALID_ARGUMENT;
    }
    if (PSA_KEY_TYPE_IS_ML_DSA(type)) {
        return (PSA_ALG_IS_ML_DSA(alg) || pqc_is_hash_mldsa(alg))
               ? PSA_SUCCESS : PSA_ERROR_INVALID_ARGUMENT;
    }
    return PSA_ERROR_INVALID_ARGUMENT;
}

psa_status_t psa_import_key(const psa_key_attributes_t *attributes,
                            const uint8_t *data, size_t data_length,
                            mbedtls_svc_key_id_t *key)
{
    psa_status_t status;
    psa_key_type_t type;
    size_t bits;
    size_t stored_len;

    *key = PSA_KEY_ID_NULL;
    status = pqc_check_init();
    if (status != PSA_SUCCESS) {
        return status;
    }
    status = pqc_check_creation_attributes(attributes);
    if (status != PSA_SUCCESS) {
        return status;
    }
    type = psa_get_key_type(attributes);
    bits = psa_get_key_bits(attributes);
    status = pqc_check_policy_alg(type, psa_get_key_algorithm(attributes));
    if (status != PSA_SUCCESS) {
        return status;
    }

    if (type == PSA_KEY_TYPE_ML_KEM_KEY_PAIR) {
        if (pqc_kem_sizes_for_bits(bits) == NULL ||
            data_length != PQC_KEM_SEED_BYTES) {
            return PSA_ERROR_INVALID_ARGUMENT;
        }
        stored_len = PQC_KEM_SEED_BYTES;
    } else if (type == PSA_KEY_TYPE_ML_KEM_PUBLIC_KEY) {
        const struct pqc_kem_sizes *row = pqc_kem_sizes_for_bits(bits);
        if (row == NULL) {
            size_t i;
            for (i = 0; i < pqc_kem_sizes_count; i++) {
                if (pqc_kem_sizes_table[i].ek == data_length && bits == 0) {
                    row = &pqc_kem_sizes_table[i];
                    bits = row->bits;
                    break;
                }
            }
            if (row == NULL) {
                return PSA_ERROR_INVALID_ARGUMENT;
            }
        }
        if (data_length != row->ek) {
            return PSA_ERROR_INVALID_ARGUMENT;
        }
        stored_len = row->ek;
    } else if (type == PSA_KEY_TYPE_ML_DSA_KEY_PAIR) {
        if (pqc_dsa_sizes_for_bits(bits) == NULL ||
            data_length != PQC_DSA_SEED_BYTES) {
            return PSA_ERROR_INVALID_ARGUMENT;
        }
        stored_len = PQC_DSA_SEED_BYTES;
    } else if (type == PSA_KEY_TYPE_ML_DSA_PUBLIC_KEY) {
        const struct pqc_dsa_sizes *row = pqc_dsa_sizes_for_bits(bits);
        if (row == NULL) {
            size_t i;
            for (i = 0; i < pqc_dsa_sizes_count; i++) {
                if (pqc_dsa_sizes_table[i].pk == data_length && bits == 0) {
                    row = &pqc_dsa_sizes_table[i];
                    bits = row->bits;
                    break;
                }
            }
            if (row == NULL) {
                return PSA_ERROR_INVALID_ARGUMENT;
            }
        }
        if (data_length != row->pk) {
            return PSA_ERROR_INVALID_ARGUMENT;
        }
        stored_len = row->pk;
    } else {
        return PSA_ERROR_NOT_SUPPORTED;
    }

    pqc_lock_acquire();
    status = pqc_create_locked(type, bits,
                               psa_get_key_usage_flags(attributes),
                               psa_get_key_algorithm(attributes),
                               data, stored_len, key);
    pqc_lock_release();
    return status;
}

psa_status_t psa_generate_key(const psa_key_attributes_t *attributes,
                              mbedtls_svc_key_id_t *key)
{
    psa_status_t status;
    psa_key_type_t type;
    size_t bits;
    uint8_t seed[PQC_KEM_SEED_BYTES];
    size_t seed_len;

    *key = PSA_KEY_ID_NULL;
    status = pqc_check_init();
    if (status != PSA_SUCCESS) {
        return status;
    }
    status = pqc_check_creation_attributes(attributes);
    if (status != PSA_SUCCESS) {
        return status;
    }
    type = psa_get_key_type(attributes);
    bits = psa_get_key_bits(attributes);
    status = pqc_check_policy_alg(type, psa_get_key_algorithm(attributes));
    if (status != PSA_SUCCESS) {
        return status;
    }

    if (type == PSA_KEY_TYPE_ML_KEM_KEY_PAIR) {
        if (pqc_kem_sizes_for_bits(bits) == NULL) {
            return PSA_ERROR_INVALID_ARGUMENT;
        }
        seed_len = PQC_KEM_SEED_BYTES;
    } else if (type == PSA_KEY_TYPE_ML_DSA_KEY_PAIR) {
        if (pqc_dsa_sizes_for_bits(bits) == NULL) {
            return PSA_ERROR_INVALID_ARGUMENT;
        }
        seed_len = PQC_DSA_SEED_BYTES;
    } else if (type == PSA_KEY_TYPE_ML_KEM_PUBLIC_KEY ||
               type == PSA_KEY_TYPE_ML_DSA_PUBLIC_KEY) {
        return PSA_ERROR_INVALID_ARGUMENT;
    } else {
        return PSA_ERROR_NOT_SUPPORTED;
    }

    pqc_lock_acquire();
    status = pqc_random_locked(seed, seed_len);
    if (status == PSA_SUCCESS) {
        status = pqc_create_locked(type, bits,
                                   psa_get_key_usage_flags(attributes),
                                   psa_get_key_algorithm(attributes),
                                   seed, seed_len, key);
    }
    pqc_lock_release();
    pqc_zeroize(seed, sizeof(seed));
    return status;
}

psa_status_t psa_destroy_key(mbedtls_svc_key_id_t key)
{
    psa_status_t status = pqc_check_init();
    pqc_slot *slot;
    if (status != PSA_SUCCESS) {
        return status;
    }
    if ((psa_key_id_t) key == PSA_KEY_ID_NULL) {
        return PSA_SUCCESS;
    }
    pqc_lock_acquire();
    slot = pqc_find_locked(key);
    if (slot == NULL) {
        pqc_lock_release();
        return PSA_ERROR_INVALID_HANDLE;
    }
    pqc_zeroize(slot, sizeof(*slot));
    pqc_lock_release();
    return PSA_SUCCESS;
}

psa_status_t psa_get_key_attributes(mbedtls_svc_key_id_t key,
                                    psa_key_attributes_t *attributes)
{
    psa_status_t status = pqc_check_init();
    pqc_slot *slot;
    if (status != PSA_SUCCESS) {
        return status;
    }
    pqc_lock_acquire();
    slot = pqc_find_locked(key);
    if (slot == NULL) {
        pqc_lock_release();
        return PSA_ERROR_INVALID_HANDLE;
    }
    *attributes = psa_key_attributes_init();
    psa_set_key_lifetime(attributes, PSA_KEY_LIFETIME_VOLATILE);
    psa_set_key_id(attributes, key);
    psa_set_key_type(attributes, slot->type);
    psa_set_key_bits(attributes, slot->bits);
    psa_set_key_usage_flags(attributes, slot->usage);
    psa_set_key_algorithm(attributes, slot->alg);
    pqc_lock_release();
    return PSA_SUCCESS;
}

psa_status_t psa_export_key(mbedtls_svc_key_id_t key,
                            uint8_t *data, size_t data_size,
                            size_t *data_length)
{
    psa_status_t status = pqc_check_init();
    pqc_slot *slot;
    if (status != PSA_SUCCESS) {
        return status;
    }
    pqc_lock_acquire();
    slot = pqc_find_locked(key);
    if (slot == NULL) {
        pqc_lock_release();
        return PSA_ERROR_INVALID_HANDLE;
    }
    if (!(slot->usage & PSA_KEY_USAGE_EXPORT)) {
        pqc_lock_release();
        return PSA_ERROR_NOT_PERMITTED;
    }
    if (data_size < slot->material_len) {
        *data_length = slot->material_len;
        pqc_lock_release();
        return PSA_ERROR_BUFFER_TOO_SMALL;
    }
    memcpy(data, slot->material, slot->material_len);
    *data_length = slot->material_len;
    pqc_lock_release();
    return PSA_SUCCESS;
}
