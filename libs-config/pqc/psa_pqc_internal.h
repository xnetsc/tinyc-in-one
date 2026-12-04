/* Internal sharing for the PSA slice of the bundled
 * post-quantum library. The slice is split into four
 * translation units so that archive linking can pull the
 * ML-KEM and ML-DSA halves independently:
 *
 *   psa_pqc.c        key store, RNG, init, import/generate/
 *                    destroy/attributes/export of stored
 *                    material, and the parameter size tables
 *   psa_pqc_kem.c    ML-KEM encapsulation entry points
 *   psa_pqc_dsa.c    ML-DSA signature entry points
 *   psa_pqc_export.c psa_export_public_key (dispatches to
 *                    both families' expansion)
 *
 * Everything declared here is private to the slice; the
 * public face is psa/crypto.h, unchanged.
 */
#ifndef PSA_PQC_INTERNAL_H
#define PSA_PQC_INTERNAL_H

#include "psa/crypto.h"

#include <stddef.h>
#include <stdint.h>

#define PQC_KEM_SEED_BYTES 64 /* (d, z) */
#define PQC_DSA_SEED_BYTES 32
#define PQC_SHARED_SECRET_BYTES 32

/* Parameter sizes (FIPS 203 / FIPS 204), no code references:
 * the core validates and stores against these tables, so a
 * program that never calls a family entry point links no
 * family code. */
struct pqc_kem_sizes {
    size_t bits;
    size_t ek; /* encapsulation (public) key */
    size_t dk; /* decapsulation key, expanded */
    size_t ct; /* ciphertext */
};
struct pqc_dsa_sizes {
    size_t bits;
    size_t pk;
    size_t sk; /* expanded secret key */
    size_t sig;
};
extern const struct pqc_kem_sizes pqc_kem_sizes_table[];
extern const size_t pqc_kem_sizes_count;
extern const struct pqc_dsa_sizes pqc_dsa_sizes_table[];
extern const size_t pqc_dsa_sizes_count;
const struct pqc_kem_sizes *pqc_kem_sizes_for_bits(size_t bits);
const struct pqc_dsa_sizes *pqc_dsa_sizes_for_bits(size_t bits);

/* Key store (psa_pqc.c). Stored material forms: ML-KEM pair
 * = 64-byte (d, z) seed pair, ML-KEM public = ek, ML-DSA
 * pair = 32-byte seed, ML-DSA public = pk, encapsulated
 * secret = the 32-byte shared secret. */
#define PQC_MAX_KEYS 32
#define PQC_MAX_MATERIAL 2592 /* largest stored form: an ML-DSA-87
                                 public key */
typedef struct {
    int in_use;
    psa_key_type_t type;
    size_t bits;
    psa_key_usage_t usage;
    psa_algorithm_t alg;
    size_t material_len;
    uint8_t material[PQC_MAX_MATERIAL];
} pqc_slot;

void pqc_lock_acquire(void);
void pqc_lock_release(void);
psa_status_t pqc_check_init(void);
psa_status_t pqc_create_locked(psa_key_type_t type, size_t bits,
                               psa_key_usage_t usage,
                               psa_algorithm_t alg,
                               const uint8_t *material,
                               size_t material_len,
                               mbedtls_svc_key_id_t *key);
psa_status_t pqc_snapshot(mbedtls_svc_key_id_t key, pqc_slot *out);
psa_status_t pqc_check_creation_attributes(
    const psa_key_attributes_t *attributes);
int pqc_alg_permits(psa_algorithm_t policy, psa_algorithm_t alg,
                    int is_verify);
int pqc_is_hash_mldsa(psa_algorithm_t alg);
void pqc_zeroize(void *buf, size_t len);

/* Randomness and the one-shot randombytes script (psa_pqc.c).
 * The script state is shared: the ML-DSA expansion and
 * deterministic signing arm it, so its controls are core
 * functions. */
psa_status_t pqc_random_locked(uint8_t *out, size_t len);
void pqc_script_arm(const uint8_t *data, size_t len);
int pqc_script_disarm(void);

/* Family expansion (psa_pqc_kem.c / psa_pqc_dsa.c). */
void pqc_kem_expand(size_t bits, const uint8_t *seed,
                    uint8_t *ek, uint8_t *dk);
psa_status_t pqc_dsa_expand(size_t bits, const uint8_t *seed,
                            uint8_t *pk, uint8_t *sk);

#endif /* PSA_PQC_INTERNAL_H */
