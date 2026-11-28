/* Default libraries battery: PSA step probe for the macOS
   TLS 1.3 server hang. The bundled mbedTLS server stalls
   inside the SERVER_HELLO handshake step: the ClientHello
   step completes (psa_crypto_init and the HKDF-Extract of
   key_schedule_stage_early included), the server random is
   drawn, and the step never returns, with no further bio or
   rng call. The calls the SERVER_HELLO step makes in that
   window, in order, are the PSA ECC key-slot operations:
   psa_generate_key, psa_export_public_key,
   psa_get_key_attributes, psa_raw_key_agreement and
   psa_destroy_key (vendor-mbedtls ssl_tls13_generic.c,
   ssl_tls13_keys.c), followed by more HKDF derivations.
   This probe issues exactly those calls, with the same key
   attributes the TLS 1.3 code uses (secp256r1, usage DERIVE,
   alg ECDH), one at a time, printing an entry and a return
   marker per call to stderr. Whichever marker has an entry
   with no return is the blocking call. Two extra controls
   split the ECC generation itself: psa_generate_random
   draws (a constant stream would starve the private-key
   candidate loop) and an AES key generation (slots and RNG
   with no EC arithmetic). The init, hash and HKDF steps are
   controls too: they already ran inside the completed
   ClientHello step, so they are expected to pass; if one of
   them blocks instead, the layering changes.
   Observation only: the probe changes no library behaviour.
   Usage: default_libs_psaprobe (no arguments) */
#include <stdio.h>
#include <string.h>
#include "psa/crypto.h"

#ifndef _WIN32
#include <signal.h>
#include <unistd.h>
static volatile const char *probe_step = "start";
static void probe_watchdog(int sig) {
    (void) sig;
    char buf[160];
    int n = snprintf(buf, sizeof(buf),
        "psaprobe: STUCK at %s after 60s\n", probe_step);
    if (n > 0) { ssize_t w = write(2, buf, (size_t) n); (void) w; }
    _exit(2);
}
#endif

static int failures = 0;

#define ENTER(name) do { \
        fprintf(stderr, "psaprobe: -> %s\n", name); \
    } while (0)
#define LEAVE(name, status) do { \
        fprintf(stderr, "psaprobe: <- %s status=%d\n", \
                name, (int) (status)); \
        if ((status) != PSA_SUCCESS) failures++; \
    } while (0)
#ifndef _WIN32
#define AT(name) (probe_step = (name))
#else
#define AT(name) ((void) 0)
#endif

int main(void) {
    psa_status_t status;
    psa_key_attributes_t attr;
    psa_key_id_t priv = MBEDTLS_SVC_KEY_ID_INIT;
    psa_key_id_t peer = MBEDTLS_SVC_KEY_ID_INIT;
    unsigned char pub[PSA_EXPORT_PUBLIC_KEY_MAX_SIZE];
    size_t pub_len = 0;
    unsigned char peer_pub[PSA_EXPORT_PUBLIC_KEY_MAX_SIZE];
    size_t peer_pub_len = 0;
    unsigned char secret[PSA_RAW_KEY_AGREEMENT_OUTPUT_MAX_SIZE];
    size_t secret_len = 0;
    unsigned char digest[PSA_HASH_MAX_SIZE];
    size_t digest_len = 0;
    static const unsigned char zeroes[32] = { 0 };
    unsigned char derived[32];

#ifndef _WIN32
    signal(SIGALRM, probe_watchdog);
    alarm(60);
#endif

    /* Layout datum for cross-target comparison: the ssl
       library allocates the derivation operation on its own
       stack from these same headers, so a size that differs
       between targets is itself a finding. */
    fprintf(stderr, "psaprobe: sizeof(psa_key_attributes_t)=%lu "
            "sizeof(psa_key_derivation_operation_t)=%lu "
            "sizeof(size_t)=%lu\n",
            (unsigned long) sizeof(psa_key_attributes_t),
            (unsigned long) sizeof(psa_key_derivation_operation_t),
            (unsigned long) sizeof(size_t));

    AT("psa_crypto_init");
    ENTER("psa_crypto_init");
    status = psa_crypto_init();
    LEAVE("psa_crypto_init", status);
    if (status != PSA_SUCCESS) return 1;

    /* RNG stream check, before any key operation: the ECC
       private-key generator draws candidates from the PSA
       global DRBG and retries until one lands in range, so a
       constant or zero stream would present exactly as a
       generate_key that never returns. Two draws, printed:
       identical or all-zero output names the RNG layer; two
       different non-zero draws clear it. */
    AT("psa_generate_random");
    ENTER("psa_generate_random");
    {
        unsigned char r1[32], r2[32];
        int all_zero = 1;
        int identical;
        size_t i;
        status = psa_generate_random(r1, sizeof(r1));
        if (status == PSA_SUCCESS) {
            status = psa_generate_random(r2, sizeof(r2));
        }
        LEAVE("psa_generate_random", status);
        for (i = 0; i < sizeof(r1); i++) {
            if (r1[i] != 0) all_zero = 0;
        }
        identical = (memcmp(r1, r2, sizeof(r1)) == 0);
        /* Printed byte by byte, not as one long argument
           list: the riscv64 backend passes the 8th and later
           variadic arguments through stack slots whose high
           bits are not cleaned for byte-sized values, which
           garbles wide argument lists on that target (found
           by this probe; see the round's CHECK). The bytes
           are the datum; the print shape is not. */
        fprintf(stderr, "psaprobe: random draw1=");
        for (i = 0; i < 4; i++) fprintf(stderr, "%02x", r1[i]);
        fprintf(stderr, " draw2=");
        for (i = 0; i < 4; i++) fprintf(stderr, "%02x", r2[i]);
        fprintf(stderr, " identical=%d all_zero=%d\n",
                identical, all_zero);
    }

    /* Slot-machinery control: an AES key generation takes a
       key slot and draws key material from the same DRBG but
       does no EC arithmetic. If this returns and the ECC
       generation below does not, the stall is in the EC path
       (private-key candidate loop or the public-key scalar
       multiplication), not in slots or the RNG. */
    AT("psa_generate_key (AES control)");
    ENTER("psa_generate_key (AES control)");
    {
        psa_key_attributes_t aattr = psa_key_attributes_init();
        psa_key_id_t aes_key = MBEDTLS_SVC_KEY_ID_INIT;
        psa_set_key_usage_flags(&aattr, PSA_KEY_USAGE_ENCRYPT |
                                PSA_KEY_USAGE_EXPORT);
        psa_set_key_algorithm(&aattr, PSA_ALG_CTR);
        psa_set_key_type(&aattr, PSA_KEY_TYPE_AES);
        psa_set_key_bits(&aattr, 128);
        status = psa_generate_key(&aattr, &aes_key);
        LEAVE("psa_generate_key (AES control)", status);
        if (status == PSA_SUCCESS) {
            psa_destroy_key(aes_key);
        }
        psa_reset_key_attributes(&aattr);
    }

    /* The attributes are the ones
       mbedtls_ssl_tls13_generate_and_write_xxdh_key_exchange
       sets for the ephemeral ECDH key: usage DERIVE only,
       alg ECDH, ECC key pair secp256r1, 256 bits. */
    attr = psa_key_attributes_init();
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_DERIVE);
    psa_set_key_algorithm(&attr, PSA_ALG_ECDH);
    psa_set_key_type(&attr,
                     PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attr, 256);

    AT("psa_generate_key");
    ENTER("psa_generate_key");
    status = psa_generate_key(&attr, &priv);
    LEAVE("psa_generate_key", status);
    if (status != PSA_SUCCESS) return 1;

    AT("psa_export_public_key");
    ENTER("psa_export_public_key");
    status = psa_export_public_key(priv, pub, sizeof(pub), &pub_len);
    LEAVE("psa_export_public_key", status);
    fprintf(stderr, "psaprobe: public key len=%lu first=0x%02x\n",
            (unsigned long) pub_len, pub_len ? pub[0] : 0);

    /* calc_shared_secret reads the attributes back before
       agreeing; mirror that call too. */
    AT("psa_get_key_attributes");
    ENTER("psa_get_key_attributes");
    {
        psa_key_attributes_t got = psa_key_attributes_init();
        status = psa_get_key_attributes(priv, &got);
        LEAVE("psa_get_key_attributes", status);
        fprintf(stderr, "psaprobe: attributes bits=%lu\n",
                (unsigned long) psa_get_key_bits(&got));
        psa_reset_key_attributes(&got);
    }

    AT("psa_generate_key (peer)");
    ENTER("psa_generate_key (peer)");
    status = psa_generate_key(&attr, &peer);
    LEAVE("psa_generate_key (peer)", status);
    if (status != PSA_SUCCESS) return 1;

    AT("psa_export_public_key (peer)");
    ENTER("psa_export_public_key (peer)");
    status = psa_export_public_key(peer, peer_pub, sizeof(peer_pub),
                                   &peer_pub_len);
    LEAVE("psa_export_public_key (peer)", status);

    AT("psa_raw_key_agreement");
    ENTER("psa_raw_key_agreement");
    status = psa_raw_key_agreement(PSA_ALG_ECDH, priv,
                                   peer_pub, peer_pub_len,
                                   secret, sizeof(secret),
                                   &secret_len);
    LEAVE("psa_raw_key_agreement", status);
    fprintf(stderr, "psaprobe: shared secret len=%lu\n",
            (unsigned long) secret_len);

    AT("psa_destroy_key");
    ENTER("psa_destroy_key");
    status = psa_destroy_key(priv);
    LEAVE("psa_destroy_key", status);
    ENTER("psa_destroy_key (peer)");
    status = psa_destroy_key(peer);
    LEAVE("psa_destroy_key (peer)", status);

    /* Controls: hash and the two HKDF derivation shapes the
       key schedule uses (EXTRACT in evolve_secret, EXPAND in
       derive_secret). Both already ran inside the completed
       ClientHello step (stage_early), so both should pass;
       they close the window behind the agreement. */
    AT("psa_hash_compute");
    ENTER("psa_hash_compute");
    status = psa_hash_compute(PSA_ALG_SHA_256,
                              (const unsigned char *) "abc", 3,
                              digest, sizeof(digest), &digest_len);
    LEAVE("psa_hash_compute", status);

    AT("psa_key_derivation HKDF_EXTRACT");
    ENTER("psa_key_derivation HKDF_EXTRACT");
    {
        psa_key_derivation_operation_t op =
            PSA_KEY_DERIVATION_OPERATION_INIT;
        status = psa_key_derivation_setup(
            &op, PSA_ALG_HKDF_EXTRACT(PSA_ALG_SHA_256));
        if (status == PSA_SUCCESS) {
            status = psa_key_derivation_input_bytes(
                &op, PSA_KEY_DERIVATION_INPUT_SALT, zeroes, 32);
        }
        if (status == PSA_SUCCESS) {
            status = psa_key_derivation_input_bytes(
                &op, PSA_KEY_DERIVATION_INPUT_SECRET, zeroes, 32);
        }
        if (status == PSA_SUCCESS) {
            status = psa_key_derivation_output_bytes(
                &op, derived, sizeof(derived));
        }
        psa_key_derivation_abort(&op);
    }
    LEAVE("psa_key_derivation HKDF_EXTRACT", status);

    AT("psa_key_derivation HKDF_EXPAND");
    ENTER("psa_key_derivation HKDF_EXPAND");
    {
        static const unsigned char label[] = "derived";
        psa_key_derivation_operation_t op =
            PSA_KEY_DERIVATION_OPERATION_INIT;
        status = psa_key_derivation_setup(
            &op, PSA_ALG_HKDF_EXPAND(PSA_ALG_SHA_256));
        if (status == PSA_SUCCESS) {
            status = psa_key_derivation_input_bytes(
                &op, PSA_KEY_DERIVATION_INPUT_SECRET, derived, 32);
        }
        if (status == PSA_SUCCESS) {
            status = psa_key_derivation_input_bytes(
                &op, PSA_KEY_DERIVATION_INPUT_INFO, label,
                sizeof(label) - 1);
        }
        if (status == PSA_SUCCESS) {
            status = psa_key_derivation_output_bytes(
                &op, derived, sizeof(derived));
        }
        psa_key_derivation_abort(&op);
    }
    LEAVE("psa_key_derivation HKDF_EXPAND", status);

#ifndef _WIN32
    alarm(0);
#endif
    if (failures) {
        printf("psaprobe: %d step(s) failed\n", failures);
        return 1;
    }
    printf("psaprobe: all steps ok\n");
    return 0;
}
