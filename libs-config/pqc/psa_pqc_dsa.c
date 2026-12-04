/* ML-DSA half of the bundled post-quantum PSA slice: the
 * signature entry points and the ML-DSA seed expansion.
 * Kept in its own translation unit so archive linking pulls
 * the ML-DSA implementations only for programs that call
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
    const struct tinyc_pqc_dsa_ops *ops;
} dsa_ops_table[] = {
    { 128, &tinyc_pqc_mldsa44_ops },
    { 192, &tinyc_pqc_mldsa65_ops },
    { 256, &tinyc_pqc_mldsa87_ops },
};

static const struct tinyc_pqc_dsa_ops *dsa_ops_for_bits(size_t bits)
{
    size_t i;
    for (i = 0; i < sizeof(dsa_ops_table) / sizeof(dsa_ops_table[0]); i++) {
        if (dsa_ops_table[i].bits == bits) {
            return dsa_ops_table[i].ops;
        }
    }
    return NULL;
}

/* Expand an ML-DSA seed into (pk, sk). */
psa_status_t pqc_dsa_expand(size_t bits, const uint8_t *seed,
                            uint8_t *pk, uint8_t *sk)
{
    psa_status_t status = PSA_SUCCESS;
    pqc_lock_acquire();
    pqc_script_arm(seed, PQC_DSA_SEED_BYTES);
    dsa_ops_for_bits(bits)->keypair(pk, sk);
    if (!pqc_script_disarm()) {
        status = PSA_ERROR_HARDWARE_FAILURE;
    }
    pqc_lock_release();
    return status;
}

/* ------------------------------------------------------------------ */
/* Signatures                                                          */

/* Classify the algorithm for the message signature entry points:
 * PSA_SUCCESS for a supported pure ML-DSA variant. */
static psa_status_t pqc_check_sign_alg(psa_algorithm_t alg)
{
    if (alg == PSA_ALG_ML_DSA || alg == PSA_ALG_DETERMINISTIC_ML_DSA) {
        return PSA_SUCCESS;
    }
    if (pqc_is_hash_mldsa(alg)) {
        return PSA_ERROR_NOT_SUPPORTED;
    }
    return PSA_ERROR_INVALID_ARGUMENT;
}

static psa_status_t pqc_dsa_sign(size_t bits, int deterministic,
                                 const uint8_t *sk,
                                 const uint8_t *input, size_t input_length,
                                 const uint8_t *context, size_t context_length,
                                 uint8_t *signature, size_t *signature_length)
{
    static const uint8_t zero_coins[PQC_DSA_SEED_BYTES] = { 0 };
    int rc;
    pqc_lock_acquire();
    if (deterministic) {
        pqc_script_arm(zero_coins, PQC_DSA_SEED_BYTES);
    }
    rc = dsa_ops_for_bits(bits)->sign_ctx(signature, signature_length,
                                          input, input_length,
                                          context, context_length, sk);
    if (deterministic && !pqc_script_disarm()) {
        pqc_lock_release();
        return PSA_ERROR_HARDWARE_FAILURE;
    }
    pqc_lock_release();
    return rc == 0 ? PSA_SUCCESS : PSA_ERROR_HARDWARE_FAILURE;
}

static psa_status_t pqc_sign_message_impl(
    mbedtls_svc_key_id_t key, psa_algorithm_t alg,
    const uint8_t *input, size_t input_length,
    const uint8_t *context, size_t context_length,
    uint8_t *signature, size_t signature_size, size_t *signature_length)
{
    psa_status_t status;
    pqc_slot snapshot;
    const struct pqc_dsa_sizes *row;
    uint8_t pk[2592];
    uint8_t sk[4896];

    status = pqc_check_init();
    if (status != PSA_SUCCESS) {
        return status;
    }
    status = pqc_check_sign_alg(alg);
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (context_length > 255) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    status = pqc_snapshot(key, &snapshot);
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (snapshot.type != PSA_KEY_TYPE_ML_DSA_KEY_PAIR) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    if (!(snapshot.usage & PSA_KEY_USAGE_SIGN_MESSAGE)) {
        return PSA_ERROR_NOT_PERMITTED;
    }
    if (!pqc_alg_permits(snapshot.alg, alg, 0)) {
        return PSA_ERROR_NOT_PERMITTED;
    }
    row = pqc_dsa_sizes_for_bits(snapshot.bits);
    if (signature_size < row->sig) {
        *signature_length = row->sig;
        return PSA_ERROR_BUFFER_TOO_SMALL;
    }
    status = pqc_dsa_expand(snapshot.bits, snapshot.material, pk, sk);
    if (status == PSA_SUCCESS) {
        status = pqc_dsa_sign(snapshot.bits,
                              alg == PSA_ALG_DETERMINISTIC_ML_DSA, sk,
                              input, input_length, context, context_length,
                              signature, signature_length);
    }
    pqc_zeroize(pk, sizeof(pk));
    pqc_zeroize(sk, sizeof(sk));
    return status;
}

static psa_status_t pqc_verify_message_impl(
    mbedtls_svc_key_id_t key, psa_algorithm_t alg,
    const uint8_t *input, size_t input_length,
    const uint8_t *context, size_t context_length,
    const uint8_t *signature, size_t signature_length)
{
    psa_status_t status;
    pqc_slot snapshot;
    const struct pqc_dsa_sizes *row;
    uint8_t pk[2592];
    uint8_t sk[4896];
    int rc;

    status = pqc_check_init();
    if (status != PSA_SUCCESS) {
        return status;
    }
    status = pqc_check_sign_alg(alg);
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (context_length > 255) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    status = pqc_snapshot(key, &snapshot);
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (snapshot.type != PSA_KEY_TYPE_ML_DSA_KEY_PAIR &&
        snapshot.type != PSA_KEY_TYPE_ML_DSA_PUBLIC_KEY) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    if (!(snapshot.usage & PSA_KEY_USAGE_VERIFY_MESSAGE)) {
        return PSA_ERROR_NOT_PERMITTED;
    }
    if (!pqc_alg_permits(snapshot.alg, alg, 1)) {
        return PSA_ERROR_NOT_PERMITTED;
    }
    row = pqc_dsa_sizes_for_bits(snapshot.bits);
    if (snapshot.type == PSA_KEY_TYPE_ML_DSA_PUBLIC_KEY) {
        memcpy(pk, snapshot.material, row->pk);
    } else {
        status = pqc_dsa_expand(snapshot.bits, snapshot.material, pk, sk);
        if (status != PSA_SUCCESS) {
            pqc_zeroize(pk, sizeof(pk));
            pqc_zeroize(sk, sizeof(sk));
            return status;
        }
    }
    rc = dsa_ops_for_bits(snapshot.bits)->verify_ctx(
        signature, signature_length,
        input, input_length,
        context, context_length, pk);
    pqc_zeroize(pk, sizeof(pk));
    pqc_zeroize(sk, sizeof(sk));
    return rc == 0 ? PSA_SUCCESS : PSA_ERROR_INVALID_SIGNATURE;
}

psa_status_t psa_sign_message(mbedtls_svc_key_id_t key,
                              psa_algorithm_t alg,
                              const uint8_t *input, size_t input_length,
                              uint8_t *signature, size_t signature_size,
                              size_t *signature_length)
{
    return pqc_sign_message_impl(key, alg, input, input_length,
                                 NULL, 0,
                                 signature, signature_size, signature_length);
}

psa_status_t psa_verify_message(mbedtls_svc_key_id_t key,
                                psa_algorithm_t alg,
                                const uint8_t *input, size_t input_length,
                                const uint8_t *signature,
                                size_t signature_length)
{
    return pqc_verify_message_impl(key, alg, input, input_length,
                                   NULL, 0, signature, signature_length);
}

psa_status_t psa_sign_message_with_context(
    mbedtls_svc_key_id_t key, psa_algorithm_t alg,
    const uint8_t *input, size_t input_length,
    const uint8_t *context, size_t context_length,
    uint8_t *signature, size_t signature_size, size_t *signature_length)
{
    return pqc_sign_message_impl(key, alg, input, input_length,
                                 context, context_length,
                                 signature, signature_size, signature_length);
}

psa_status_t psa_verify_message_with_context(
    mbedtls_svc_key_id_t key, psa_algorithm_t alg,
    const uint8_t *input, size_t input_length,
    const uint8_t *context, size_t context_length,
    const uint8_t *signature, size_t signature_length)
{
    return pqc_verify_message_impl(key, alg, input, input_length,
                                   context, context_length,
                                   signature, signature_length);
}

psa_status_t psa_sign_hash(mbedtls_svc_key_id_t key,
                           psa_algorithm_t alg,
                           const uint8_t *hash, size_t hash_length,
                           uint8_t *signature, size_t signature_size,
                           size_t *signature_length)
{
    psa_status_t status = pqc_check_init();
    (void) key; (void) hash; (void) hash_length;
    (void) signature; (void) signature_size; (void) signature_length;
    if (status != PSA_SUCCESS) {
        return status;
    }
    /* Pure ML-DSA cannot sign a precomputed hash; HashML-DSA is
     * declared but not provided by this slice. */
    if (pqc_is_hash_mldsa(alg)) {
        return PSA_ERROR_NOT_SUPPORTED;
    }
    return PSA_ERROR_INVALID_ARGUMENT;
}

psa_status_t psa_verify_hash(mbedtls_svc_key_id_t key,
                             psa_algorithm_t alg,
                             const uint8_t *hash, size_t hash_length,
                             const uint8_t *signature,
                             size_t signature_length)
{
    psa_status_t status = pqc_check_init();
    (void) key; (void) hash; (void) hash_length;
    (void) signature; (void) signature_length;
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (pqc_is_hash_mldsa(alg)) {
        return PSA_ERROR_NOT_SUPPORTED;
    }
    return PSA_ERROR_INVALID_ARGUMENT;
}
