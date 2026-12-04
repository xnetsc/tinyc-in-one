/* psa_export_public_key for the bundled post-quantum PSA
 * slice. This entry point derives the public form of either
 * family, so it expands ML-KEM and ML-DSA seeds alike and
 * links both families; it lives in its own translation unit
 * so that programs which never export a public key link only
 * the family they actually use. See psa_pqc.c for the
 * slice's overall shape. */

/* See psa_pqc.c for why this comes first. */
#undef _MSC_VER

#include "psa/crypto.h"

#include "psa_pqc_internal.h"

#include <string.h>

psa_status_t psa_export_public_key(mbedtls_svc_key_id_t key,
                                   uint8_t *data, size_t data_size,
                                   size_t *data_length)
{
    psa_status_t status;
    pqc_slot snapshot;
    uint8_t ek[1568];
    uint8_t dk[3168];
    uint8_t pk[2592];
    uint8_t sk[4896];
    size_t need;

    status = pqc_snapshot(key, &snapshot);
    if (status != PSA_SUCCESS) {
        return status;
    }

    if (snapshot.type == PSA_KEY_TYPE_ML_KEM_PUBLIC_KEY ||
        snapshot.type == PSA_KEY_TYPE_ML_DSA_PUBLIC_KEY) {
        if (data_size < snapshot.material_len) {
            *data_length = snapshot.material_len;
            return PSA_ERROR_BUFFER_TOO_SMALL;
        }
        memcpy(data, snapshot.material, snapshot.material_len);
        *data_length = snapshot.material_len;
        return PSA_SUCCESS;
    }
    if (snapshot.type == PSA_KEY_TYPE_ML_KEM_KEY_PAIR) {
        need = pqc_kem_sizes_for_bits(snapshot.bits)->ek;
        if (data_size < need) {
            *data_length = need;
            return PSA_ERROR_BUFFER_TOO_SMALL;
        }
        pqc_kem_expand(snapshot.bits, snapshot.material, ek, dk);
        memcpy(data, ek, need);
        *data_length = need;
        pqc_zeroize(ek, sizeof(ek));
        pqc_zeroize(dk, sizeof(dk));
        return PSA_SUCCESS;
    }
    if (snapshot.type == PSA_KEY_TYPE_ML_DSA_KEY_PAIR) {
        need = pqc_dsa_sizes_for_bits(snapshot.bits)->pk;
        if (data_size < need) {
            *data_length = need;
            return PSA_ERROR_BUFFER_TOO_SMALL;
        }
        status = pqc_dsa_expand(snapshot.bits, snapshot.material, pk, sk);
        if (status == PSA_SUCCESS) {
            memcpy(data, pk, need);
            *data_length = need;
        }
        pqc_zeroize(pk, sizeof(pk));
        pqc_zeroize(sk, sizeof(sk));
        return status;
    }
    /* A derived key (the encapsulated secret) has no public form. */
    return PSA_ERROR_NOT_SUPPORTED;
}
