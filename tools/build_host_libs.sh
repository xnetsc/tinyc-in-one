#!/usr/bin/env bash
# Build the host-flavoured static archives the compiler binary
# itself links for its URL support (core/tcc_url.c): libcurl with
# mbedTLS as its TLS backend, from the same vendored sources and
# the same linux-gnu family configuration as the bundled default
# libraries (compare tools/build_default_libs.sh). The difference
# is only the flavour: these archives are compiled with the host
# compiler against the host's own headers and libc, because they
# run inside the compiler process, not inside compiled programs.
#
# Output: build/host-libs/{libcurl.a,libmbedtls.a,libmbedx509.a,
# libmbedcrypto.a}. build.sh rebuilds them when missing.
#
# The flavour is selectable for the other host builds:
# HOST_LIBS_OUT names the output directory, HOST_LIBS_CFG the
# libs-config family whose configuration headers describe the
# host platform, and CC/AR the toolchain that runs on (or targets)
# that host. The defaults are the Linux host flavour; build.sh
# asks for a windows-family set built with the MinGW cross
# compiler for the Windows host build, a linux-gnu set built with
# the aarch64 cross compiler for the aarch64 crosshost bodies, and
# mac-test-bundle/build-mac.sh asks for a darwin-family set built
# with the Mac's clang.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${HOST_LIBS_OUT:-$ROOT/build/host-libs}"
WORK="${OUT}-work"
CC="${CC:-cc}"
AR="${AR:-ar}"
CFG="${HOST_LIBS_CFG:-$ROOT/libs-config/linux-gnu}"

rm -rf "$WORK"
mkdir -p "$WORK" "$OUT"

CFLAGS="-O2 -fno-stack-protector -D_FORTIFY_SOURCE=0 -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-strict-aliasing -w ${HOST_LIBS_CFLAGS:-}"

# ------------------------------------------------------------------
# libcurl (host flavour)

V="$WORK/curl-src"
mkdir -p "$V"
cp -r "$ROOT/vendor-curl/lib" "$ROOT/vendor-curl/include" "$V/"
for p in "$ROOT"/libs-config/patches/curl-*.patch; do
  [ -e "$p" ] || continue
  python3 "$ROOT/tools/apply_patch.py" "$p" "$V"
done

# Source groups exactly as the default-library build derives them
# from vendor-curl/lib/Makefile.inc.
extract_list() { # file var-prefix tag
  awk -v pre="$2" '
    $0 ~ "^" pre " =" { grab=1; sub(/^[^=]*=[ \t]*/, ""); }
    grab {
      line=$0; cont=(line ~ /\\[ \t]*$/); gsub(/\\/, "", line);
      n=split(line, parts, /[ \t]+/);
      for (i=1;i<=n;i++) if (parts[i] != "") print parts[i];
      if (!cont) grab=0;
    }' "$1"
}
LIB_CFILES="$(extract_list "$ROOT/vendor-curl/lib/Makefile.inc" LIB_CFILES)"
LIB_VAUTH_CFILES="$(extract_list "$ROOT/vendor-curl/lib/Makefile.inc" LIB_VAUTH_CFILES)"
LIB_VTLS_CFILES="$(extract_list "$ROOT/vendor-curl/lib/Makefile.inc" LIB_VTLS_CFILES)"
LIB_VQUIC_CFILES="$(extract_list "$ROOT/vendor-curl/lib/Makefile.inc" LIB_VQUIC_CFILES)"
LIB_VSSH_CFILES="$(extract_list "$ROOT/vendor-curl/lib/Makefile.inc" LIB_VSSH_CFILES)"

mkdir -p "$WORK/curl-obj"
for f in $LIB_CFILES $LIB_VAUTH_CFILES $LIB_VTLS_CFILES $LIB_VQUIC_CFILES $LIB_VSSH_CFILES; do
  o="$WORK/curl-obj/$(echo "$f" | tr '/' '_').o"
  # shellcheck disable=SC2086
  $CC $CFLAGS -DBUILDING_LIBCURL -DCURL_STATICLIB -DHAVE_CONFIG_H -D_GNU_SOURCE \
    -I"$CFG" -I"$V/lib" -I"$V/include" -I"$ROOT/vendor-mbedtls/include" \
    -c "$V/lib/$f" -o "$o"
done
# shellcheck disable=SC2086
$AR rcs "$OUT/libcurl.a" $WORK/curl-obj/*.o
echo "built $OUT/libcurl.a (host flavour)"

# ------------------------------------------------------------------
# mbedTLS (host flavour): crypto, x509 and tls libraries with the
# linux-gnu family configuration and the native acceleration
# dispatch, same as the default-library build.

MB="$WORK/mbedtls-src"
mkdir -p "$MB"
cp -r "$ROOT/vendor-mbedtls/library" "$ROOT/vendor-mbedtls/include" "$MB/"
for p in "$ROOT"/libs-config/patches/mbedtls-*.patch; do
  [ -e "$p" ] || continue
  python3 "$ROOT/tools/apply_patch.py" "$p" "$MB"
done
cp "$ROOT/libs-config/tinyc_mbedtls_accel.c" "$MB/library/"
cp "$ROOT/libs-config/mbedtls_aes_x86_simd.c" "$MB/library/"
cp "$ROOT/libs-config/mbedtls_sha256_x86_simd.c" "$MB/library/"
cp "$ROOT/libs-config/mbedtls_aes_neon_simd.c" "$MB/library/"
cp "$ROOT/libs-config/mbedtls_sha256_neon_simd.c" "$MB/library/"
cp "$ROOT/wasm-backend/include/tinyc_mbedtls_accel.h" "$MB/include/"

# The acceleration flags describe the CPU the archives will run
# on, which is the compiler's target, not the build machine's:
# a cross build (MinGW, aarch64 crosshost) runs elsewhere.
case "$($CC -dumpmachine 2>/dev/null)" in
  x86_64*) HW_FLAGS="-maes -mpclmul -msse4.1" ;;
  aarch64*|arm64*) HW_FLAGS="-march=armv8-a+crypto" ;;
  *) HW_FLAGS="" ;;
esac

CRYPTO_SRCS="aes.c aesni.c aesce.c aria.c asn1parse.c asn1write.c base64.c
  bignum.c bignum_core.c bignum_mod.c bignum_mod_raw.c block_cipher.c
  camellia.c ccm.c chacha20.c chachapoly.c cipher.c cipher_wrap.c
  constant_time.c cmac.c ctr_drbg.c des.c dhm.c ecdh.c ecdsa.c ecjpake.c
  ecp.c ecp_curves.c ecp_curves_new.c entropy.c entropy_poll.c error.c
  gcm.c hkdf.c hmac_drbg.c lmots.c lms.c md.c md5.c memory_buffer_alloc.c
  nist_kw.c oid.c padlock.c pem.c pk.c pk_ecc.c pk_wrap.c pkcs12.c
  pkcs5.c pkparse.c pkwrite.c platform.c platform_util.c poly1305.c
  psa_crypto.c psa_crypto_aead.c psa_crypto_cipher.c psa_crypto_client.c
  psa_crypto_driver_wrappers_no_static.c psa_crypto_ecp.c
  psa_crypto_ffdh.c psa_crypto_hash.c psa_crypto_mac.c psa_crypto_pake.c
  psa_crypto_rsa.c psa_crypto_se.c psa_crypto_slot_management.c
  psa_crypto_storage.c psa_its_file.c psa_util.c ripemd160.c rsa.c
  rsa_alt_helpers.c sha1.c sha256.c sha512.c sha3.c threading.c timing.c
  tinyc_mbedtls_accel.c mbedtls_aes_x86_simd.c mbedtls_sha256_x86_simd.c
  mbedtls_aes_neon_simd.c mbedtls_sha256_neon_simd.c version.c
  version_features.c"
X509_SRCS="pkcs7.c x509.c x509_create.c x509_crl.c x509_crt.c x509_csr.c x509write.c
  x509write_crt.c x509write_csr.c"
TLS_SRCS="debug.c mps_reader.c mps_trace.c net_sockets.c ssl_cache.c ssl_ciphersuites.c
  ssl_client.c ssl_cookie.c ssl_debug_helpers_generated.c ssl_msg.c ssl_ticket.c
  ssl_tls.c ssl_tls12_client.c ssl_tls12_server.c ssl_tls13_client.c
  ssl_tls13_generic.c ssl_tls13_keys.c ssl_tls13_server.c"

mkdir -p "$WORK/mb-obj"
for f in $CRYPTO_SRCS; do
  case "$f" in *.h) continue ;; esac
  o="$WORK/mb-obj/crypto_$(basename "$f").o"
  # shellcheck disable=SC2086
  $CC $CFLAGS $HW_FLAGS -DMBEDTLS_NO_UDBL_DIVISION -DMBEDTLS_TINYC_ACCEL_NATIVE \
    -I"$CFG" -I"$MB/include" -I"$MB/library" -c "$MB/library/$f" -o "$o"
done
# shellcheck disable=SC2086
$AR rcs "$OUT/libmbedcrypto.a" $WORK/mb-obj/crypto_*.o
for f in $X509_SRCS; do
  o="$WORK/mb-obj/x509_$(basename "$f").o"
  # shellcheck disable=SC2086
  $CC $CFLAGS -DMBEDTLS_NO_UDBL_DIVISION \
    -I"$CFG" -I"$MB/include" -I"$MB/library" -c "$MB/library/$f" -o "$o"
done
# shellcheck disable=SC2086
$AR rcs "$OUT/libmbedx509.a" $WORK/mb-obj/x509_*.o
for f in $TLS_SRCS; do
  o="$WORK/mb-obj/tls_$(basename "$f").o"
  # shellcheck disable=SC2086
  $CC $CFLAGS -DMBEDTLS_NO_UDBL_DIVISION \
    -I"$CFG" -I"$MB/include" -I"$MB/library" -c "$MB/library/$f" -o "$o"
done
# shellcheck disable=SC2086
$AR rcs "$OUT/libmbedtls.a" $WORK/mb-obj/tls_*.o
echo "built $OUT/libmbedtls.a $OUT/libmbedx509.a $OUT/libmbedcrypto.a (host flavour)"

rm -rf "$WORK"
