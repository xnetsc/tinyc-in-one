/* ML-KEM half of the bundled post-quantum PSA slice: the
 * encapsulation entry points and the ML-KEM seed expansion.
 * Kept in its own translation unit so archive linking pulls
 * the ML-KEM implementations only for programs that call
 * these entry points (or psa_export_public_key, which
 * expands either family). See psa_pqc.c for the slice's
 * overall shape. */

/* See psa_pqc.c for why this comes first. */
#undef _MSC_VER

#include "psa/crypto.h"

#include "psa_pqc_internal.h"
#include "tinyc_pqc_ops.h"

#include <string.h>

static const struct {
    size_t bits;
    const struct tinyc_pqc_kem_ops *ops;
} kem_ops_table[] = {
    { 512, &tinyc_pqc_mlkem512_ops },
    { 768, &tinyc_pqc_mlkem768_ops },
    { 1024, &tinyc_pqc_mlkem1024_ops },
};

static const struct tinyc_pqc_kem_ops *kem_ops_for_bits(size_t bits)
{
    size_t i;
    for (i = 0; i < sizeof(kem_ops_table) / sizeof(kem_ops_table[0]); i++) {
        if (kem_ops_table[i].bits == bits) {
            return kem_ops_table[i].ops;
        }
    }
    return NULL;
}

/* Expand an ML-KEM seed pair into (ek, dk). Pure derivation,
 * no shared state. */
void pqc_kem_expand(size_t bits, const uint8_t *seed,
                    uint8_t *ek, uint8_t *dk)
{
    kem_ops_for_bits(bits)->expand(seed, ek, dk);
}

/* ------------------------------------------------------------------ */
/* Key encapsulation                                                   */

/* Validate the attributes for the shared secret created by
 * encapsulate/decapsulate. */
static psa_status_t pqc_check_output_attributes(
    const psa_key_attributes_t *attributes)
{
    psa_status_t status = pqc_check_creation_attributes(attributes);
    psa_key_type_t type;
    size_t bits;
    if (status != PSA_SUCCESS) {
        return status;
    }
    type = psa_get_key_type(attributes);
    if (type != PSA_KEY_TYPE_DERIVE && type != PSA_KEY_TYPE_HMAC &&
        type != PSA_KEY_TYPE_RAW_DATA && type != PSA_KEY_TYPE_AES) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    bits = psa_get_key_bits(attributes);
    if (bits != 0 && bits != PQC_SHARED_SECRET_BYTES * 8) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    return PSA_SUCCESS;
}

static psa_status_t pqc_create_output_key(
    const psa_key_attributes_t *attributes, const uint8_t *secret,
    mbedtls_svc_key_id_t *output_key)
{
    psa_status_t status;
    pqc_lock_acquire();
    status = pqc_create_locked(psa_get_key_type(attributes),
                               PQC_SHARED_SECRET_BYTES * 8,
                               psa_get_key_usage_flags(attributes),
                               psa_get_key_algorithm(attributes),
                               secret, PQC_SHARED_SECRET_BYTES, output_key);
    pqc_lock_release();
    return status;
}

psa_status_t psa_encapsulate(mbedtls_svc_key_id_t key,
                             psa_algorithm_t alg,
                             const psa_key_attributes_t *attributes,
                             mbedtls_svc_key_id_t *output_key,
                             uint8_t *ciphertext, size_t ciphertext_size,
                             size_t *ciphertext_length)
{
    psa_status_t status;
    pqc_slot snapshot;
    const struct pqc_kem_sizes *row;
    uint8_t ek[1568];
    uint8_t dk[3168];
    uint8_t coins[PQC_SHARED_SECRET_BYTES];
    uint8_t ss[PQC_SHARED_SECRET_BYTES];

    *output_key = PSA_KEY_ID_NULL;
    status = pqc_check_init();
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (!PSA_ALG_IS_KEY_ENCAPSULATION(alg)) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    if (alg != PSA_ALG_ML_KEM) {
        return PSA_ERROR_NOT_SUPPORTED;
    }
    status = pqc_check_output_attributes(attributes);
    if (status != PSA_SUCCESS) {
        return status;
    }
    status = pqc_snapshot(key, &snapshot);
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (snapshot.type != PSA_KEY_TYPE_ML_KEM_KEY_PAIR &&
        snapshot.type != PSA_KEY_TYPE_ML_KEM_PUBLIC_KEY) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    if (!(snapshot.usage & PSA_KEY_USAGE_ENCRYPT)) {
        return PSA_ERROR_NOT_PERMITTED;
    }
    if (!pqc_alg_permits(snapshot.alg, alg, 0)) {
        return PSA_ERROR_NOT_PERMITTED;
    }
    row = pqc_kem_sizes_for_bits(snapshot.bits);
    if (ciphertext_size < row->ct) {
        *ciphertext_length = row->ct;
        return PSA_ERROR_BUFFER_TOO_SMALL;
    }
    if (snapshot.type == PSA_KEY_TYPE_ML_KEM_PUBLIC_KEY) {
        memcpy(ek, snapshot.material, row->ek);
    } else {
        pqc_kem_expand(snapshot.bits, snapshot.material, ek, dk);
    }
    pqc_lock_acquire();
    status = pqc_random_locked(coins, sizeof(coins));
    pqc_lock_release();
    if (status == PSA_SUCCESS) {
        kem_ops_for_bits(snapshot.bits)->enc_derand(ek, coins, ciphertext, ss);
        *ciphertext_length = row->ct;
        status = pqc_create_output_key(attributes, ss, output_key);
    }
    pqc_zeroize(ek, sizeof(ek));
    pqc_zeroize(dk, sizeof(dk));
    pqc_zeroize(coins, sizeof(coins));
    pqc_zeroize(ss, sizeof(ss));
    return status;
}

psa_status_t psa_decapsulate(mbedtls_svc_key_id_t key,
                             psa_algorithm_t alg,
                             const uint8_t *ciphertext,
                             size_t ciphertext_length,
                             const psa_key_attributes_t *attributes,
                             mbedtls_svc_key_id_t *output_key)
{
    psa_status_t status;
    pqc_slot snapshot;
    const struct pqc_kem_sizes *row;
    uint8_t ek[1568];
    uint8_t dk[3168];
    uint8_t ss[PQC_SHARED_SECRET_BYTES];

    *output_key = PSA_KEY_ID_NULL;
    status = pqc_check_init();
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (!PSA_ALG_IS_KEY_ENCAPSULATION(alg)) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    if (alg != PSA_ALG_ML_KEM) {
        return PSA_ERROR_NOT_SUPPORTED;
    }
    status = pqc_check_output_attributes(attributes);
    if (status != PSA_SUCCESS) {
        return status;
    }
    status = pqc_snapshot(key, &snapshot);
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (snapshot.type != PSA_KEY_TYPE_ML_KEM_KEY_PAIR) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    if (!(snapshot.usage & PSA_KEY_USAGE_DECRYPT)) {
        return PSA_ERROR_NOT_PERMITTED;
    }
    if (!pqc_alg_permits(snapshot.alg, alg, 0)) {
        return PSA_ERROR_NOT_PERMITTED;
    }
    row = pqc_kem_sizes_for_bits(snapshot.bits);
    if (ciphertext_length != row->ct) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    pqc_kem_expand(snapshot.bits, snapshot.material, ek, dk);
    /* Implicit rejection is part of the algorithm: a malformed
     * ciphertext yields a pseudorandom secret and PSA_SUCCESS. */
    kem_ops_for_bits(snapshot.bits)->dec(dk, ciphertext, ss);
    status = pqc_create_output_key(attributes, ss, output_key);
    pqc_zeroize(ek, sizeof(ek));
    pqc_zeroize(dk, sizeof(dk));
    pqc_zeroize(ss, sizeof(ss));
    return status;
}
