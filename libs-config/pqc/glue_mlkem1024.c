/* Glue between psa_pqc.c and the vendored ML-KEM-1024 clean
 * implementation (vendor-pqc/ml-kem-1024). The vendored code is
 * unmodified; this unit only forwards to its derand entry
 * points, which kem.h declares. */
#include "../../vendor-pqc/ml-kem-1024/api.h"
#include "../../vendor-pqc/ml-kem-1024/kem.h"
#include "tinyc_pqc_ops.h"

static void expand(const uint8_t *coins, uint8_t *ek, uint8_t *dk)
{
    PQCLEAN_MLKEM1024_CLEAN_crypto_kem_keypair_derand(ek, dk, coins);
}

static void enc_derand(const uint8_t *ek, const uint8_t *coins,
                       uint8_t *ct, uint8_t *ss)
{
    PQCLEAN_MLKEM1024_CLEAN_crypto_kem_enc_derand(ct, ss, ek, coins);
}

static void dec(const uint8_t *dk, const uint8_t *ct, uint8_t *ss)
{
    PQCLEAN_MLKEM1024_CLEAN_crypto_kem_dec(ss, ct, dk);
}

const struct tinyc_pqc_kem_ops tinyc_pqc_mlkem1024_ops = {
    expand, enc_derand, dec
};
