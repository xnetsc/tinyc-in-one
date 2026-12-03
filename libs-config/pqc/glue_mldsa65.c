/* Glue between psa_pqc.c and the vendored ML-DSA-65 clean
 * implementation (vendor-pqc/ml-dsa-65). The vendored code is
 * unmodified. Its keypair draws the seed from the randombytes
 * source and its hedged signing draws rnd the same way;
 * psa_pqc.c arms that source for the duration of the call
 * (the seed for keypair expansion, zero coins for the
 * deterministic form), which is the integration form the
 * implementation's own test harness uses. */
#include "../../vendor-pqc/ml-dsa-65/api.h"
#include "../../vendor-pqc/ml-dsa-65/sign.h"
#include "tinyc_pqc_ops.h"

static void keypair(uint8_t *pk, uint8_t *sk)
{
    PQCLEAN_MLDSA65_CLEAN_crypto_sign_keypair(pk, sk);
}

static int sign_ctx(uint8_t *sig, size_t *siglen,
                    const uint8_t *m, size_t mlen,
                    const uint8_t *ctx, size_t ctxlen,
                    const uint8_t *sk)
{
    return PQCLEAN_MLDSA65_CLEAN_crypto_sign_signature_ctx(
        sig, siglen, m, mlen, ctx, ctxlen, sk);
}

static int verify_ctx(const uint8_t *sig, size_t siglen,
                      const uint8_t *m, size_t mlen,
                      const uint8_t *ctx, size_t ctxlen,
                      const uint8_t *pk)
{
    return PQCLEAN_MLDSA65_CLEAN_crypto_sign_verify_ctx(
        sig, siglen, m, mlen, ctx, ctxlen, pk);
}

const struct tinyc_pqc_dsa_ops tinyc_pqc_mldsa65_ops = {
    keypair, sign_ctx, verify_ctx
};
