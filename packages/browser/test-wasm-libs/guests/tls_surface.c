/* Link surface of the full mbedTLS unit: the addresses of
 * a broad sample of the public API across every module
 * group are taken and counted, so a guest linking the three
 * native spellings (-lmbedtls -lmbedx509 -lmbedcrypto)
 * resolves the whole surface the headers declare. The
 * functional cases live in tls_client.c / tls_server.c /
 * crypto_need.c. */
#include <stdio.h>
#include <string.h>
#include "guest_check.h"
#include <mbedtls/aes.h>
#include <mbedtls/aria.h>
#include <mbedtls/asn1.h>
#include <mbedtls/asn1write.h>
#include <mbedtls/base64.h>
#include <mbedtls/bignum.h>
#include <mbedtls/block_cipher.h>
#include <mbedtls/build_info.h>
#include <mbedtls/camellia.h>
#include <mbedtls/ccm.h>
#include <mbedtls/chacha20.h>
#include <mbedtls/chachapoly.h>
#include <mbedtls/check_config.h>
#include <mbedtls/cipher.h>
#include <mbedtls/cmac.h>
#include <mbedtls/compat-2.x.h>
#include <mbedtls/config_adjust_legacy_crypto.h>
#include <mbedtls/config_adjust_legacy_from_psa.h>
#include <mbedtls/config_adjust_psa_from_legacy.h>
#include <mbedtls/config_adjust_psa_superset_legacy.h>
#include <mbedtls/config_adjust_ssl.h>
#include <mbedtls/config_adjust_x509.h>
#include <mbedtls/config_psa.h>
#include <mbedtls/constant_time.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/debug.h>
#include <mbedtls/des.h>
#include <mbedtls/dhm.h>
#include <mbedtls/ecdh.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/ecjpake.h>
#include <mbedtls/ecp.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/gcm.h>
#include <mbedtls/hkdf.h>
#include <mbedtls/hmac_drbg.h>
#include <mbedtls/lms.h>
#include <mbedtls/mbedtls_config.h>
#include <mbedtls/md.h>
#include <mbedtls/md5.h>
#include <mbedtls/memory_buffer_alloc.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/nist_kw.h>
#include <mbedtls/oid.h>
#include <mbedtls/pem.h>
#include <mbedtls/pk.h>
#include <mbedtls/pkcs12.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/pkcs7.h>
#include <mbedtls/platform.h>
#include <mbedtls/platform_time.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/poly1305.h>
#include <mbedtls/private_access.h>
#include <mbedtls/psa_util.h>
#include <mbedtls/ripemd160.h>
#include <mbedtls/rsa.h>
#include <mbedtls/sha1.h>
#include <mbedtls/sha256.h>
#include <mbedtls/sha3.h>
#include <mbedtls/sha512.h>
#include <mbedtls/ssl.h>
#include <mbedtls/ssl_cache.h>
#include <mbedtls/ssl_ciphersuites.h>
#include <mbedtls/ssl_cookie.h>
#include <mbedtls/ssl_ticket.h>
#include <mbedtls/threading.h>
#include <mbedtls/timing.h>
#include <mbedtls/version.h>
#include <mbedtls/x509.h>
#include <mbedtls/x509_crl.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/x509_csr.h>
#include <psa/build_info.h>
#include <psa/crypto.h>
#include <psa/crypto_adjust_auto_enabled.h>
#include <psa/crypto_adjust_config_dependencies.h>
#include <psa/crypto_adjust_config_key_pair_types.h>
#include <psa/crypto_adjust_config_synonyms.h>
#include <psa/crypto_builtin_composites.h>
#include <psa/crypto_builtin_key_derivation.h>
#include <psa/crypto_builtin_primitives.h>
#include <psa/crypto_compat.h>
#include <psa/crypto_config.h>
#include <psa/crypto_driver_common.h>
#include <psa/crypto_driver_contexts_composites.h>
#include <psa/crypto_driver_contexts_key_derivation.h>
#include <psa/crypto_driver_contexts_primitives.h>
#include <psa/crypto_extra.h>
#include <psa/crypto_legacy.h>
#include <psa/crypto_platform.h>
#include <psa/crypto_se_driver.h>
#include <psa/crypto_sizes.h>
#include <psa/crypto_struct.h>
#include <psa/crypto_types.h>
#include <psa/crypto_values.h>
#include <tinyc_mbedtls_accel.h>

static void *const surface[] = {
  (void *) &mbedtls_aes_cmac_prf_128,
  (void *) &mbedtls_aes_crypt_cfb128,
  (void *) &mbedtls_aes_crypt_ctr,
  (void *) &mbedtls_aes_crypt_ofb,
  (void *) &mbedtls_aes_free,
  (void *) &mbedtls_aes_self_test,
  (void *) &mbedtls_aes_setkey_enc,
  (void *) &mbedtls_aes_xts_init,
  (void *) &mbedtls_aes_xts_setkey_enc,
  (void *) &mbedtls_aria_crypt_cfb128,
  (void *) &mbedtls_aria_crypt_ecb,
  (void *) &mbedtls_aria_init,
  (void *) &mbedtls_aria_setkey_dec,
  (void *) &mbedtls_asn1_find_named_data,
  (void *) &mbedtls_asn1_free_named_data_list,
  (void *) &mbedtls_asn1_get_alg,
  (void *) &mbedtls_asn1_get_bitstring,
  (void *) &mbedtls_asn1_get_bool,
  (void *) &mbedtls_asn1_get_int,
  (void *) &mbedtls_asn1_get_mpi,
  (void *) &mbedtls_asn1_get_tag,
  (void *) &mbedtls_asn1_store_named_data,
  (void *) &mbedtls_asn1_write_algorithm_identifier,
  (void *) &mbedtls_asn1_write_bitstring,
  (void *) &mbedtls_asn1_write_enum,
  (void *) &mbedtls_asn1_write_int,
  (void *) &mbedtls_asn1_write_mpi,
  (void *) &mbedtls_asn1_write_null,
  (void *) &mbedtls_asn1_write_oid,
  (void *) &mbedtls_asn1_write_raw_buffer,
  (void *) &mbedtls_asn1_write_tagged_string,
  (void *) &mbedtls_base64_decode,
  (void *) &mbedtls_base64_self_test,
  (void *) &mbedtls_camellia_crypt_cfb128,
  (void *) &mbedtls_camellia_crypt_ecb,
  (void *) &mbedtls_camellia_init,
  (void *) &mbedtls_camellia_setkey_dec,
  (void *) &mbedtls_ccm_auth_decrypt,
  (void *) &mbedtls_ccm_finish,
  (void *) &mbedtls_ccm_init,
  (void *) &mbedtls_ccm_set_lengths,
  (void *) &mbedtls_ccm_star_auth_decrypt,
  (void *) &mbedtls_ccm_starts,
  (void *) &mbedtls_ccm_update_ad,
  (void *) &mbedtls_chacha20_free,
  (void *) &mbedtls_chacha20_self_test,
  (void *) &mbedtls_chacha20_starts,
  (void *) &mbedtls_chachapoly_auth_decrypt,
  (void *) &mbedtls_chachapoly_finish,
  (void *) &mbedtls_chachapoly_init,
  (void *) &mbedtls_chachapoly_setkey,
  (void *) &mbedtls_chachapoly_update,
  (void *) &mbedtls_cipher_auth_decrypt_ext,
  (void *) &mbedtls_cipher_check_tag,
  (void *) &mbedtls_cipher_cmac_finish,
  (void *) &mbedtls_cipher_cmac_starts,
  (void *) &mbedtls_cipher_crypt,
  (void *) &mbedtls_cipher_free,
  (void *) &mbedtls_cipher_info_from_type,
  (void *) &mbedtls_cipher_init,
  (void *) &mbedtls_cipher_reset,
  (void *) &mbedtls_cipher_set_padding_mode,
  (void *) &mbedtls_cipher_setup,
  (void *) &mbedtls_cipher_update_ad,
  (void *) &mbedtls_cmac_self_test,
  (void *) &mbedtls_ctr_drbg_free,
  (void *) &mbedtls_ctr_drbg_random,
  (void *) &mbedtls_ctr_drbg_reseed,
  (void *) &mbedtls_ctr_drbg_self_test,
  (void *) &mbedtls_ctr_drbg_set_nonce_len,
  (void *) &mbedtls_ctr_drbg_set_reseed_interval,
  (void *) &mbedtls_ctr_drbg_update_seed_file,
  (void *) &mbedtls_debug_set_threshold,
  (void *) &mbedtls_des3_crypt_ecb,
  (void *) &mbedtls_des3_init,
  (void *) &mbedtls_des3_set2key_enc,
  (void *) &mbedtls_des3_set3key_enc,
  (void *) &mbedtls_des_crypt_ecb,
  (void *) &mbedtls_des_init,
  (void *) &mbedtls_des_key_check_weak,
  (void *) &mbedtls_des_self_test,
  (void *) &mbedtls_des_setkey_dec,
  (void *) &mbedtls_dhm_calc_secret,
  (void *) &mbedtls_dhm_get_bitlen,
  (void *) &mbedtls_dhm_get_value,
  (void *) &mbedtls_dhm_make_params,
  (void *) &mbedtls_dhm_parse_dhm,
  (void *) &mbedtls_dhm_read_params,
  (void *) &mbedtls_dhm_self_test,
  (void *) &mbedtls_ecc_group_from_psa,
  (void *) &mbedtls_ecdh_calc_secret,
  (void *) &mbedtls_ecdh_compute_shared,
  (void *) &mbedtls_ecdh_gen_public,
  (void *) &mbedtls_ecdh_get_params,
  (void *) &mbedtls_ecdh_make_params,
  (void *) &mbedtls_ecdh_read_params,
  (void *) &mbedtls_ecdh_setup,
  (void *) &mbedtls_ecdsa_der_to_raw,
  (void *) &mbedtls_ecdsa_from_keypair,
  (void *) &mbedtls_ecdsa_init,
  (void *) &mbedtls_ecdsa_read_signature,
  (void *) &mbedtls_ecdsa_sign,
  (void *) &mbedtls_ecdsa_sign_det_restartable,
  (void *) &mbedtls_ecdsa_verify,
  (void *) &mbedtls_ecdsa_write_signature,
  (void *) &mbedtls_ecjpake_check,
  (void *) &mbedtls_ecjpake_free,
  (void *) &mbedtls_ecjpake_read_round_one,
  (void *) &mbedtls_ecjpake_self_test,
  (void *) &mbedtls_ecjpake_setup,
  (void *) &mbedtls_ecjpake_write_round_two,
  (void *) &mbedtls_ecp_check_privkey,
  (void *) &mbedtls_ecp_check_pubkey,
  (void *) &mbedtls_ecp_curve_info_from_grp_id,
  (void *) &mbedtls_ecp_curve_info_from_tls_id,
  (void *) &mbedtls_ecp_export,
  (void *) &mbedtls_ecp_gen_keypair,
  (void *) &mbedtls_ecp_gen_privkey,
  (void *) &mbedtls_ecp_group_copy,
  (void *) &mbedtls_ecp_group_init,
  (void *) &mbedtls_ecp_grp_id_list,
  (void *) &mbedtls_ecp_keypair_calc_public,
  (void *) &mbedtls_ecp_keypair_get_group_id,
  (void *) &mbedtls_ecp_mul,
  (void *) &mbedtls_ecp_muladd,
  (void *) &mbedtls_ecp_point_cmp,
  (void *) &mbedtls_ecp_point_init,
  (void *) &mbedtls_ecp_point_read_string,
  (void *) &mbedtls_ecp_read_key,
  (void *) &mbedtls_ecp_set_public_key,
  (void *) &mbedtls_ecp_tls_read_group,
  (void *) &mbedtls_ecp_tls_read_point,
  (void *) &mbedtls_ecp_tls_write_point,
  (void *) &mbedtls_ecp_write_key_ext,
  (void *) &mbedtls_entropy_add_source,
  (void *) &mbedtls_entropy_func,
  (void *) &mbedtls_entropy_init,
  (void *) &mbedtls_entropy_source_self_test,
  (void *) &mbedtls_entropy_update_seed_file,
  (void *) &mbedtls_gcm_auth_decrypt,
  (void *) &mbedtls_gcm_finish,
  (void *) &mbedtls_gcm_init,
  (void *) &mbedtls_gcm_setkey,
  (void *) &mbedtls_gcm_update,
  (void *) &mbedtls_high_level_strerr,
  (void *) &mbedtls_hkdf_expand,
  (void *) &mbedtls_hmac_drbg_free,
  (void *) &mbedtls_hmac_drbg_random,
  (void *) &mbedtls_hmac_drbg_reseed,
  (void *) &mbedtls_hmac_drbg_seed_buf,
  (void *) &mbedtls_hmac_drbg_set_entropy_len,
  (void *) &mbedtls_hmac_drbg_set_reseed_interval,
  (void *) &mbedtls_hmac_drbg_update_seed_file,
  (void *) &mbedtls_internal_aes_decrypt,
  (void *) &mbedtls_internal_md5_process,
  (void *) &mbedtls_internal_sha1_process,
  (void *) &mbedtls_internal_sha512_process,
  (void *) &mbedtls_lms_import_public_key,
  (void *) &mbedtls_lms_public_init,
  (void *) &mbedtls_low_level_strerr,
  (void *) &mbedtls_md5,
  (void *) &mbedtls_md5_finish,
  (void *) &mbedtls_md5_init,
  (void *) &mbedtls_md5_starts,
  (void *) &mbedtls_md_clone,
  (void *) &mbedtls_md_finish,
  (void *) &mbedtls_md_get_name,
  (void *) &mbedtls_md_get_type,
  (void *) &mbedtls_md_hmac_finish,
  (void *) &mbedtls_md_hmac_starts,
  (void *) &mbedtls_md_info_from_ctx,
  (void *) &mbedtls_md_info_from_type,
  (void *) &mbedtls_md_list,
  (void *) &mbedtls_md_starts,
  (void *) &mbedtls_mpi_add_abs,
  (void *) &mbedtls_mpi_add_mpi,
  (void *) &mbedtls_mpi_cmp_abs,
  (void *) &mbedtls_mpi_cmp_mpi,
  (void *) &mbedtls_mpi_div_int,
  (void *) &mbedtls_mpi_exp_mod,
  (void *) &mbedtls_mpi_free,
  (void *) &mbedtls_mpi_gen_prime,
  (void *) &mbedtls_mpi_grow,
  (void *) &mbedtls_mpi_inv_mod,
  (void *) &mbedtls_mpi_lsb,
  (void *) &mbedtls_mpi_lt_mpi_ct,
  (void *) &mbedtls_mpi_mod_mpi,
  (void *) &mbedtls_mpi_mul_mpi,
  (void *) &mbedtls_mpi_read_binary,
  (void *) &mbedtls_mpi_read_file,
  (void *) &mbedtls_mpi_safe_cond_assign,
  (void *) &mbedtls_mpi_self_test,
  (void *) &mbedtls_mpi_shift_l,
  (void *) &mbedtls_mpi_shrink,
  (void *) &mbedtls_mpi_sub_abs,
  (void *) &mbedtls_mpi_sub_mpi,
  (void *) &mbedtls_mpi_write_binary,
  (void *) &mbedtls_mpi_write_file,
  (void *) &mbedtls_ms_time,
  (void *) &mbedtls_net_bind,
  (void *) &mbedtls_net_connect,
  (void *) &mbedtls_net_init,
  (void *) &mbedtls_net_recv,
  (void *) &mbedtls_net_send,
  (void *) &mbedtls_net_set_nonblock,
  (void *) &mbedtls_nist_kw_free,
  (void *) &mbedtls_nist_kw_self_test,
  (void *) &mbedtls_nist_kw_unwrap,
  (void *) &mbedtls_oid_from_numeric_string,
  (void *) &mbedtls_oid_get_certificate_policies,
  (void *) &mbedtls_oid_get_ec_grp,
  (void *) &mbedtls_oid_get_extended_key_usage,
  (void *) &mbedtls_oid_get_md_hmac,
  (void *) &mbedtls_oid_get_oid_by_ec_grp,
  (void *) &mbedtls_oid_get_oid_by_md,
  (void *) &mbedtls_oid_get_oid_by_sig_alg,
  (void *) &mbedtls_oid_get_pkcs12_pbe_alg,
  (void *) &mbedtls_oid_get_sig_alg_desc,
  (void *) &mbedtls_pem_free,
  (void *) &mbedtls_pem_read_buffer,
  (void *) &mbedtls_pk_can_do,
  (void *) &mbedtls_pk_copy_from_psa,
  (void *) &mbedtls_pk_debug,
  (void *) &mbedtls_pk_encrypt,
  (void *) &mbedtls_pk_get_bitlen,
  (void *) &mbedtls_pk_get_psa_attributes,
  (void *) &mbedtls_pk_import_into_psa,
  (void *) &mbedtls_pk_init,
  (void *) &mbedtls_pk_parse_keyfile,
  (void *) &mbedtls_pk_parse_public_keyfile,
  (void *) &mbedtls_pk_setup,
  (void *) &mbedtls_pk_sign,
  (void *) &mbedtls_pk_sign_restartable,
  (void *) &mbedtls_pk_verify_ext,
  (void *) &mbedtls_pk_write_key_der,
  (void *) &mbedtls_pk_write_pubkey,
  (void *) &mbedtls_pk_write_pubkey_pem,
  (void *) &mbedtls_pkcs12_pbe,
  (void *) &mbedtls_pkcs5_pbes2,
  (void *) &mbedtls_pkcs5_pbkdf2_hmac,
  (void *) &mbedtls_pkcs5_self_test,
  (void *) &mbedtls_pkcs7_init,
  (void *) &mbedtls_pkcs7_signed_data_verify,
  (void *) &mbedtls_platform_gmtime_r,
  (void *) &mbedtls_platform_teardown,
  (void *) &mbedtls_poly1305_finish,
  (void *) &mbedtls_poly1305_init,
  (void *) &mbedtls_poly1305_self_test,
  (void *) &mbedtls_poly1305_update,
  (void *) &mbedtls_psa_get_random,
  (void *) &mbedtls_ripemd160,
  (void *) &mbedtls_ripemd160_finish,
  (void *) &mbedtls_ripemd160_init,
  (void *) &mbedtls_ripemd160_starts,
  (void *) &mbedtls_rsa_check_privkey,
  (void *) &mbedtls_rsa_check_pubkey,
  (void *) &mbedtls_rsa_copy,
  (void *) &mbedtls_rsa_export_crt,
  (void *) &mbedtls_rsa_free,
  (void *) &mbedtls_rsa_get_bitlen,
  (void *) &mbedtls_rsa_get_md_alg,
  (void *) &mbedtls_rsa_import,
  (void *) &mbedtls_rsa_init,
  (void *) &mbedtls_rsa_pkcs1_encrypt,
  (void *) &mbedtls_rsa_pkcs1_verify,
  (void *) &mbedtls_rsa_public,
  (void *) &mbedtls_rsa_rsaes_oaep_encrypt,
  (void *) &mbedtls_rsa_rsaes_pkcs1_v15_encrypt,
  (void *) &mbedtls_rsa_rsassa_pkcs1_v15_verify,
  (void *) &mbedtls_rsa_rsassa_pss_sign_ext,
  (void *) &mbedtls_rsa_rsassa_pss_verify_ext,
  (void *) &mbedtls_rsa_set_padding,
  (void *) &mbedtls_sha1_clone,
  (void *) &mbedtls_sha1_free,
  (void *) &mbedtls_sha1_self_test,
  (void *) &mbedtls_sha1_update,
  (void *) &mbedtls_sha256,
  (void *) &mbedtls_sha256_finish,
  (void *) &mbedtls_sha256_init,
  (void *) &mbedtls_sha256_starts,
  (void *) &mbedtls_sha3,
  (void *) &mbedtls_sha3_clone,
  (void *) &mbedtls_sha3_free,
  (void *) &mbedtls_sha3_self_test,
  (void *) &mbedtls_sha3_update,
  (void *) &mbedtls_sha512_clone,
  (void *) &mbedtls_sha512_free,
  (void *) &mbedtls_sha512_self_test,
  (void *) &mbedtls_sha512_update,
  (void *) &mbedtls_ssl_cache_get,
  (void *) &mbedtls_ssl_cache_remove,
  (void *) &mbedtls_ssl_cache_set_max_entries,
  (void *) &mbedtls_ssl_check_pending,
  (void *) &mbedtls_ssl_ciphersuite_from_id,
  (void *) &mbedtls_ssl_ciphersuite_get_cipher_key_bitlen,
  (void *) &mbedtls_ssl_conf_alpn_protocols,
  (void *) &mbedtls_ssl_conf_ca_chain,
  (void *) &mbedtls_ssl_conf_cert_req_ca_list,
  (void *) &mbedtls_ssl_conf_ciphersuites,
  (void *) &mbedtls_ssl_conf_dbg,
  (void *) &mbedtls_ssl_conf_dh_param_ctx,
  (void *) &mbedtls_ssl_conf_dtls_anti_replay,
  (void *) &mbedtls_ssl_conf_dtls_cookies,
  (void *) &mbedtls_ssl_conf_endpoint,
  (void *) &mbedtls_ssl_conf_groups,
  (void *) &mbedtls_ssl_conf_legacy_renegotiation,
  (void *) &mbedtls_ssl_conf_max_version,
  (void *) &mbedtls_ssl_conf_new_session_tickets,
  (void *) &mbedtls_ssl_conf_preference_order,
  (void *) &mbedtls_ssl_conf_psk_cb,
  (void *) &mbedtls_ssl_conf_renegotiation,
  (void *) &mbedtls_ssl_conf_renegotiation_period,
  (void *) &mbedtls_ssl_conf_session_cache,
  (void *) &mbedtls_ssl_conf_session_tickets_cb,
  (void *) &mbedtls_ssl_conf_sig_hashes,
  (void *) &mbedtls_ssl_conf_tls13_enable_signal_new_session_tickets,
  (void *) &mbedtls_ssl_conf_transport,
  (void *) &mbedtls_ssl_config_defaults,
  (void *) &mbedtls_ssl_config_init,
  (void *) &mbedtls_ssl_context_save,
  (void *) &mbedtls_ssl_cookie_init,
  (void *) &mbedtls_ssl_cookie_setup,
  (void *) &mbedtls_ssl_get_alpn_protocol,
  (void *) &mbedtls_ssl_get_ciphersuite,
  (void *) &mbedtls_ssl_get_ciphersuite_id_from_ssl,
  (void *) &mbedtls_ssl_get_hs_sni,
  (void *) &mbedtls_ssl_get_max_out_record_payload,
  (void *) &mbedtls_ssl_get_peer_cert,
  (void *) &mbedtls_ssl_get_record_expansion,
  (void *) &mbedtls_ssl_get_verify_result,
  (void *) &mbedtls_ssl_handshake,
  (void *) &mbedtls_ssl_init,
  (void *) &mbedtls_ssl_read,
  (void *) &mbedtls_ssl_send_alert_message,
  (void *) &mbedtls_ssl_session_init,
  (void *) &mbedtls_ssl_session_reset,
  (void *) &mbedtls_ssl_set_bio,
  (void *) &mbedtls_ssl_set_client_transport_id,
  (void *) &mbedtls_ssl_set_export_keys_cb,
  (void *) &mbedtls_ssl_set_hs_authmode,
  (void *) &mbedtls_ssl_set_hs_dn_hints,
  (void *) &mbedtls_ssl_set_hs_psk,
  (void *) &mbedtls_ssl_set_session,
  (void *) &mbedtls_ssl_set_verify,
  (void *) &mbedtls_ssl_ticket_free,
  (void *) &mbedtls_ssl_ticket_rotate,
  (void *) &mbedtls_ssl_tls_prf,
  (void *) &mbedtls_strerror,
  (void *) &mbedtls_timing_get_final_delay,
  (void *) &mbedtls_timing_set_delay,
  (void *) &mbedtls_version_get_number,
  (void *) &mbedtls_version_get_string_full,
  (void *) &mbedtls_x509_crl_info,
  (void *) &mbedtls_x509_crl_parse,
  (void *) &mbedtls_x509_crl_parse_file,
  (void *) &mbedtls_x509_crt_check_key_usage,
  (void *) &mbedtls_x509_crt_get_ca_istrue,
  (void *) &mbedtls_x509_crt_init,
  (void *) &mbedtls_x509_crt_parse,
  (void *) &mbedtls_x509_crt_parse_der,
  (void *) &mbedtls_x509_crt_parse_der_with_ext_cb,
  (void *) &mbedtls_x509_crt_parse_path,
  (void *) &mbedtls_x509_crt_verify_info,
  (void *) &mbedtls_x509_crt_verify_with_profile,
  (void *) &mbedtls_x509_csr_info,
  (void *) &mbedtls_x509_csr_parse,
  (void *) &mbedtls_x509_csr_parse_der_with_ext_cb,
  (void *) &mbedtls_x509_dn_gets,
  (void *) &mbedtls_x509_parse_subject_alt_name,
  (void *) &mbedtls_x509_string_to_names,
  (void *) &mbedtls_x509_time_gmtime,
  (void *) &mbedtls_x509_time_is_past,
  (void *) &mbedtls_x509write_crt_free,
  (void *) &mbedtls_x509write_crt_pem,
  (void *) &mbedtls_x509write_crt_set_basic_constraints,
  (void *) &mbedtls_x509write_crt_set_extension,
  (void *) &mbedtls_x509write_crt_set_issuer_name,
  (void *) &mbedtls_x509write_crt_set_md_alg,
  (void *) &mbedtls_x509write_crt_set_serial,
  (void *) &mbedtls_x509write_crt_set_subject_alternative_name,
  (void *) &mbedtls_x509write_crt_set_subject_key_identifier,
  (void *) &mbedtls_x509write_crt_set_validity,
  (void *) &mbedtls_x509write_csr_der,
  (void *) &mbedtls_x509write_csr_init,
  (void *) &mbedtls_x509write_csr_set_extension,
  (void *) &mbedtls_x509write_csr_set_key_usage,
  (void *) &mbedtls_x509write_csr_set_ns_cert_type,
  (void *) &mbedtls_x509write_csr_set_subject_name,
  (void *) &psa_aead_decrypt,
  (void *) &psa_aead_encrypt,
  (void *) &psa_aead_finish,
  (void *) &psa_aead_set_lengths,
  (void *) &psa_aead_update,
  (void *) &psa_aead_verify,
  (void *) &psa_asymmetric_encrypt,
  (void *) &psa_cipher_decrypt,
  (void *) &psa_cipher_encrypt,
  (void *) &psa_cipher_finish,
  (void *) &psa_cipher_set_iv,
  (void *) &psa_close_key,
  (void *) &psa_crypto_driver_pake_get_cipher_suite,
  (void *) &psa_crypto_driver_pake_get_password_len,
  (void *) &psa_crypto_driver_pake_get_peer_len,
  (void *) &psa_crypto_driver_pake_get_user_len,
  (void *) &psa_destroy_key,
  (void *) &psa_export_public_key,
  (void *) &psa_generate_key_custom,
  (void *) &psa_generate_random,
  (void *) &psa_hash_abort,
  (void *) &psa_hash_compare,
  (void *) &psa_hash_finish,
  (void *) &psa_hash_update,
  (void *) &psa_import_key,
  (void *) &psa_interruptible_set_max_ops,
  (void *) &psa_key_derivation_get_capacity,
  (void *) &psa_key_derivation_input_integer,
  (void *) &psa_key_derivation_key_agreement,
  (void *) &psa_key_derivation_output_key,
  (void *) &psa_key_derivation_output_key_ext,
  (void *) &psa_key_derivation_setup,
  (void *) &psa_mac_compute,
  (void *) &psa_mac_sign_setup,
  (void *) &psa_mac_verify,
  (void *) &psa_mac_verify_setup,
  (void *) &psa_pake_abort,
  (void *) &psa_pake_input,
  (void *) &psa_pake_set_password_key,
  (void *) &psa_pake_set_role,
  (void *) &psa_pake_setup,
  (void *) &psa_raw_key_agreement,
  (void *) &psa_sign_hash,
  (void *) &psa_sign_hash_complete,
  (void *) &psa_sign_hash_start,
  (void *) &psa_verify_hash,
  (void *) &psa_verify_hash_complete,
  (void *) &psa_verify_hash_start,
  (void *) &tinyc_mbedtls_set_accel,
};

int main(void) {
  size_t n = sizeof(surface) / sizeof(surface[0]);
  size_t live = 0;
  for (size_t i = 0; i < n; i++) if (surface[i]) live++;
  printf("surface: %zu entries, %zu live\n", n, live);
  CK("surface_all_live", live == n);
  DONE();
}
