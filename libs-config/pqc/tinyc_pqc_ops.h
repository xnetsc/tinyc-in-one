/* Internal dispatch tables for the bundled post-quantum library.
 *
 * Each vendored parameter set has its own translation unit (the
 * sets share header names with different contents, so they cannot
 * be included together), exporting one ops table. psa_pqc.c holds
 * the PSA key store and dispatches through these tables; the
 * vendored implementations are not modified.
 */
#ifndef TINYC_PQC_OPS_H
#define TINYC_PQC_OPS_H

#include <stddef.h>
#include <stdint.h>

struct tinyc_pqc_kem_ops {
    /* Expand the (d, z) seed pair into (ek, dk). */
    void (*expand)(const uint8_t *coins, uint8_t *ek, uint8_t *dk);
    /* Encapsulate with the given 32-byte coin (the message m). */
    void (*enc_derand)(const uint8_t *ek, const uint8_t *coins,
                       uint8_t *ct, uint8_t *ss);
    /* Decapsulate; implicit rejection is inside. */
    void (*dec)(const uint8_t *dk, const uint8_t *ct, uint8_t *ss);
};

struct tinyc_pqc_dsa_ops {
    /* Expand the seed held by the randombytes source (armed by
     * psa_pqc.c for the duration of this call) into (pk, sk). */
    void (*keypair)(uint8_t *pk, uint8_t *sk);
    /* Sign with a context; the hedged form draws its rnd from
     * the randombytes source, the deterministic form is armed
     * with zero coins by psa_pqc.c. */
    int (*sign_ctx)(uint8_t *sig, size_t *siglen,
                    const uint8_t *m, size_t mlen,
                    const uint8_t *ctx, size_t ctxlen,
                    const uint8_t *sk);
    /* Verify with a context. 0 on success. */
    int (*verify_ctx)(const uint8_t *sig, size_t siglen,
                      const uint8_t *m, size_t mlen,
                      const uint8_t *ctx, size_t ctxlen,
                      const uint8_t *pk);
};

extern const struct tinyc_pqc_kem_ops tinyc_pqc_mlkem512_ops;
extern const struct tinyc_pqc_kem_ops tinyc_pqc_mlkem768_ops;
extern const struct tinyc_pqc_kem_ops tinyc_pqc_mlkem1024_ops;
extern const struct tinyc_pqc_dsa_ops tinyc_pqc_mldsa44_ops;
extern const struct tinyc_pqc_dsa_ops tinyc_pqc_mldsa65_ops;
extern const struct tinyc_pqc_dsa_ops tinyc_pqc_mldsa87_ops;

#endif /* TINYC_PQC_OPS_H */
