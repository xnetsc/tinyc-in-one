var TinycWeb = (() => {
  var __defProp = Object.defineProperty;
  var __getOwnPropDesc = Object.getOwnPropertyDescriptor;
  var __getOwnPropNames = Object.getOwnPropertyNames;
  var __hasOwnProp = Object.prototype.hasOwnProperty;
  var __esm = (fn, res) => function __init() {
    return fn && (res = (0, fn[__getOwnPropNames(fn)[0]])(fn = 0)), res;
  };
  var __export = (target, all) => {
    for (var name in all)
      __defProp(target, name, { get: all[name], enumerable: true });
  };
  var __copyProps = (to, from, except, desc) => {
    if (from && typeof from === "object" || typeof from === "function") {
      for (let key of __getOwnPropNames(from))
        if (!__hasOwnProp.call(to, key) && key !== except)
          __defProp(to, key, { get: () => from[key], enumerable: !(desc = __getOwnPropDesc(from, key)) || desc.enumerable });
    }
    return to;
  };
  var __toCommonJS = (mod) => __copyProps(__defProp({}, "__esModule", { value: true }), mod);

  // sysroot-manifests/wasm32-wasi.json
  var wasm32_wasi_default;
  var init_wasm32_wasi = __esm({
    "sysroot-manifests/wasm32-wasi.json"() {
      wasm32_wasi_default = {
        name: "tinyc-sysroot",
        version: 1,
        target: "wasm32-wasi",
        binPath: "/sysroot/bin/tinyc",
        includeDir: "/sysroot/include",
        includeFiles: [
          {
            path: "/sysroot/include/arm_neon.h",
            source: "include/arm_neon.h"
          },
          {
            path: "/sysroot/include/arpa/inet.h",
            source: "include/arpa/inet.h"
          },
          {
            path: "/sysroot/include/assert.h",
            source: "include/assert.h"
          },
          {
            path: "/sysroot/include/ctype.h",
            source: "include/ctype.h"
          },
          {
            path: "/sysroot/include/curl/curl.h",
            source: "include/curl/curl.h"
          },
          {
            path: "/sysroot/include/curl/curlver.h",
            source: "include/curl/curlver.h"
          },
          {
            path: "/sysroot/include/curl/easy.h",
            source: "include/curl/easy.h"
          },
          {
            path: "/sysroot/include/curl/header.h",
            source: "include/curl/header.h"
          },
          {
            path: "/sysroot/include/curl/mprintf.h",
            source: "include/curl/mprintf.h"
          },
          {
            path: "/sysroot/include/curl/multi.h",
            source: "include/curl/multi.h"
          },
          {
            path: "/sysroot/include/curl/options.h",
            source: "include/curl/options.h"
          },
          {
            path: "/sysroot/include/curl/system.h",
            source: "include/curl/system.h"
          },
          {
            path: "/sysroot/include/curl/typecheck-gcc.h",
            source: "include/curl/typecheck-gcc.h"
          },
          {
            path: "/sysroot/include/curl/urlapi.h",
            source: "include/curl/urlapi.h"
          },
          {
            path: "/sysroot/include/curl/websockets.h",
            source: "include/curl/websockets.h"
          },
          {
            path: "/sysroot/include/dlfcn.h",
            source: "include/dlfcn.h"
          },
          {
            path: "/sysroot/include/emmintrin.h",
            source: "include/emmintrin.h"
          },
          {
            path: "/sysroot/include/errno.h",
            source: "include/errno.h"
          },
          {
            path: "/sysroot/include/fcntl.h",
            source: "include/fcntl.h"
          },
          {
            path: "/sysroot/include/fenv.h",
            source: "include/fenv.h"
          },
          {
            path: "/sysroot/include/float.h",
            source: "include/float.h"
          },
          {
            path: "/sysroot/include/inttypes.h",
            source: "include/inttypes.h"
          },
          {
            path: "/sysroot/include/iso646.h",
            source: "include/iso646.h"
          },
          {
            path: "/sysroot/include/limits.h",
            source: "include/limits.h"
          },
          {
            path: "/sysroot/include/locale.h",
            source: "include/locale.h"
          },
          {
            path: "/sysroot/include/math.h",
            source: "include/math.h"
          },
          {
            path: "/sysroot/include/mbedtls/aes.h",
            source: "include/mbedtls/aes.h"
          },
          {
            path: "/sysroot/include/mbedtls/aria.h",
            source: "include/mbedtls/aria.h"
          },
          {
            path: "/sysroot/include/mbedtls/asn1.h",
            source: "include/mbedtls/asn1.h"
          },
          {
            path: "/sysroot/include/mbedtls/asn1write.h",
            source: "include/mbedtls/asn1write.h"
          },
          {
            path: "/sysroot/include/mbedtls/base64.h",
            source: "include/mbedtls/base64.h"
          },
          {
            path: "/sysroot/include/mbedtls/bignum.h",
            source: "include/mbedtls/bignum.h"
          },
          {
            path: "/sysroot/include/mbedtls/block_cipher.h",
            source: "include/mbedtls/block_cipher.h"
          },
          {
            path: "/sysroot/include/mbedtls/build_info.h",
            source: "include/mbedtls/build_info.h"
          },
          {
            path: "/sysroot/include/mbedtls/camellia.h",
            source: "include/mbedtls/camellia.h"
          },
          {
            path: "/sysroot/include/mbedtls/ccm.h",
            source: "include/mbedtls/ccm.h"
          },
          {
            path: "/sysroot/include/mbedtls/chacha20.h",
            source: "include/mbedtls/chacha20.h"
          },
          {
            path: "/sysroot/include/mbedtls/chachapoly.h",
            source: "include/mbedtls/chachapoly.h"
          },
          {
            path: "/sysroot/include/mbedtls/check_config.h",
            source: "include/mbedtls/check_config.h"
          },
          {
            path: "/sysroot/include/mbedtls/cipher.h",
            source: "include/mbedtls/cipher.h"
          },
          {
            path: "/sysroot/include/mbedtls/cmac.h",
            source: "include/mbedtls/cmac.h"
          },
          {
            path: "/sysroot/include/mbedtls/compat-2.x.h",
            source: "include/mbedtls/compat-2.x.h"
          },
          {
            path: "/sysroot/include/mbedtls/config_adjust_legacy_crypto.h",
            source: "include/mbedtls/config_adjust_legacy_crypto.h"
          },
          {
            path: "/sysroot/include/mbedtls/config_adjust_legacy_from_psa.h",
            source: "include/mbedtls/config_adjust_legacy_from_psa.h"
          },
          {
            path: "/sysroot/include/mbedtls/config_adjust_psa_from_legacy.h",
            source: "include/mbedtls/config_adjust_psa_from_legacy.h"
          },
          {
            path: "/sysroot/include/mbedtls/config_adjust_psa_superset_legacy.h",
            source: "include/mbedtls/config_adjust_psa_superset_legacy.h"
          },
          {
            path: "/sysroot/include/mbedtls/config_adjust_ssl.h",
            source: "include/mbedtls/config_adjust_ssl.h"
          },
          {
            path: "/sysroot/include/mbedtls/config_adjust_x509.h",
            source: "include/mbedtls/config_adjust_x509.h"
          },
          {
            path: "/sysroot/include/mbedtls/config_psa.h",
            source: "include/mbedtls/config_psa.h"
          },
          {
            path: "/sysroot/include/mbedtls/constant_time.h",
            source: "include/mbedtls/constant_time.h"
          },
          {
            path: "/sysroot/include/mbedtls/ctr_drbg.h",
            source: "include/mbedtls/ctr_drbg.h"
          },
          {
            path: "/sysroot/include/mbedtls/debug.h",
            source: "include/mbedtls/debug.h"
          },
          {
            path: "/sysroot/include/mbedtls/des.h",
            source: "include/mbedtls/des.h"
          },
          {
            path: "/sysroot/include/mbedtls/dhm.h",
            source: "include/mbedtls/dhm.h"
          },
          {
            path: "/sysroot/include/mbedtls/ecdh.h",
            source: "include/mbedtls/ecdh.h"
          },
          {
            path: "/sysroot/include/mbedtls/ecdsa.h",
            source: "include/mbedtls/ecdsa.h"
          },
          {
            path: "/sysroot/include/mbedtls/ecjpake.h",
            source: "include/mbedtls/ecjpake.h"
          },
          {
            path: "/sysroot/include/mbedtls/ecp.h",
            source: "include/mbedtls/ecp.h"
          },
          {
            path: "/sysroot/include/mbedtls/entropy.h",
            source: "include/mbedtls/entropy.h"
          },
          {
            path: "/sysroot/include/mbedtls/error.h",
            source: "include/mbedtls/error.h"
          },
          {
            path: "/sysroot/include/mbedtls/gcm.h",
            source: "include/mbedtls/gcm.h"
          },
          {
            path: "/sysroot/include/mbedtls/hkdf.h",
            source: "include/mbedtls/hkdf.h"
          },
          {
            path: "/sysroot/include/mbedtls/hmac_drbg.h",
            source: "include/mbedtls/hmac_drbg.h"
          },
          {
            path: "/sysroot/include/mbedtls/lms.h",
            source: "include/mbedtls/lms.h"
          },
          {
            path: "/sysroot/include/mbedtls/mbedtls_config.h",
            source: "include/mbedtls/mbedtls_config.h"
          },
          {
            path: "/sysroot/include/mbedtls/md.h",
            source: "include/mbedtls/md.h"
          },
          {
            path: "/sysroot/include/mbedtls/md5.h",
            source: "include/mbedtls/md5.h"
          },
          {
            path: "/sysroot/include/mbedtls/memory_buffer_alloc.h",
            source: "include/mbedtls/memory_buffer_alloc.h"
          },
          {
            path: "/sysroot/include/mbedtls/net_sockets.h",
            source: "include/mbedtls/net_sockets.h"
          },
          {
            path: "/sysroot/include/mbedtls/nist_kw.h",
            source: "include/mbedtls/nist_kw.h"
          },
          {
            path: "/sysroot/include/mbedtls/oid.h",
            source: "include/mbedtls/oid.h"
          },
          {
            path: "/sysroot/include/mbedtls/pem.h",
            source: "include/mbedtls/pem.h"
          },
          {
            path: "/sysroot/include/mbedtls/pk.h",
            source: "include/mbedtls/pk.h"
          },
          {
            path: "/sysroot/include/mbedtls/pkcs12.h",
            source: "include/mbedtls/pkcs12.h"
          },
          {
            path: "/sysroot/include/mbedtls/pkcs5.h",
            source: "include/mbedtls/pkcs5.h"
          },
          {
            path: "/sysroot/include/mbedtls/pkcs7.h",
            source: "include/mbedtls/pkcs7.h"
          },
          {
            path: "/sysroot/include/mbedtls/platform.h",
            source: "include/mbedtls/platform.h"
          },
          {
            path: "/sysroot/include/mbedtls/platform_time.h",
            source: "include/mbedtls/platform_time.h"
          },
          {
            path: "/sysroot/include/mbedtls/platform_util.h",
            source: "include/mbedtls/platform_util.h"
          },
          {
            path: "/sysroot/include/mbedtls/poly1305.h",
            source: "include/mbedtls/poly1305.h"
          },
          {
            path: "/sysroot/include/mbedtls/private_access.h",
            source: "include/mbedtls/private_access.h"
          },
          {
            path: "/sysroot/include/mbedtls/psa_util.h",
            source: "include/mbedtls/psa_util.h"
          },
          {
            path: "/sysroot/include/mbedtls/ripemd160.h",
            source: "include/mbedtls/ripemd160.h"
          },
          {
            path: "/sysroot/include/mbedtls/rsa.h",
            source: "include/mbedtls/rsa.h"
          },
          {
            path: "/sysroot/include/mbedtls/sha1.h",
            source: "include/mbedtls/sha1.h"
          },
          {
            path: "/sysroot/include/mbedtls/sha256.h",
            source: "include/mbedtls/sha256.h"
          },
          {
            path: "/sysroot/include/mbedtls/sha3.h",
            source: "include/mbedtls/sha3.h"
          },
          {
            path: "/sysroot/include/mbedtls/sha512.h",
            source: "include/mbedtls/sha512.h"
          },
          {
            path: "/sysroot/include/mbedtls/ssl.h",
            source: "include/mbedtls/ssl.h"
          },
          {
            path: "/sysroot/include/mbedtls/ssl_cache.h",
            source: "include/mbedtls/ssl_cache.h"
          },
          {
            path: "/sysroot/include/mbedtls/ssl_ciphersuites.h",
            source: "include/mbedtls/ssl_ciphersuites.h"
          },
          {
            path: "/sysroot/include/mbedtls/ssl_cookie.h",
            source: "include/mbedtls/ssl_cookie.h"
          },
          {
            path: "/sysroot/include/mbedtls/ssl_ticket.h",
            source: "include/mbedtls/ssl_ticket.h"
          },
          {
            path: "/sysroot/include/mbedtls/threading.h",
            source: "include/mbedtls/threading.h"
          },
          {
            path: "/sysroot/include/mbedtls/timing.h",
            source: "include/mbedtls/timing.h"
          },
          {
            path: "/sysroot/include/mbedtls/version.h",
            source: "include/mbedtls/version.h"
          },
          {
            path: "/sysroot/include/mbedtls/x509.h",
            source: "include/mbedtls/x509.h"
          },
          {
            path: "/sysroot/include/mbedtls/x509_crl.h",
            source: "include/mbedtls/x509_crl.h"
          },
          {
            path: "/sysroot/include/mbedtls/x509_crt.h",
            source: "include/mbedtls/x509_crt.h"
          },
          {
            path: "/sysroot/include/mbedtls/x509_csr.h",
            source: "include/mbedtls/x509_csr.h"
          },
          {
            path: "/sysroot/include/netdb.h",
            source: "include/netdb.h"
          },
          {
            path: "/sysroot/include/netinet/in.h",
            source: "include/netinet/in.h"
          },
          {
            path: "/sysroot/include/netinet/tcp.h",
            source: "include/netinet/tcp.h"
          },
          {
            path: "/sysroot/include/netinet/udp.h",
            source: "include/netinet/udp.h"
          },
          {
            path: "/sysroot/include/pcre2.h",
            source: "include/pcre2.h"
          },
          {
            path: "/sysroot/include/poll.h",
            source: "include/poll.h"
          },
          {
            path: "/sysroot/include/psa/build_info.h",
            source: "include/psa/build_info.h"
          },
          {
            path: "/sysroot/include/psa/crypto.h",
            source: "include/psa/crypto.h"
          },
          {
            path: "/sysroot/include/psa/crypto_adjust_auto_enabled.h",
            source: "include/psa/crypto_adjust_auto_enabled.h"
          },
          {
            path: "/sysroot/include/psa/crypto_adjust_config_dependencies.h",
            source: "include/psa/crypto_adjust_config_dependencies.h"
          },
          {
            path: "/sysroot/include/psa/crypto_adjust_config_key_pair_types.h",
            source: "include/psa/crypto_adjust_config_key_pair_types.h"
          },
          {
            path: "/sysroot/include/psa/crypto_adjust_config_synonyms.h",
            source: "include/psa/crypto_adjust_config_synonyms.h"
          },
          {
            path: "/sysroot/include/psa/crypto_builtin_composites.h",
            source: "include/psa/crypto_builtin_composites.h"
          },
          {
            path: "/sysroot/include/psa/crypto_builtin_key_derivation.h",
            source: "include/psa/crypto_builtin_key_derivation.h"
          },
          {
            path: "/sysroot/include/psa/crypto_builtin_primitives.h",
            source: "include/psa/crypto_builtin_primitives.h"
          },
          {
            path: "/sysroot/include/psa/crypto_compat.h",
            source: "include/psa/crypto_compat.h"
          },
          {
            path: "/sysroot/include/psa/crypto_config.h",
            source: "include/psa/crypto_config.h"
          },
          {
            path: "/sysroot/include/psa/crypto_driver_common.h",
            source: "include/psa/crypto_driver_common.h"
          },
          {
            path: "/sysroot/include/psa/crypto_driver_contexts_composites.h",
            source: "include/psa/crypto_driver_contexts_composites.h"
          },
          {
            path: "/sysroot/include/psa/crypto_driver_contexts_key_derivation.h",
            source: "include/psa/crypto_driver_contexts_key_derivation.h"
          },
          {
            path: "/sysroot/include/psa/crypto_driver_contexts_primitives.h",
            source: "include/psa/crypto_driver_contexts_primitives.h"
          },
          {
            path: "/sysroot/include/psa/crypto_extra.h",
            source: "include/psa/crypto_extra.h"
          },
          {
            path: "/sysroot/include/psa/crypto_legacy.h",
            source: "include/psa/crypto_legacy.h"
          },
          {
            path: "/sysroot/include/psa/crypto_platform.h",
            source: "include/psa/crypto_platform.h"
          },
          {
            path: "/sysroot/include/psa/crypto_se_driver.h",
            source: "include/psa/crypto_se_driver.h"
          },
          {
            path: "/sysroot/include/psa/crypto_sizes.h",
            source: "include/psa/crypto_sizes.h"
          },
          {
            path: "/sysroot/include/psa/crypto_struct.h",
            source: "include/psa/crypto_struct.h"
          },
          {
            path: "/sysroot/include/psa/crypto_types.h",
            source: "include/psa/crypto_types.h"
          },
          {
            path: "/sysroot/include/psa/crypto_values.h",
            source: "include/psa/crypto_values.h"
          },
          {
            path: "/sysroot/include/pthread.h",
            source: "include/pthread.h"
          },
          {
            path: "/sysroot/include/sched.h",
            source: "include/sched.h"
          },
          {
            path: "/sysroot/include/semaphore.h",
            source: "include/semaphore.h"
          },
          {
            path: "/sysroot/include/stdalign.h",
            source: "include/stdalign.h"
          },
          {
            path: "/sysroot/include/stdarg.h",
            source: "include/stdarg.h"
          },
          {
            path: "/sysroot/include/stdatomic.h",
            source: "include/stdatomic.h"
          },
          {
            path: "/sysroot/include/stdbool.h",
            source: "include/stdbool.h"
          },
          {
            path: "/sysroot/include/stddef.h",
            source: "include/stddef.h"
          },
          {
            path: "/sysroot/include/stdint.h",
            source: "include/stdint.h"
          },
          {
            path: "/sysroot/include/stdio.h",
            source: "include/stdio.h"
          },
          {
            path: "/sysroot/include/stdlib.h",
            source: "include/stdlib.h"
          },
          {
            path: "/sysroot/include/stdnoreturn.h",
            source: "include/stdnoreturn.h"
          },
          {
            path: "/sysroot/include/string.h",
            source: "include/string.h"
          },
          {
            path: "/sysroot/include/sys/ioctl.h",
            source: "include/sys/ioctl.h"
          },
          {
            path: "/sysroot/include/sys/poll.h",
            source: "include/sys/poll.h"
          },
          {
            path: "/sysroot/include/sys/select.h",
            source: "include/sys/select.h"
          },
          {
            path: "/sysroot/include/sys/socket.h",
            source: "include/sys/socket.h"
          },
          {
            path: "/sysroot/include/sys/stat.h",
            source: "include/sys/stat.h"
          },
          {
            path: "/sysroot/include/sys/time.h",
            source: "include/sys/time.h"
          },
          {
            path: "/sysroot/include/sys/types.h",
            source: "include/sys/types.h"
          },
          {
            path: "/sysroot/include/sys/un.h",
            source: "include/sys/un.h"
          },
          {
            path: "/sysroot/include/tccdefs.h",
            source: "include/tccdefs.h"
          },
          {
            path: "/sysroot/include/tcclib.h",
            source: "tcclib.h"
          },
          {
            path: "/sysroot/include/tgmath.h",
            source: "include/tgmath.h"
          },
          {
            path: "/sysroot/include/time.h",
            source: "include/time.h"
          },
          {
            path: "/sysroot/include/tinyc_mbedtls_accel.h",
            source: "include/tinyc_mbedtls_accel.h"
          },
          {
            path: "/sysroot/include/uchar.h",
            source: "include/uchar.h"
          },
          {
            path: "/sysroot/include/varargs.h",
            source: "include/varargs.h"
          },
          {
            path: "/sysroot/include/wasm_simd128.h",
            source: "include/wasm_simd128.h"
          },
          {
            path: "/sysroot/include/xmmintrin.h",
            source: "include/xmmintrin.h"
          }
        ],
        libDir: "/sysroot/lib",
        libFiles: [
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.a",
            source: "lib/wasm32-wasi/libtcc1.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/libcurl.a",
            source: "lib/wasm32-wasi/libcurl.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/libpcre2.a",
            source: "lib/wasm32-wasi/libpcre2.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/libmbedcrypto.a",
            source: "lib/wasm32-wasi/libmbedcrypto.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/libmbedx509.a",
            source: "lib/wasm32-wasi/libmbedx509.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/libmbedtls.a",
            source: "lib/wasm32-wasi/libmbedtls.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/libpqc.a",
            source: "lib/wasm32-wasi/libpqc.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.tinyc.js",
            source: "lib/wasm32-wasi/libtcc1.tinyc.js"
          }
        ],
        outputs: {
          module: {
            format: "WebAssembly",
            ext: ".wasm"
          }
        }
      };
    }
  });

  // sysroot-manifests/x86_64-linux-gnu.json
  var x86_64_linux_gnu_default;
  var init_x86_64_linux_gnu = __esm({
    "sysroot-manifests/x86_64-linux-gnu.json"() {
      x86_64_linux_gnu_default = {
        name: "tinyc-sysroot",
        version: 1,
        target: "x86_64-linux-gnu",
        binPath: "/sysroot/bin/tinyc",
        includeDir: "/sysroot/include",
        includeFiles: [
          {
            path: "/sysroot/include/alloca.h",
            source: "include/alloca.h"
          },
          {
            path: "/sysroot/include/ar.h",
            source: "include/ar.h"
          },
          {
            path: "/sysroot/include/arm_neon.h",
            source: "include/arm_neon.h"
          },
          {
            path: "/sysroot/include/arpa/inet.h",
            source: "include/arpa/inet.h"
          },
          {
            path: "/sysroot/include/asm-generic/bitsperlong.h",
            source: "include/asm-generic/bitsperlong.h"
          },
          {
            path: "/sysroot/include/asm-generic/errno-base.h",
            source: "include/asm-generic/errno-base.h"
          },
          {
            path: "/sysroot/include/asm-generic/errno.h",
            source: "include/asm-generic/errno.h"
          },
          {
            path: "/sysroot/include/asm-generic/int-ll64.h",
            source: "include/asm-generic/int-ll64.h"
          },
          {
            path: "/sysroot/include/asm-generic/ioctl.h",
            source: "include/asm-generic/ioctl.h"
          },
          {
            path: "/sysroot/include/asm-generic/ioctls.h",
            source: "include/asm-generic/ioctls.h"
          },
          {
            path: "/sysroot/include/asm-generic/posix_types.h",
            source: "include/asm-generic/posix_types.h"
          },
          {
            path: "/sysroot/include/asm-generic/socket.h",
            source: "include/asm-generic/socket.h"
          },
          {
            path: "/sysroot/include/asm-generic/sockios.h",
            source: "include/asm-generic/sockios.h"
          },
          {
            path: "/sysroot/include/asm-generic/types.h",
            source: "include/asm-generic/types.h"
          },
          {
            path: "/sysroot/include/asm/bitsperlong.h",
            source: "include/asm/bitsperlong.h"
          },
          {
            path: "/sysroot/include/asm/errno.h",
            source: "include/asm/errno.h"
          },
          {
            path: "/sysroot/include/asm/ioctl.h",
            source: "include/asm/ioctl.h"
          },
          {
            path: "/sysroot/include/asm/ioctls.h",
            source: "include/asm/ioctls.h"
          },
          {
            path: "/sysroot/include/asm/posix_types.h",
            source: "include/asm/posix_types.h"
          },
          {
            path: "/sysroot/include/asm/posix_types_32.h",
            source: "include/asm/posix_types_32.h"
          },
          {
            path: "/sysroot/include/asm/posix_types_64.h",
            source: "include/asm/posix_types_64.h"
          },
          {
            path: "/sysroot/include/asm/posix_types_x32.h",
            source: "include/asm/posix_types_x32.h"
          },
          {
            path: "/sysroot/include/asm/socket.h",
            source: "include/asm/socket.h"
          },
          {
            path: "/sysroot/include/asm/sockios.h",
            source: "include/asm/sockios.h"
          },
          {
            path: "/sysroot/include/asm/types.h",
            source: "include/asm/types.h"
          },
          {
            path: "/sysroot/include/assert.h",
            source: "include/assert.h"
          },
          {
            path: "/sysroot/include/avx2intrin.h",
            source: "include/avx2intrin.h"
          },
          {
            path: "/sysroot/include/avx512bwintrin.h",
            source: "include/avx512bwintrin.h"
          },
          {
            path: "/sysroot/include/avx512cdintrin.h",
            source: "include/avx512cdintrin.h"
          },
          {
            path: "/sysroot/include/avx512dqintrin.h",
            source: "include/avx512dqintrin.h"
          },
          {
            path: "/sysroot/include/avx512fintrin.h",
            source: "include/avx512fintrin.h"
          },
          {
            path: "/sysroot/include/avx512vbmiintrin.h",
            source: "include/avx512vbmiintrin.h"
          },
          {
            path: "/sysroot/include/avx512vlintrin.h",
            source: "include/avx512vlintrin.h"
          },
          {
            path: "/sysroot/include/avx512vnniintrin.h",
            source: "include/avx512vnniintrin.h"
          },
          {
            path: "/sysroot/include/avxintrin.h",
            source: "include/avxintrin.h"
          },
          {
            path: "/sysroot/include/bits/atomic_wide_counter.h",
            source: "include/bits/atomic_wide_counter.h"
          },
          {
            path: "/sysroot/include/bits/byteswap.h",
            source: "include/bits/byteswap.h"
          },
          {
            path: "/sysroot/include/bits/cmathcalls.h",
            source: "include/bits/cmathcalls.h"
          },
          {
            path: "/sysroot/include/bits/confname.h",
            source: "include/bits/confname.h"
          },
          {
            path: "/sysroot/include/bits/cpu-set.h",
            source: "include/bits/cpu-set.h"
          },
          {
            path: "/sysroot/include/bits/dirent.h",
            source: "include/bits/dirent.h"
          },
          {
            path: "/sysroot/include/bits/dirent_ext.h",
            source: "include/bits/dirent_ext.h"
          },
          {
            path: "/sysroot/include/bits/dl_find_object.h",
            source: "include/bits/dl_find_object.h"
          },
          {
            path: "/sysroot/include/bits/dlfcn.h",
            source: "include/bits/dlfcn.h"
          },
          {
            path: "/sysroot/include/bits/endian.h",
            source: "include/bits/endian.h"
          },
          {
            path: "/sysroot/include/bits/endianness.h",
            source: "include/bits/endianness.h"
          },
          {
            path: "/sysroot/include/bits/environments.h",
            source: "include/bits/environments.h"
          },
          {
            path: "/sysroot/include/bits/errno.h",
            source: "include/bits/errno.h"
          },
          {
            path: "/sysroot/include/bits/fcntl-linux.h",
            source: "include/bits/fcntl-linux.h"
          },
          {
            path: "/sysroot/include/bits/fcntl.h",
            source: "include/bits/fcntl.h"
          },
          {
            path: "/sysroot/include/bits/fcntl2.h",
            source: "include/bits/fcntl2.h"
          },
          {
            path: "/sysroot/include/bits/fenv.h",
            source: "include/bits/fenv.h"
          },
          {
            path: "/sysroot/include/bits/floatn-common.h",
            source: "include/bits/floatn-common.h"
          },
          {
            path: "/sysroot/include/bits/floatn.h",
            source: "include/bits/floatn.h"
          },
          {
            path: "/sysroot/include/bits/flt-eval-method.h",
            source: "include/bits/flt-eval-method.h"
          },
          {
            path: "/sysroot/include/bits/fp-fast.h",
            source: "include/bits/fp-fast.h"
          },
          {
            path: "/sysroot/include/bits/fp-logb.h",
            source: "include/bits/fp-logb.h"
          },
          {
            path: "/sysroot/include/bits/getopt_core.h",
            source: "include/bits/getopt_core.h"
          },
          {
            path: "/sysroot/include/bits/getopt_posix.h",
            source: "include/bits/getopt_posix.h"
          },
          {
            path: "/sysroot/include/bits/in.h",
            source: "include/bits/in.h"
          },
          {
            path: "/sysroot/include/bits/indirect-return.h",
            source: "include/bits/indirect-return.h"
          },
          {
            path: "/sysroot/include/bits/ioctl-types.h",
            source: "include/bits/ioctl-types.h"
          },
          {
            path: "/sysroot/include/bits/ioctls.h",
            source: "include/bits/ioctls.h"
          },
          {
            path: "/sysroot/include/bits/iscanonical.h",
            source: "include/bits/iscanonical.h"
          },
          {
            path: "/sysroot/include/bits/libc-header-start.h",
            source: "include/bits/libc-header-start.h"
          },
          {
            path: "/sysroot/include/bits/libm-simd-decl-stubs.h",
            source: "include/bits/libm-simd-decl-stubs.h"
          },
          {
            path: "/sysroot/include/bits/local_lim.h",
            source: "include/bits/local_lim.h"
          },
          {
            path: "/sysroot/include/bits/locale.h",
            source: "include/bits/locale.h"
          },
          {
            path: "/sysroot/include/bits/long-double.h",
            source: "include/bits/long-double.h"
          },
          {
            path: "/sysroot/include/bits/math-vector.h",
            source: "include/bits/math-vector.h"
          },
          {
            path: "/sysroot/include/bits/mathcalls-helper-functions.h",
            source: "include/bits/mathcalls-helper-functions.h"
          },
          {
            path: "/sysroot/include/bits/mathcalls-narrow.h",
            source: "include/bits/mathcalls-narrow.h"
          },
          {
            path: "/sysroot/include/bits/mathcalls.h",
            source: "include/bits/mathcalls.h"
          },
          {
            path: "/sysroot/include/bits/mathdef.h",
            source: "include/bits/mathdef.h"
          },
          {
            path: "/sysroot/include/bits/mman-linux.h",
            source: "include/bits/mman-linux.h"
          },
          {
            path: "/sysroot/include/bits/mman-map-flags-generic.h",
            source: "include/bits/mman-map-flags-generic.h"
          },
          {
            path: "/sysroot/include/bits/mman-shared.h",
            source: "include/bits/mman-shared.h"
          },
          {
            path: "/sysroot/include/bits/mman.h",
            source: "include/bits/mman.h"
          },
          {
            path: "/sysroot/include/bits/mman_ext.h",
            source: "include/bits/mman_ext.h"
          },
          {
            path: "/sysroot/include/bits/monetary-ldbl.h",
            source: "include/bits/monetary-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/netdb.h",
            source: "include/bits/netdb.h"
          },
          {
            path: "/sysroot/include/bits/poll.h",
            source: "include/bits/poll.h"
          },
          {
            path: "/sysroot/include/bits/poll2.h",
            source: "include/bits/poll2.h"
          },
          {
            path: "/sysroot/include/bits/posix1_lim.h",
            source: "include/bits/posix1_lim.h"
          },
          {
            path: "/sysroot/include/bits/posix2_lim.h",
            source: "include/bits/posix2_lim.h"
          },
          {
            path: "/sysroot/include/bits/posix_opt.h",
            source: "include/bits/posix_opt.h"
          },
          {
            path: "/sysroot/include/bits/pthread_stack_min-dynamic.h",
            source: "include/bits/pthread_stack_min-dynamic.h"
          },
          {
            path: "/sysroot/include/bits/pthread_stack_min.h",
            source: "include/bits/pthread_stack_min.h"
          },
          {
            path: "/sysroot/include/bits/pthreadtypes-arch.h",
            source: "include/bits/pthreadtypes-arch.h"
          },
          {
            path: "/sysroot/include/bits/pthreadtypes.h",
            source: "include/bits/pthreadtypes.h"
          },
          {
            path: "/sysroot/include/bits/resource.h",
            source: "include/bits/resource.h"
          },
          {
            path: "/sysroot/include/bits/sched.h",
            source: "include/bits/sched.h"
          },
          {
            path: "/sysroot/include/bits/select-decl.h",
            source: "include/bits/select-decl.h"
          },
          {
            path: "/sysroot/include/bits/select.h",
            source: "include/bits/select.h"
          },
          {
            path: "/sysroot/include/bits/select2.h",
            source: "include/bits/select2.h"
          },
          {
            path: "/sysroot/include/bits/semaphore.h",
            source: "include/bits/semaphore.h"
          },
          {
            path: "/sysroot/include/bits/setjmp.h",
            source: "include/bits/setjmp.h"
          },
          {
            path: "/sysroot/include/bits/setjmp2.h",
            source: "include/bits/setjmp2.h"
          },
          {
            path: "/sysroot/include/bits/sigaction.h",
            source: "include/bits/sigaction.h"
          },
          {
            path: "/sysroot/include/bits/sigcontext.h",
            source: "include/bits/sigcontext.h"
          },
          {
            path: "/sysroot/include/bits/sigevent-consts.h",
            source: "include/bits/sigevent-consts.h"
          },
          {
            path: "/sysroot/include/bits/siginfo-arch.h",
            source: "include/bits/siginfo-arch.h"
          },
          {
            path: "/sysroot/include/bits/siginfo-consts-arch.h",
            source: "include/bits/siginfo-consts-arch.h"
          },
          {
            path: "/sysroot/include/bits/siginfo-consts.h",
            source: "include/bits/siginfo-consts.h"
          },
          {
            path: "/sysroot/include/bits/signal_ext.h",
            source: "include/bits/signal_ext.h"
          },
          {
            path: "/sysroot/include/bits/signum-arch.h",
            source: "include/bits/signum-arch.h"
          },
          {
            path: "/sysroot/include/bits/signum-generic.h",
            source: "include/bits/signum-generic.h"
          },
          {
            path: "/sysroot/include/bits/sigstack.h",
            source: "include/bits/sigstack.h"
          },
          {
            path: "/sysroot/include/bits/sigstksz.h",
            source: "include/bits/sigstksz.h"
          },
          {
            path: "/sysroot/include/bits/sigthread.h",
            source: "include/bits/sigthread.h"
          },
          {
            path: "/sysroot/include/bits/sockaddr.h",
            source: "include/bits/sockaddr.h"
          },
          {
            path: "/sysroot/include/bits/socket-constants.h",
            source: "include/bits/socket-constants.h"
          },
          {
            path: "/sysroot/include/bits/socket.h",
            source: "include/bits/socket.h"
          },
          {
            path: "/sysroot/include/bits/socket2.h",
            source: "include/bits/socket2.h"
          },
          {
            path: "/sysroot/include/bits/socket_type.h",
            source: "include/bits/socket_type.h"
          },
          {
            path: "/sysroot/include/bits/spawn_ext.h",
            source: "include/bits/spawn_ext.h"
          },
          {
            path: "/sysroot/include/bits/ss_flags.h",
            source: "include/bits/ss_flags.h"
          },
          {
            path: "/sysroot/include/bits/stat.h",
            source: "include/bits/stat.h"
          },
          {
            path: "/sysroot/include/bits/statvfs.h",
            source: "include/bits/statvfs.h"
          },
          {
            path: "/sysroot/include/bits/statx-generic.h",
            source: "include/bits/statx-generic.h"
          },
          {
            path: "/sysroot/include/bits/statx.h",
            source: "include/bits/statx.h"
          },
          {
            path: "/sysroot/include/bits/stdint-intn.h",
            source: "include/bits/stdint-intn.h"
          },
          {
            path: "/sysroot/include/bits/stdint-least.h",
            source: "include/bits/stdint-least.h"
          },
          {
            path: "/sysroot/include/bits/stdint-uintn.h",
            source: "include/bits/stdint-uintn.h"
          },
          {
            path: "/sysroot/include/bits/stdio-ldbl.h",
            source: "include/bits/stdio-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/stdio.h",
            source: "include/bits/stdio.h"
          },
          {
            path: "/sysroot/include/bits/stdio2-decl.h",
            source: "include/bits/stdio2-decl.h"
          },
          {
            path: "/sysroot/include/bits/stdio2.h",
            source: "include/bits/stdio2.h"
          },
          {
            path: "/sysroot/include/bits/stdio_lim.h",
            source: "include/bits/stdio_lim.h"
          },
          {
            path: "/sysroot/include/bits/stdlib-bsearch.h",
            source: "include/bits/stdlib-bsearch.h"
          },
          {
            path: "/sysroot/include/bits/stdlib-float.h",
            source: "include/bits/stdlib-float.h"
          },
          {
            path: "/sysroot/include/bits/stdlib-ldbl.h",
            source: "include/bits/stdlib-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/stdlib.h",
            source: "include/bits/stdlib.h"
          },
          {
            path: "/sysroot/include/bits/string_fortified.h",
            source: "include/bits/string_fortified.h"
          },
          {
            path: "/sysroot/include/bits/strings_fortified.h",
            source: "include/bits/strings_fortified.h"
          },
          {
            path: "/sysroot/include/bits/struct_mutex.h",
            source: "include/bits/struct_mutex.h"
          },
          {
            path: "/sysroot/include/bits/struct_rwlock.h",
            source: "include/bits/struct_rwlock.h"
          },
          {
            path: "/sysroot/include/bits/struct_stat.h",
            source: "include/bits/struct_stat.h"
          },
          {
            path: "/sysroot/include/bits/struct_stat_time64_helper.h",
            source: "include/bits/struct_stat_time64_helper.h"
          },
          {
            path: "/sysroot/include/bits/syslog-decl.h",
            source: "include/bits/syslog-decl.h"
          },
          {
            path: "/sysroot/include/bits/syslog-ldbl.h",
            source: "include/bits/syslog-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/syslog-path.h",
            source: "include/bits/syslog-path.h"
          },
          {
            path: "/sysroot/include/bits/syslog.h",
            source: "include/bits/syslog.h"
          },
          {
            path: "/sysroot/include/bits/sysmacros.h",
            source: "include/bits/sysmacros.h"
          },
          {
            path: "/sysroot/include/bits/termios-baud.h",
            source: "include/bits/termios-baud.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_cc.h",
            source: "include/bits/termios-c_cc.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_cflag.h",
            source: "include/bits/termios-c_cflag.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_iflag.h",
            source: "include/bits/termios-c_iflag.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_lflag.h",
            source: "include/bits/termios-c_lflag.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_oflag.h",
            source: "include/bits/termios-c_oflag.h"
          },
          {
            path: "/sysroot/include/bits/termios-misc.h",
            source: "include/bits/termios-misc.h"
          },
          {
            path: "/sysroot/include/bits/termios-struct.h",
            source: "include/bits/termios-struct.h"
          },
          {
            path: "/sysroot/include/bits/termios-tcflow.h",
            source: "include/bits/termios-tcflow.h"
          },
          {
            path: "/sysroot/include/bits/termios.h",
            source: "include/bits/termios.h"
          },
          {
            path: "/sysroot/include/bits/thread-shared-types.h",
            source: "include/bits/thread-shared-types.h"
          },
          {
            path: "/sysroot/include/bits/time.h",
            source: "include/bits/time.h"
          },
          {
            path: "/sysroot/include/bits/time64.h",
            source: "include/bits/time64.h"
          },
          {
            path: "/sysroot/include/bits/timesize.h",
            source: "include/bits/timesize.h"
          },
          {
            path: "/sysroot/include/bits/timex.h",
            source: "include/bits/timex.h"
          },
          {
            path: "/sysroot/include/bits/types.h",
            source: "include/bits/types.h"
          },
          {
            path: "/sysroot/include/bits/types/FILE.h",
            source: "include/bits/types/FILE.h"
          },
          {
            path: "/sysroot/include/bits/types/__FILE.h",
            source: "include/bits/types/__FILE.h"
          },
          {
            path: "/sysroot/include/bits/types/__fpos64_t.h",
            source: "include/bits/types/__fpos64_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__fpos_t.h",
            source: "include/bits/types/__fpos_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__locale_t.h",
            source: "include/bits/types/__locale_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__mbstate_t.h",
            source: "include/bits/types/__mbstate_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__sigset_t.h",
            source: "include/bits/types/__sigset_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__sigval_t.h",
            source: "include/bits/types/__sigval_t.h"
          },
          {
            path: "/sysroot/include/bits/types/clock_t.h",
            source: "include/bits/types/clock_t.h"
          },
          {
            path: "/sysroot/include/bits/types/clockid_t.h",
            source: "include/bits/types/clockid_t.h"
          },
          {
            path: "/sysroot/include/bits/types/cookie_io_functions_t.h",
            source: "include/bits/types/cookie_io_functions_t.h"
          },
          {
            path: "/sysroot/include/bits/types/error_t.h",
            source: "include/bits/types/error_t.h"
          },
          {
            path: "/sysroot/include/bits/types/idtype_t.h",
            source: "include/bits/types/idtype_t.h"
          },
          {
            path: "/sysroot/include/bits/types/locale_t.h",
            source: "include/bits/types/locale_t.h"
          },
          {
            path: "/sysroot/include/bits/types/mbstate_t.h",
            source: "include/bits/types/mbstate_t.h"
          },
          {
            path: "/sysroot/include/bits/types/sig_atomic_t.h",
            source: "include/bits/types/sig_atomic_t.h"
          },
          {
            path: "/sysroot/include/bits/types/sigevent_t.h",
            source: "include/bits/types/sigevent_t.h"
          },
          {
            path: "/sysroot/include/bits/types/siginfo_t.h",
            source: "include/bits/types/siginfo_t.h"
          },
          {
            path: "/sysroot/include/bits/types/sigset_t.h",
            source: "include/bits/types/sigset_t.h"
          },
          {
            path: "/sysroot/include/bits/types/sigval_t.h",
            source: "include/bits/types/sigval_t.h"
          },
          {
            path: "/sysroot/include/bits/types/stack_t.h",
            source: "include/bits/types/stack_t.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_FILE.h",
            source: "include/bits/types/struct_FILE.h"
          },
          {
            path: "/sysroot/include/bits/types/struct___jmp_buf_tag.h",
            source: "include/bits/types/struct___jmp_buf_tag.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_iovec.h",
            source: "include/bits/types/struct_iovec.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_itimerspec.h",
            source: "include/bits/types/struct_itimerspec.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_osockaddr.h",
            source: "include/bits/types/struct_osockaddr.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_rusage.h",
            source: "include/bits/types/struct_rusage.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_sched_param.h",
            source: "include/bits/types/struct_sched_param.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_sigstack.h",
            source: "include/bits/types/struct_sigstack.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_statx.h",
            source: "include/bits/types/struct_statx.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_statx_timestamp.h",
            source: "include/bits/types/struct_statx_timestamp.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_timespec.h",
            source: "include/bits/types/struct_timespec.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_timeval.h",
            source: "include/bits/types/struct_timeval.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_tm.h",
            source: "include/bits/types/struct_tm.h"
          },
          {
            path: "/sysroot/include/bits/types/time_t.h",
            source: "include/bits/types/time_t.h"
          },
          {
            path: "/sysroot/include/bits/types/timer_t.h",
            source: "include/bits/types/timer_t.h"
          },
          {
            path: "/sysroot/include/bits/types/wint_t.h",
            source: "include/bits/types/wint_t.h"
          },
          {
            path: "/sysroot/include/bits/typesizes.h",
            source: "include/bits/typesizes.h"
          },
          {
            path: "/sysroot/include/bits/uintn-identity.h",
            source: "include/bits/uintn-identity.h"
          },
          {
            path: "/sysroot/include/bits/uio-ext.h",
            source: "include/bits/uio-ext.h"
          },
          {
            path: "/sysroot/include/bits/uio_lim.h",
            source: "include/bits/uio_lim.h"
          },
          {
            path: "/sysroot/include/bits/unistd-decl.h",
            source: "include/bits/unistd-decl.h"
          },
          {
            path: "/sysroot/include/bits/unistd.h",
            source: "include/bits/unistd.h"
          },
          {
            path: "/sysroot/include/bits/unistd_ext.h",
            source: "include/bits/unistd_ext.h"
          },
          {
            path: "/sysroot/include/bits/utsname.h",
            source: "include/bits/utsname.h"
          },
          {
            path: "/sysroot/include/bits/waitflags.h",
            source: "include/bits/waitflags.h"
          },
          {
            path: "/sysroot/include/bits/waitstatus.h",
            source: "include/bits/waitstatus.h"
          },
          {
            path: "/sysroot/include/bits/wchar-ldbl.h",
            source: "include/bits/wchar-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/wchar.h",
            source: "include/bits/wchar.h"
          },
          {
            path: "/sysroot/include/bits/wchar2-decl.h",
            source: "include/bits/wchar2-decl.h"
          },
          {
            path: "/sysroot/include/bits/wchar2.h",
            source: "include/bits/wchar2.h"
          },
          {
            path: "/sysroot/include/bits/wctype-wchar.h",
            source: "include/bits/wctype-wchar.h"
          },
          {
            path: "/sysroot/include/bits/wordsize.h",
            source: "include/bits/wordsize.h"
          },
          {
            path: "/sysroot/include/bits/xopen_lim.h",
            source: "include/bits/xopen_lim.h"
          },
          {
            path: "/sysroot/include/byteswap.h",
            source: "include/byteswap.h"
          },
          {
            path: "/sysroot/include/complex.h",
            source: "include/complex.h"
          },
          {
            path: "/sysroot/include/cpio.h",
            source: "include/cpio.h"
          },
          {
            path: "/sysroot/include/ctype.h",
            source: "include/ctype.h"
          },
          {
            path: "/sysroot/include/dirent.h",
            source: "include/dirent.h"
          },
          {
            path: "/sysroot/include/dlfcn.h",
            source: "include/dlfcn.h"
          },
          {
            path: "/sysroot/include/emmintrin.h",
            source: "include/emmintrin.h"
          },
          {
            path: "/sysroot/include/endian.h",
            source: "include/endian.h"
          },
          {
            path: "/sysroot/include/errno.h",
            source: "include/errno.h"
          },
          {
            path: "/sysroot/include/f16cintrin.h",
            source: "include/f16cintrin.h"
          },
          {
            path: "/sysroot/include/fcntl.h",
            source: "include/fcntl.h"
          },
          {
            path: "/sysroot/include/features-time64.h",
            source: "include/features-time64.h"
          },
          {
            path: "/sysroot/include/features.h",
            source: "include/features.h"
          },
          {
            path: "/sysroot/include/fenv.h",
            source: "include/fenv.h"
          },
          {
            path: "/sysroot/include/float.h",
            source: "include/float.h"
          },
          {
            path: "/sysroot/include/fmaintrin.h",
            source: "include/fmaintrin.h"
          },
          {
            path: "/sysroot/include/fmtmsg.h",
            source: "include/fmtmsg.h"
          },
          {
            path: "/sysroot/include/fnmatch.h",
            source: "include/fnmatch.h"
          },
          {
            path: "/sysroot/include/ftw.h",
            source: "include/ftw.h"
          },
          {
            path: "/sysroot/include/glob.h",
            source: "include/glob.h"
          },
          {
            path: "/sysroot/include/gnu/stubs-64.h",
            source: "include/gnu/stubs-64.h"
          },
          {
            path: "/sysroot/include/gnu/stubs.h",
            source: "include/gnu/stubs.h"
          },
          {
            path: "/sysroot/include/grp.h",
            source: "include/grp.h"
          },
          {
            path: "/sysroot/include/iconv.h",
            source: "include/iconv.h"
          },
          {
            path: "/sysroot/include/immintrin.h",
            source: "include/immintrin.h"
          },
          {
            path: "/sysroot/include/inttypes.h",
            source: "include/inttypes.h"
          },
          {
            path: "/sysroot/include/iso646.h",
            source: "include/iso646.h"
          },
          {
            path: "/sysroot/include/langinfo.h",
            source: "include/langinfo.h"
          },
          {
            path: "/sysroot/include/libgen.h",
            source: "include/libgen.h"
          },
          {
            path: "/sysroot/include/limits.h",
            source: "include/limits.h"
          },
          {
            path: "/sysroot/include/linux/close_range.h",
            source: "include/linux/close_range.h"
          },
          {
            path: "/sysroot/include/linux/errno.h",
            source: "include/linux/errno.h"
          },
          {
            path: "/sysroot/include/linux/falloc.h",
            source: "include/linux/falloc.h"
          },
          {
            path: "/sysroot/include/linux/ioctl.h",
            source: "include/linux/ioctl.h"
          },
          {
            path: "/sysroot/include/linux/limits.h",
            source: "include/linux/limits.h"
          },
          {
            path: "/sysroot/include/linux/posix_types.h",
            source: "include/linux/posix_types.h"
          },
          {
            path: "/sysroot/include/linux/stat.h",
            source: "include/linux/stat.h"
          },
          {
            path: "/sysroot/include/linux/stddef.h",
            source: "include/linux/stddef.h"
          },
          {
            path: "/sysroot/include/linux/types.h",
            source: "include/linux/types.h"
          },
          {
            path: "/sysroot/include/locale.h",
            source: "include/locale.h"
          },
          {
            path: "/sysroot/include/math.h",
            source: "include/math.h"
          },
          {
            path: "/sysroot/include/monetary.h",
            source: "include/monetary.h"
          },
          {
            path: "/sysroot/include/netdb.h",
            source: "include/netdb.h"
          },
          {
            path: "/sysroot/include/netinet/in.h",
            source: "include/netinet/in.h"
          },
          {
            path: "/sysroot/include/netinet/tcp.h",
            source: "include/netinet/tcp.h"
          },
          {
            path: "/sysroot/include/nl_types.h",
            source: "include/nl_types.h"
          },
          {
            path: "/sysroot/include/pmmintrin.h",
            source: "include/pmmintrin.h"
          },
          {
            path: "/sysroot/include/poll.h",
            source: "include/poll.h"
          },
          {
            path: "/sysroot/include/pthread.h",
            source: "include/pthread.h"
          },
          {
            path: "/sysroot/include/pwd.h",
            source: "include/pwd.h"
          },
          {
            path: "/sysroot/include/regex.h",
            source: "include/regex.h"
          },
          {
            path: "/sysroot/include/riscv_vector.h",
            source: "include/riscv_vector.h"
          },
          {
            path: "/sysroot/include/rpc/netdb.h",
            source: "include/rpc/netdb.h"
          },
          {
            path: "/sysroot/include/sched.h",
            source: "include/sched.h"
          },
          {
            path: "/sysroot/include/search.h",
            source: "include/search.h"
          },
          {
            path: "/sysroot/include/semaphore.h",
            source: "include/semaphore.h"
          },
          {
            path: "/sysroot/include/setjmp.h",
            source: "include/setjmp.h"
          },
          {
            path: "/sysroot/include/shaintrin.h",
            source: "include/shaintrin.h"
          },
          {
            path: "/sysroot/include/signal.h",
            source: "include/signal.h"
          },
          {
            path: "/sysroot/include/smmintrin.h",
            source: "include/smmintrin.h"
          },
          {
            path: "/sysroot/include/spawn.h",
            source: "include/spawn.h"
          },
          {
            path: "/sysroot/include/stdalign.h",
            source: "include/stdalign.h"
          },
          {
            path: "/sysroot/include/stdarg.h",
            source: "include/stdarg.h"
          },
          {
            path: "/sysroot/include/stdatomic.h",
            source: "include/stdatomic.h"
          },
          {
            path: "/sysroot/include/stdbit.h",
            source: "include/stdbit.h"
          },
          {
            path: "/sysroot/include/stdbool.h",
            source: "include/stdbool.h"
          },
          {
            path: "/sysroot/include/stdc-predef.h",
            source: "include/stdc-predef.h"
          },
          {
            path: "/sysroot/include/stddef.h",
            source: "include/stddef.h"
          },
          {
            path: "/sysroot/include/stdint.h",
            source: "include/stdint.h"
          },
          {
            path: "/sysroot/include/stdio.h",
            source: "include/stdio.h"
          },
          {
            path: "/sysroot/include/stdlib.h",
            source: "include/stdlib.h"
          },
          {
            path: "/sysroot/include/stdnoreturn.h",
            source: "include/stdnoreturn.h"
          },
          {
            path: "/sysroot/include/string.h",
            source: "include/string.h"
          },
          {
            path: "/sysroot/include/strings.h",
            source: "include/strings.h"
          },
          {
            path: "/sysroot/include/sys/cdefs.h",
            source: "include/sys/cdefs.h"
          },
          {
            path: "/sysroot/include/sys/ioctl.h",
            source: "include/sys/ioctl.h"
          },
          {
            path: "/sysroot/include/sys/mman.h",
            source: "include/sys/mman.h"
          },
          {
            path: "/sysroot/include/sys/poll.h",
            source: "include/sys/poll.h"
          },
          {
            path: "/sysroot/include/sys/resource.h",
            source: "include/sys/resource.h"
          },
          {
            path: "/sysroot/include/sys/select.h",
            source: "include/sys/select.h"
          },
          {
            path: "/sysroot/include/sys/socket.h",
            source: "include/sys/socket.h"
          },
          {
            path: "/sysroot/include/sys/stat.h",
            source: "include/sys/stat.h"
          },
          {
            path: "/sysroot/include/sys/statvfs.h",
            source: "include/sys/statvfs.h"
          },
          {
            path: "/sysroot/include/sys/syslog.h",
            source: "include/sys/syslog.h"
          },
          {
            path: "/sysroot/include/sys/sysmacros.h",
            source: "include/sys/sysmacros.h"
          },
          {
            path: "/sysroot/include/sys/time.h",
            source: "include/sys/time.h"
          },
          {
            path: "/sysroot/include/sys/times.h",
            source: "include/sys/times.h"
          },
          {
            path: "/sysroot/include/sys/ttydefaults.h",
            source: "include/sys/ttydefaults.h"
          },
          {
            path: "/sysroot/include/sys/types.h",
            source: "include/sys/types.h"
          },
          {
            path: "/sysroot/include/sys/ucontext.h",
            source: "include/sys/ucontext.h"
          },
          {
            path: "/sysroot/include/sys/uio.h",
            source: "include/sys/uio.h"
          },
          {
            path: "/sysroot/include/sys/utsname.h",
            source: "include/sys/utsname.h"
          },
          {
            path: "/sysroot/include/sys/wait.h",
            source: "include/sys/wait.h"
          },
          {
            path: "/sysroot/include/syslog.h",
            source: "include/syslog.h"
          },
          {
            path: "/sysroot/include/tar.h",
            source: "include/tar.h"
          },
          {
            path: "/sysroot/include/tccdefs.h",
            source: "include/tccdefs.h"
          },
          {
            path: "/sysroot/include/tcclib.h",
            source: "tcclib.h"
          },
          {
            path: "/sysroot/include/termios.h",
            source: "include/termios.h"
          },
          {
            path: "/sysroot/include/tgmath.h",
            source: "include/tgmath.h"
          },
          {
            path: "/sysroot/include/threads.h",
            source: "include/threads.h"
          },
          {
            path: "/sysroot/include/time.h",
            source: "include/time.h"
          },
          {
            path: "/sysroot/include/tmmintrin.h",
            source: "include/tmmintrin.h"
          },
          {
            path: "/sysroot/include/uchar.h",
            source: "include/uchar.h"
          },
          {
            path: "/sysroot/include/ucontext.h",
            source: "include/ucontext.h"
          },
          {
            path: "/sysroot/include/unistd.h",
            source: "include/unistd.h"
          },
          {
            path: "/sysroot/include/utime.h",
            source: "include/utime.h"
          },
          {
            path: "/sysroot/include/varargs.h",
            source: "include/varargs.h"
          },
          {
            path: "/sysroot/include/wchar.h",
            source: "include/wchar.h"
          },
          {
            path: "/sysroot/include/wctype.h",
            source: "include/wctype.h"
          },
          {
            path: "/sysroot/include/wmmintrin.h",
            source: "include/wmmintrin.h"
          },
          {
            path: "/sysroot/include/xmmintrin.h",
            source: "include/xmmintrin.h"
          }
        ],
        libDir: "/sysroot/lib",
        libFiles: [
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.a",
            source: "lib/x86_64-linux-gnu/libtcc1.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/crt1.o",
            source: "lib/x86_64-linux-gnu/crt1.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crti.o",
            source: "lib/x86_64-linux-gnu/crti.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtn.o",
            source: "lib/x86_64-linux-gnu/crtn.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/libc.so",
            source: "lib/x86_64-linux-gnu/libc.so"
          },
          {
            binary: true,
            path: "/sysroot/lib/libm.so",
            source: "lib/x86_64-linux-gnu/libm.so"
          }
        ],
        outputs: {
          exe: {
            format: "ELF executable",
            ext: ""
          },
          obj: {
            format: "ELF relocatable",
            ext: ".o"
          },
          shared: {
            format: "ELF shared object",
            ext: ".so"
          },
          ar: {
            format: "ar archive",
            ext: ".a"
          }
        },
        libcIncludeRoot: "vendor-glibc/x86_64-linux-gnu/include"
      };
    }
  });

  // sysroot-manifests/aarch64-linux-gnu.json
  var aarch64_linux_gnu_default;
  var init_aarch64_linux_gnu = __esm({
    "sysroot-manifests/aarch64-linux-gnu.json"() {
      aarch64_linux_gnu_default = {
        name: "tinyc-sysroot",
        version: 1,
        target: "aarch64-linux-gnu",
        binPath: "/sysroot/bin/tinyc",
        includeDir: "/sysroot/include",
        includeFiles: [
          {
            path: "/sysroot/include/alloca.h",
            source: "include/alloca.h"
          },
          {
            path: "/sysroot/include/ar.h",
            source: "include/ar.h"
          },
          {
            path: "/sysroot/include/arm_neon.h",
            source: "include/arm_neon.h"
          },
          {
            path: "/sysroot/include/arpa/inet.h",
            source: "include/arpa/inet.h"
          },
          {
            path: "/sysroot/include/asm-generic/bitsperlong.h",
            source: "include/asm-generic/bitsperlong.h"
          },
          {
            path: "/sysroot/include/asm-generic/errno-base.h",
            source: "include/asm-generic/errno-base.h"
          },
          {
            path: "/sysroot/include/asm-generic/errno.h",
            source: "include/asm-generic/errno.h"
          },
          {
            path: "/sysroot/include/asm-generic/int-ll64.h",
            source: "include/asm-generic/int-ll64.h"
          },
          {
            path: "/sysroot/include/asm-generic/ioctl.h",
            source: "include/asm-generic/ioctl.h"
          },
          {
            path: "/sysroot/include/asm-generic/ioctls.h",
            source: "include/asm-generic/ioctls.h"
          },
          {
            path: "/sysroot/include/asm-generic/posix_types.h",
            source: "include/asm-generic/posix_types.h"
          },
          {
            path: "/sysroot/include/asm-generic/socket.h",
            source: "include/asm-generic/socket.h"
          },
          {
            path: "/sysroot/include/asm-generic/sockios.h",
            source: "include/asm-generic/sockios.h"
          },
          {
            path: "/sysroot/include/asm-generic/types.h",
            source: "include/asm-generic/types.h"
          },
          {
            path: "/sysroot/include/asm/bitsperlong.h",
            source: "include/asm/bitsperlong.h"
          },
          {
            path: "/sysroot/include/asm/errno.h",
            source: "include/asm/errno.h"
          },
          {
            path: "/sysroot/include/asm/ioctl.h",
            source: "include/asm/ioctl.h"
          },
          {
            path: "/sysroot/include/asm/ioctls.h",
            source: "include/asm/ioctls.h"
          },
          {
            path: "/sysroot/include/asm/posix_types.h",
            source: "include/asm/posix_types.h"
          },
          {
            path: "/sysroot/include/asm/sigcontext.h",
            source: "include/asm/sigcontext.h"
          },
          {
            path: "/sysroot/include/asm/socket.h",
            source: "include/asm/socket.h"
          },
          {
            path: "/sysroot/include/asm/sockios.h",
            source: "include/asm/sockios.h"
          },
          {
            path: "/sysroot/include/asm/sve_context.h",
            source: "include/asm/sve_context.h"
          },
          {
            path: "/sysroot/include/asm/types.h",
            source: "include/asm/types.h"
          },
          {
            path: "/sysroot/include/assert.h",
            source: "include/assert.h"
          },
          {
            path: "/sysroot/include/avx2intrin.h",
            source: "include/avx2intrin.h"
          },
          {
            path: "/sysroot/include/avx512bwintrin.h",
            source: "include/avx512bwintrin.h"
          },
          {
            path: "/sysroot/include/avx512cdintrin.h",
            source: "include/avx512cdintrin.h"
          },
          {
            path: "/sysroot/include/avx512dqintrin.h",
            source: "include/avx512dqintrin.h"
          },
          {
            path: "/sysroot/include/avx512fintrin.h",
            source: "include/avx512fintrin.h"
          },
          {
            path: "/sysroot/include/avx512vbmiintrin.h",
            source: "include/avx512vbmiintrin.h"
          },
          {
            path: "/sysroot/include/avx512vlintrin.h",
            source: "include/avx512vlintrin.h"
          },
          {
            path: "/sysroot/include/avx512vnniintrin.h",
            source: "include/avx512vnniintrin.h"
          },
          {
            path: "/sysroot/include/avxintrin.h",
            source: "include/avxintrin.h"
          },
          {
            path: "/sysroot/include/bits/atomic_wide_counter.h",
            source: "include/bits/atomic_wide_counter.h"
          },
          {
            path: "/sysroot/include/bits/byteswap.h",
            source: "include/bits/byteswap.h"
          },
          {
            path: "/sysroot/include/bits/cmathcalls.h",
            source: "include/bits/cmathcalls.h"
          },
          {
            path: "/sysroot/include/bits/confname.h",
            source: "include/bits/confname.h"
          },
          {
            path: "/sysroot/include/bits/cpu-set.h",
            source: "include/bits/cpu-set.h"
          },
          {
            path: "/sysroot/include/bits/dirent.h",
            source: "include/bits/dirent.h"
          },
          {
            path: "/sysroot/include/bits/dirent_ext.h",
            source: "include/bits/dirent_ext.h"
          },
          {
            path: "/sysroot/include/bits/dl_find_object.h",
            source: "include/bits/dl_find_object.h"
          },
          {
            path: "/sysroot/include/bits/dlfcn.h",
            source: "include/bits/dlfcn.h"
          },
          {
            path: "/sysroot/include/bits/endian.h",
            source: "include/bits/endian.h"
          },
          {
            path: "/sysroot/include/bits/endianness.h",
            source: "include/bits/endianness.h"
          },
          {
            path: "/sysroot/include/bits/environments.h",
            source: "include/bits/environments.h"
          },
          {
            path: "/sysroot/include/bits/errno.h",
            source: "include/bits/errno.h"
          },
          {
            path: "/sysroot/include/bits/fcntl-linux.h",
            source: "include/bits/fcntl-linux.h"
          },
          {
            path: "/sysroot/include/bits/fcntl.h",
            source: "include/bits/fcntl.h"
          },
          {
            path: "/sysroot/include/bits/fcntl2.h",
            source: "include/bits/fcntl2.h"
          },
          {
            path: "/sysroot/include/bits/fenv.h",
            source: "include/bits/fenv.h"
          },
          {
            path: "/sysroot/include/bits/floatn-common.h",
            source: "include/bits/floatn-common.h"
          },
          {
            path: "/sysroot/include/bits/floatn.h",
            source: "include/bits/floatn.h"
          },
          {
            path: "/sysroot/include/bits/flt-eval-method.h",
            source: "include/bits/flt-eval-method.h"
          },
          {
            path: "/sysroot/include/bits/fp-fast.h",
            source: "include/bits/fp-fast.h"
          },
          {
            path: "/sysroot/include/bits/fp-logb.h",
            source: "include/bits/fp-logb.h"
          },
          {
            path: "/sysroot/include/bits/getopt_core.h",
            source: "include/bits/getopt_core.h"
          },
          {
            path: "/sysroot/include/bits/getopt_posix.h",
            source: "include/bits/getopt_posix.h"
          },
          {
            path: "/sysroot/include/bits/in.h",
            source: "include/bits/in.h"
          },
          {
            path: "/sysroot/include/bits/indirect-return.h",
            source: "include/bits/indirect-return.h"
          },
          {
            path: "/sysroot/include/bits/ioctl-types.h",
            source: "include/bits/ioctl-types.h"
          },
          {
            path: "/sysroot/include/bits/ioctls.h",
            source: "include/bits/ioctls.h"
          },
          {
            path: "/sysroot/include/bits/iscanonical.h",
            source: "include/bits/iscanonical.h"
          },
          {
            path: "/sysroot/include/bits/libc-header-start.h",
            source: "include/bits/libc-header-start.h"
          },
          {
            path: "/sysroot/include/bits/libm-simd-decl-stubs.h",
            source: "include/bits/libm-simd-decl-stubs.h"
          },
          {
            path: "/sysroot/include/bits/local_lim.h",
            source: "include/bits/local_lim.h"
          },
          {
            path: "/sysroot/include/bits/locale.h",
            source: "include/bits/locale.h"
          },
          {
            path: "/sysroot/include/bits/long-double.h",
            source: "include/bits/long-double.h"
          },
          {
            path: "/sysroot/include/bits/math-vector.h",
            source: "include/bits/math-vector.h"
          },
          {
            path: "/sysroot/include/bits/mathcalls-helper-functions.h",
            source: "include/bits/mathcalls-helper-functions.h"
          },
          {
            path: "/sysroot/include/bits/mathcalls-narrow.h",
            source: "include/bits/mathcalls-narrow.h"
          },
          {
            path: "/sysroot/include/bits/mathcalls.h",
            source: "include/bits/mathcalls.h"
          },
          {
            path: "/sysroot/include/bits/mathdef.h",
            source: "include/bits/mathdef.h"
          },
          {
            path: "/sysroot/include/bits/mman-linux.h",
            source: "include/bits/mman-linux.h"
          },
          {
            path: "/sysroot/include/bits/mman-map-flags-generic.h",
            source: "include/bits/mman-map-flags-generic.h"
          },
          {
            path: "/sysroot/include/bits/mman-shared.h",
            source: "include/bits/mman-shared.h"
          },
          {
            path: "/sysroot/include/bits/mman.h",
            source: "include/bits/mman.h"
          },
          {
            path: "/sysroot/include/bits/mman_ext.h",
            source: "include/bits/mman_ext.h"
          },
          {
            path: "/sysroot/include/bits/monetary-ldbl.h",
            source: "include/bits/monetary-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/netdb.h",
            source: "include/bits/netdb.h"
          },
          {
            path: "/sysroot/include/bits/poll.h",
            source: "include/bits/poll.h"
          },
          {
            path: "/sysroot/include/bits/poll2.h",
            source: "include/bits/poll2.h"
          },
          {
            path: "/sysroot/include/bits/posix1_lim.h",
            source: "include/bits/posix1_lim.h"
          },
          {
            path: "/sysroot/include/bits/posix2_lim.h",
            source: "include/bits/posix2_lim.h"
          },
          {
            path: "/sysroot/include/bits/posix_opt.h",
            source: "include/bits/posix_opt.h"
          },
          {
            path: "/sysroot/include/bits/procfs-extra.h",
            source: "include/bits/procfs-extra.h"
          },
          {
            path: "/sysroot/include/bits/procfs-id.h",
            source: "include/bits/procfs-id.h"
          },
          {
            path: "/sysroot/include/bits/procfs-prregset.h",
            source: "include/bits/procfs-prregset.h"
          },
          {
            path: "/sysroot/include/bits/procfs.h",
            source: "include/bits/procfs.h"
          },
          {
            path: "/sysroot/include/bits/pthread_stack_min-dynamic.h",
            source: "include/bits/pthread_stack_min-dynamic.h"
          },
          {
            path: "/sysroot/include/bits/pthread_stack_min.h",
            source: "include/bits/pthread_stack_min.h"
          },
          {
            path: "/sysroot/include/bits/pthreadtypes-arch.h",
            source: "include/bits/pthreadtypes-arch.h"
          },
          {
            path: "/sysroot/include/bits/pthreadtypes.h",
            source: "include/bits/pthreadtypes.h"
          },
          {
            path: "/sysroot/include/bits/resource.h",
            source: "include/bits/resource.h"
          },
          {
            path: "/sysroot/include/bits/sched.h",
            source: "include/bits/sched.h"
          },
          {
            path: "/sysroot/include/bits/select-decl.h",
            source: "include/bits/select-decl.h"
          },
          {
            path: "/sysroot/include/bits/select.h",
            source: "include/bits/select.h"
          },
          {
            path: "/sysroot/include/bits/select2.h",
            source: "include/bits/select2.h"
          },
          {
            path: "/sysroot/include/bits/semaphore.h",
            source: "include/bits/semaphore.h"
          },
          {
            path: "/sysroot/include/bits/setjmp.h",
            source: "include/bits/setjmp.h"
          },
          {
            path: "/sysroot/include/bits/setjmp2.h",
            source: "include/bits/setjmp2.h"
          },
          {
            path: "/sysroot/include/bits/sigaction.h",
            source: "include/bits/sigaction.h"
          },
          {
            path: "/sysroot/include/bits/sigcontext.h",
            source: "include/bits/sigcontext.h"
          },
          {
            path: "/sysroot/include/bits/sigevent-consts.h",
            source: "include/bits/sigevent-consts.h"
          },
          {
            path: "/sysroot/include/bits/siginfo-arch.h",
            source: "include/bits/siginfo-arch.h"
          },
          {
            path: "/sysroot/include/bits/siginfo-consts-arch.h",
            source: "include/bits/siginfo-consts-arch.h"
          },
          {
            path: "/sysroot/include/bits/siginfo-consts.h",
            source: "include/bits/siginfo-consts.h"
          },
          {
            path: "/sysroot/include/bits/signal_ext.h",
            source: "include/bits/signal_ext.h"
          },
          {
            path: "/sysroot/include/bits/signum-arch.h",
            source: "include/bits/signum-arch.h"
          },
          {
            path: "/sysroot/include/bits/signum-generic.h",
            source: "include/bits/signum-generic.h"
          },
          {
            path: "/sysroot/include/bits/sigstack.h",
            source: "include/bits/sigstack.h"
          },
          {
            path: "/sysroot/include/bits/sigstksz.h",
            source: "include/bits/sigstksz.h"
          },
          {
            path: "/sysroot/include/bits/sigthread.h",
            source: "include/bits/sigthread.h"
          },
          {
            path: "/sysroot/include/bits/sockaddr.h",
            source: "include/bits/sockaddr.h"
          },
          {
            path: "/sysroot/include/bits/socket-constants.h",
            source: "include/bits/socket-constants.h"
          },
          {
            path: "/sysroot/include/bits/socket.h",
            source: "include/bits/socket.h"
          },
          {
            path: "/sysroot/include/bits/socket2.h",
            source: "include/bits/socket2.h"
          },
          {
            path: "/sysroot/include/bits/socket_type.h",
            source: "include/bits/socket_type.h"
          },
          {
            path: "/sysroot/include/bits/spawn_ext.h",
            source: "include/bits/spawn_ext.h"
          },
          {
            path: "/sysroot/include/bits/ss_flags.h",
            source: "include/bits/ss_flags.h"
          },
          {
            path: "/sysroot/include/bits/stat.h",
            source: "include/bits/stat.h"
          },
          {
            path: "/sysroot/include/bits/statvfs.h",
            source: "include/bits/statvfs.h"
          },
          {
            path: "/sysroot/include/bits/statx-generic.h",
            source: "include/bits/statx-generic.h"
          },
          {
            path: "/sysroot/include/bits/statx.h",
            source: "include/bits/statx.h"
          },
          {
            path: "/sysroot/include/bits/stdint-intn.h",
            source: "include/bits/stdint-intn.h"
          },
          {
            path: "/sysroot/include/bits/stdint-least.h",
            source: "include/bits/stdint-least.h"
          },
          {
            path: "/sysroot/include/bits/stdint-uintn.h",
            source: "include/bits/stdint-uintn.h"
          },
          {
            path: "/sysroot/include/bits/stdio-ldbl.h",
            source: "include/bits/stdio-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/stdio.h",
            source: "include/bits/stdio.h"
          },
          {
            path: "/sysroot/include/bits/stdio2-decl.h",
            source: "include/bits/stdio2-decl.h"
          },
          {
            path: "/sysroot/include/bits/stdio2.h",
            source: "include/bits/stdio2.h"
          },
          {
            path: "/sysroot/include/bits/stdio_lim.h",
            source: "include/bits/stdio_lim.h"
          },
          {
            path: "/sysroot/include/bits/stdlib-bsearch.h",
            source: "include/bits/stdlib-bsearch.h"
          },
          {
            path: "/sysroot/include/bits/stdlib-float.h",
            source: "include/bits/stdlib-float.h"
          },
          {
            path: "/sysroot/include/bits/stdlib-ldbl.h",
            source: "include/bits/stdlib-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/stdlib.h",
            source: "include/bits/stdlib.h"
          },
          {
            path: "/sysroot/include/bits/string_fortified.h",
            source: "include/bits/string_fortified.h"
          },
          {
            path: "/sysroot/include/bits/strings_fortified.h",
            source: "include/bits/strings_fortified.h"
          },
          {
            path: "/sysroot/include/bits/struct_mutex.h",
            source: "include/bits/struct_mutex.h"
          },
          {
            path: "/sysroot/include/bits/struct_rwlock.h",
            source: "include/bits/struct_rwlock.h"
          },
          {
            path: "/sysroot/include/bits/struct_stat.h",
            source: "include/bits/struct_stat.h"
          },
          {
            path: "/sysroot/include/bits/syslog-decl.h",
            source: "include/bits/syslog-decl.h"
          },
          {
            path: "/sysroot/include/bits/syslog-ldbl.h",
            source: "include/bits/syslog-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/syslog-path.h",
            source: "include/bits/syslog-path.h"
          },
          {
            path: "/sysroot/include/bits/syslog.h",
            source: "include/bits/syslog.h"
          },
          {
            path: "/sysroot/include/bits/sysmacros.h",
            source: "include/bits/sysmacros.h"
          },
          {
            path: "/sysroot/include/bits/termios-baud.h",
            source: "include/bits/termios-baud.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_cc.h",
            source: "include/bits/termios-c_cc.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_cflag.h",
            source: "include/bits/termios-c_cflag.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_iflag.h",
            source: "include/bits/termios-c_iflag.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_lflag.h",
            source: "include/bits/termios-c_lflag.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_oflag.h",
            source: "include/bits/termios-c_oflag.h"
          },
          {
            path: "/sysroot/include/bits/termios-misc.h",
            source: "include/bits/termios-misc.h"
          },
          {
            path: "/sysroot/include/bits/termios-struct.h",
            source: "include/bits/termios-struct.h"
          },
          {
            path: "/sysroot/include/bits/termios-tcflow.h",
            source: "include/bits/termios-tcflow.h"
          },
          {
            path: "/sysroot/include/bits/termios.h",
            source: "include/bits/termios.h"
          },
          {
            path: "/sysroot/include/bits/thread-shared-types.h",
            source: "include/bits/thread-shared-types.h"
          },
          {
            path: "/sysroot/include/bits/time.h",
            source: "include/bits/time.h"
          },
          {
            path: "/sysroot/include/bits/time64.h",
            source: "include/bits/time64.h"
          },
          {
            path: "/sysroot/include/bits/timesize.h",
            source: "include/bits/timesize.h"
          },
          {
            path: "/sysroot/include/bits/timex.h",
            source: "include/bits/timex.h"
          },
          {
            path: "/sysroot/include/bits/types.h",
            source: "include/bits/types.h"
          },
          {
            path: "/sysroot/include/bits/types/FILE.h",
            source: "include/bits/types/FILE.h"
          },
          {
            path: "/sysroot/include/bits/types/__FILE.h",
            source: "include/bits/types/__FILE.h"
          },
          {
            path: "/sysroot/include/bits/types/__fpos64_t.h",
            source: "include/bits/types/__fpos64_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__fpos_t.h",
            source: "include/bits/types/__fpos_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__locale_t.h",
            source: "include/bits/types/__locale_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__mbstate_t.h",
            source: "include/bits/types/__mbstate_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__sigset_t.h",
            source: "include/bits/types/__sigset_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__sigval_t.h",
            source: "include/bits/types/__sigval_t.h"
          },
          {
            path: "/sysroot/include/bits/types/clock_t.h",
            source: "include/bits/types/clock_t.h"
          },
          {
            path: "/sysroot/include/bits/types/clockid_t.h",
            source: "include/bits/types/clockid_t.h"
          },
          {
            path: "/sysroot/include/bits/types/cookie_io_functions_t.h",
            source: "include/bits/types/cookie_io_functions_t.h"
          },
          {
            path: "/sysroot/include/bits/types/error_t.h",
            source: "include/bits/types/error_t.h"
          },
          {
            path: "/sysroot/include/bits/types/idtype_t.h",
            source: "include/bits/types/idtype_t.h"
          },
          {
            path: "/sysroot/include/bits/types/locale_t.h",
            source: "include/bits/types/locale_t.h"
          },
          {
            path: "/sysroot/include/bits/types/mbstate_t.h",
            source: "include/bits/types/mbstate_t.h"
          },
          {
            path: "/sysroot/include/bits/types/sig_atomic_t.h",
            source: "include/bits/types/sig_atomic_t.h"
          },
          {
            path: "/sysroot/include/bits/types/sigevent_t.h",
            source: "include/bits/types/sigevent_t.h"
          },
          {
            path: "/sysroot/include/bits/types/siginfo_t.h",
            source: "include/bits/types/siginfo_t.h"
          },
          {
            path: "/sysroot/include/bits/types/sigset_t.h",
            source: "include/bits/types/sigset_t.h"
          },
          {
            path: "/sysroot/include/bits/types/sigval_t.h",
            source: "include/bits/types/sigval_t.h"
          },
          {
            path: "/sysroot/include/bits/types/stack_t.h",
            source: "include/bits/types/stack_t.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_FILE.h",
            source: "include/bits/types/struct_FILE.h"
          },
          {
            path: "/sysroot/include/bits/types/struct___jmp_buf_tag.h",
            source: "include/bits/types/struct___jmp_buf_tag.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_iovec.h",
            source: "include/bits/types/struct_iovec.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_itimerspec.h",
            source: "include/bits/types/struct_itimerspec.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_osockaddr.h",
            source: "include/bits/types/struct_osockaddr.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_rusage.h",
            source: "include/bits/types/struct_rusage.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_sched_param.h",
            source: "include/bits/types/struct_sched_param.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_sigstack.h",
            source: "include/bits/types/struct_sigstack.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_statx.h",
            source: "include/bits/types/struct_statx.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_statx_timestamp.h",
            source: "include/bits/types/struct_statx_timestamp.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_timespec.h",
            source: "include/bits/types/struct_timespec.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_timeval.h",
            source: "include/bits/types/struct_timeval.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_tm.h",
            source: "include/bits/types/struct_tm.h"
          },
          {
            path: "/sysroot/include/bits/types/time_t.h",
            source: "include/bits/types/time_t.h"
          },
          {
            path: "/sysroot/include/bits/types/timer_t.h",
            source: "include/bits/types/timer_t.h"
          },
          {
            path: "/sysroot/include/bits/types/wint_t.h",
            source: "include/bits/types/wint_t.h"
          },
          {
            path: "/sysroot/include/bits/typesizes.h",
            source: "include/bits/typesizes.h"
          },
          {
            path: "/sysroot/include/bits/uintn-identity.h",
            source: "include/bits/uintn-identity.h"
          },
          {
            path: "/sysroot/include/bits/uio-ext.h",
            source: "include/bits/uio-ext.h"
          },
          {
            path: "/sysroot/include/bits/uio_lim.h",
            source: "include/bits/uio_lim.h"
          },
          {
            path: "/sysroot/include/bits/unistd-decl.h",
            source: "include/bits/unistd-decl.h"
          },
          {
            path: "/sysroot/include/bits/unistd.h",
            source: "include/bits/unistd.h"
          },
          {
            path: "/sysroot/include/bits/unistd_ext.h",
            source: "include/bits/unistd_ext.h"
          },
          {
            path: "/sysroot/include/bits/utsname.h",
            source: "include/bits/utsname.h"
          },
          {
            path: "/sysroot/include/bits/waitflags.h",
            source: "include/bits/waitflags.h"
          },
          {
            path: "/sysroot/include/bits/waitstatus.h",
            source: "include/bits/waitstatus.h"
          },
          {
            path: "/sysroot/include/bits/wchar-ldbl.h",
            source: "include/bits/wchar-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/wchar.h",
            source: "include/bits/wchar.h"
          },
          {
            path: "/sysroot/include/bits/wchar2-decl.h",
            source: "include/bits/wchar2-decl.h"
          },
          {
            path: "/sysroot/include/bits/wchar2.h",
            source: "include/bits/wchar2.h"
          },
          {
            path: "/sysroot/include/bits/wctype-wchar.h",
            source: "include/bits/wctype-wchar.h"
          },
          {
            path: "/sysroot/include/bits/wordsize.h",
            source: "include/bits/wordsize.h"
          },
          {
            path: "/sysroot/include/bits/xopen_lim.h",
            source: "include/bits/xopen_lim.h"
          },
          {
            path: "/sysroot/include/byteswap.h",
            source: "include/byteswap.h"
          },
          {
            path: "/sysroot/include/complex.h",
            source: "include/complex.h"
          },
          {
            path: "/sysroot/include/cpio.h",
            source: "include/cpio.h"
          },
          {
            path: "/sysroot/include/ctype.h",
            source: "include/ctype.h"
          },
          {
            path: "/sysroot/include/dirent.h",
            source: "include/dirent.h"
          },
          {
            path: "/sysroot/include/dlfcn.h",
            source: "include/dlfcn.h"
          },
          {
            path: "/sysroot/include/emmintrin.h",
            source: "include/emmintrin.h"
          },
          {
            path: "/sysroot/include/endian.h",
            source: "include/endian.h"
          },
          {
            path: "/sysroot/include/errno.h",
            source: "include/errno.h"
          },
          {
            path: "/sysroot/include/f16cintrin.h",
            source: "include/f16cintrin.h"
          },
          {
            path: "/sysroot/include/fcntl.h",
            source: "include/fcntl.h"
          },
          {
            path: "/sysroot/include/features-time64.h",
            source: "include/features-time64.h"
          },
          {
            path: "/sysroot/include/features.h",
            source: "include/features.h"
          },
          {
            path: "/sysroot/include/fenv.h",
            source: "include/fenv.h"
          },
          {
            path: "/sysroot/include/float.h",
            source: "include/float.h"
          },
          {
            path: "/sysroot/include/fmaintrin.h",
            source: "include/fmaintrin.h"
          },
          {
            path: "/sysroot/include/fmtmsg.h",
            source: "include/fmtmsg.h"
          },
          {
            path: "/sysroot/include/fnmatch.h",
            source: "include/fnmatch.h"
          },
          {
            path: "/sysroot/include/ftw.h",
            source: "include/ftw.h"
          },
          {
            path: "/sysroot/include/glob.h",
            source: "include/glob.h"
          },
          {
            path: "/sysroot/include/gnu/lib-names-lp64.h",
            source: "include/gnu/lib-names-lp64.h"
          },
          {
            path: "/sysroot/include/gnu/stubs-lp64.h",
            source: "include/gnu/stubs-lp64.h"
          },
          {
            path: "/sysroot/include/gnu/stubs.h",
            source: "include/gnu/stubs.h"
          },
          {
            path: "/sysroot/include/grp.h",
            source: "include/grp.h"
          },
          {
            path: "/sysroot/include/iconv.h",
            source: "include/iconv.h"
          },
          {
            path: "/sysroot/include/immintrin.h",
            source: "include/immintrin.h"
          },
          {
            path: "/sysroot/include/inttypes.h",
            source: "include/inttypes.h"
          },
          {
            path: "/sysroot/include/iso646.h",
            source: "include/iso646.h"
          },
          {
            path: "/sysroot/include/langinfo.h",
            source: "include/langinfo.h"
          },
          {
            path: "/sysroot/include/libgen.h",
            source: "include/libgen.h"
          },
          {
            path: "/sysroot/include/limits.h",
            source: "include/limits.h"
          },
          {
            path: "/sysroot/include/linux/close_range.h",
            source: "include/linux/close_range.h"
          },
          {
            path: "/sysroot/include/linux/errno.h",
            source: "include/linux/errno.h"
          },
          {
            path: "/sysroot/include/linux/falloc.h",
            source: "include/linux/falloc.h"
          },
          {
            path: "/sysroot/include/linux/ioctl.h",
            source: "include/linux/ioctl.h"
          },
          {
            path: "/sysroot/include/linux/limits.h",
            source: "include/linux/limits.h"
          },
          {
            path: "/sysroot/include/linux/posix_types.h",
            source: "include/linux/posix_types.h"
          },
          {
            path: "/sysroot/include/linux/stat.h",
            source: "include/linux/stat.h"
          },
          {
            path: "/sysroot/include/linux/stddef.h",
            source: "include/linux/stddef.h"
          },
          {
            path: "/sysroot/include/linux/types.h",
            source: "include/linux/types.h"
          },
          {
            path: "/sysroot/include/locale.h",
            source: "include/locale.h"
          },
          {
            path: "/sysroot/include/math.h",
            source: "include/math.h"
          },
          {
            path: "/sysroot/include/monetary.h",
            source: "include/monetary.h"
          },
          {
            path: "/sysroot/include/netdb.h",
            source: "include/netdb.h"
          },
          {
            path: "/sysroot/include/netinet/in.h",
            source: "include/netinet/in.h"
          },
          {
            path: "/sysroot/include/netinet/tcp.h",
            source: "include/netinet/tcp.h"
          },
          {
            path: "/sysroot/include/nl_types.h",
            source: "include/nl_types.h"
          },
          {
            path: "/sysroot/include/pmmintrin.h",
            source: "include/pmmintrin.h"
          },
          {
            path: "/sysroot/include/poll.h",
            source: "include/poll.h"
          },
          {
            path: "/sysroot/include/pthread.h",
            source: "include/pthread.h"
          },
          {
            path: "/sysroot/include/pwd.h",
            source: "include/pwd.h"
          },
          {
            path: "/sysroot/include/regex.h",
            source: "include/regex.h"
          },
          {
            path: "/sysroot/include/riscv_vector.h",
            source: "include/riscv_vector.h"
          },
          {
            path: "/sysroot/include/rpc/netdb.h",
            source: "include/rpc/netdb.h"
          },
          {
            path: "/sysroot/include/sched.h",
            source: "include/sched.h"
          },
          {
            path: "/sysroot/include/search.h",
            source: "include/search.h"
          },
          {
            path: "/sysroot/include/semaphore.h",
            source: "include/semaphore.h"
          },
          {
            path: "/sysroot/include/setjmp.h",
            source: "include/setjmp.h"
          },
          {
            path: "/sysroot/include/shaintrin.h",
            source: "include/shaintrin.h"
          },
          {
            path: "/sysroot/include/signal.h",
            source: "include/signal.h"
          },
          {
            path: "/sysroot/include/smmintrin.h",
            source: "include/smmintrin.h"
          },
          {
            path: "/sysroot/include/spawn.h",
            source: "include/spawn.h"
          },
          {
            path: "/sysroot/include/stdalign.h",
            source: "include/stdalign.h"
          },
          {
            path: "/sysroot/include/stdarg.h",
            source: "include/stdarg.h"
          },
          {
            path: "/sysroot/include/stdatomic.h",
            source: "include/stdatomic.h"
          },
          {
            path: "/sysroot/include/stdbit.h",
            source: "include/stdbit.h"
          },
          {
            path: "/sysroot/include/stdbool.h",
            source: "include/stdbool.h"
          },
          {
            path: "/sysroot/include/stdc-predef.h",
            source: "include/stdc-predef.h"
          },
          {
            path: "/sysroot/include/stddef.h",
            source: "include/stddef.h"
          },
          {
            path: "/sysroot/include/stdint.h",
            source: "include/stdint.h"
          },
          {
            path: "/sysroot/include/stdio.h",
            source: "include/stdio.h"
          },
          {
            path: "/sysroot/include/stdlib.h",
            source: "include/stdlib.h"
          },
          {
            path: "/sysroot/include/stdnoreturn.h",
            source: "include/stdnoreturn.h"
          },
          {
            path: "/sysroot/include/string.h",
            source: "include/string.h"
          },
          {
            path: "/sysroot/include/strings.h",
            source: "include/strings.h"
          },
          {
            path: "/sysroot/include/sys/cdefs.h",
            source: "include/sys/cdefs.h"
          },
          {
            path: "/sysroot/include/sys/ifunc.h",
            source: "include/sys/ifunc.h"
          },
          {
            path: "/sysroot/include/sys/ioctl.h",
            source: "include/sys/ioctl.h"
          },
          {
            path: "/sysroot/include/sys/mman.h",
            source: "include/sys/mman.h"
          },
          {
            path: "/sysroot/include/sys/poll.h",
            source: "include/sys/poll.h"
          },
          {
            path: "/sysroot/include/sys/procfs.h",
            source: "include/sys/procfs.h"
          },
          {
            path: "/sysroot/include/sys/resource.h",
            source: "include/sys/resource.h"
          },
          {
            path: "/sysroot/include/sys/select.h",
            source: "include/sys/select.h"
          },
          {
            path: "/sysroot/include/sys/socket.h",
            source: "include/sys/socket.h"
          },
          {
            path: "/sysroot/include/sys/stat.h",
            source: "include/sys/stat.h"
          },
          {
            path: "/sysroot/include/sys/statvfs.h",
            source: "include/sys/statvfs.h"
          },
          {
            path: "/sysroot/include/sys/syslog.h",
            source: "include/sys/syslog.h"
          },
          {
            path: "/sysroot/include/sys/sysmacros.h",
            source: "include/sys/sysmacros.h"
          },
          {
            path: "/sysroot/include/sys/time.h",
            source: "include/sys/time.h"
          },
          {
            path: "/sysroot/include/sys/times.h",
            source: "include/sys/times.h"
          },
          {
            path: "/sysroot/include/sys/ttydefaults.h",
            source: "include/sys/ttydefaults.h"
          },
          {
            path: "/sysroot/include/sys/types.h",
            source: "include/sys/types.h"
          },
          {
            path: "/sysroot/include/sys/ucontext.h",
            source: "include/sys/ucontext.h"
          },
          {
            path: "/sysroot/include/sys/uio.h",
            source: "include/sys/uio.h"
          },
          {
            path: "/sysroot/include/sys/user.h",
            source: "include/sys/user.h"
          },
          {
            path: "/sysroot/include/sys/utsname.h",
            source: "include/sys/utsname.h"
          },
          {
            path: "/sysroot/include/sys/wait.h",
            source: "include/sys/wait.h"
          },
          {
            path: "/sysroot/include/syslog.h",
            source: "include/syslog.h"
          },
          {
            path: "/sysroot/include/tar.h",
            source: "include/tar.h"
          },
          {
            path: "/sysroot/include/tccdefs.h",
            source: "include/tccdefs.h"
          },
          {
            path: "/sysroot/include/tcclib.h",
            source: "tcclib.h"
          },
          {
            path: "/sysroot/include/termios.h",
            source: "include/termios.h"
          },
          {
            path: "/sysroot/include/tgmath.h",
            source: "include/tgmath.h"
          },
          {
            path: "/sysroot/include/threads.h",
            source: "include/threads.h"
          },
          {
            path: "/sysroot/include/time.h",
            source: "include/time.h"
          },
          {
            path: "/sysroot/include/tmmintrin.h",
            source: "include/tmmintrin.h"
          },
          {
            path: "/sysroot/include/uchar.h",
            source: "include/uchar.h"
          },
          {
            path: "/sysroot/include/ucontext.h",
            source: "include/ucontext.h"
          },
          {
            path: "/sysroot/include/unistd.h",
            source: "include/unistd.h"
          },
          {
            path: "/sysroot/include/utime.h",
            source: "include/utime.h"
          },
          {
            path: "/sysroot/include/varargs.h",
            source: "include/varargs.h"
          },
          {
            path: "/sysroot/include/wchar.h",
            source: "include/wchar.h"
          },
          {
            path: "/sysroot/include/wctype.h",
            source: "include/wctype.h"
          },
          {
            path: "/sysroot/include/wmmintrin.h",
            source: "include/wmmintrin.h"
          },
          {
            path: "/sysroot/include/xmmintrin.h",
            source: "include/xmmintrin.h"
          }
        ],
        libDir: "/sysroot/lib",
        libFiles: [
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.a",
            source: "lib/aarch64-linux-gnu/libtcc1.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/crt1.o",
            source: "lib/aarch64-linux-gnu/crt1.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crti.o",
            source: "lib/aarch64-linux-gnu/crti.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtn.o",
            source: "lib/aarch64-linux-gnu/crtn.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/libc.so",
            source: "lib/aarch64-linux-gnu/libc.so"
          },
          {
            binary: true,
            path: "/sysroot/lib/libm.so",
            source: "lib/aarch64-linux-gnu/libm.so"
          }
        ],
        outputs: {
          exe: {
            format: "ELF executable",
            ext: ""
          },
          obj: {
            format: "ELF relocatable",
            ext: ".o"
          },
          shared: {
            format: "ELF shared object",
            ext: ".so"
          },
          ar: {
            format: "ar archive",
            ext: ".a"
          }
        },
        libcIncludeRoot: "vendor-glibc/aarch64-linux-gnu/include"
      };
    }
  });

  // sysroot-manifests/riscv64-linux-gnu.json
  var riscv64_linux_gnu_default;
  var init_riscv64_linux_gnu = __esm({
    "sysroot-manifests/riscv64-linux-gnu.json"() {
      riscv64_linux_gnu_default = {
        name: "tinyc-sysroot",
        version: 1,
        target: "riscv64-linux-gnu",
        binPath: "/sysroot/bin/tinyc",
        includeDir: "/sysroot/include",
        includeFiles: [
          {
            path: "/sysroot/include/alloca.h",
            source: "include/alloca.h"
          },
          {
            path: "/sysroot/include/ar.h",
            source: "include/ar.h"
          },
          {
            path: "/sysroot/include/arm_neon.h",
            source: "include/arm_neon.h"
          },
          {
            path: "/sysroot/include/arpa/inet.h",
            source: "include/arpa/inet.h"
          },
          {
            path: "/sysroot/include/asm-generic/bitsperlong.h",
            source: "include/asm-generic/bitsperlong.h"
          },
          {
            path: "/sysroot/include/asm-generic/errno-base.h",
            source: "include/asm-generic/errno-base.h"
          },
          {
            path: "/sysroot/include/asm-generic/errno.h",
            source: "include/asm-generic/errno.h"
          },
          {
            path: "/sysroot/include/asm-generic/int-ll64.h",
            source: "include/asm-generic/int-ll64.h"
          },
          {
            path: "/sysroot/include/asm-generic/ioctl.h",
            source: "include/asm-generic/ioctl.h"
          },
          {
            path: "/sysroot/include/asm-generic/ioctls.h",
            source: "include/asm-generic/ioctls.h"
          },
          {
            path: "/sysroot/include/asm-generic/posix_types.h",
            source: "include/asm-generic/posix_types.h"
          },
          {
            path: "/sysroot/include/asm-generic/socket.h",
            source: "include/asm-generic/socket.h"
          },
          {
            path: "/sysroot/include/asm-generic/sockios.h",
            source: "include/asm-generic/sockios.h"
          },
          {
            path: "/sysroot/include/asm-generic/types.h",
            source: "include/asm-generic/types.h"
          },
          {
            path: "/sysroot/include/asm/bitsperlong.h",
            source: "include/asm/bitsperlong.h"
          },
          {
            path: "/sysroot/include/asm/errno.h",
            source: "include/asm/errno.h"
          },
          {
            path: "/sysroot/include/asm/ioctl.h",
            source: "include/asm/ioctl.h"
          },
          {
            path: "/sysroot/include/asm/ioctls.h",
            source: "include/asm/ioctls.h"
          },
          {
            path: "/sysroot/include/asm/posix_types.h",
            source: "include/asm/posix_types.h"
          },
          {
            path: "/sysroot/include/asm/socket.h",
            source: "include/asm/socket.h"
          },
          {
            path: "/sysroot/include/asm/sockios.h",
            source: "include/asm/sockios.h"
          },
          {
            path: "/sysroot/include/asm/types.h",
            source: "include/asm/types.h"
          },
          {
            path: "/sysroot/include/assert.h",
            source: "include/assert.h"
          },
          {
            path: "/sysroot/include/avx2intrin.h",
            source: "include/avx2intrin.h"
          },
          {
            path: "/sysroot/include/avx512bwintrin.h",
            source: "include/avx512bwintrin.h"
          },
          {
            path: "/sysroot/include/avx512cdintrin.h",
            source: "include/avx512cdintrin.h"
          },
          {
            path: "/sysroot/include/avx512dqintrin.h",
            source: "include/avx512dqintrin.h"
          },
          {
            path: "/sysroot/include/avx512fintrin.h",
            source: "include/avx512fintrin.h"
          },
          {
            path: "/sysroot/include/avx512vbmiintrin.h",
            source: "include/avx512vbmiintrin.h"
          },
          {
            path: "/sysroot/include/avx512vlintrin.h",
            source: "include/avx512vlintrin.h"
          },
          {
            path: "/sysroot/include/avx512vnniintrin.h",
            source: "include/avx512vnniintrin.h"
          },
          {
            path: "/sysroot/include/avxintrin.h",
            source: "include/avxintrin.h"
          },
          {
            path: "/sysroot/include/bits/atomic_wide_counter.h",
            source: "include/bits/atomic_wide_counter.h"
          },
          {
            path: "/sysroot/include/bits/byteswap.h",
            source: "include/bits/byteswap.h"
          },
          {
            path: "/sysroot/include/bits/cmathcalls.h",
            source: "include/bits/cmathcalls.h"
          },
          {
            path: "/sysroot/include/bits/confname.h",
            source: "include/bits/confname.h"
          },
          {
            path: "/sysroot/include/bits/cpu-set.h",
            source: "include/bits/cpu-set.h"
          },
          {
            path: "/sysroot/include/bits/dirent.h",
            source: "include/bits/dirent.h"
          },
          {
            path: "/sysroot/include/bits/dirent_ext.h",
            source: "include/bits/dirent_ext.h"
          },
          {
            path: "/sysroot/include/bits/dl_find_object.h",
            source: "include/bits/dl_find_object.h"
          },
          {
            path: "/sysroot/include/bits/dlfcn.h",
            source: "include/bits/dlfcn.h"
          },
          {
            path: "/sysroot/include/bits/endian.h",
            source: "include/bits/endian.h"
          },
          {
            path: "/sysroot/include/bits/endianness.h",
            source: "include/bits/endianness.h"
          },
          {
            path: "/sysroot/include/bits/environments.h",
            source: "include/bits/environments.h"
          },
          {
            path: "/sysroot/include/bits/errno.h",
            source: "include/bits/errno.h"
          },
          {
            path: "/sysroot/include/bits/fcntl-linux.h",
            source: "include/bits/fcntl-linux.h"
          },
          {
            path: "/sysroot/include/bits/fcntl.h",
            source: "include/bits/fcntl.h"
          },
          {
            path: "/sysroot/include/bits/fcntl2.h",
            source: "include/bits/fcntl2.h"
          },
          {
            path: "/sysroot/include/bits/fenv.h",
            source: "include/bits/fenv.h"
          },
          {
            path: "/sysroot/include/bits/floatn-common.h",
            source: "include/bits/floatn-common.h"
          },
          {
            path: "/sysroot/include/bits/floatn.h",
            source: "include/bits/floatn.h"
          },
          {
            path: "/sysroot/include/bits/flt-eval-method.h",
            source: "include/bits/flt-eval-method.h"
          },
          {
            path: "/sysroot/include/bits/fp-fast.h",
            source: "include/bits/fp-fast.h"
          },
          {
            path: "/sysroot/include/bits/fp-logb.h",
            source: "include/bits/fp-logb.h"
          },
          {
            path: "/sysroot/include/bits/getopt_core.h",
            source: "include/bits/getopt_core.h"
          },
          {
            path: "/sysroot/include/bits/getopt_posix.h",
            source: "include/bits/getopt_posix.h"
          },
          {
            path: "/sysroot/include/bits/in.h",
            source: "include/bits/in.h"
          },
          {
            path: "/sysroot/include/bits/indirect-return.h",
            source: "include/bits/indirect-return.h"
          },
          {
            path: "/sysroot/include/bits/ioctl-types.h",
            source: "include/bits/ioctl-types.h"
          },
          {
            path: "/sysroot/include/bits/ioctls.h",
            source: "include/bits/ioctls.h"
          },
          {
            path: "/sysroot/include/bits/iscanonical.h",
            source: "include/bits/iscanonical.h"
          },
          {
            path: "/sysroot/include/bits/libc-header-start.h",
            source: "include/bits/libc-header-start.h"
          },
          {
            path: "/sysroot/include/bits/libm-simd-decl-stubs.h",
            source: "include/bits/libm-simd-decl-stubs.h"
          },
          {
            path: "/sysroot/include/bits/local_lim.h",
            source: "include/bits/local_lim.h"
          },
          {
            path: "/sysroot/include/bits/locale.h",
            source: "include/bits/locale.h"
          },
          {
            path: "/sysroot/include/bits/long-double.h",
            source: "include/bits/long-double.h"
          },
          {
            path: "/sysroot/include/bits/math-vector.h",
            source: "include/bits/math-vector.h"
          },
          {
            path: "/sysroot/include/bits/mathcalls-helper-functions.h",
            source: "include/bits/mathcalls-helper-functions.h"
          },
          {
            path: "/sysroot/include/bits/mathcalls-narrow.h",
            source: "include/bits/mathcalls-narrow.h"
          },
          {
            path: "/sysroot/include/bits/mathcalls.h",
            source: "include/bits/mathcalls.h"
          },
          {
            path: "/sysroot/include/bits/mathdef.h",
            source: "include/bits/mathdef.h"
          },
          {
            path: "/sysroot/include/bits/mman-linux.h",
            source: "include/bits/mman-linux.h"
          },
          {
            path: "/sysroot/include/bits/mman-map-flags-generic.h",
            source: "include/bits/mman-map-flags-generic.h"
          },
          {
            path: "/sysroot/include/bits/mman-shared.h",
            source: "include/bits/mman-shared.h"
          },
          {
            path: "/sysroot/include/bits/mman.h",
            source: "include/bits/mman.h"
          },
          {
            path: "/sysroot/include/bits/mman_ext.h",
            source: "include/bits/mman_ext.h"
          },
          {
            path: "/sysroot/include/bits/monetary-ldbl.h",
            source: "include/bits/monetary-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/netdb.h",
            source: "include/bits/netdb.h"
          },
          {
            path: "/sysroot/include/bits/poll.h",
            source: "include/bits/poll.h"
          },
          {
            path: "/sysroot/include/bits/poll2.h",
            source: "include/bits/poll2.h"
          },
          {
            path: "/sysroot/include/bits/posix1_lim.h",
            source: "include/bits/posix1_lim.h"
          },
          {
            path: "/sysroot/include/bits/posix2_lim.h",
            source: "include/bits/posix2_lim.h"
          },
          {
            path: "/sysroot/include/bits/posix_opt.h",
            source: "include/bits/posix_opt.h"
          },
          {
            path: "/sysroot/include/bits/pthread_stack_min-dynamic.h",
            source: "include/bits/pthread_stack_min-dynamic.h"
          },
          {
            path: "/sysroot/include/bits/pthread_stack_min.h",
            source: "include/bits/pthread_stack_min.h"
          },
          {
            path: "/sysroot/include/bits/pthreadtypes-arch.h",
            source: "include/bits/pthreadtypes-arch.h"
          },
          {
            path: "/sysroot/include/bits/pthreadtypes.h",
            source: "include/bits/pthreadtypes.h"
          },
          {
            path: "/sysroot/include/bits/resource.h",
            source: "include/bits/resource.h"
          },
          {
            path: "/sysroot/include/bits/sched.h",
            source: "include/bits/sched.h"
          },
          {
            path: "/sysroot/include/bits/select-decl.h",
            source: "include/bits/select-decl.h"
          },
          {
            path: "/sysroot/include/bits/select.h",
            source: "include/bits/select.h"
          },
          {
            path: "/sysroot/include/bits/select2.h",
            source: "include/bits/select2.h"
          },
          {
            path: "/sysroot/include/bits/semaphore.h",
            source: "include/bits/semaphore.h"
          },
          {
            path: "/sysroot/include/bits/setjmp.h",
            source: "include/bits/setjmp.h"
          },
          {
            path: "/sysroot/include/bits/setjmp2.h",
            source: "include/bits/setjmp2.h"
          },
          {
            path: "/sysroot/include/bits/sigaction.h",
            source: "include/bits/sigaction.h"
          },
          {
            path: "/sysroot/include/bits/sigcontext.h",
            source: "include/bits/sigcontext.h"
          },
          {
            path: "/sysroot/include/bits/sigevent-consts.h",
            source: "include/bits/sigevent-consts.h"
          },
          {
            path: "/sysroot/include/bits/siginfo-arch.h",
            source: "include/bits/siginfo-arch.h"
          },
          {
            path: "/sysroot/include/bits/siginfo-consts-arch.h",
            source: "include/bits/siginfo-consts-arch.h"
          },
          {
            path: "/sysroot/include/bits/siginfo-consts.h",
            source: "include/bits/siginfo-consts.h"
          },
          {
            path: "/sysroot/include/bits/signal_ext.h",
            source: "include/bits/signal_ext.h"
          },
          {
            path: "/sysroot/include/bits/signum-arch.h",
            source: "include/bits/signum-arch.h"
          },
          {
            path: "/sysroot/include/bits/signum-generic.h",
            source: "include/bits/signum-generic.h"
          },
          {
            path: "/sysroot/include/bits/sigstack.h",
            source: "include/bits/sigstack.h"
          },
          {
            path: "/sysroot/include/bits/sigstksz.h",
            source: "include/bits/sigstksz.h"
          },
          {
            path: "/sysroot/include/bits/sigthread.h",
            source: "include/bits/sigthread.h"
          },
          {
            path: "/sysroot/include/bits/sockaddr.h",
            source: "include/bits/sockaddr.h"
          },
          {
            path: "/sysroot/include/bits/socket-constants.h",
            source: "include/bits/socket-constants.h"
          },
          {
            path: "/sysroot/include/bits/socket.h",
            source: "include/bits/socket.h"
          },
          {
            path: "/sysroot/include/bits/socket2.h",
            source: "include/bits/socket2.h"
          },
          {
            path: "/sysroot/include/bits/socket_type.h",
            source: "include/bits/socket_type.h"
          },
          {
            path: "/sysroot/include/bits/spawn_ext.h",
            source: "include/bits/spawn_ext.h"
          },
          {
            path: "/sysroot/include/bits/ss_flags.h",
            source: "include/bits/ss_flags.h"
          },
          {
            path: "/sysroot/include/bits/stat.h",
            source: "include/bits/stat.h"
          },
          {
            path: "/sysroot/include/bits/statvfs.h",
            source: "include/bits/statvfs.h"
          },
          {
            path: "/sysroot/include/bits/statx-generic.h",
            source: "include/bits/statx-generic.h"
          },
          {
            path: "/sysroot/include/bits/statx.h",
            source: "include/bits/statx.h"
          },
          {
            path: "/sysroot/include/bits/stdint-intn.h",
            source: "include/bits/stdint-intn.h"
          },
          {
            path: "/sysroot/include/bits/stdint-least.h",
            source: "include/bits/stdint-least.h"
          },
          {
            path: "/sysroot/include/bits/stdint-uintn.h",
            source: "include/bits/stdint-uintn.h"
          },
          {
            path: "/sysroot/include/bits/stdio-ldbl.h",
            source: "include/bits/stdio-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/stdio.h",
            source: "include/bits/stdio.h"
          },
          {
            path: "/sysroot/include/bits/stdio2-decl.h",
            source: "include/bits/stdio2-decl.h"
          },
          {
            path: "/sysroot/include/bits/stdio2.h",
            source: "include/bits/stdio2.h"
          },
          {
            path: "/sysroot/include/bits/stdio_lim.h",
            source: "include/bits/stdio_lim.h"
          },
          {
            path: "/sysroot/include/bits/stdlib-bsearch.h",
            source: "include/bits/stdlib-bsearch.h"
          },
          {
            path: "/sysroot/include/bits/stdlib-float.h",
            source: "include/bits/stdlib-float.h"
          },
          {
            path: "/sysroot/include/bits/stdlib-ldbl.h",
            source: "include/bits/stdlib-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/stdlib.h",
            source: "include/bits/stdlib.h"
          },
          {
            path: "/sysroot/include/bits/string_fortified.h",
            source: "include/bits/string_fortified.h"
          },
          {
            path: "/sysroot/include/bits/strings_fortified.h",
            source: "include/bits/strings_fortified.h"
          },
          {
            path: "/sysroot/include/bits/struct_mutex.h",
            source: "include/bits/struct_mutex.h"
          },
          {
            path: "/sysroot/include/bits/struct_rwlock.h",
            source: "include/bits/struct_rwlock.h"
          },
          {
            path: "/sysroot/include/bits/struct_stat.h",
            source: "include/bits/struct_stat.h"
          },
          {
            path: "/sysroot/include/bits/syslog-decl.h",
            source: "include/bits/syslog-decl.h"
          },
          {
            path: "/sysroot/include/bits/syslog-ldbl.h",
            source: "include/bits/syslog-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/syslog-path.h",
            source: "include/bits/syslog-path.h"
          },
          {
            path: "/sysroot/include/bits/syslog.h",
            source: "include/bits/syslog.h"
          },
          {
            path: "/sysroot/include/bits/sysmacros.h",
            source: "include/bits/sysmacros.h"
          },
          {
            path: "/sysroot/include/bits/termios-baud.h",
            source: "include/bits/termios-baud.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_cc.h",
            source: "include/bits/termios-c_cc.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_cflag.h",
            source: "include/bits/termios-c_cflag.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_iflag.h",
            source: "include/bits/termios-c_iflag.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_lflag.h",
            source: "include/bits/termios-c_lflag.h"
          },
          {
            path: "/sysroot/include/bits/termios-c_oflag.h",
            source: "include/bits/termios-c_oflag.h"
          },
          {
            path: "/sysroot/include/bits/termios-misc.h",
            source: "include/bits/termios-misc.h"
          },
          {
            path: "/sysroot/include/bits/termios-struct.h",
            source: "include/bits/termios-struct.h"
          },
          {
            path: "/sysroot/include/bits/termios-tcflow.h",
            source: "include/bits/termios-tcflow.h"
          },
          {
            path: "/sysroot/include/bits/termios.h",
            source: "include/bits/termios.h"
          },
          {
            path: "/sysroot/include/bits/thread-shared-types.h",
            source: "include/bits/thread-shared-types.h"
          },
          {
            path: "/sysroot/include/bits/time.h",
            source: "include/bits/time.h"
          },
          {
            path: "/sysroot/include/bits/time64.h",
            source: "include/bits/time64.h"
          },
          {
            path: "/sysroot/include/bits/timesize.h",
            source: "include/bits/timesize.h"
          },
          {
            path: "/sysroot/include/bits/timex.h",
            source: "include/bits/timex.h"
          },
          {
            path: "/sysroot/include/bits/types.h",
            source: "include/bits/types.h"
          },
          {
            path: "/sysroot/include/bits/types/FILE.h",
            source: "include/bits/types/FILE.h"
          },
          {
            path: "/sysroot/include/bits/types/__FILE.h",
            source: "include/bits/types/__FILE.h"
          },
          {
            path: "/sysroot/include/bits/types/__fpos64_t.h",
            source: "include/bits/types/__fpos64_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__fpos_t.h",
            source: "include/bits/types/__fpos_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__locale_t.h",
            source: "include/bits/types/__locale_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__mbstate_t.h",
            source: "include/bits/types/__mbstate_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__sigset_t.h",
            source: "include/bits/types/__sigset_t.h"
          },
          {
            path: "/sysroot/include/bits/types/__sigval_t.h",
            source: "include/bits/types/__sigval_t.h"
          },
          {
            path: "/sysroot/include/bits/types/clock_t.h",
            source: "include/bits/types/clock_t.h"
          },
          {
            path: "/sysroot/include/bits/types/clockid_t.h",
            source: "include/bits/types/clockid_t.h"
          },
          {
            path: "/sysroot/include/bits/types/cookie_io_functions_t.h",
            source: "include/bits/types/cookie_io_functions_t.h"
          },
          {
            path: "/sysroot/include/bits/types/error_t.h",
            source: "include/bits/types/error_t.h"
          },
          {
            path: "/sysroot/include/bits/types/idtype_t.h",
            source: "include/bits/types/idtype_t.h"
          },
          {
            path: "/sysroot/include/bits/types/locale_t.h",
            source: "include/bits/types/locale_t.h"
          },
          {
            path: "/sysroot/include/bits/types/mbstate_t.h",
            source: "include/bits/types/mbstate_t.h"
          },
          {
            path: "/sysroot/include/bits/types/sig_atomic_t.h",
            source: "include/bits/types/sig_atomic_t.h"
          },
          {
            path: "/sysroot/include/bits/types/sigevent_t.h",
            source: "include/bits/types/sigevent_t.h"
          },
          {
            path: "/sysroot/include/bits/types/siginfo_t.h",
            source: "include/bits/types/siginfo_t.h"
          },
          {
            path: "/sysroot/include/bits/types/sigset_t.h",
            source: "include/bits/types/sigset_t.h"
          },
          {
            path: "/sysroot/include/bits/types/sigval_t.h",
            source: "include/bits/types/sigval_t.h"
          },
          {
            path: "/sysroot/include/bits/types/stack_t.h",
            source: "include/bits/types/stack_t.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_FILE.h",
            source: "include/bits/types/struct_FILE.h"
          },
          {
            path: "/sysroot/include/bits/types/struct___jmp_buf_tag.h",
            source: "include/bits/types/struct___jmp_buf_tag.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_iovec.h",
            source: "include/bits/types/struct_iovec.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_itimerspec.h",
            source: "include/bits/types/struct_itimerspec.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_osockaddr.h",
            source: "include/bits/types/struct_osockaddr.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_rusage.h",
            source: "include/bits/types/struct_rusage.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_sched_param.h",
            source: "include/bits/types/struct_sched_param.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_sigstack.h",
            source: "include/bits/types/struct_sigstack.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_statx.h",
            source: "include/bits/types/struct_statx.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_statx_timestamp.h",
            source: "include/bits/types/struct_statx_timestamp.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_timespec.h",
            source: "include/bits/types/struct_timespec.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_timeval.h",
            source: "include/bits/types/struct_timeval.h"
          },
          {
            path: "/sysroot/include/bits/types/struct_tm.h",
            source: "include/bits/types/struct_tm.h"
          },
          {
            path: "/sysroot/include/bits/types/time_t.h",
            source: "include/bits/types/time_t.h"
          },
          {
            path: "/sysroot/include/bits/types/timer_t.h",
            source: "include/bits/types/timer_t.h"
          },
          {
            path: "/sysroot/include/bits/types/wint_t.h",
            source: "include/bits/types/wint_t.h"
          },
          {
            path: "/sysroot/include/bits/typesizes.h",
            source: "include/bits/typesizes.h"
          },
          {
            path: "/sysroot/include/bits/uintn-identity.h",
            source: "include/bits/uintn-identity.h"
          },
          {
            path: "/sysroot/include/bits/uio-ext.h",
            source: "include/bits/uio-ext.h"
          },
          {
            path: "/sysroot/include/bits/uio_lim.h",
            source: "include/bits/uio_lim.h"
          },
          {
            path: "/sysroot/include/bits/unistd-decl.h",
            source: "include/bits/unistd-decl.h"
          },
          {
            path: "/sysroot/include/bits/unistd.h",
            source: "include/bits/unistd.h"
          },
          {
            path: "/sysroot/include/bits/unistd_ext.h",
            source: "include/bits/unistd_ext.h"
          },
          {
            path: "/sysroot/include/bits/utsname.h",
            source: "include/bits/utsname.h"
          },
          {
            path: "/sysroot/include/bits/waitflags.h",
            source: "include/bits/waitflags.h"
          },
          {
            path: "/sysroot/include/bits/waitstatus.h",
            source: "include/bits/waitstatus.h"
          },
          {
            path: "/sysroot/include/bits/wchar-ldbl.h",
            source: "include/bits/wchar-ldbl.h"
          },
          {
            path: "/sysroot/include/bits/wchar.h",
            source: "include/bits/wchar.h"
          },
          {
            path: "/sysroot/include/bits/wchar2-decl.h",
            source: "include/bits/wchar2-decl.h"
          },
          {
            path: "/sysroot/include/bits/wchar2.h",
            source: "include/bits/wchar2.h"
          },
          {
            path: "/sysroot/include/bits/wctype-wchar.h",
            source: "include/bits/wctype-wchar.h"
          },
          {
            path: "/sysroot/include/bits/wordsize.h",
            source: "include/bits/wordsize.h"
          },
          {
            path: "/sysroot/include/bits/xopen_lim.h",
            source: "include/bits/xopen_lim.h"
          },
          {
            path: "/sysroot/include/byteswap.h",
            source: "include/byteswap.h"
          },
          {
            path: "/sysroot/include/complex.h",
            source: "include/complex.h"
          },
          {
            path: "/sysroot/include/cpio.h",
            source: "include/cpio.h"
          },
          {
            path: "/sysroot/include/ctype.h",
            source: "include/ctype.h"
          },
          {
            path: "/sysroot/include/dirent.h",
            source: "include/dirent.h"
          },
          {
            path: "/sysroot/include/dlfcn.h",
            source: "include/dlfcn.h"
          },
          {
            path: "/sysroot/include/emmintrin.h",
            source: "include/emmintrin.h"
          },
          {
            path: "/sysroot/include/endian.h",
            source: "include/endian.h"
          },
          {
            path: "/sysroot/include/errno.h",
            source: "include/errno.h"
          },
          {
            path: "/sysroot/include/f16cintrin.h",
            source: "include/f16cintrin.h"
          },
          {
            path: "/sysroot/include/fcntl.h",
            source: "include/fcntl.h"
          },
          {
            path: "/sysroot/include/features-time64.h",
            source: "include/features-time64.h"
          },
          {
            path: "/sysroot/include/features.h",
            source: "include/features.h"
          },
          {
            path: "/sysroot/include/fenv.h",
            source: "include/fenv.h"
          },
          {
            path: "/sysroot/include/float.h",
            source: "include/float.h"
          },
          {
            path: "/sysroot/include/fmaintrin.h",
            source: "include/fmaintrin.h"
          },
          {
            path: "/sysroot/include/fmtmsg.h",
            source: "include/fmtmsg.h"
          },
          {
            path: "/sysroot/include/fnmatch.h",
            source: "include/fnmatch.h"
          },
          {
            path: "/sysroot/include/ftw.h",
            source: "include/ftw.h"
          },
          {
            path: "/sysroot/include/glob.h",
            source: "include/glob.h"
          },
          {
            path: "/sysroot/include/gnu/lib-names-lp64d.h",
            source: "include/gnu/lib-names-lp64d.h"
          },
          {
            path: "/sysroot/include/gnu/stubs-lp64d.h",
            source: "include/gnu/stubs-lp64d.h"
          },
          {
            path: "/sysroot/include/gnu/stubs.h",
            source: "include/gnu/stubs.h"
          },
          {
            path: "/sysroot/include/grp.h",
            source: "include/grp.h"
          },
          {
            path: "/sysroot/include/iconv.h",
            source: "include/iconv.h"
          },
          {
            path: "/sysroot/include/immintrin.h",
            source: "include/immintrin.h"
          },
          {
            path: "/sysroot/include/inttypes.h",
            source: "include/inttypes.h"
          },
          {
            path: "/sysroot/include/iso646.h",
            source: "include/iso646.h"
          },
          {
            path: "/sysroot/include/langinfo.h",
            source: "include/langinfo.h"
          },
          {
            path: "/sysroot/include/libgen.h",
            source: "include/libgen.h"
          },
          {
            path: "/sysroot/include/limits.h",
            source: "include/limits.h"
          },
          {
            path: "/sysroot/include/linux/close_range.h",
            source: "include/linux/close_range.h"
          },
          {
            path: "/sysroot/include/linux/errno.h",
            source: "include/linux/errno.h"
          },
          {
            path: "/sysroot/include/linux/falloc.h",
            source: "include/linux/falloc.h"
          },
          {
            path: "/sysroot/include/linux/ioctl.h",
            source: "include/linux/ioctl.h"
          },
          {
            path: "/sysroot/include/linux/limits.h",
            source: "include/linux/limits.h"
          },
          {
            path: "/sysroot/include/linux/posix_types.h",
            source: "include/linux/posix_types.h"
          },
          {
            path: "/sysroot/include/linux/stat.h",
            source: "include/linux/stat.h"
          },
          {
            path: "/sysroot/include/linux/stddef.h",
            source: "include/linux/stddef.h"
          },
          {
            path: "/sysroot/include/linux/types.h",
            source: "include/linux/types.h"
          },
          {
            path: "/sysroot/include/locale.h",
            source: "include/locale.h"
          },
          {
            path: "/sysroot/include/math.h",
            source: "include/math.h"
          },
          {
            path: "/sysroot/include/monetary.h",
            source: "include/monetary.h"
          },
          {
            path: "/sysroot/include/netdb.h",
            source: "include/netdb.h"
          },
          {
            path: "/sysroot/include/netinet/in.h",
            source: "include/netinet/in.h"
          },
          {
            path: "/sysroot/include/netinet/tcp.h",
            source: "include/netinet/tcp.h"
          },
          {
            path: "/sysroot/include/nl_types.h",
            source: "include/nl_types.h"
          },
          {
            path: "/sysroot/include/pmmintrin.h",
            source: "include/pmmintrin.h"
          },
          {
            path: "/sysroot/include/poll.h",
            source: "include/poll.h"
          },
          {
            path: "/sysroot/include/pthread.h",
            source: "include/pthread.h"
          },
          {
            path: "/sysroot/include/pwd.h",
            source: "include/pwd.h"
          },
          {
            path: "/sysroot/include/regex.h",
            source: "include/regex.h"
          },
          {
            path: "/sysroot/include/riscv_vector.h",
            source: "include/riscv_vector.h"
          },
          {
            path: "/sysroot/include/rpc/netdb.h",
            source: "include/rpc/netdb.h"
          },
          {
            path: "/sysroot/include/sched.h",
            source: "include/sched.h"
          },
          {
            path: "/sysroot/include/search.h",
            source: "include/search.h"
          },
          {
            path: "/sysroot/include/semaphore.h",
            source: "include/semaphore.h"
          },
          {
            path: "/sysroot/include/setjmp.h",
            source: "include/setjmp.h"
          },
          {
            path: "/sysroot/include/shaintrin.h",
            source: "include/shaintrin.h"
          },
          {
            path: "/sysroot/include/signal.h",
            source: "include/signal.h"
          },
          {
            path: "/sysroot/include/smmintrin.h",
            source: "include/smmintrin.h"
          },
          {
            path: "/sysroot/include/spawn.h",
            source: "include/spawn.h"
          },
          {
            path: "/sysroot/include/stdalign.h",
            source: "include/stdalign.h"
          },
          {
            path: "/sysroot/include/stdarg.h",
            source: "include/stdarg.h"
          },
          {
            path: "/sysroot/include/stdatomic.h",
            source: "include/stdatomic.h"
          },
          {
            path: "/sysroot/include/stdbit.h",
            source: "include/stdbit.h"
          },
          {
            path: "/sysroot/include/stdbool.h",
            source: "include/stdbool.h"
          },
          {
            path: "/sysroot/include/stdc-predef.h",
            source: "include/stdc-predef.h"
          },
          {
            path: "/sysroot/include/stddef.h",
            source: "include/stddef.h"
          },
          {
            path: "/sysroot/include/stdint.h",
            source: "include/stdint.h"
          },
          {
            path: "/sysroot/include/stdio.h",
            source: "include/stdio.h"
          },
          {
            path: "/sysroot/include/stdlib.h",
            source: "include/stdlib.h"
          },
          {
            path: "/sysroot/include/stdnoreturn.h",
            source: "include/stdnoreturn.h"
          },
          {
            path: "/sysroot/include/string.h",
            source: "include/string.h"
          },
          {
            path: "/sysroot/include/strings.h",
            source: "include/strings.h"
          },
          {
            path: "/sysroot/include/sys/asm.h",
            source: "include/sys/asm.h"
          },
          {
            path: "/sysroot/include/sys/cachectl.h",
            source: "include/sys/cachectl.h"
          },
          {
            path: "/sysroot/include/sys/cdefs.h",
            source: "include/sys/cdefs.h"
          },
          {
            path: "/sysroot/include/sys/ioctl.h",
            source: "include/sys/ioctl.h"
          },
          {
            path: "/sysroot/include/sys/mman.h",
            source: "include/sys/mman.h"
          },
          {
            path: "/sysroot/include/sys/poll.h",
            source: "include/sys/poll.h"
          },
          {
            path: "/sysroot/include/sys/resource.h",
            source: "include/sys/resource.h"
          },
          {
            path: "/sysroot/include/sys/select.h",
            source: "include/sys/select.h"
          },
          {
            path: "/sysroot/include/sys/socket.h",
            source: "include/sys/socket.h"
          },
          {
            path: "/sysroot/include/sys/stat.h",
            source: "include/sys/stat.h"
          },
          {
            path: "/sysroot/include/sys/statvfs.h",
            source: "include/sys/statvfs.h"
          },
          {
            path: "/sysroot/include/sys/syslog.h",
            source: "include/sys/syslog.h"
          },
          {
            path: "/sysroot/include/sys/sysmacros.h",
            source: "include/sys/sysmacros.h"
          },
          {
            path: "/sysroot/include/sys/time.h",
            source: "include/sys/time.h"
          },
          {
            path: "/sysroot/include/sys/times.h",
            source: "include/sys/times.h"
          },
          {
            path: "/sysroot/include/sys/ttydefaults.h",
            source: "include/sys/ttydefaults.h"
          },
          {
            path: "/sysroot/include/sys/types.h",
            source: "include/sys/types.h"
          },
          {
            path: "/sysroot/include/sys/ucontext.h",
            source: "include/sys/ucontext.h"
          },
          {
            path: "/sysroot/include/sys/uio.h",
            source: "include/sys/uio.h"
          },
          {
            path: "/sysroot/include/sys/utsname.h",
            source: "include/sys/utsname.h"
          },
          {
            path: "/sysroot/include/sys/wait.h",
            source: "include/sys/wait.h"
          },
          {
            path: "/sysroot/include/syslog.h",
            source: "include/syslog.h"
          },
          {
            path: "/sysroot/include/tar.h",
            source: "include/tar.h"
          },
          {
            path: "/sysroot/include/tccdefs.h",
            source: "include/tccdefs.h"
          },
          {
            path: "/sysroot/include/tcclib.h",
            source: "tcclib.h"
          },
          {
            path: "/sysroot/include/termios.h",
            source: "include/termios.h"
          },
          {
            path: "/sysroot/include/tgmath.h",
            source: "include/tgmath.h"
          },
          {
            path: "/sysroot/include/threads.h",
            source: "include/threads.h"
          },
          {
            path: "/sysroot/include/time.h",
            source: "include/time.h"
          },
          {
            path: "/sysroot/include/tmmintrin.h",
            source: "include/tmmintrin.h"
          },
          {
            path: "/sysroot/include/uchar.h",
            source: "include/uchar.h"
          },
          {
            path: "/sysroot/include/ucontext.h",
            source: "include/ucontext.h"
          },
          {
            path: "/sysroot/include/unistd.h",
            source: "include/unistd.h"
          },
          {
            path: "/sysroot/include/utime.h",
            source: "include/utime.h"
          },
          {
            path: "/sysroot/include/varargs.h",
            source: "include/varargs.h"
          },
          {
            path: "/sysroot/include/wchar.h",
            source: "include/wchar.h"
          },
          {
            path: "/sysroot/include/wctype.h",
            source: "include/wctype.h"
          },
          {
            path: "/sysroot/include/wmmintrin.h",
            source: "include/wmmintrin.h"
          },
          {
            path: "/sysroot/include/xmmintrin.h",
            source: "include/xmmintrin.h"
          }
        ],
        libDir: "/sysroot/lib",
        libFiles: [
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.a",
            source: "lib/riscv64-linux-gnu/libtcc1.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/crt1.o",
            source: "lib/riscv64-linux-gnu/crt1.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crti.o",
            source: "lib/riscv64-linux-gnu/crti.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtn.o",
            source: "lib/riscv64-linux-gnu/crtn.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/libc.so",
            source: "lib/riscv64-linux-gnu/libc.so"
          },
          {
            binary: true,
            path: "/sysroot/lib/libm.so",
            source: "lib/riscv64-linux-gnu/libm.so"
          }
        ],
        outputs: {
          exe: {
            format: "ELF executable",
            ext: ""
          },
          obj: {
            format: "ELF relocatable",
            ext: ".o"
          },
          shared: {
            format: "ELF shared object",
            ext: ".so"
          },
          ar: {
            format: "ar archive",
            ext: ".a"
          }
        },
        libcIncludeRoot: "vendor-glibc/riscv64-linux-gnu/include"
      };
    }
  });

  // sysroot-manifests/x86_64-windows.json
  var x86_64_windows_default;
  var init_x86_64_windows = __esm({
    "sysroot-manifests/x86_64-windows.json"() {
      x86_64_windows_default = {
        name: "tinyc-sysroot",
        version: 1,
        target: "x86_64-windows",
        binPath: "/sysroot/bin/tinyc",
        includeDir: "/sysroot/include",
        includeFiles: [
          {
            path: "/sysroot/include/_mingw.h",
            source: "include/_mingw.h"
          },
          {
            path: "/sysroot/include/arm_neon.h",
            source: "include/arm_neon.h"
          },
          {
            path: "/sysroot/include/assert.h",
            source: "include/assert.h"
          },
          {
            path: "/sysroot/include/avx2intrin.h",
            source: "include/avx2intrin.h"
          },
          {
            path: "/sysroot/include/avx512bwintrin.h",
            source: "include/avx512bwintrin.h"
          },
          {
            path: "/sysroot/include/avx512cdintrin.h",
            source: "include/avx512cdintrin.h"
          },
          {
            path: "/sysroot/include/avx512dqintrin.h",
            source: "include/avx512dqintrin.h"
          },
          {
            path: "/sysroot/include/avx512fintrin.h",
            source: "include/avx512fintrin.h"
          },
          {
            path: "/sysroot/include/avx512vbmiintrin.h",
            source: "include/avx512vbmiintrin.h"
          },
          {
            path: "/sysroot/include/avx512vlintrin.h",
            source: "include/avx512vlintrin.h"
          },
          {
            path: "/sysroot/include/avx512vnniintrin.h",
            source: "include/avx512vnniintrin.h"
          },
          {
            path: "/sysroot/include/avxintrin.h",
            source: "include/avxintrin.h"
          },
          {
            path: "/sysroot/include/conio.h",
            source: "include/conio.h"
          },
          {
            path: "/sysroot/include/ctype.h",
            source: "include/ctype.h"
          },
          {
            path: "/sysroot/include/dir.h",
            source: "include/dir.h"
          },
          {
            path: "/sysroot/include/direct.h",
            source: "include/direct.h"
          },
          {
            path: "/sysroot/include/dirent.h",
            source: "include/dirent.h"
          },
          {
            path: "/sysroot/include/dos.h",
            source: "include/dos.h"
          },
          {
            path: "/sysroot/include/emmintrin.h",
            source: "include/emmintrin.h"
          },
          {
            path: "/sysroot/include/errno.h",
            source: "include/errno.h"
          },
          {
            path: "/sysroot/include/excpt.h",
            source: "include/excpt.h"
          },
          {
            path: "/sysroot/include/f16cintrin.h",
            source: "include/f16cintrin.h"
          },
          {
            path: "/sysroot/include/fcntl.h",
            source: "include/fcntl.h"
          },
          {
            path: "/sysroot/include/fenv.h",
            source: "include/fenv.h"
          },
          {
            path: "/sysroot/include/float.h",
            source: "include/float.h"
          },
          {
            path: "/sysroot/include/fmaintrin.h",
            source: "include/fmaintrin.h"
          },
          {
            path: "/sysroot/include/immintrin.h",
            source: "include/immintrin.h"
          },
          {
            path: "/sysroot/include/inttypes.h",
            source: "include/inttypes.h"
          },
          {
            path: "/sysroot/include/io.h",
            source: "include/io.h"
          },
          {
            path: "/sysroot/include/iso646.h",
            source: "include/iso646.h"
          },
          {
            path: "/sysroot/include/limits.h",
            source: "include/limits.h"
          },
          {
            path: "/sysroot/include/locale.h",
            source: "include/locale.h"
          },
          {
            path: "/sysroot/include/malloc.h",
            source: "include/malloc.h"
          },
          {
            path: "/sysroot/include/math.h",
            source: "include/math.h"
          },
          {
            path: "/sysroot/include/mem.h",
            source: "include/mem.h"
          },
          {
            path: "/sysroot/include/memory.h",
            source: "include/memory.h"
          },
          {
            path: "/sysroot/include/pmmintrin.h",
            source: "include/pmmintrin.h"
          },
          {
            path: "/sysroot/include/process.h",
            source: "include/process.h"
          },
          {
            path: "/sysroot/include/pthread.h",
            source: "include/pthread.h"
          },
          {
            path: "/sysroot/include/riscv_vector.h",
            source: "include/riscv_vector.h"
          },
          {
            path: "/sysroot/include/sched.h",
            source: "include/sched.h"
          },
          {
            path: "/sysroot/include/sec_api/conio_s.h",
            source: "include/sec_api/conio_s.h"
          },
          {
            path: "/sysroot/include/sec_api/crtdbg_s.h",
            source: "include/sec_api/crtdbg_s.h"
          },
          {
            path: "/sysroot/include/sec_api/io_s.h",
            source: "include/sec_api/io_s.h"
          },
          {
            path: "/sysroot/include/sec_api/mbstring_s.h",
            source: "include/sec_api/mbstring_s.h"
          },
          {
            path: "/sysroot/include/sec_api/search_s.h",
            source: "include/sec_api/search_s.h"
          },
          {
            path: "/sysroot/include/sec_api/stdio_s.h",
            source: "include/sec_api/stdio_s.h"
          },
          {
            path: "/sysroot/include/sec_api/stdlib_s.h",
            source: "include/sec_api/stdlib_s.h"
          },
          {
            path: "/sysroot/include/sec_api/stralign_s.h",
            source: "include/sec_api/stralign_s.h"
          },
          {
            path: "/sysroot/include/sec_api/string_s.h",
            source: "include/sec_api/string_s.h"
          },
          {
            path: "/sysroot/include/sec_api/sys/timeb_s.h",
            source: "include/sec_api/sys/timeb_s.h"
          },
          {
            path: "/sysroot/include/sec_api/tchar_s.h",
            source: "include/sec_api/tchar_s.h"
          },
          {
            path: "/sysroot/include/sec_api/time_s.h",
            source: "include/sec_api/time_s.h"
          },
          {
            path: "/sysroot/include/sec_api/wchar_s.h",
            source: "include/sec_api/wchar_s.h"
          },
          {
            path: "/sysroot/include/semaphore.h",
            source: "include/semaphore.h"
          },
          {
            path: "/sysroot/include/setjmp.h",
            source: "include/setjmp.h"
          },
          {
            path: "/sysroot/include/shaintrin.h",
            source: "include/shaintrin.h"
          },
          {
            path: "/sysroot/include/share.h",
            source: "include/share.h"
          },
          {
            path: "/sysroot/include/signal.h",
            source: "include/signal.h"
          },
          {
            path: "/sysroot/include/smmintrin.h",
            source: "include/smmintrin.h"
          },
          {
            path: "/sysroot/include/stdalign.h",
            source: "include/stdalign.h"
          },
          {
            path: "/sysroot/include/stdarg.h",
            source: "include/stdarg.h"
          },
          {
            path: "/sysroot/include/stdatomic.h",
            source: "include/stdatomic.h"
          },
          {
            path: "/sysroot/include/stdbool.h",
            source: "include/stdbool.h"
          },
          {
            path: "/sysroot/include/stddef.h",
            source: "include/stddef.h"
          },
          {
            path: "/sysroot/include/stdint.h",
            source: "include/stdint.h"
          },
          {
            path: "/sysroot/include/stdio.h",
            source: "include/stdio.h"
          },
          {
            path: "/sysroot/include/stdlib.h",
            source: "include/stdlib.h"
          },
          {
            path: "/sysroot/include/stdnoreturn.h",
            source: "include/stdnoreturn.h"
          },
          {
            path: "/sysroot/include/string.h",
            source: "include/string.h"
          },
          {
            path: "/sysroot/include/sys/fcntl.h",
            source: "include/sys/fcntl.h"
          },
          {
            path: "/sysroot/include/sys/file.h",
            source: "include/sys/file.h"
          },
          {
            path: "/sysroot/include/sys/locking.h",
            source: "include/sys/locking.h"
          },
          {
            path: "/sysroot/include/sys/stat.h",
            source: "include/sys/stat.h"
          },
          {
            path: "/sysroot/include/sys/time.h",
            source: "include/sys/time.h"
          },
          {
            path: "/sysroot/include/sys/timeb.h",
            source: "include/sys/timeb.h"
          },
          {
            path: "/sysroot/include/sys/types.h",
            source: "include/sys/types.h"
          },
          {
            path: "/sysroot/include/sys/unistd.h",
            source: "include/sys/unistd.h"
          },
          {
            path: "/sysroot/include/sys/utime.h",
            source: "include/sys/utime.h"
          },
          {
            path: "/sysroot/include/tcc/tcc_libm.h",
            source: "include/tcc/tcc_libm.h"
          },
          {
            path: "/sysroot/include/tccdefs.h",
            source: "include/tccdefs.h"
          },
          {
            path: "/sysroot/include/tcclib.h",
            source: "tcclib.h"
          },
          {
            path: "/sysroot/include/tchar.h",
            source: "include/tchar.h"
          },
          {
            path: "/sysroot/include/tgmath.h",
            source: "include/tgmath.h"
          },
          {
            path: "/sysroot/include/threads.h",
            source: "include/threads.h"
          },
          {
            path: "/sysroot/include/time.h",
            source: "include/time.h"
          },
          {
            path: "/sysroot/include/tmmintrin.h",
            source: "include/tmmintrin.h"
          },
          {
            path: "/sysroot/include/uchar.h",
            source: "include/uchar.h"
          },
          {
            path: "/sysroot/include/unistd.h",
            source: "include/unistd.h"
          },
          {
            path: "/sysroot/include/vadefs.h",
            source: "include/vadefs.h"
          },
          {
            path: "/sysroot/include/values.h",
            source: "include/values.h"
          },
          {
            path: "/sysroot/include/varargs.h",
            source: "include/varargs.h"
          },
          {
            path: "/sysroot/include/wchar.h",
            source: "include/wchar.h"
          },
          {
            path: "/sysroot/include/wctype.h",
            source: "include/wctype.h"
          },
          {
            path: "/sysroot/include/winapi/basetsd.h",
            source: "include/winapi/basetsd.h"
          },
          {
            path: "/sysroot/include/winapi/basetyps.h",
            source: "include/winapi/basetyps.h"
          },
          {
            path: "/sysroot/include/winapi/guiddef.h",
            source: "include/winapi/guiddef.h"
          },
          {
            path: "/sysroot/include/winapi/poppack.h",
            source: "include/winapi/poppack.h"
          },
          {
            path: "/sysroot/include/winapi/pshpack1.h",
            source: "include/winapi/pshpack1.h"
          },
          {
            path: "/sysroot/include/winapi/pshpack2.h",
            source: "include/winapi/pshpack2.h"
          },
          {
            path: "/sysroot/include/winapi/pshpack4.h",
            source: "include/winapi/pshpack4.h"
          },
          {
            path: "/sysroot/include/winapi/pshpack8.h",
            source: "include/winapi/pshpack8.h"
          },
          {
            path: "/sysroot/include/winapi/qos.h",
            source: "include/winapi/qos.h"
          },
          {
            path: "/sysroot/include/winapi/shellapi.h",
            source: "include/winapi/shellapi.h"
          },
          {
            path: "/sysroot/include/winapi/winbase.h",
            source: "include/winapi/winbase.h"
          },
          {
            path: "/sysroot/include/winapi/wincon.h",
            source: "include/winapi/wincon.h"
          },
          {
            path: "/sysroot/include/winapi/windef.h",
            source: "include/winapi/windef.h"
          },
          {
            path: "/sysroot/include/winapi/windows.h",
            source: "include/winapi/windows.h"
          },
          {
            path: "/sysroot/include/winapi/winerror.h",
            source: "include/winapi/winerror.h"
          },
          {
            path: "/sysroot/include/winapi/wingdi.h",
            source: "include/winapi/wingdi.h"
          },
          {
            path: "/sysroot/include/winapi/winnls.h",
            source: "include/winapi/winnls.h"
          },
          {
            path: "/sysroot/include/winapi/winnt.h",
            source: "include/winapi/winnt.h"
          },
          {
            path: "/sysroot/include/winapi/winreg.h",
            source: "include/winapi/winreg.h"
          },
          {
            path: "/sysroot/include/winapi/winsock2.h",
            source: "include/winapi/winsock2.h"
          },
          {
            path: "/sysroot/include/winapi/winuser.h",
            source: "include/winapi/winuser.h"
          },
          {
            path: "/sysroot/include/winapi/winver.h",
            source: "include/winapi/winver.h"
          },
          {
            path: "/sysroot/include/winapi/ws2ipdef.h",
            source: "include/winapi/ws2ipdef.h"
          },
          {
            path: "/sysroot/include/winapi/ws2tcpip.h",
            source: "include/winapi/ws2tcpip.h"
          },
          {
            path: "/sysroot/include/wmmintrin.h",
            source: "include/wmmintrin.h"
          },
          {
            path: "/sysroot/include/xmmintrin.h",
            source: "include/xmmintrin.h"
          }
        ],
        libDir: "/sysroot/lib",
        libFiles: [
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.a",
            source: "lib/x86_64-windows/libtcc1.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/advapi32.def",
            source: "lib/x86_64-windows/advapi32.def"
          },
          {
            binary: true,
            path: "/sysroot/lib/gdi32.def",
            source: "lib/x86_64-windows/gdi32.def"
          },
          {
            binary: true,
            path: "/sysroot/lib/kernel32.def",
            source: "lib/x86_64-windows/kernel32.def"
          },
          {
            binary: true,
            path: "/sysroot/lib/msvcrt.def",
            source: "lib/x86_64-windows/msvcrt.def"
          },
          {
            binary: true,
            path: "/sysroot/lib/opengl32.def",
            source: "lib/x86_64-windows/opengl32.def"
          },
          {
            binary: true,
            path: "/sysroot/lib/user32.def",
            source: "lib/x86_64-windows/user32.def"
          },
          {
            binary: true,
            path: "/sysroot/lib/version.def",
            source: "lib/x86_64-windows/version.def"
          },
          {
            binary: true,
            path: "/sysroot/lib/winspool.def",
            source: "lib/x86_64-windows/winspool.def"
          },
          {
            binary: true,
            path: "/sysroot/lib/ws2_32.def",
            source: "lib/x86_64-windows/ws2_32.def"
          }
        ],
        outputs: {
          exe: {
            format: "PE executable",
            ext: ".exe"
          },
          obj: {
            format: "COFF object",
            ext: ".o"
          },
          shared: {
            format: "PE DLL",
            ext: ".dll"
          },
          ar: {
            format: "ar archive",
            ext: ".a"
          }
        },
        libcIncludeRoot: "vendor-tinycc/win32/include"
      };
    }
  });

  // sysroot-manifests/aarch64-linux-android.json
  var aarch64_linux_android_default;
  var init_aarch64_linux_android = __esm({
    "sysroot-manifests/aarch64-linux-android.json"() {
      aarch64_linux_android_default = {
        name: "tinyc-sysroot",
        version: 1,
        target: "aarch64-linux-android",
        binPath: "/sysroot/bin/tinyc",
        includeDir: "/sysroot/include",
        includeFiles: [
          {
            path: "/sysroot/include/aarch64-linux-android/asm/auxvec.h",
            source: "include/aarch64-linux-android/asm/auxvec.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/bitsperlong.h",
            source: "include/aarch64-linux-android/asm/bitsperlong.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/byteorder.h",
            source: "include/aarch64-linux-android/asm/byteorder.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/errno.h",
            source: "include/aarch64-linux-android/asm/errno.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/fcntl.h",
            source: "include/aarch64-linux-android/asm/fcntl.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/hwcap.h",
            source: "include/aarch64-linux-android/asm/hwcap.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/ioctl.h",
            source: "include/aarch64-linux-android/asm/ioctl.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/ioctls.h",
            source: "include/aarch64-linux-android/asm/ioctls.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/mman.h",
            source: "include/aarch64-linux-android/asm/mman.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/poll.h",
            source: "include/aarch64-linux-android/asm/poll.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/posix_types.h",
            source: "include/aarch64-linux-android/asm/posix_types.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/resource.h",
            source: "include/aarch64-linux-android/asm/resource.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/sigcontext.h",
            source: "include/aarch64-linux-android/asm/sigcontext.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/siginfo.h",
            source: "include/aarch64-linux-android/asm/siginfo.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/signal.h",
            source: "include/aarch64-linux-android/asm/signal.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/socket.h",
            source: "include/aarch64-linux-android/asm/socket.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/sockios.h",
            source: "include/aarch64-linux-android/asm/sockios.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/sve_context.h",
            source: "include/aarch64-linux-android/asm/sve_context.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/swab.h",
            source: "include/aarch64-linux-android/asm/swab.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/termbits.h",
            source: "include/aarch64-linux-android/asm/termbits.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/termios.h",
            source: "include/aarch64-linux-android/asm/termios.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/types.h",
            source: "include/aarch64-linux-android/asm/types.h"
          },
          {
            path: "/sysroot/include/alloca.h",
            source: "include/alloca.h"
          },
          {
            path: "/sysroot/include/android/api-level.h",
            source: "include/android/api-level.h"
          },
          {
            path: "/sysroot/include/android/dlext.h",
            source: "include/android/dlext.h"
          },
          {
            path: "/sysroot/include/android/fdsan.h",
            source: "include/android/fdsan.h"
          },
          {
            path: "/sysroot/include/android/legacy_stdlib_inlines.h",
            source: "include/android/legacy_stdlib_inlines.h"
          },
          {
            path: "/sysroot/include/android/legacy_termios_inlines.h",
            source: "include/android/legacy_termios_inlines.h"
          },
          {
            path: "/sysroot/include/android/legacy_threads_inlines.h",
            source: "include/android/legacy_threads_inlines.h"
          },
          {
            path: "/sysroot/include/android/legacy_unistd_inlines.h",
            source: "include/android/legacy_unistd_inlines.h"
          },
          {
            path: "/sysroot/include/android/ndk-version.h",
            source: "include/android/ndk-version.h"
          },
          {
            path: "/sysroot/include/android/set_abort_message.h",
            source: "include/android/set_abort_message.h"
          },
          {
            path: "/sysroot/include/android/versioning.h",
            source: "include/android/versioning.h"
          },
          {
            path: "/sysroot/include/ar.h",
            source: "include/ar.h"
          },
          {
            path: "/sysroot/include/arm_neon.h",
            source: "include/arm_neon.h"
          },
          {
            path: "/sysroot/include/arpa/inet.h",
            source: "include/arpa/inet.h"
          },
          {
            path: "/sysroot/include/asm-generic/bitsperlong.h",
            source: "include/asm-generic/bitsperlong.h"
          },
          {
            path: "/sysroot/include/asm-generic/errno-base.h",
            source: "include/asm-generic/errno-base.h"
          },
          {
            path: "/sysroot/include/asm-generic/errno.h",
            source: "include/asm-generic/errno.h"
          },
          {
            path: "/sysroot/include/asm-generic/fcntl.h",
            source: "include/asm-generic/fcntl.h"
          },
          {
            path: "/sysroot/include/asm-generic/hugetlb_encode.h",
            source: "include/asm-generic/hugetlb_encode.h"
          },
          {
            path: "/sysroot/include/asm-generic/int-ll64.h",
            source: "include/asm-generic/int-ll64.h"
          },
          {
            path: "/sysroot/include/asm-generic/ioctl.h",
            source: "include/asm-generic/ioctl.h"
          },
          {
            path: "/sysroot/include/asm-generic/ioctls.h",
            source: "include/asm-generic/ioctls.h"
          },
          {
            path: "/sysroot/include/asm-generic/mman-common.h",
            source: "include/asm-generic/mman-common.h"
          },
          {
            path: "/sysroot/include/asm-generic/mman.h",
            source: "include/asm-generic/mman.h"
          },
          {
            path: "/sysroot/include/asm-generic/poll.h",
            source: "include/asm-generic/poll.h"
          },
          {
            path: "/sysroot/include/asm-generic/posix_types.h",
            source: "include/asm-generic/posix_types.h"
          },
          {
            path: "/sysroot/include/asm-generic/resource.h",
            source: "include/asm-generic/resource.h"
          },
          {
            path: "/sysroot/include/asm-generic/siginfo.h",
            source: "include/asm-generic/siginfo.h"
          },
          {
            path: "/sysroot/include/asm-generic/signal-defs.h",
            source: "include/asm-generic/signal-defs.h"
          },
          {
            path: "/sysroot/include/asm-generic/signal.h",
            source: "include/asm-generic/signal.h"
          },
          {
            path: "/sysroot/include/asm-generic/socket.h",
            source: "include/asm-generic/socket.h"
          },
          {
            path: "/sysroot/include/asm-generic/sockios.h",
            source: "include/asm-generic/sockios.h"
          },
          {
            path: "/sysroot/include/asm-generic/swab.h",
            source: "include/asm-generic/swab.h"
          },
          {
            path: "/sysroot/include/asm-generic/termbits-common.h",
            source: "include/asm-generic/termbits-common.h"
          },
          {
            path: "/sysroot/include/asm-generic/termbits.h",
            source: "include/asm-generic/termbits.h"
          },
          {
            path: "/sysroot/include/asm-generic/termios.h",
            source: "include/asm-generic/termios.h"
          },
          {
            path: "/sysroot/include/asm-generic/types.h",
            source: "include/asm-generic/types.h"
          },
          {
            path: "/sysroot/include/assert.h",
            source: "include/assert.h"
          },
          {
            path: "/sysroot/include/avx2intrin.h",
            source: "include/avx2intrin.h"
          },
          {
            path: "/sysroot/include/avx512bwintrin.h",
            source: "include/avx512bwintrin.h"
          },
          {
            path: "/sysroot/include/avx512cdintrin.h",
            source: "include/avx512cdintrin.h"
          },
          {
            path: "/sysroot/include/avx512dqintrin.h",
            source: "include/avx512dqintrin.h"
          },
          {
            path: "/sysroot/include/avx512fintrin.h",
            source: "include/avx512fintrin.h"
          },
          {
            path: "/sysroot/include/avx512vbmiintrin.h",
            source: "include/avx512vbmiintrin.h"
          },
          {
            path: "/sysroot/include/avx512vlintrin.h",
            source: "include/avx512vlintrin.h"
          },
          {
            path: "/sysroot/include/avx512vnniintrin.h",
            source: "include/avx512vnniintrin.h"
          },
          {
            path: "/sysroot/include/avxintrin.h",
            source: "include/avxintrin.h"
          },
          {
            path: "/sysroot/include/bits/ctype_inlines.h",
            source: "include/bits/ctype_inlines.h"
          },
          {
            path: "/sysroot/include/bits/fcntl.h",
            source: "include/bits/fcntl.h"
          },
          {
            path: "/sysroot/include/bits/fenv_arm.h",
            source: "include/bits/fenv_arm.h"
          },
          {
            path: "/sysroot/include/bits/fenv_riscv64.h",
            source: "include/bits/fenv_riscv64.h"
          },
          {
            path: "/sysroot/include/bits/fenv_x86.h",
            source: "include/bits/fenv_x86.h"
          },
          {
            path: "/sysroot/include/bits/fenv_x86_64.h",
            source: "include/bits/fenv_x86_64.h"
          },
          {
            path: "/sysroot/include/bits/flock.h",
            source: "include/bits/flock.h"
          },
          {
            path: "/sysroot/include/bits/flock64.h",
            source: "include/bits/flock64.h"
          },
          {
            path: "/sysroot/include/bits/fortify/fcntl.h",
            source: "include/bits/fortify/fcntl.h"
          },
          {
            path: "/sysroot/include/bits/fortify/poll.h",
            source: "include/bits/fortify/poll.h"
          },
          {
            path: "/sysroot/include/bits/fortify/socket.h",
            source: "include/bits/fortify/socket.h"
          },
          {
            path: "/sysroot/include/bits/fortify/stat.h",
            source: "include/bits/fortify/stat.h"
          },
          {
            path: "/sysroot/include/bits/fortify/stdio.h",
            source: "include/bits/fortify/stdio.h"
          },
          {
            path: "/sysroot/include/bits/fortify/stdlib.h",
            source: "include/bits/fortify/stdlib.h"
          },
          {
            path: "/sysroot/include/bits/fortify/string.h",
            source: "include/bits/fortify/string.h"
          },
          {
            path: "/sysroot/include/bits/fortify/strings.h",
            source: "include/bits/fortify/strings.h"
          },
          {
            path: "/sysroot/include/bits/fortify/unistd.h",
            source: "include/bits/fortify/unistd.h"
          },
          {
            path: "/sysroot/include/bits/get_device_api_level_inlines.h",
            source: "include/bits/get_device_api_level_inlines.h"
          },
          {
            path: "/sysroot/include/bits/getopt.h",
            source: "include/bits/getopt.h"
          },
          {
            path: "/sysroot/include/bits/in_addr.h",
            source: "include/bits/in_addr.h"
          },
          {
            path: "/sysroot/include/bits/ioctl.h",
            source: "include/bits/ioctl.h"
          },
          {
            path: "/sysroot/include/bits/ip_mreq_source.h",
            source: "include/bits/ip_mreq_source.h"
          },
          {
            path: "/sysroot/include/bits/ip_msfilter.h",
            source: "include/bits/ip_msfilter.h"
          },
          {
            path: "/sysroot/include/bits/lockf.h",
            source: "include/bits/lockf.h"
          },
          {
            path: "/sysroot/include/bits/mbstate_t.h",
            source: "include/bits/mbstate_t.h"
          },
          {
            path: "/sysroot/include/bits/posix_limits.h",
            source: "include/bits/posix_limits.h"
          },
          {
            path: "/sysroot/include/bits/pthread_types.h",
            source: "include/bits/pthread_types.h"
          },
          {
            path: "/sysroot/include/bits/sa_family_t.h",
            source: "include/bits/sa_family_t.h"
          },
          {
            path: "/sysroot/include/bits/seek_constants.h",
            source: "include/bits/seek_constants.h"
          },
          {
            path: "/sysroot/include/bits/signal_types.h",
            source: "include/bits/signal_types.h"
          },
          {
            path: "/sysroot/include/bits/stdatomic.h",
            source: "include/bits/stdatomic.h"
          },
          {
            path: "/sysroot/include/bits/strcasecmp.h",
            source: "include/bits/strcasecmp.h"
          },
          {
            path: "/sysroot/include/bits/struct_file.h",
            source: "include/bits/struct_file.h"
          },
          {
            path: "/sysroot/include/bits/swab.h",
            source: "include/bits/swab.h"
          },
          {
            path: "/sysroot/include/bits/sysconf.h",
            source: "include/bits/sysconf.h"
          },
          {
            path: "/sysroot/include/bits/termios_inlines.h",
            source: "include/bits/termios_inlines.h"
          },
          {
            path: "/sysroot/include/bits/threads_inlines.h",
            source: "include/bits/threads_inlines.h"
          },
          {
            path: "/sysroot/include/bits/timespec.h",
            source: "include/bits/timespec.h"
          },
          {
            path: "/sysroot/include/bits/wait.h",
            source: "include/bits/wait.h"
          },
          {
            path: "/sysroot/include/bits/wchar_limits.h",
            source: "include/bits/wchar_limits.h"
          },
          {
            path: "/sysroot/include/bits/wctype.h",
            source: "include/bits/wctype.h"
          },
          {
            path: "/sysroot/include/byteswap.h",
            source: "include/byteswap.h"
          },
          {
            path: "/sysroot/include/complex.h",
            source: "include/complex.h"
          },
          {
            path: "/sysroot/include/cpio.h",
            source: "include/cpio.h"
          },
          {
            path: "/sysroot/include/ctype.h",
            source: "include/ctype.h"
          },
          {
            path: "/sysroot/include/dirent.h",
            source: "include/dirent.h"
          },
          {
            path: "/sysroot/include/dlfcn.h",
            source: "include/dlfcn.h"
          },
          {
            path: "/sysroot/include/emmintrin.h",
            source: "include/emmintrin.h"
          },
          {
            path: "/sysroot/include/endian.h",
            source: "include/endian.h"
          },
          {
            path: "/sysroot/include/errno.h",
            source: "include/errno.h"
          },
          {
            path: "/sysroot/include/f16cintrin.h",
            source: "include/f16cintrin.h"
          },
          {
            path: "/sysroot/include/fcntl.h",
            source: "include/fcntl.h"
          },
          {
            path: "/sysroot/include/fenv.h",
            source: "include/fenv.h"
          },
          {
            path: "/sysroot/include/float.h",
            source: "include/float.h"
          },
          {
            path: "/sysroot/include/fmaintrin.h",
            source: "include/fmaintrin.h"
          },
          {
            path: "/sysroot/include/fnmatch.h",
            source: "include/fnmatch.h"
          },
          {
            path: "/sysroot/include/ftw.h",
            source: "include/ftw.h"
          },
          {
            path: "/sysroot/include/glob.h",
            source: "include/glob.h"
          },
          {
            path: "/sysroot/include/grp.h",
            source: "include/grp.h"
          },
          {
            path: "/sysroot/include/iconv.h",
            source: "include/iconv.h"
          },
          {
            path: "/sysroot/include/immintrin.h",
            source: "include/immintrin.h"
          },
          {
            path: "/sysroot/include/inttypes.h",
            source: "include/inttypes.h"
          },
          {
            path: "/sysroot/include/iso646.h",
            source: "include/iso646.h"
          },
          {
            path: "/sysroot/include/langinfo.h",
            source: "include/langinfo.h"
          },
          {
            path: "/sysroot/include/libgen.h",
            source: "include/libgen.h"
          },
          {
            path: "/sysroot/include/limits.h",
            source: "include/limits.h"
          },
          {
            path: "/sysroot/include/linux/auxvec.h",
            source: "include/linux/auxvec.h"
          },
          {
            path: "/sysroot/include/linux/byteorder/big_endian.h",
            source: "include/linux/byteorder/big_endian.h"
          },
          {
            path: "/sysroot/include/linux/byteorder/little_endian.h",
            source: "include/linux/byteorder/little_endian.h"
          },
          {
            path: "/sysroot/include/linux/compiler.h",
            source: "include/linux/compiler.h"
          },
          {
            path: "/sysroot/include/linux/compiler_types.h",
            source: "include/linux/compiler_types.h"
          },
          {
            path: "/sysroot/include/linux/const.h",
            source: "include/linux/const.h"
          },
          {
            path: "/sysroot/include/linux/errno.h",
            source: "include/linux/errno.h"
          },
          {
            path: "/sysroot/include/linux/fadvise.h",
            source: "include/linux/fadvise.h"
          },
          {
            path: "/sysroot/include/linux/falloc.h",
            source: "include/linux/falloc.h"
          },
          {
            path: "/sysroot/include/linux/fcntl.h",
            source: "include/linux/fcntl.h"
          },
          {
            path: "/sysroot/include/linux/hdlc/ioctl.h",
            source: "include/linux/hdlc/ioctl.h"
          },
          {
            path: "/sysroot/include/linux/if.h",
            source: "include/linux/if.h"
          },
          {
            path: "/sysroot/include/linux/in.h",
            source: "include/linux/in.h"
          },
          {
            path: "/sysroot/include/linux/in6.h",
            source: "include/linux/in6.h"
          },
          {
            path: "/sysroot/include/linux/ioctl.h",
            source: "include/linux/ioctl.h"
          },
          {
            path: "/sysroot/include/linux/ipv6.h",
            source: "include/linux/ipv6.h"
          },
          {
            path: "/sysroot/include/linux/libc-compat.h",
            source: "include/linux/libc-compat.h"
          },
          {
            path: "/sysroot/include/linux/limits.h",
            source: "include/linux/limits.h"
          },
          {
            path: "/sysroot/include/linux/memfd.h",
            source: "include/linux/memfd.h"
          },
          {
            path: "/sysroot/include/linux/mman.h",
            source: "include/linux/mman.h"
          },
          {
            path: "/sysroot/include/linux/openat2.h",
            source: "include/linux/openat2.h"
          },
          {
            path: "/sysroot/include/linux/poll.h",
            source: "include/linux/poll.h"
          },
          {
            path: "/sysroot/include/linux/posix_types.h",
            source: "include/linux/posix_types.h"
          },
          {
            path: "/sysroot/include/linux/resource.h",
            source: "include/linux/resource.h"
          },
          {
            path: "/sysroot/include/linux/sched.h",
            source: "include/linux/sched.h"
          },
          {
            path: "/sysroot/include/linux/signal.h",
            source: "include/linux/signal.h"
          },
          {
            path: "/sysroot/include/linux/socket.h",
            source: "include/linux/socket.h"
          },
          {
            path: "/sysroot/include/linux/sockios.h",
            source: "include/linux/sockios.h"
          },
          {
            path: "/sysroot/include/linux/stat.h",
            source: "include/linux/stat.h"
          },
          {
            path: "/sysroot/include/linux/stddef.h",
            source: "include/linux/stddef.h"
          },
          {
            path: "/sysroot/include/linux/swab.h",
            source: "include/linux/swab.h"
          },
          {
            path: "/sysroot/include/linux/tcp.h",
            source: "include/linux/tcp.h"
          },
          {
            path: "/sysroot/include/linux/termios.h",
            source: "include/linux/termios.h"
          },
          {
            path: "/sysroot/include/linux/time.h",
            source: "include/linux/time.h"
          },
          {
            path: "/sysroot/include/linux/time_types.h",
            source: "include/linux/time_types.h"
          },
          {
            path: "/sysroot/include/linux/times.h",
            source: "include/linux/times.h"
          },
          {
            path: "/sysroot/include/linux/tty.h",
            source: "include/linux/tty.h"
          },
          {
            path: "/sysroot/include/linux/types.h",
            source: "include/linux/types.h"
          },
          {
            path: "/sysroot/include/linux/uio.h",
            source: "include/linux/uio.h"
          },
          {
            path: "/sysroot/include/linux/un.h",
            source: "include/linux/un.h"
          },
          {
            path: "/sysroot/include/linux/utime.h",
            source: "include/linux/utime.h"
          },
          {
            path: "/sysroot/include/linux/wait.h",
            source: "include/linux/wait.h"
          },
          {
            path: "/sysroot/include/locale.h",
            source: "include/locale.h"
          },
          {
            path: "/sysroot/include/malloc.h",
            source: "include/malloc.h"
          },
          {
            path: "/sysroot/include/math.h",
            source: "include/math.h"
          },
          {
            path: "/sysroot/include/net/if.h",
            source: "include/net/if.h"
          },
          {
            path: "/sysroot/include/netdb.h",
            source: "include/netdb.h"
          },
          {
            path: "/sysroot/include/netinet/in.h",
            source: "include/netinet/in.h"
          },
          {
            path: "/sysroot/include/netinet/in6.h",
            source: "include/netinet/in6.h"
          },
          {
            path: "/sysroot/include/netinet/tcp.h",
            source: "include/netinet/tcp.h"
          },
          {
            path: "/sysroot/include/nl_types.h",
            source: "include/nl_types.h"
          },
          {
            path: "/sysroot/include/pmmintrin.h",
            source: "include/pmmintrin.h"
          },
          {
            path: "/sysroot/include/poll.h",
            source: "include/poll.h"
          },
          {
            path: "/sysroot/include/pthread.h",
            source: "include/pthread.h"
          },
          {
            path: "/sysroot/include/pwd.h",
            source: "include/pwd.h"
          },
          {
            path: "/sysroot/include/regex.h",
            source: "include/regex.h"
          },
          {
            path: "/sysroot/include/riscv_vector.h",
            source: "include/riscv_vector.h"
          },
          {
            path: "/sysroot/include/sched.h",
            source: "include/sched.h"
          },
          {
            path: "/sysroot/include/search.h",
            source: "include/search.h"
          },
          {
            path: "/sysroot/include/semaphore.h",
            source: "include/semaphore.h"
          },
          {
            path: "/sysroot/include/setjmp.h",
            source: "include/setjmp.h"
          },
          {
            path: "/sysroot/include/shaintrin.h",
            source: "include/shaintrin.h"
          },
          {
            path: "/sysroot/include/signal.h",
            source: "include/signal.h"
          },
          {
            path: "/sysroot/include/smmintrin.h",
            source: "include/smmintrin.h"
          },
          {
            path: "/sysroot/include/spawn.h",
            source: "include/spawn.h"
          },
          {
            path: "/sysroot/include/stdalign.h",
            source: "include/stdalign.h"
          },
          {
            path: "/sysroot/include/stdarg.h",
            source: "include/stdarg.h"
          },
          {
            path: "/sysroot/include/stdatomic.h",
            source: "include/stdatomic.h"
          },
          {
            path: "/sysroot/include/stdbool.h",
            source: "include/stdbool.h"
          },
          {
            path: "/sysroot/include/stddef.h",
            source: "include/stddef.h"
          },
          {
            path: "/sysroot/include/stdint.h",
            source: "include/stdint.h"
          },
          {
            path: "/sysroot/include/stdio.h",
            source: "include/stdio.h"
          },
          {
            path: "/sysroot/include/stdlib.h",
            source: "include/stdlib.h"
          },
          {
            path: "/sysroot/include/stdnoreturn.h",
            source: "include/stdnoreturn.h"
          },
          {
            path: "/sysroot/include/string.h",
            source: "include/string.h"
          },
          {
            path: "/sysroot/include/strings.h",
            source: "include/strings.h"
          },
          {
            path: "/sysroot/include/sys/cdefs.h",
            source: "include/sys/cdefs.h"
          },
          {
            path: "/sysroot/include/sys/endian.h",
            source: "include/sys/endian.h"
          },
          {
            path: "/sysroot/include/sys/ioctl.h",
            source: "include/sys/ioctl.h"
          },
          {
            path: "/sysroot/include/sys/mman.h",
            source: "include/sys/mman.h"
          },
          {
            path: "/sysroot/include/sys/resource.h",
            source: "include/sys/resource.h"
          },
          {
            path: "/sysroot/include/sys/select.h",
            source: "include/sys/select.h"
          },
          {
            path: "/sysroot/include/sys/socket.h",
            source: "include/sys/socket.h"
          },
          {
            path: "/sysroot/include/sys/stat.h",
            source: "include/sys/stat.h"
          },
          {
            path: "/sysroot/include/sys/statvfs.h",
            source: "include/sys/statvfs.h"
          },
          {
            path: "/sysroot/include/sys/syslog.h",
            source: "include/sys/syslog.h"
          },
          {
            path: "/sysroot/include/sys/sysmacros.h",
            source: "include/sys/sysmacros.h"
          },
          {
            path: "/sysroot/include/sys/time.h",
            source: "include/sys/time.h"
          },
          {
            path: "/sysroot/include/sys/times.h",
            source: "include/sys/times.h"
          },
          {
            path: "/sysroot/include/sys/types.h",
            source: "include/sys/types.h"
          },
          {
            path: "/sysroot/include/sys/ucontext.h",
            source: "include/sys/ucontext.h"
          },
          {
            path: "/sysroot/include/sys/uio.h",
            source: "include/sys/uio.h"
          },
          {
            path: "/sysroot/include/sys/un.h",
            source: "include/sys/un.h"
          },
          {
            path: "/sysroot/include/sys/user.h",
            source: "include/sys/user.h"
          },
          {
            path: "/sysroot/include/sys/utsname.h",
            source: "include/sys/utsname.h"
          },
          {
            path: "/sysroot/include/sys/wait.h",
            source: "include/sys/wait.h"
          },
          {
            path: "/sysroot/include/syslog.h",
            source: "include/syslog.h"
          },
          {
            path: "/sysroot/include/tar.h",
            source: "include/tar.h"
          },
          {
            path: "/sysroot/include/tccdefs.h",
            source: "include/tccdefs.h"
          },
          {
            path: "/sysroot/include/tcclib.h",
            source: "tcclib.h"
          },
          {
            path: "/sysroot/include/termios.h",
            source: "include/termios.h"
          },
          {
            path: "/sysroot/include/tgmath.h",
            source: "include/tgmath.h"
          },
          {
            path: "/sysroot/include/threads.h",
            source: "include/threads.h"
          },
          {
            path: "/sysroot/include/time.h",
            source: "include/time.h"
          },
          {
            path: "/sysroot/include/tmmintrin.h",
            source: "include/tmmintrin.h"
          },
          {
            path: "/sysroot/include/uchar.h",
            source: "include/uchar.h"
          },
          {
            path: "/sysroot/include/ucontext.h",
            source: "include/ucontext.h"
          },
          {
            path: "/sysroot/include/unistd.h",
            source: "include/unistd.h"
          },
          {
            path: "/sysroot/include/utime.h",
            source: "include/utime.h"
          },
          {
            path: "/sysroot/include/varargs.h",
            source: "include/varargs.h"
          },
          {
            path: "/sysroot/include/wchar.h",
            source: "include/wchar.h"
          },
          {
            path: "/sysroot/include/wctype.h",
            source: "include/wctype.h"
          },
          {
            path: "/sysroot/include/wmmintrin.h",
            source: "include/wmmintrin.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/auxvec.h",
            source: "include/x86_64-linux-android/asm/auxvec.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/bitsperlong.h",
            source: "include/x86_64-linux-android/asm/bitsperlong.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/byteorder.h",
            source: "include/x86_64-linux-android/asm/byteorder.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/errno.h",
            source: "include/x86_64-linux-android/asm/errno.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/fcntl.h",
            source: "include/x86_64-linux-android/asm/fcntl.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/hwcap2.h",
            source: "include/x86_64-linux-android/asm/hwcap2.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/ioctl.h",
            source: "include/x86_64-linux-android/asm/ioctl.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/ioctls.h",
            source: "include/x86_64-linux-android/asm/ioctls.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/mman.h",
            source: "include/x86_64-linux-android/asm/mman.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/poll.h",
            source: "include/x86_64-linux-android/asm/poll.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/posix_types.h",
            source: "include/x86_64-linux-android/asm/posix_types.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/posix_types_32.h",
            source: "include/x86_64-linux-android/asm/posix_types_32.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/posix_types_64.h",
            source: "include/x86_64-linux-android/asm/posix_types_64.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/posix_types_x32.h",
            source: "include/x86_64-linux-android/asm/posix_types_x32.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/resource.h",
            source: "include/x86_64-linux-android/asm/resource.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/sigcontext.h",
            source: "include/x86_64-linux-android/asm/sigcontext.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/siginfo.h",
            source: "include/x86_64-linux-android/asm/siginfo.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/signal.h",
            source: "include/x86_64-linux-android/asm/signal.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/socket.h",
            source: "include/x86_64-linux-android/asm/socket.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/sockios.h",
            source: "include/x86_64-linux-android/asm/sockios.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/swab.h",
            source: "include/x86_64-linux-android/asm/swab.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/termbits.h",
            source: "include/x86_64-linux-android/asm/termbits.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/termios.h",
            source: "include/x86_64-linux-android/asm/termios.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/types.h",
            source: "include/x86_64-linux-android/asm/types.h"
          },
          {
            path: "/sysroot/include/xlocale.h",
            source: "include/xlocale.h"
          },
          {
            path: "/sysroot/include/xmmintrin.h",
            source: "include/xmmintrin.h"
          }
        ],
        libDir: "/sysroot/lib",
        libFiles: [
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.a",
            source: "lib/aarch64-linux-android/libtcc1.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtbegin_dynamic.o",
            source: "lib/aarch64-linux-android/crtbegin_dynamic.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtbegin_so.o",
            source: "lib/aarch64-linux-android/crtbegin_so.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtbegin_static.o",
            source: "lib/aarch64-linux-android/crtbegin_static.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtend_android.o",
            source: "lib/aarch64-linux-android/crtend_android.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtend_so.o",
            source: "lib/aarch64-linux-android/crtend_so.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/libc.so",
            source: "lib/aarch64-linux-android/libc.so"
          },
          {
            binary: true,
            path: "/sysroot/lib/libdl.so",
            source: "lib/aarch64-linux-android/libdl.so"
          },
          {
            binary: true,
            path: "/sysroot/lib/libm.so",
            source: "lib/aarch64-linux-android/libm.so"
          }
        ],
        outputs: {
          exe: {
            format: "ELF executable",
            ext: ""
          },
          obj: {
            format: "ELF relocatable",
            ext: ".o"
          },
          shared: {
            format: "ELF shared object",
            ext: ".so"
          },
          ar: {
            format: "ar archive",
            ext: ".a"
          }
        },
        libc: "bionic",
        androidApi: 30,
        dynamicLinker: "/system/bin/linker64",
        libcIncludeRoot: "vendor-android/include",
        builtinHeadersFirst: true,
        extraIncludeDirs: [
          "/sysroot/include/aarch64-linux-android"
        ]
      };
    }
  });

  // sysroot-manifests/x86_64-linux-android.json
  var x86_64_linux_android_default;
  var init_x86_64_linux_android = __esm({
    "sysroot-manifests/x86_64-linux-android.json"() {
      x86_64_linux_android_default = {
        name: "tinyc-sysroot",
        version: 1,
        target: "x86_64-linux-android",
        binPath: "/sysroot/bin/tinyc",
        includeDir: "/sysroot/include",
        includeFiles: [
          {
            path: "/sysroot/include/aarch64-linux-android/asm/auxvec.h",
            source: "include/aarch64-linux-android/asm/auxvec.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/bitsperlong.h",
            source: "include/aarch64-linux-android/asm/bitsperlong.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/byteorder.h",
            source: "include/aarch64-linux-android/asm/byteorder.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/errno.h",
            source: "include/aarch64-linux-android/asm/errno.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/fcntl.h",
            source: "include/aarch64-linux-android/asm/fcntl.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/hwcap.h",
            source: "include/aarch64-linux-android/asm/hwcap.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/ioctl.h",
            source: "include/aarch64-linux-android/asm/ioctl.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/ioctls.h",
            source: "include/aarch64-linux-android/asm/ioctls.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/mman.h",
            source: "include/aarch64-linux-android/asm/mman.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/poll.h",
            source: "include/aarch64-linux-android/asm/poll.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/posix_types.h",
            source: "include/aarch64-linux-android/asm/posix_types.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/resource.h",
            source: "include/aarch64-linux-android/asm/resource.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/sigcontext.h",
            source: "include/aarch64-linux-android/asm/sigcontext.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/siginfo.h",
            source: "include/aarch64-linux-android/asm/siginfo.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/signal.h",
            source: "include/aarch64-linux-android/asm/signal.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/socket.h",
            source: "include/aarch64-linux-android/asm/socket.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/sockios.h",
            source: "include/aarch64-linux-android/asm/sockios.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/sve_context.h",
            source: "include/aarch64-linux-android/asm/sve_context.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/swab.h",
            source: "include/aarch64-linux-android/asm/swab.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/termbits.h",
            source: "include/aarch64-linux-android/asm/termbits.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/termios.h",
            source: "include/aarch64-linux-android/asm/termios.h"
          },
          {
            path: "/sysroot/include/aarch64-linux-android/asm/types.h",
            source: "include/aarch64-linux-android/asm/types.h"
          },
          {
            path: "/sysroot/include/alloca.h",
            source: "include/alloca.h"
          },
          {
            path: "/sysroot/include/android/api-level.h",
            source: "include/android/api-level.h"
          },
          {
            path: "/sysroot/include/android/dlext.h",
            source: "include/android/dlext.h"
          },
          {
            path: "/sysroot/include/android/fdsan.h",
            source: "include/android/fdsan.h"
          },
          {
            path: "/sysroot/include/android/legacy_stdlib_inlines.h",
            source: "include/android/legacy_stdlib_inlines.h"
          },
          {
            path: "/sysroot/include/android/legacy_termios_inlines.h",
            source: "include/android/legacy_termios_inlines.h"
          },
          {
            path: "/sysroot/include/android/legacy_threads_inlines.h",
            source: "include/android/legacy_threads_inlines.h"
          },
          {
            path: "/sysroot/include/android/legacy_unistd_inlines.h",
            source: "include/android/legacy_unistd_inlines.h"
          },
          {
            path: "/sysroot/include/android/ndk-version.h",
            source: "include/android/ndk-version.h"
          },
          {
            path: "/sysroot/include/android/set_abort_message.h",
            source: "include/android/set_abort_message.h"
          },
          {
            path: "/sysroot/include/android/versioning.h",
            source: "include/android/versioning.h"
          },
          {
            path: "/sysroot/include/ar.h",
            source: "include/ar.h"
          },
          {
            path: "/sysroot/include/arm_neon.h",
            source: "include/arm_neon.h"
          },
          {
            path: "/sysroot/include/arpa/inet.h",
            source: "include/arpa/inet.h"
          },
          {
            path: "/sysroot/include/asm-generic/bitsperlong.h",
            source: "include/asm-generic/bitsperlong.h"
          },
          {
            path: "/sysroot/include/asm-generic/errno-base.h",
            source: "include/asm-generic/errno-base.h"
          },
          {
            path: "/sysroot/include/asm-generic/errno.h",
            source: "include/asm-generic/errno.h"
          },
          {
            path: "/sysroot/include/asm-generic/fcntl.h",
            source: "include/asm-generic/fcntl.h"
          },
          {
            path: "/sysroot/include/asm-generic/hugetlb_encode.h",
            source: "include/asm-generic/hugetlb_encode.h"
          },
          {
            path: "/sysroot/include/asm-generic/int-ll64.h",
            source: "include/asm-generic/int-ll64.h"
          },
          {
            path: "/sysroot/include/asm-generic/ioctl.h",
            source: "include/asm-generic/ioctl.h"
          },
          {
            path: "/sysroot/include/asm-generic/ioctls.h",
            source: "include/asm-generic/ioctls.h"
          },
          {
            path: "/sysroot/include/asm-generic/mman-common.h",
            source: "include/asm-generic/mman-common.h"
          },
          {
            path: "/sysroot/include/asm-generic/mman.h",
            source: "include/asm-generic/mman.h"
          },
          {
            path: "/sysroot/include/asm-generic/poll.h",
            source: "include/asm-generic/poll.h"
          },
          {
            path: "/sysroot/include/asm-generic/posix_types.h",
            source: "include/asm-generic/posix_types.h"
          },
          {
            path: "/sysroot/include/asm-generic/resource.h",
            source: "include/asm-generic/resource.h"
          },
          {
            path: "/sysroot/include/asm-generic/siginfo.h",
            source: "include/asm-generic/siginfo.h"
          },
          {
            path: "/sysroot/include/asm-generic/signal-defs.h",
            source: "include/asm-generic/signal-defs.h"
          },
          {
            path: "/sysroot/include/asm-generic/signal.h",
            source: "include/asm-generic/signal.h"
          },
          {
            path: "/sysroot/include/asm-generic/socket.h",
            source: "include/asm-generic/socket.h"
          },
          {
            path: "/sysroot/include/asm-generic/sockios.h",
            source: "include/asm-generic/sockios.h"
          },
          {
            path: "/sysroot/include/asm-generic/swab.h",
            source: "include/asm-generic/swab.h"
          },
          {
            path: "/sysroot/include/asm-generic/termbits-common.h",
            source: "include/asm-generic/termbits-common.h"
          },
          {
            path: "/sysroot/include/asm-generic/termbits.h",
            source: "include/asm-generic/termbits.h"
          },
          {
            path: "/sysroot/include/asm-generic/termios.h",
            source: "include/asm-generic/termios.h"
          },
          {
            path: "/sysroot/include/asm-generic/types.h",
            source: "include/asm-generic/types.h"
          },
          {
            path: "/sysroot/include/assert.h",
            source: "include/assert.h"
          },
          {
            path: "/sysroot/include/avx2intrin.h",
            source: "include/avx2intrin.h"
          },
          {
            path: "/sysroot/include/avx512bwintrin.h",
            source: "include/avx512bwintrin.h"
          },
          {
            path: "/sysroot/include/avx512cdintrin.h",
            source: "include/avx512cdintrin.h"
          },
          {
            path: "/sysroot/include/avx512dqintrin.h",
            source: "include/avx512dqintrin.h"
          },
          {
            path: "/sysroot/include/avx512fintrin.h",
            source: "include/avx512fintrin.h"
          },
          {
            path: "/sysroot/include/avx512vbmiintrin.h",
            source: "include/avx512vbmiintrin.h"
          },
          {
            path: "/sysroot/include/avx512vlintrin.h",
            source: "include/avx512vlintrin.h"
          },
          {
            path: "/sysroot/include/avx512vnniintrin.h",
            source: "include/avx512vnniintrin.h"
          },
          {
            path: "/sysroot/include/avxintrin.h",
            source: "include/avxintrin.h"
          },
          {
            path: "/sysroot/include/bits/ctype_inlines.h",
            source: "include/bits/ctype_inlines.h"
          },
          {
            path: "/sysroot/include/bits/fcntl.h",
            source: "include/bits/fcntl.h"
          },
          {
            path: "/sysroot/include/bits/fenv_arm.h",
            source: "include/bits/fenv_arm.h"
          },
          {
            path: "/sysroot/include/bits/fenv_riscv64.h",
            source: "include/bits/fenv_riscv64.h"
          },
          {
            path: "/sysroot/include/bits/fenv_x86.h",
            source: "include/bits/fenv_x86.h"
          },
          {
            path: "/sysroot/include/bits/fenv_x86_64.h",
            source: "include/bits/fenv_x86_64.h"
          },
          {
            path: "/sysroot/include/bits/flock.h",
            source: "include/bits/flock.h"
          },
          {
            path: "/sysroot/include/bits/flock64.h",
            source: "include/bits/flock64.h"
          },
          {
            path: "/sysroot/include/bits/fortify/fcntl.h",
            source: "include/bits/fortify/fcntl.h"
          },
          {
            path: "/sysroot/include/bits/fortify/poll.h",
            source: "include/bits/fortify/poll.h"
          },
          {
            path: "/sysroot/include/bits/fortify/socket.h",
            source: "include/bits/fortify/socket.h"
          },
          {
            path: "/sysroot/include/bits/fortify/stat.h",
            source: "include/bits/fortify/stat.h"
          },
          {
            path: "/sysroot/include/bits/fortify/stdio.h",
            source: "include/bits/fortify/stdio.h"
          },
          {
            path: "/sysroot/include/bits/fortify/stdlib.h",
            source: "include/bits/fortify/stdlib.h"
          },
          {
            path: "/sysroot/include/bits/fortify/string.h",
            source: "include/bits/fortify/string.h"
          },
          {
            path: "/sysroot/include/bits/fortify/strings.h",
            source: "include/bits/fortify/strings.h"
          },
          {
            path: "/sysroot/include/bits/fortify/unistd.h",
            source: "include/bits/fortify/unistd.h"
          },
          {
            path: "/sysroot/include/bits/get_device_api_level_inlines.h",
            source: "include/bits/get_device_api_level_inlines.h"
          },
          {
            path: "/sysroot/include/bits/getopt.h",
            source: "include/bits/getopt.h"
          },
          {
            path: "/sysroot/include/bits/in_addr.h",
            source: "include/bits/in_addr.h"
          },
          {
            path: "/sysroot/include/bits/ioctl.h",
            source: "include/bits/ioctl.h"
          },
          {
            path: "/sysroot/include/bits/ip_mreq_source.h",
            source: "include/bits/ip_mreq_source.h"
          },
          {
            path: "/sysroot/include/bits/ip_msfilter.h",
            source: "include/bits/ip_msfilter.h"
          },
          {
            path: "/sysroot/include/bits/lockf.h",
            source: "include/bits/lockf.h"
          },
          {
            path: "/sysroot/include/bits/mbstate_t.h",
            source: "include/bits/mbstate_t.h"
          },
          {
            path: "/sysroot/include/bits/posix_limits.h",
            source: "include/bits/posix_limits.h"
          },
          {
            path: "/sysroot/include/bits/pthread_types.h",
            source: "include/bits/pthread_types.h"
          },
          {
            path: "/sysroot/include/bits/sa_family_t.h",
            source: "include/bits/sa_family_t.h"
          },
          {
            path: "/sysroot/include/bits/seek_constants.h",
            source: "include/bits/seek_constants.h"
          },
          {
            path: "/sysroot/include/bits/signal_types.h",
            source: "include/bits/signal_types.h"
          },
          {
            path: "/sysroot/include/bits/stdatomic.h",
            source: "include/bits/stdatomic.h"
          },
          {
            path: "/sysroot/include/bits/strcasecmp.h",
            source: "include/bits/strcasecmp.h"
          },
          {
            path: "/sysroot/include/bits/struct_file.h",
            source: "include/bits/struct_file.h"
          },
          {
            path: "/sysroot/include/bits/swab.h",
            source: "include/bits/swab.h"
          },
          {
            path: "/sysroot/include/bits/sysconf.h",
            source: "include/bits/sysconf.h"
          },
          {
            path: "/sysroot/include/bits/termios_inlines.h",
            source: "include/bits/termios_inlines.h"
          },
          {
            path: "/sysroot/include/bits/threads_inlines.h",
            source: "include/bits/threads_inlines.h"
          },
          {
            path: "/sysroot/include/bits/timespec.h",
            source: "include/bits/timespec.h"
          },
          {
            path: "/sysroot/include/bits/wait.h",
            source: "include/bits/wait.h"
          },
          {
            path: "/sysroot/include/bits/wchar_limits.h",
            source: "include/bits/wchar_limits.h"
          },
          {
            path: "/sysroot/include/bits/wctype.h",
            source: "include/bits/wctype.h"
          },
          {
            path: "/sysroot/include/byteswap.h",
            source: "include/byteswap.h"
          },
          {
            path: "/sysroot/include/complex.h",
            source: "include/complex.h"
          },
          {
            path: "/sysroot/include/cpio.h",
            source: "include/cpio.h"
          },
          {
            path: "/sysroot/include/ctype.h",
            source: "include/ctype.h"
          },
          {
            path: "/sysroot/include/dirent.h",
            source: "include/dirent.h"
          },
          {
            path: "/sysroot/include/dlfcn.h",
            source: "include/dlfcn.h"
          },
          {
            path: "/sysroot/include/emmintrin.h",
            source: "include/emmintrin.h"
          },
          {
            path: "/sysroot/include/endian.h",
            source: "include/endian.h"
          },
          {
            path: "/sysroot/include/errno.h",
            source: "include/errno.h"
          },
          {
            path: "/sysroot/include/f16cintrin.h",
            source: "include/f16cintrin.h"
          },
          {
            path: "/sysroot/include/fcntl.h",
            source: "include/fcntl.h"
          },
          {
            path: "/sysroot/include/fenv.h",
            source: "include/fenv.h"
          },
          {
            path: "/sysroot/include/float.h",
            source: "include/float.h"
          },
          {
            path: "/sysroot/include/fmaintrin.h",
            source: "include/fmaintrin.h"
          },
          {
            path: "/sysroot/include/fnmatch.h",
            source: "include/fnmatch.h"
          },
          {
            path: "/sysroot/include/ftw.h",
            source: "include/ftw.h"
          },
          {
            path: "/sysroot/include/glob.h",
            source: "include/glob.h"
          },
          {
            path: "/sysroot/include/grp.h",
            source: "include/grp.h"
          },
          {
            path: "/sysroot/include/iconv.h",
            source: "include/iconv.h"
          },
          {
            path: "/sysroot/include/immintrin.h",
            source: "include/immintrin.h"
          },
          {
            path: "/sysroot/include/inttypes.h",
            source: "include/inttypes.h"
          },
          {
            path: "/sysroot/include/iso646.h",
            source: "include/iso646.h"
          },
          {
            path: "/sysroot/include/langinfo.h",
            source: "include/langinfo.h"
          },
          {
            path: "/sysroot/include/libgen.h",
            source: "include/libgen.h"
          },
          {
            path: "/sysroot/include/limits.h",
            source: "include/limits.h"
          },
          {
            path: "/sysroot/include/linux/auxvec.h",
            source: "include/linux/auxvec.h"
          },
          {
            path: "/sysroot/include/linux/byteorder/big_endian.h",
            source: "include/linux/byteorder/big_endian.h"
          },
          {
            path: "/sysroot/include/linux/byteorder/little_endian.h",
            source: "include/linux/byteorder/little_endian.h"
          },
          {
            path: "/sysroot/include/linux/compiler.h",
            source: "include/linux/compiler.h"
          },
          {
            path: "/sysroot/include/linux/compiler_types.h",
            source: "include/linux/compiler_types.h"
          },
          {
            path: "/sysroot/include/linux/const.h",
            source: "include/linux/const.h"
          },
          {
            path: "/sysroot/include/linux/errno.h",
            source: "include/linux/errno.h"
          },
          {
            path: "/sysroot/include/linux/fadvise.h",
            source: "include/linux/fadvise.h"
          },
          {
            path: "/sysroot/include/linux/falloc.h",
            source: "include/linux/falloc.h"
          },
          {
            path: "/sysroot/include/linux/fcntl.h",
            source: "include/linux/fcntl.h"
          },
          {
            path: "/sysroot/include/linux/hdlc/ioctl.h",
            source: "include/linux/hdlc/ioctl.h"
          },
          {
            path: "/sysroot/include/linux/if.h",
            source: "include/linux/if.h"
          },
          {
            path: "/sysroot/include/linux/in.h",
            source: "include/linux/in.h"
          },
          {
            path: "/sysroot/include/linux/in6.h",
            source: "include/linux/in6.h"
          },
          {
            path: "/sysroot/include/linux/ioctl.h",
            source: "include/linux/ioctl.h"
          },
          {
            path: "/sysroot/include/linux/ipv6.h",
            source: "include/linux/ipv6.h"
          },
          {
            path: "/sysroot/include/linux/libc-compat.h",
            source: "include/linux/libc-compat.h"
          },
          {
            path: "/sysroot/include/linux/limits.h",
            source: "include/linux/limits.h"
          },
          {
            path: "/sysroot/include/linux/memfd.h",
            source: "include/linux/memfd.h"
          },
          {
            path: "/sysroot/include/linux/mman.h",
            source: "include/linux/mman.h"
          },
          {
            path: "/sysroot/include/linux/openat2.h",
            source: "include/linux/openat2.h"
          },
          {
            path: "/sysroot/include/linux/poll.h",
            source: "include/linux/poll.h"
          },
          {
            path: "/sysroot/include/linux/posix_types.h",
            source: "include/linux/posix_types.h"
          },
          {
            path: "/sysroot/include/linux/resource.h",
            source: "include/linux/resource.h"
          },
          {
            path: "/sysroot/include/linux/sched.h",
            source: "include/linux/sched.h"
          },
          {
            path: "/sysroot/include/linux/signal.h",
            source: "include/linux/signal.h"
          },
          {
            path: "/sysroot/include/linux/socket.h",
            source: "include/linux/socket.h"
          },
          {
            path: "/sysroot/include/linux/sockios.h",
            source: "include/linux/sockios.h"
          },
          {
            path: "/sysroot/include/linux/stat.h",
            source: "include/linux/stat.h"
          },
          {
            path: "/sysroot/include/linux/stddef.h",
            source: "include/linux/stddef.h"
          },
          {
            path: "/sysroot/include/linux/swab.h",
            source: "include/linux/swab.h"
          },
          {
            path: "/sysroot/include/linux/tcp.h",
            source: "include/linux/tcp.h"
          },
          {
            path: "/sysroot/include/linux/termios.h",
            source: "include/linux/termios.h"
          },
          {
            path: "/sysroot/include/linux/time.h",
            source: "include/linux/time.h"
          },
          {
            path: "/sysroot/include/linux/time_types.h",
            source: "include/linux/time_types.h"
          },
          {
            path: "/sysroot/include/linux/times.h",
            source: "include/linux/times.h"
          },
          {
            path: "/sysroot/include/linux/tty.h",
            source: "include/linux/tty.h"
          },
          {
            path: "/sysroot/include/linux/types.h",
            source: "include/linux/types.h"
          },
          {
            path: "/sysroot/include/linux/uio.h",
            source: "include/linux/uio.h"
          },
          {
            path: "/sysroot/include/linux/un.h",
            source: "include/linux/un.h"
          },
          {
            path: "/sysroot/include/linux/utime.h",
            source: "include/linux/utime.h"
          },
          {
            path: "/sysroot/include/linux/wait.h",
            source: "include/linux/wait.h"
          },
          {
            path: "/sysroot/include/locale.h",
            source: "include/locale.h"
          },
          {
            path: "/sysroot/include/malloc.h",
            source: "include/malloc.h"
          },
          {
            path: "/sysroot/include/math.h",
            source: "include/math.h"
          },
          {
            path: "/sysroot/include/net/if.h",
            source: "include/net/if.h"
          },
          {
            path: "/sysroot/include/netdb.h",
            source: "include/netdb.h"
          },
          {
            path: "/sysroot/include/netinet/in.h",
            source: "include/netinet/in.h"
          },
          {
            path: "/sysroot/include/netinet/in6.h",
            source: "include/netinet/in6.h"
          },
          {
            path: "/sysroot/include/netinet/tcp.h",
            source: "include/netinet/tcp.h"
          },
          {
            path: "/sysroot/include/nl_types.h",
            source: "include/nl_types.h"
          },
          {
            path: "/sysroot/include/pmmintrin.h",
            source: "include/pmmintrin.h"
          },
          {
            path: "/sysroot/include/poll.h",
            source: "include/poll.h"
          },
          {
            path: "/sysroot/include/pthread.h",
            source: "include/pthread.h"
          },
          {
            path: "/sysroot/include/pwd.h",
            source: "include/pwd.h"
          },
          {
            path: "/sysroot/include/regex.h",
            source: "include/regex.h"
          },
          {
            path: "/sysroot/include/riscv_vector.h",
            source: "include/riscv_vector.h"
          },
          {
            path: "/sysroot/include/sched.h",
            source: "include/sched.h"
          },
          {
            path: "/sysroot/include/search.h",
            source: "include/search.h"
          },
          {
            path: "/sysroot/include/semaphore.h",
            source: "include/semaphore.h"
          },
          {
            path: "/sysroot/include/setjmp.h",
            source: "include/setjmp.h"
          },
          {
            path: "/sysroot/include/shaintrin.h",
            source: "include/shaintrin.h"
          },
          {
            path: "/sysroot/include/signal.h",
            source: "include/signal.h"
          },
          {
            path: "/sysroot/include/smmintrin.h",
            source: "include/smmintrin.h"
          },
          {
            path: "/sysroot/include/spawn.h",
            source: "include/spawn.h"
          },
          {
            path: "/sysroot/include/stdalign.h",
            source: "include/stdalign.h"
          },
          {
            path: "/sysroot/include/stdarg.h",
            source: "include/stdarg.h"
          },
          {
            path: "/sysroot/include/stdatomic.h",
            source: "include/stdatomic.h"
          },
          {
            path: "/sysroot/include/stdbool.h",
            source: "include/stdbool.h"
          },
          {
            path: "/sysroot/include/stddef.h",
            source: "include/stddef.h"
          },
          {
            path: "/sysroot/include/stdint.h",
            source: "include/stdint.h"
          },
          {
            path: "/sysroot/include/stdio.h",
            source: "include/stdio.h"
          },
          {
            path: "/sysroot/include/stdlib.h",
            source: "include/stdlib.h"
          },
          {
            path: "/sysroot/include/stdnoreturn.h",
            source: "include/stdnoreturn.h"
          },
          {
            path: "/sysroot/include/string.h",
            source: "include/string.h"
          },
          {
            path: "/sysroot/include/strings.h",
            source: "include/strings.h"
          },
          {
            path: "/sysroot/include/sys/cdefs.h",
            source: "include/sys/cdefs.h"
          },
          {
            path: "/sysroot/include/sys/endian.h",
            source: "include/sys/endian.h"
          },
          {
            path: "/sysroot/include/sys/ioctl.h",
            source: "include/sys/ioctl.h"
          },
          {
            path: "/sysroot/include/sys/mman.h",
            source: "include/sys/mman.h"
          },
          {
            path: "/sysroot/include/sys/resource.h",
            source: "include/sys/resource.h"
          },
          {
            path: "/sysroot/include/sys/select.h",
            source: "include/sys/select.h"
          },
          {
            path: "/sysroot/include/sys/socket.h",
            source: "include/sys/socket.h"
          },
          {
            path: "/sysroot/include/sys/stat.h",
            source: "include/sys/stat.h"
          },
          {
            path: "/sysroot/include/sys/statvfs.h",
            source: "include/sys/statvfs.h"
          },
          {
            path: "/sysroot/include/sys/syslog.h",
            source: "include/sys/syslog.h"
          },
          {
            path: "/sysroot/include/sys/sysmacros.h",
            source: "include/sys/sysmacros.h"
          },
          {
            path: "/sysroot/include/sys/time.h",
            source: "include/sys/time.h"
          },
          {
            path: "/sysroot/include/sys/times.h",
            source: "include/sys/times.h"
          },
          {
            path: "/sysroot/include/sys/types.h",
            source: "include/sys/types.h"
          },
          {
            path: "/sysroot/include/sys/ucontext.h",
            source: "include/sys/ucontext.h"
          },
          {
            path: "/sysroot/include/sys/uio.h",
            source: "include/sys/uio.h"
          },
          {
            path: "/sysroot/include/sys/un.h",
            source: "include/sys/un.h"
          },
          {
            path: "/sysroot/include/sys/user.h",
            source: "include/sys/user.h"
          },
          {
            path: "/sysroot/include/sys/utsname.h",
            source: "include/sys/utsname.h"
          },
          {
            path: "/sysroot/include/sys/wait.h",
            source: "include/sys/wait.h"
          },
          {
            path: "/sysroot/include/syslog.h",
            source: "include/syslog.h"
          },
          {
            path: "/sysroot/include/tar.h",
            source: "include/tar.h"
          },
          {
            path: "/sysroot/include/tccdefs.h",
            source: "include/tccdefs.h"
          },
          {
            path: "/sysroot/include/tcclib.h",
            source: "tcclib.h"
          },
          {
            path: "/sysroot/include/termios.h",
            source: "include/termios.h"
          },
          {
            path: "/sysroot/include/tgmath.h",
            source: "include/tgmath.h"
          },
          {
            path: "/sysroot/include/threads.h",
            source: "include/threads.h"
          },
          {
            path: "/sysroot/include/time.h",
            source: "include/time.h"
          },
          {
            path: "/sysroot/include/tmmintrin.h",
            source: "include/tmmintrin.h"
          },
          {
            path: "/sysroot/include/uchar.h",
            source: "include/uchar.h"
          },
          {
            path: "/sysroot/include/ucontext.h",
            source: "include/ucontext.h"
          },
          {
            path: "/sysroot/include/unistd.h",
            source: "include/unistd.h"
          },
          {
            path: "/sysroot/include/utime.h",
            source: "include/utime.h"
          },
          {
            path: "/sysroot/include/varargs.h",
            source: "include/varargs.h"
          },
          {
            path: "/sysroot/include/wchar.h",
            source: "include/wchar.h"
          },
          {
            path: "/sysroot/include/wctype.h",
            source: "include/wctype.h"
          },
          {
            path: "/sysroot/include/wmmintrin.h",
            source: "include/wmmintrin.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/auxvec.h",
            source: "include/x86_64-linux-android/asm/auxvec.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/bitsperlong.h",
            source: "include/x86_64-linux-android/asm/bitsperlong.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/byteorder.h",
            source: "include/x86_64-linux-android/asm/byteorder.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/errno.h",
            source: "include/x86_64-linux-android/asm/errno.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/fcntl.h",
            source: "include/x86_64-linux-android/asm/fcntl.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/hwcap2.h",
            source: "include/x86_64-linux-android/asm/hwcap2.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/ioctl.h",
            source: "include/x86_64-linux-android/asm/ioctl.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/ioctls.h",
            source: "include/x86_64-linux-android/asm/ioctls.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/mman.h",
            source: "include/x86_64-linux-android/asm/mman.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/poll.h",
            source: "include/x86_64-linux-android/asm/poll.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/posix_types.h",
            source: "include/x86_64-linux-android/asm/posix_types.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/posix_types_32.h",
            source: "include/x86_64-linux-android/asm/posix_types_32.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/posix_types_64.h",
            source: "include/x86_64-linux-android/asm/posix_types_64.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/posix_types_x32.h",
            source: "include/x86_64-linux-android/asm/posix_types_x32.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/resource.h",
            source: "include/x86_64-linux-android/asm/resource.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/sigcontext.h",
            source: "include/x86_64-linux-android/asm/sigcontext.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/siginfo.h",
            source: "include/x86_64-linux-android/asm/siginfo.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/signal.h",
            source: "include/x86_64-linux-android/asm/signal.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/socket.h",
            source: "include/x86_64-linux-android/asm/socket.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/sockios.h",
            source: "include/x86_64-linux-android/asm/sockios.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/swab.h",
            source: "include/x86_64-linux-android/asm/swab.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/termbits.h",
            source: "include/x86_64-linux-android/asm/termbits.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/termios.h",
            source: "include/x86_64-linux-android/asm/termios.h"
          },
          {
            path: "/sysroot/include/x86_64-linux-android/asm/types.h",
            source: "include/x86_64-linux-android/asm/types.h"
          },
          {
            path: "/sysroot/include/xlocale.h",
            source: "include/xlocale.h"
          },
          {
            path: "/sysroot/include/xmmintrin.h",
            source: "include/xmmintrin.h"
          }
        ],
        libDir: "/sysroot/lib",
        libFiles: [
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.a",
            source: "lib/x86_64-linux-android/libtcc1.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtbegin_dynamic.o",
            source: "lib/x86_64-linux-android/crtbegin_dynamic.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtbegin_so.o",
            source: "lib/x86_64-linux-android/crtbegin_so.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtbegin_static.o",
            source: "lib/x86_64-linux-android/crtbegin_static.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtend_android.o",
            source: "lib/x86_64-linux-android/crtend_android.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/crtend_so.o",
            source: "lib/x86_64-linux-android/crtend_so.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/libc.so",
            source: "lib/x86_64-linux-android/libc.so"
          },
          {
            binary: true,
            path: "/sysroot/lib/libdl.so",
            source: "lib/x86_64-linux-android/libdl.so"
          },
          {
            binary: true,
            path: "/sysroot/lib/libm.so",
            source: "lib/x86_64-linux-android/libm.so"
          }
        ],
        outputs: {
          exe: {
            format: "ELF executable",
            ext: ""
          },
          obj: {
            format: "ELF relocatable",
            ext: ".o"
          },
          shared: {
            format: "ELF shared object",
            ext: ".so"
          },
          ar: {
            format: "ar archive",
            ext: ".a"
          }
        },
        libc: "bionic",
        androidApi: 30,
        dynamicLinker: "/system/bin/linker64",
        libcIncludeRoot: "vendor-android/include",
        builtinHeadersFirst: true,
        extraIncludeDirs: [
          "/sysroot/include/x86_64-linux-android"
        ]
      };
    }
  });

  // sysroot-manifests/arm64-apple-darwin.json
  var arm64_apple_darwin_default;
  var init_arm64_apple_darwin = __esm({
    "sysroot-manifests/arm64-apple-darwin.json"() {
      arm64_apple_darwin_default = {
        name: "tinyc-sysroot",
        version: 1,
        target: "arm64-apple-darwin",
        binPath: "/sysroot/bin/tinyc",
        includeDir: "/sysroot/include",
        includeFiles: [
          {
            path: "/sysroot/include/alloca.h",
            source: "include/alloca.h"
          },
          {
            path: "/sysroot/include/ar.h",
            source: "include/ar.h"
          },
          {
            path: "/sysroot/include/arm_neon.h",
            source: "include/arm_neon.h"
          },
          {
            path: "/sysroot/include/arpa/inet.h",
            source: "include/arpa/inet.h"
          },
          {
            path: "/sysroot/include/assert.h",
            source: "include/assert.h"
          },
          {
            path: "/sysroot/include/avx2intrin.h",
            source: "include/avx2intrin.h"
          },
          {
            path: "/sysroot/include/avx512bwintrin.h",
            source: "include/avx512bwintrin.h"
          },
          {
            path: "/sysroot/include/avx512cdintrin.h",
            source: "include/avx512cdintrin.h"
          },
          {
            path: "/sysroot/include/avx512dqintrin.h",
            source: "include/avx512dqintrin.h"
          },
          {
            path: "/sysroot/include/avx512fintrin.h",
            source: "include/avx512fintrin.h"
          },
          {
            path: "/sysroot/include/avx512vbmiintrin.h",
            source: "include/avx512vbmiintrin.h"
          },
          {
            path: "/sysroot/include/avx512vlintrin.h",
            source: "include/avx512vlintrin.h"
          },
          {
            path: "/sysroot/include/avx512vnniintrin.h",
            source: "include/avx512vnniintrin.h"
          },
          {
            path: "/sysroot/include/avxintrin.h",
            source: "include/avxintrin.h"
          },
          {
            path: "/sysroot/include/complex.h",
            source: "include/complex.h"
          },
          {
            path: "/sysroot/include/cpio.h",
            source: "include/cpio.h"
          },
          {
            path: "/sysroot/include/ctype.h",
            source: "include/ctype.h"
          },
          {
            path: "/sysroot/include/dirent.h",
            source: "include/dirent.h"
          },
          {
            path: "/sysroot/include/dispatch/dispatch.h",
            source: "include/dispatch/dispatch.h"
          },
          {
            path: "/sysroot/include/dlfcn.h",
            source: "include/dlfcn.h"
          },
          {
            path: "/sysroot/include/emmintrin.h",
            source: "include/emmintrin.h"
          },
          {
            path: "/sysroot/include/errno.h",
            source: "include/errno.h"
          },
          {
            path: "/sysroot/include/f16cintrin.h",
            source: "include/f16cintrin.h"
          },
          {
            path: "/sysroot/include/fcntl.h",
            source: "include/fcntl.h"
          },
          {
            path: "/sysroot/include/fenv.h",
            source: "include/fenv.h"
          },
          {
            path: "/sysroot/include/float.h",
            source: "include/float.h"
          },
          {
            path: "/sysroot/include/fmaintrin.h",
            source: "include/fmaintrin.h"
          },
          {
            path: "/sysroot/include/fmtmsg.h",
            source: "include/fmtmsg.h"
          },
          {
            path: "/sysroot/include/fnmatch.h",
            source: "include/fnmatch.h"
          },
          {
            path: "/sysroot/include/ftw.h",
            source: "include/ftw.h"
          },
          {
            path: "/sysroot/include/glob.h",
            source: "include/glob.h"
          },
          {
            path: "/sysroot/include/grp.h",
            source: "include/grp.h"
          },
          {
            path: "/sysroot/include/iconv.h",
            source: "include/iconv.h"
          },
          {
            path: "/sysroot/include/immintrin.h",
            source: "include/immintrin.h"
          },
          {
            path: "/sysroot/include/inttypes.h",
            source: "include/inttypes.h"
          },
          {
            path: "/sysroot/include/iso646.h",
            source: "include/iso646.h"
          },
          {
            path: "/sysroot/include/langinfo.h",
            source: "include/langinfo.h"
          },
          {
            path: "/sysroot/include/libgen.h",
            source: "include/libgen.h"
          },
          {
            path: "/sysroot/include/limits.h",
            source: "include/limits.h"
          },
          {
            path: "/sysroot/include/locale.h",
            source: "include/locale.h"
          },
          {
            path: "/sysroot/include/math.h",
            source: "include/math.h"
          },
          {
            path: "/sysroot/include/monetary.h",
            source: "include/monetary.h"
          },
          {
            path: "/sysroot/include/netdb.h",
            source: "include/netdb.h"
          },
          {
            path: "/sysroot/include/netinet/in.h",
            source: "include/netinet/in.h"
          },
          {
            path: "/sysroot/include/netinet/tcp.h",
            source: "include/netinet/tcp.h"
          },
          {
            path: "/sysroot/include/nl_types.h",
            source: "include/nl_types.h"
          },
          {
            path: "/sysroot/include/pmmintrin.h",
            source: "include/pmmintrin.h"
          },
          {
            path: "/sysroot/include/poll.h",
            source: "include/poll.h"
          },
          {
            path: "/sysroot/include/pthread.h",
            source: "include/pthread.h"
          },
          {
            path: "/sysroot/include/pwd.h",
            source: "include/pwd.h"
          },
          {
            path: "/sysroot/include/regex.h",
            source: "include/regex.h"
          },
          {
            path: "/sysroot/include/riscv_vector.h",
            source: "include/riscv_vector.h"
          },
          {
            path: "/sysroot/include/runetype.h",
            source: "include/runetype.h"
          },
          {
            path: "/sysroot/include/sched.h",
            source: "include/sched.h"
          },
          {
            path: "/sysroot/include/search.h",
            source: "include/search.h"
          },
          {
            path: "/sysroot/include/semaphore.h",
            source: "include/semaphore.h"
          },
          {
            path: "/sysroot/include/setjmp.h",
            source: "include/setjmp.h"
          },
          {
            path: "/sysroot/include/shaintrin.h",
            source: "include/shaintrin.h"
          },
          {
            path: "/sysroot/include/signal.h",
            source: "include/signal.h"
          },
          {
            path: "/sysroot/include/smmintrin.h",
            source: "include/smmintrin.h"
          },
          {
            path: "/sysroot/include/spawn.h",
            source: "include/spawn.h"
          },
          {
            path: "/sysroot/include/stdalign.h",
            source: "include/stdalign.h"
          },
          {
            path: "/sysroot/include/stdarg.h",
            source: "include/stdarg.h"
          },
          {
            path: "/sysroot/include/stdatomic.h",
            source: "include/stdatomic.h"
          },
          {
            path: "/sysroot/include/stdbool.h",
            source: "include/stdbool.h"
          },
          {
            path: "/sysroot/include/stddef.h",
            source: "include/stddef.h"
          },
          {
            path: "/sysroot/include/stdint.h",
            source: "include/stdint.h"
          },
          {
            path: "/sysroot/include/stdio.h",
            source: "include/stdio.h"
          },
          {
            path: "/sysroot/include/stdlib.h",
            source: "include/stdlib.h"
          },
          {
            path: "/sysroot/include/stdnoreturn.h",
            source: "include/stdnoreturn.h"
          },
          {
            path: "/sysroot/include/string.h",
            source: "include/string.h"
          },
          {
            path: "/sysroot/include/strings.h",
            source: "include/strings.h"
          },
          {
            path: "/sysroot/include/sys/cdefs.h",
            source: "include/sys/cdefs.h"
          },
          {
            path: "/sysroot/include/sys/filio.h",
            source: "include/sys/filio.h"
          },
          {
            path: "/sysroot/include/sys/ioccom.h",
            source: "include/sys/ioccom.h"
          },
          {
            path: "/sysroot/include/sys/ioctl.h",
            source: "include/sys/ioctl.h"
          },
          {
            path: "/sysroot/include/sys/mman.h",
            source: "include/sys/mman.h"
          },
          {
            path: "/sysroot/include/sys/poll.h",
            source: "include/sys/poll.h"
          },
          {
            path: "/sysroot/include/sys/resource.h",
            source: "include/sys/resource.h"
          },
          {
            path: "/sysroot/include/sys/select.h",
            source: "include/sys/select.h"
          },
          {
            path: "/sysroot/include/sys/semaphore.h",
            source: "include/sys/semaphore.h"
          },
          {
            path: "/sysroot/include/sys/socket.h",
            source: "include/sys/socket.h"
          },
          {
            path: "/sysroot/include/sys/spawn.h",
            source: "include/sys/spawn.h"
          },
          {
            path: "/sysroot/include/sys/stat.h",
            source: "include/sys/stat.h"
          },
          {
            path: "/sysroot/include/sys/statvfs.h",
            source: "include/sys/statvfs.h"
          },
          {
            path: "/sysroot/include/sys/syscall.h",
            source: "include/sys/syscall.h"
          },
          {
            path: "/sysroot/include/sys/syslog.h",
            source: "include/sys/syslog.h"
          },
          {
            path: "/sysroot/include/sys/termios.h",
            source: "include/sys/termios.h"
          },
          {
            path: "/sysroot/include/sys/time.h",
            source: "include/sys/time.h"
          },
          {
            path: "/sysroot/include/sys/times.h",
            source: "include/sys/times.h"
          },
          {
            path: "/sysroot/include/sys/ttycom.h",
            source: "include/sys/ttycom.h"
          },
          {
            path: "/sysroot/include/sys/ttydefaults.h",
            source: "include/sys/ttydefaults.h"
          },
          {
            path: "/sysroot/include/sys/types.h",
            source: "include/sys/types.h"
          },
          {
            path: "/sysroot/include/sys/ucontext.h",
            source: "include/sys/ucontext.h"
          },
          {
            path: "/sysroot/include/sys/uio.h",
            source: "include/sys/uio.h"
          },
          {
            path: "/sysroot/include/sys/utsname.h",
            source: "include/sys/utsname.h"
          },
          {
            path: "/sysroot/include/sys/wait.h",
            source: "include/sys/wait.h"
          },
          {
            path: "/sysroot/include/syslog.h",
            source: "include/syslog.h"
          },
          {
            path: "/sysroot/include/tar.h",
            source: "include/tar.h"
          },
          {
            path: "/sysroot/include/tccdefs.h",
            source: "include/tccdefs.h"
          },
          {
            path: "/sysroot/include/tcclib.h",
            source: "tcclib.h"
          },
          {
            path: "/sysroot/include/termios.h",
            source: "include/termios.h"
          },
          {
            path: "/sysroot/include/tgmath.h",
            source: "include/tgmath.h"
          },
          {
            path: "/sysroot/include/threads.h",
            source: "include/threads.h"
          },
          {
            path: "/sysroot/include/time.h",
            source: "include/time.h"
          },
          {
            path: "/sysroot/include/tmmintrin.h",
            source: "include/tmmintrin.h"
          },
          {
            path: "/sysroot/include/uchar.h",
            source: "include/uchar.h"
          },
          {
            path: "/sysroot/include/ucontext.h",
            source: "include/ucontext.h"
          },
          {
            path: "/sysroot/include/unistd.h",
            source: "include/unistd.h"
          },
          {
            path: "/sysroot/include/utime.h",
            source: "include/utime.h"
          },
          {
            path: "/sysroot/include/varargs.h",
            source: "include/varargs.h"
          },
          {
            path: "/sysroot/include/wchar.h",
            source: "include/wchar.h"
          },
          {
            path: "/sysroot/include/wctype.h",
            source: "include/wctype.h"
          },
          {
            path: "/sysroot/include/wmmintrin.h",
            source: "include/wmmintrin.h"
          },
          {
            path: "/sysroot/include/xmmintrin.h",
            source: "include/xmmintrin.h"
          }
        ],
        libDir: "/sysroot/lib",
        libFiles: [
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.a",
            source: "lib/arm64-apple-darwin/libtcc1.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/libSystem.tbd",
            source: "lib/arm64-apple-darwin/libSystem.tbd"
          },
          {
            binary: true,
            path: "/sysroot/lib/libc.tbd",
            source: "lib/arm64-apple-darwin/libc.tbd"
          },
          {
            binary: true,
            path: "/sysroot/lib/libdl.tbd",
            source: "lib/arm64-apple-darwin/libdl.tbd"
          },
          {
            binary: true,
            path: "/sysroot/lib/libiconv.tbd",
            source: "lib/arm64-apple-darwin/libiconv.tbd"
          },
          {
            binary: true,
            path: "/sysroot/lib/libm.tbd",
            source: "lib/arm64-apple-darwin/libm.tbd"
          },
          {
            binary: true,
            path: "/sysroot/lib/libpthread.tbd",
            source: "lib/arm64-apple-darwin/libpthread.tbd"
          }
        ],
        outputs: {
          exe: {
            format: "Mach-O executable",
            ext: ""
          },
          obj: {
            format: "Mach-O object",
            ext: ".o"
          },
          shared: {
            format: "Mach-O dylib",
            ext: ".dylib"
          },
          ar: {
            format: "ar archive",
            ext: ".a"
          }
        },
        systemHeaders: "user-sdk",
        libcIncludeRoot: "vendor-darwin/include"
      };
    }
  });

  // sysroot-manifests/x86_64-apple-darwin.json
  var x86_64_apple_darwin_default;
  var init_x86_64_apple_darwin = __esm({
    "sysroot-manifests/x86_64-apple-darwin.json"() {
      x86_64_apple_darwin_default = {
        name: "tinyc-sysroot",
        version: 1,
        target: "x86_64-apple-darwin",
        binPath: "/sysroot/bin/tinyc",
        includeDir: "/sysroot/include",
        includeFiles: [
          {
            path: "/sysroot/include/alloca.h",
            source: "include/alloca.h"
          },
          {
            path: "/sysroot/include/ar.h",
            source: "include/ar.h"
          },
          {
            path: "/sysroot/include/arm_neon.h",
            source: "include/arm_neon.h"
          },
          {
            path: "/sysroot/include/arpa/inet.h",
            source: "include/arpa/inet.h"
          },
          {
            path: "/sysroot/include/assert.h",
            source: "include/assert.h"
          },
          {
            path: "/sysroot/include/avx2intrin.h",
            source: "include/avx2intrin.h"
          },
          {
            path: "/sysroot/include/avx512bwintrin.h",
            source: "include/avx512bwintrin.h"
          },
          {
            path: "/sysroot/include/avx512cdintrin.h",
            source: "include/avx512cdintrin.h"
          },
          {
            path: "/sysroot/include/avx512dqintrin.h",
            source: "include/avx512dqintrin.h"
          },
          {
            path: "/sysroot/include/avx512fintrin.h",
            source: "include/avx512fintrin.h"
          },
          {
            path: "/sysroot/include/avx512vbmiintrin.h",
            source: "include/avx512vbmiintrin.h"
          },
          {
            path: "/sysroot/include/avx512vlintrin.h",
            source: "include/avx512vlintrin.h"
          },
          {
            path: "/sysroot/include/avx512vnniintrin.h",
            source: "include/avx512vnniintrin.h"
          },
          {
            path: "/sysroot/include/avxintrin.h",
            source: "include/avxintrin.h"
          },
          {
            path: "/sysroot/include/complex.h",
            source: "include/complex.h"
          },
          {
            path: "/sysroot/include/cpio.h",
            source: "include/cpio.h"
          },
          {
            path: "/sysroot/include/ctype.h",
            source: "include/ctype.h"
          },
          {
            path: "/sysroot/include/dirent.h",
            source: "include/dirent.h"
          },
          {
            path: "/sysroot/include/dispatch/dispatch.h",
            source: "include/dispatch/dispatch.h"
          },
          {
            path: "/sysroot/include/dlfcn.h",
            source: "include/dlfcn.h"
          },
          {
            path: "/sysroot/include/emmintrin.h",
            source: "include/emmintrin.h"
          },
          {
            path: "/sysroot/include/errno.h",
            source: "include/errno.h"
          },
          {
            path: "/sysroot/include/f16cintrin.h",
            source: "include/f16cintrin.h"
          },
          {
            path: "/sysroot/include/fcntl.h",
            source: "include/fcntl.h"
          },
          {
            path: "/sysroot/include/fenv.h",
            source: "include/fenv.h"
          },
          {
            path: "/sysroot/include/float.h",
            source: "include/float.h"
          },
          {
            path: "/sysroot/include/fmaintrin.h",
            source: "include/fmaintrin.h"
          },
          {
            path: "/sysroot/include/fmtmsg.h",
            source: "include/fmtmsg.h"
          },
          {
            path: "/sysroot/include/fnmatch.h",
            source: "include/fnmatch.h"
          },
          {
            path: "/sysroot/include/ftw.h",
            source: "include/ftw.h"
          },
          {
            path: "/sysroot/include/glob.h",
            source: "include/glob.h"
          },
          {
            path: "/sysroot/include/grp.h",
            source: "include/grp.h"
          },
          {
            path: "/sysroot/include/iconv.h",
            source: "include/iconv.h"
          },
          {
            path: "/sysroot/include/immintrin.h",
            source: "include/immintrin.h"
          },
          {
            path: "/sysroot/include/inttypes.h",
            source: "include/inttypes.h"
          },
          {
            path: "/sysroot/include/iso646.h",
            source: "include/iso646.h"
          },
          {
            path: "/sysroot/include/langinfo.h",
            source: "include/langinfo.h"
          },
          {
            path: "/sysroot/include/libgen.h",
            source: "include/libgen.h"
          },
          {
            path: "/sysroot/include/limits.h",
            source: "include/limits.h"
          },
          {
            path: "/sysroot/include/locale.h",
            source: "include/locale.h"
          },
          {
            path: "/sysroot/include/math.h",
            source: "include/math.h"
          },
          {
            path: "/sysroot/include/monetary.h",
            source: "include/monetary.h"
          },
          {
            path: "/sysroot/include/netdb.h",
            source: "include/netdb.h"
          },
          {
            path: "/sysroot/include/netinet/in.h",
            source: "include/netinet/in.h"
          },
          {
            path: "/sysroot/include/netinet/tcp.h",
            source: "include/netinet/tcp.h"
          },
          {
            path: "/sysroot/include/nl_types.h",
            source: "include/nl_types.h"
          },
          {
            path: "/sysroot/include/pmmintrin.h",
            source: "include/pmmintrin.h"
          },
          {
            path: "/sysroot/include/poll.h",
            source: "include/poll.h"
          },
          {
            path: "/sysroot/include/pthread.h",
            source: "include/pthread.h"
          },
          {
            path: "/sysroot/include/pwd.h",
            source: "include/pwd.h"
          },
          {
            path: "/sysroot/include/regex.h",
            source: "include/regex.h"
          },
          {
            path: "/sysroot/include/riscv_vector.h",
            source: "include/riscv_vector.h"
          },
          {
            path: "/sysroot/include/runetype.h",
            source: "include/runetype.h"
          },
          {
            path: "/sysroot/include/sched.h",
            source: "include/sched.h"
          },
          {
            path: "/sysroot/include/search.h",
            source: "include/search.h"
          },
          {
            path: "/sysroot/include/semaphore.h",
            source: "include/semaphore.h"
          },
          {
            path: "/sysroot/include/setjmp.h",
            source: "include/setjmp.h"
          },
          {
            path: "/sysroot/include/shaintrin.h",
            source: "include/shaintrin.h"
          },
          {
            path: "/sysroot/include/signal.h",
            source: "include/signal.h"
          },
          {
            path: "/sysroot/include/smmintrin.h",
            source: "include/smmintrin.h"
          },
          {
            path: "/sysroot/include/spawn.h",
            source: "include/spawn.h"
          },
          {
            path: "/sysroot/include/stdalign.h",
            source: "include/stdalign.h"
          },
          {
            path: "/sysroot/include/stdarg.h",
            source: "include/stdarg.h"
          },
          {
            path: "/sysroot/include/stdatomic.h",
            source: "include/stdatomic.h"
          },
          {
            path: "/sysroot/include/stdbool.h",
            source: "include/stdbool.h"
          },
          {
            path: "/sysroot/include/stddef.h",
            source: "include/stddef.h"
          },
          {
            path: "/sysroot/include/stdint.h",
            source: "include/stdint.h"
          },
          {
            path: "/sysroot/include/stdio.h",
            source: "include/stdio.h"
          },
          {
            path: "/sysroot/include/stdlib.h",
            source: "include/stdlib.h"
          },
          {
            path: "/sysroot/include/stdnoreturn.h",
            source: "include/stdnoreturn.h"
          },
          {
            path: "/sysroot/include/string.h",
            source: "include/string.h"
          },
          {
            path: "/sysroot/include/strings.h",
            source: "include/strings.h"
          },
          {
            path: "/sysroot/include/sys/cdefs.h",
            source: "include/sys/cdefs.h"
          },
          {
            path: "/sysroot/include/sys/filio.h",
            source: "include/sys/filio.h"
          },
          {
            path: "/sysroot/include/sys/ioccom.h",
            source: "include/sys/ioccom.h"
          },
          {
            path: "/sysroot/include/sys/ioctl.h",
            source: "include/sys/ioctl.h"
          },
          {
            path: "/sysroot/include/sys/mman.h",
            source: "include/sys/mman.h"
          },
          {
            path: "/sysroot/include/sys/poll.h",
            source: "include/sys/poll.h"
          },
          {
            path: "/sysroot/include/sys/resource.h",
            source: "include/sys/resource.h"
          },
          {
            path: "/sysroot/include/sys/select.h",
            source: "include/sys/select.h"
          },
          {
            path: "/sysroot/include/sys/semaphore.h",
            source: "include/sys/semaphore.h"
          },
          {
            path: "/sysroot/include/sys/socket.h",
            source: "include/sys/socket.h"
          },
          {
            path: "/sysroot/include/sys/spawn.h",
            source: "include/sys/spawn.h"
          },
          {
            path: "/sysroot/include/sys/stat.h",
            source: "include/sys/stat.h"
          },
          {
            path: "/sysroot/include/sys/statvfs.h",
            source: "include/sys/statvfs.h"
          },
          {
            path: "/sysroot/include/sys/syscall.h",
            source: "include/sys/syscall.h"
          },
          {
            path: "/sysroot/include/sys/syslog.h",
            source: "include/sys/syslog.h"
          },
          {
            path: "/sysroot/include/sys/termios.h",
            source: "include/sys/termios.h"
          },
          {
            path: "/sysroot/include/sys/time.h",
            source: "include/sys/time.h"
          },
          {
            path: "/sysroot/include/sys/times.h",
            source: "include/sys/times.h"
          },
          {
            path: "/sysroot/include/sys/ttycom.h",
            source: "include/sys/ttycom.h"
          },
          {
            path: "/sysroot/include/sys/ttydefaults.h",
            source: "include/sys/ttydefaults.h"
          },
          {
            path: "/sysroot/include/sys/types.h",
            source: "include/sys/types.h"
          },
          {
            path: "/sysroot/include/sys/ucontext.h",
            source: "include/sys/ucontext.h"
          },
          {
            path: "/sysroot/include/sys/uio.h",
            source: "include/sys/uio.h"
          },
          {
            path: "/sysroot/include/sys/utsname.h",
            source: "include/sys/utsname.h"
          },
          {
            path: "/sysroot/include/sys/wait.h",
            source: "include/sys/wait.h"
          },
          {
            path: "/sysroot/include/syslog.h",
            source: "include/syslog.h"
          },
          {
            path: "/sysroot/include/tar.h",
            source: "include/tar.h"
          },
          {
            path: "/sysroot/include/tccdefs.h",
            source: "include/tccdefs.h"
          },
          {
            path: "/sysroot/include/tcclib.h",
            source: "tcclib.h"
          },
          {
            path: "/sysroot/include/termios.h",
            source: "include/termios.h"
          },
          {
            path: "/sysroot/include/tgmath.h",
            source: "include/tgmath.h"
          },
          {
            path: "/sysroot/include/threads.h",
            source: "include/threads.h"
          },
          {
            path: "/sysroot/include/time.h",
            source: "include/time.h"
          },
          {
            path: "/sysroot/include/tmmintrin.h",
            source: "include/tmmintrin.h"
          },
          {
            path: "/sysroot/include/uchar.h",
            source: "include/uchar.h"
          },
          {
            path: "/sysroot/include/ucontext.h",
            source: "include/ucontext.h"
          },
          {
            path: "/sysroot/include/unistd.h",
            source: "include/unistd.h"
          },
          {
            path: "/sysroot/include/utime.h",
            source: "include/utime.h"
          },
          {
            path: "/sysroot/include/varargs.h",
            source: "include/varargs.h"
          },
          {
            path: "/sysroot/include/wchar.h",
            source: "include/wchar.h"
          },
          {
            path: "/sysroot/include/wctype.h",
            source: "include/wctype.h"
          },
          {
            path: "/sysroot/include/wmmintrin.h",
            source: "include/wmmintrin.h"
          },
          {
            path: "/sysroot/include/xmmintrin.h",
            source: "include/xmmintrin.h"
          }
        ],
        libDir: "/sysroot/lib",
        libFiles: [
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.a",
            source: "lib/x86_64-apple-darwin/libtcc1.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/libSystem.tbd",
            source: "lib/x86_64-apple-darwin/libSystem.tbd"
          },
          {
            binary: true,
            path: "/sysroot/lib/libc.tbd",
            source: "lib/x86_64-apple-darwin/libc.tbd"
          },
          {
            binary: true,
            path: "/sysroot/lib/libdl.tbd",
            source: "lib/x86_64-apple-darwin/libdl.tbd"
          },
          {
            binary: true,
            path: "/sysroot/lib/libiconv.tbd",
            source: "lib/x86_64-apple-darwin/libiconv.tbd"
          },
          {
            binary: true,
            path: "/sysroot/lib/libm.tbd",
            source: "lib/x86_64-apple-darwin/libm.tbd"
          },
          {
            binary: true,
            path: "/sysroot/lib/libpthread.tbd",
            source: "lib/x86_64-apple-darwin/libpthread.tbd"
          }
        ],
        outputs: {
          exe: {
            format: "Mach-O executable",
            ext: ""
          },
          obj: {
            format: "Mach-O object",
            ext: ".o"
          },
          shared: {
            format: "Mach-O dylib",
            ext: ".dylib"
          },
          ar: {
            format: "ar archive",
            ext: ".a"
          }
        },
        systemHeaders: "user-sdk",
        libcIncludeRoot: "vendor-darwin/include"
      };
    }
  });

  // sysroot-manifests/x86_64-none.json
  var x86_64_none_default;
  var init_x86_64_none = __esm({
    "sysroot-manifests/x86_64-none.json"() {
      x86_64_none_default = {
        name: "tinyc-sysroot",
        version: 1,
        target: "x86_64-none",
        binPath: "/sysroot/bin/tinyc",
        includeDir: "/sysroot/include",
        libDir: "/sysroot/lib",
        outputs: {
          exe: {
            format: "flat binary image",
            ext: ".bin"
          },
          obj: {
            format: "ELF relocatable",
            ext: ".o"
          },
          ar: {
            format: "ar archive",
            ext: ".a"
          }
        },
        includeFiles: [
          {
            path: "/sysroot/include/arm_neon.h",
            source: "include/arm_neon.h"
          },
          {
            path: "/sysroot/include/avx2intrin.h",
            source: "include/avx2intrin.h"
          },
          {
            path: "/sysroot/include/avx512bwintrin.h",
            source: "include/avx512bwintrin.h"
          },
          {
            path: "/sysroot/include/avx512cdintrin.h",
            source: "include/avx512cdintrin.h"
          },
          {
            path: "/sysroot/include/avx512dqintrin.h",
            source: "include/avx512dqintrin.h"
          },
          {
            path: "/sysroot/include/avx512fintrin.h",
            source: "include/avx512fintrin.h"
          },
          {
            path: "/sysroot/include/avx512vbmiintrin.h",
            source: "include/avx512vbmiintrin.h"
          },
          {
            path: "/sysroot/include/avx512vlintrin.h",
            source: "include/avx512vlintrin.h"
          },
          {
            path: "/sysroot/include/avx512vnniintrin.h",
            source: "include/avx512vnniintrin.h"
          },
          {
            path: "/sysroot/include/avxintrin.h",
            source: "include/avxintrin.h"
          },
          {
            path: "/sysroot/include/dirent.h",
            source: "include/dirent.h"
          },
          {
            path: "/sysroot/include/emmintrin.h",
            source: "include/emmintrin.h"
          },
          {
            path: "/sysroot/include/errno.h",
            source: "include/errno.h"
          },
          {
            path: "/sysroot/include/f16cintrin.h",
            source: "include/f16cintrin.h"
          },
          {
            path: "/sysroot/include/fcntl.h",
            source: "include/fcntl.h"
          },
          {
            path: "/sysroot/include/float.h",
            source: "include/float.h"
          },
          {
            path: "/sysroot/include/fmaintrin.h",
            source: "include/fmaintrin.h"
          },
          {
            path: "/sysroot/include/immintrin.h",
            source: "include/immintrin.h"
          },
          {
            path: "/sysroot/include/iso646.h",
            source: "include/iso646.h"
          },
          {
            path: "/sysroot/include/limits.h",
            source: "include/limits.h"
          },
          {
            path: "/sysroot/include/pmmintrin.h",
            source: "include/pmmintrin.h"
          },
          {
            path: "/sysroot/include/riscv_vector.h",
            source: "include/riscv_vector.h"
          },
          {
            path: "/sysroot/include/shaintrin.h",
            source: "include/shaintrin.h"
          },
          {
            path: "/sysroot/include/smmintrin.h",
            source: "include/smmintrin.h"
          },
          {
            path: "/sysroot/include/stdalign.h",
            source: "include/stdalign.h"
          },
          {
            path: "/sysroot/include/stdarg.h",
            source: "include/stdarg.h"
          },
          {
            path: "/sysroot/include/stdatomic.h",
            source: "include/stdatomic.h"
          },
          {
            path: "/sysroot/include/stdbool.h",
            source: "include/stdbool.h"
          },
          {
            path: "/sysroot/include/stddef.h",
            source: "include/stddef.h"
          },
          {
            path: "/sysroot/include/stdint.h",
            source: "include/stdint.h"
          },
          {
            path: "/sysroot/include/stdio.h",
            source: "include/stdio.h"
          },
          {
            path: "/sysroot/include/stdnoreturn.h",
            source: "include/stdnoreturn.h"
          },
          {
            path: "/sysroot/include/sys/stat.h",
            source: "include/sys/stat.h"
          },
          {
            path: "/sysroot/include/sys/types.h",
            source: "include/sys/types.h"
          },
          {
            path: "/sysroot/include/tccdefs.h",
            source: "include/tccdefs.h"
          },
          {
            path: "/sysroot/include/tcclib.h",
            source: "tcclib.h"
          },
          {
            path: "/sysroot/include/tinyccca.h",
            source: "include/tinyccca.h"
          },
          {
            path: "/sysroot/include/tinycove.h",
            source: "include/tinycove.h"
          },
          {
            path: "/sysroot/include/tinycplat-cc.h",
            source: "include/tinycplat-cc.h"
          },
          {
            path: "/sysroot/include/tinycplat-ccflow.h",
            source: "include/tinycplat-ccflow.h"
          },
          {
            path: "/sysroot/include/tinycplat-display.h",
            source: "include/tinycplat-display.h"
          },
          {
            path: "/sysroot/include/tinycplat-ev.h",
            source: "include/tinycplat-ev.h"
          },
          {
            path: "/sysroot/include/tinycplat-fwenv.h",
            source: "include/tinycplat-fwenv.h"
          },
          {
            path: "/sysroot/include/tinycplat-heap.h",
            source: "include/tinycplat-heap.h"
          },
          {
            path: "/sysroot/include/tinycplat-input.h",
            source: "include/tinycplat-input.h"
          },
          {
            path: "/sysroot/include/tinycplat-pci.h",
            source: "include/tinycplat-pci.h"
          },
          {
            path: "/sysroot/include/tinycplat-stdio.h",
            source: "include/tinycplat-stdio.h"
          },
          {
            path: "/sysroot/include/tinycplat-wq.h",
            source: "include/tinycplat-wq.h"
          },
          {
            path: "/sysroot/include/tinycplat.h",
            source: "include/tinycplat.h"
          },
          {
            path: "/sysroot/include/tinycsec-fwenv.h",
            source: "include/tinycsec-fwenv.h"
          },
          {
            path: "/sysroot/include/tinycsec.h",
            source: "include/tinycsec.h"
          },
          {
            path: "/sysroot/include/tinycsecfw.h",
            source: "include/tinycsecfw.h"
          },
          {
            path: "/sysroot/include/tinycsev.h",
            source: "include/tinycsev.h"
          },
          {
            path: "/sysroot/include/tinycsha384.h",
            source: "include/tinycsha384.h"
          },
          {
            path: "/sysroot/include/tinycsnp-ld.h",
            source: "include/tinycsnp-ld.h"
          },
          {
            path: "/sysroot/include/tinycsvc-peer.h",
            source: "include/tinycsvc-peer.h"
          },
          {
            path: "/sysroot/include/tinycsvc-pipe.h",
            source: "include/tinycsvc-pipe.h"
          },
          {
            path: "/sysroot/include/tinycsvc-proto.h",
            source: "include/tinycsvc-proto.h"
          },
          {
            path: "/sysroot/include/tinyctdx.h",
            source: "include/tinyctdx.h"
          },
          {
            path: "/sysroot/include/tinycvirt-cove.h",
            source: "include/tinycvirt-cove.h"
          },
          {
            path: "/sysroot/include/tinycvirt-plat.h",
            source: "include/tinycvirt-plat.h"
          },
          {
            path: "/sysroot/include/tinycvirt-pt.h",
            source: "include/tinycvirt-pt.h"
          },
          {
            path: "/sysroot/include/tinycvirt-sev.h",
            source: "include/tinycvirt-sev.h"
          },
          {
            path: "/sysroot/include/tinycvirt-sgx.h",
            source: "include/tinycvirt-sgx.h"
          },
          {
            path: "/sysroot/include/tinycvirt-svc.h",
            source: "include/tinycvirt-svc.h"
          },
          {
            path: "/sysroot/include/tinycvirt-tdx.h",
            source: "include/tinycvirt-tdx.h"
          },
          {
            path: "/sysroot/include/tinycvirt.h",
            source: "include/tinycvirt.h"
          },
          {
            path: "/sysroot/include/tmmintrin.h",
            source: "include/tmmintrin.h"
          },
          {
            path: "/sysroot/include/unistd.h",
            source: "include/unistd.h"
          },
          {
            path: "/sysroot/include/varargs.h",
            source: "include/varargs.h"
          },
          {
            path: "/sysroot/include/wmmintrin.h",
            source: "include/wmmintrin.h"
          },
          {
            path: "/sysroot/include/xmmintrin.h",
            source: "include/xmmintrin.h"
          }
        ],
        libcIncludeRoot: "freestanding-include",
        builtinHeadersFirst: true,
        libFiles: [
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.a",
            source: "lib/x86_64-none/libtcc1.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/libtinycplat.a",
            source: "lib/x86_64-none/libtinycplat.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/flatstart.o",
            source: "lib/x86_64-none/flatstart.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/service-x86_64-none.img",
            source: "lib/x86_64-none/service-x86_64-none.img"
          },
          {
            binary: true,
            path: "/sysroot/lib/libtcc.a",
            source: "lib/x86_64-none/libtcc.a"
          }
        ]
      };
    }
  });

  // sysroot-manifests/aarch64-none.json
  var aarch64_none_default;
  var init_aarch64_none = __esm({
    "sysroot-manifests/aarch64-none.json"() {
      aarch64_none_default = {
        name: "tinyc-sysroot",
        version: 1,
        target: "aarch64-none",
        binPath: "/sysroot/bin/tinyc",
        includeDir: "/sysroot/include",
        libDir: "/sysroot/lib",
        outputs: {
          exe: {
            format: "flat binary image",
            ext: ".bin"
          },
          obj: {
            format: "ELF relocatable",
            ext: ".o"
          },
          ar: {
            format: "ar archive",
            ext: ".a"
          }
        },
        includeFiles: [
          {
            path: "/sysroot/include/arm_neon.h",
            source: "include/arm_neon.h"
          },
          {
            path: "/sysroot/include/avx2intrin.h",
            source: "include/avx2intrin.h"
          },
          {
            path: "/sysroot/include/avx512bwintrin.h",
            source: "include/avx512bwintrin.h"
          },
          {
            path: "/sysroot/include/avx512cdintrin.h",
            source: "include/avx512cdintrin.h"
          },
          {
            path: "/sysroot/include/avx512dqintrin.h",
            source: "include/avx512dqintrin.h"
          },
          {
            path: "/sysroot/include/avx512fintrin.h",
            source: "include/avx512fintrin.h"
          },
          {
            path: "/sysroot/include/avx512vbmiintrin.h",
            source: "include/avx512vbmiintrin.h"
          },
          {
            path: "/sysroot/include/avx512vlintrin.h",
            source: "include/avx512vlintrin.h"
          },
          {
            path: "/sysroot/include/avx512vnniintrin.h",
            source: "include/avx512vnniintrin.h"
          },
          {
            path: "/sysroot/include/avxintrin.h",
            source: "include/avxintrin.h"
          },
          {
            path: "/sysroot/include/dirent.h",
            source: "include/dirent.h"
          },
          {
            path: "/sysroot/include/emmintrin.h",
            source: "include/emmintrin.h"
          },
          {
            path: "/sysroot/include/errno.h",
            source: "include/errno.h"
          },
          {
            path: "/sysroot/include/f16cintrin.h",
            source: "include/f16cintrin.h"
          },
          {
            path: "/sysroot/include/fcntl.h",
            source: "include/fcntl.h"
          },
          {
            path: "/sysroot/include/float.h",
            source: "include/float.h"
          },
          {
            path: "/sysroot/include/fmaintrin.h",
            source: "include/fmaintrin.h"
          },
          {
            path: "/sysroot/include/immintrin.h",
            source: "include/immintrin.h"
          },
          {
            path: "/sysroot/include/iso646.h",
            source: "include/iso646.h"
          },
          {
            path: "/sysroot/include/limits.h",
            source: "include/limits.h"
          },
          {
            path: "/sysroot/include/pmmintrin.h",
            source: "include/pmmintrin.h"
          },
          {
            path: "/sysroot/include/riscv_vector.h",
            source: "include/riscv_vector.h"
          },
          {
            path: "/sysroot/include/shaintrin.h",
            source: "include/shaintrin.h"
          },
          {
            path: "/sysroot/include/smmintrin.h",
            source: "include/smmintrin.h"
          },
          {
            path: "/sysroot/include/stdalign.h",
            source: "include/stdalign.h"
          },
          {
            path: "/sysroot/include/stdarg.h",
            source: "include/stdarg.h"
          },
          {
            path: "/sysroot/include/stdatomic.h",
            source: "include/stdatomic.h"
          },
          {
            path: "/sysroot/include/stdbool.h",
            source: "include/stdbool.h"
          },
          {
            path: "/sysroot/include/stddef.h",
            source: "include/stddef.h"
          },
          {
            path: "/sysroot/include/stdint.h",
            source: "include/stdint.h"
          },
          {
            path: "/sysroot/include/stdio.h",
            source: "include/stdio.h"
          },
          {
            path: "/sysroot/include/stdnoreturn.h",
            source: "include/stdnoreturn.h"
          },
          {
            path: "/sysroot/include/sys/stat.h",
            source: "include/sys/stat.h"
          },
          {
            path: "/sysroot/include/sys/types.h",
            source: "include/sys/types.h"
          },
          {
            path: "/sysroot/include/tccdefs.h",
            source: "include/tccdefs.h"
          },
          {
            path: "/sysroot/include/tcclib.h",
            source: "tcclib.h"
          },
          {
            path: "/sysroot/include/tinyccca.h",
            source: "include/tinyccca.h"
          },
          {
            path: "/sysroot/include/tinycove.h",
            source: "include/tinycove.h"
          },
          {
            path: "/sysroot/include/tinycplat-cc.h",
            source: "include/tinycplat-cc.h"
          },
          {
            path: "/sysroot/include/tinycplat-ccflow.h",
            source: "include/tinycplat-ccflow.h"
          },
          {
            path: "/sysroot/include/tinycplat-display.h",
            source: "include/tinycplat-display.h"
          },
          {
            path: "/sysroot/include/tinycplat-ev.h",
            source: "include/tinycplat-ev.h"
          },
          {
            path: "/sysroot/include/tinycplat-fwenv.h",
            source: "include/tinycplat-fwenv.h"
          },
          {
            path: "/sysroot/include/tinycplat-heap.h",
            source: "include/tinycplat-heap.h"
          },
          {
            path: "/sysroot/include/tinycplat-input.h",
            source: "include/tinycplat-input.h"
          },
          {
            path: "/sysroot/include/tinycplat-pci.h",
            source: "include/tinycplat-pci.h"
          },
          {
            path: "/sysroot/include/tinycplat-stdio.h",
            source: "include/tinycplat-stdio.h"
          },
          {
            path: "/sysroot/include/tinycplat-wq.h",
            source: "include/tinycplat-wq.h"
          },
          {
            path: "/sysroot/include/tinycplat.h",
            source: "include/tinycplat.h"
          },
          {
            path: "/sysroot/include/tinycsec-fwenv.h",
            source: "include/tinycsec-fwenv.h"
          },
          {
            path: "/sysroot/include/tinycsec.h",
            source: "include/tinycsec.h"
          },
          {
            path: "/sysroot/include/tinycsecfw.h",
            source: "include/tinycsecfw.h"
          },
          {
            path: "/sysroot/include/tinycsev.h",
            source: "include/tinycsev.h"
          },
          {
            path: "/sysroot/include/tinycsha384.h",
            source: "include/tinycsha384.h"
          },
          {
            path: "/sysroot/include/tinycsnp-ld.h",
            source: "include/tinycsnp-ld.h"
          },
          {
            path: "/sysroot/include/tinycsvc-peer.h",
            source: "include/tinycsvc-peer.h"
          },
          {
            path: "/sysroot/include/tinycsvc-pipe.h",
            source: "include/tinycsvc-pipe.h"
          },
          {
            path: "/sysroot/include/tinycsvc-proto.h",
            source: "include/tinycsvc-proto.h"
          },
          {
            path: "/sysroot/include/tinyctdx.h",
            source: "include/tinyctdx.h"
          },
          {
            path: "/sysroot/include/tinycvirt-cove.h",
            source: "include/tinycvirt-cove.h"
          },
          {
            path: "/sysroot/include/tinycvirt-plat.h",
            source: "include/tinycvirt-plat.h"
          },
          {
            path: "/sysroot/include/tinycvirt-pt.h",
            source: "include/tinycvirt-pt.h"
          },
          {
            path: "/sysroot/include/tinycvirt-sev.h",
            source: "include/tinycvirt-sev.h"
          },
          {
            path: "/sysroot/include/tinycvirt-sgx.h",
            source: "include/tinycvirt-sgx.h"
          },
          {
            path: "/sysroot/include/tinycvirt-svc.h",
            source: "include/tinycvirt-svc.h"
          },
          {
            path: "/sysroot/include/tinycvirt-tdx.h",
            source: "include/tinycvirt-tdx.h"
          },
          {
            path: "/sysroot/include/tinycvirt.h",
            source: "include/tinycvirt.h"
          },
          {
            path: "/sysroot/include/tmmintrin.h",
            source: "include/tmmintrin.h"
          },
          {
            path: "/sysroot/include/unistd.h",
            source: "include/unistd.h"
          },
          {
            path: "/sysroot/include/varargs.h",
            source: "include/varargs.h"
          },
          {
            path: "/sysroot/include/wmmintrin.h",
            source: "include/wmmintrin.h"
          },
          {
            path: "/sysroot/include/xmmintrin.h",
            source: "include/xmmintrin.h"
          }
        ],
        libcIncludeRoot: "freestanding-include",
        builtinHeadersFirst: true,
        libFiles: [
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.a",
            source: "lib/aarch64-none/libtcc1.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/libtinycplat.a",
            source: "lib/aarch64-none/libtinycplat.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/flatstart.o",
            source: "lib/aarch64-none/flatstart.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/service-aarch64-none.img",
            source: "lib/aarch64-none/service-aarch64-none.img"
          },
          {
            binary: true,
            path: "/sysroot/lib/libtcc.a",
            source: "lib/aarch64-none/libtcc.a"
          }
        ]
      };
    }
  });

  // sysroot-manifests/riscv64-none.json
  var riscv64_none_default;
  var init_riscv64_none = __esm({
    "sysroot-manifests/riscv64-none.json"() {
      riscv64_none_default = {
        name: "tinyc-sysroot",
        version: 1,
        target: "riscv64-none",
        binPath: "/sysroot/bin/tinyc",
        includeDir: "/sysroot/include",
        libDir: "/sysroot/lib",
        outputs: {
          exe: {
            format: "flat binary image",
            ext: ".bin"
          },
          obj: {
            format: "ELF relocatable",
            ext: ".o"
          },
          ar: {
            format: "ar archive",
            ext: ".a"
          }
        },
        includeFiles: [
          {
            path: "/sysroot/include/arm_neon.h",
            source: "include/arm_neon.h"
          },
          {
            path: "/sysroot/include/avx2intrin.h",
            source: "include/avx2intrin.h"
          },
          {
            path: "/sysroot/include/avx512bwintrin.h",
            source: "include/avx512bwintrin.h"
          },
          {
            path: "/sysroot/include/avx512cdintrin.h",
            source: "include/avx512cdintrin.h"
          },
          {
            path: "/sysroot/include/avx512dqintrin.h",
            source: "include/avx512dqintrin.h"
          },
          {
            path: "/sysroot/include/avx512fintrin.h",
            source: "include/avx512fintrin.h"
          },
          {
            path: "/sysroot/include/avx512vbmiintrin.h",
            source: "include/avx512vbmiintrin.h"
          },
          {
            path: "/sysroot/include/avx512vlintrin.h",
            source: "include/avx512vlintrin.h"
          },
          {
            path: "/sysroot/include/avx512vnniintrin.h",
            source: "include/avx512vnniintrin.h"
          },
          {
            path: "/sysroot/include/avxintrin.h",
            source: "include/avxintrin.h"
          },
          {
            path: "/sysroot/include/dirent.h",
            source: "include/dirent.h"
          },
          {
            path: "/sysroot/include/emmintrin.h",
            source: "include/emmintrin.h"
          },
          {
            path: "/sysroot/include/errno.h",
            source: "include/errno.h"
          },
          {
            path: "/sysroot/include/f16cintrin.h",
            source: "include/f16cintrin.h"
          },
          {
            path: "/sysroot/include/fcntl.h",
            source: "include/fcntl.h"
          },
          {
            path: "/sysroot/include/float.h",
            source: "include/float.h"
          },
          {
            path: "/sysroot/include/fmaintrin.h",
            source: "include/fmaintrin.h"
          },
          {
            path: "/sysroot/include/immintrin.h",
            source: "include/immintrin.h"
          },
          {
            path: "/sysroot/include/iso646.h",
            source: "include/iso646.h"
          },
          {
            path: "/sysroot/include/limits.h",
            source: "include/limits.h"
          },
          {
            path: "/sysroot/include/pmmintrin.h",
            source: "include/pmmintrin.h"
          },
          {
            path: "/sysroot/include/riscv_vector.h",
            source: "include/riscv_vector.h"
          },
          {
            path: "/sysroot/include/shaintrin.h",
            source: "include/shaintrin.h"
          },
          {
            path: "/sysroot/include/smmintrin.h",
            source: "include/smmintrin.h"
          },
          {
            path: "/sysroot/include/stdalign.h",
            source: "include/stdalign.h"
          },
          {
            path: "/sysroot/include/stdarg.h",
            source: "include/stdarg.h"
          },
          {
            path: "/sysroot/include/stdatomic.h",
            source: "include/stdatomic.h"
          },
          {
            path: "/sysroot/include/stdbool.h",
            source: "include/stdbool.h"
          },
          {
            path: "/sysroot/include/stddef.h",
            source: "include/stddef.h"
          },
          {
            path: "/sysroot/include/stdint.h",
            source: "include/stdint.h"
          },
          {
            path: "/sysroot/include/stdio.h",
            source: "include/stdio.h"
          },
          {
            path: "/sysroot/include/stdnoreturn.h",
            source: "include/stdnoreturn.h"
          },
          {
            path: "/sysroot/include/sys/stat.h",
            source: "include/sys/stat.h"
          },
          {
            path: "/sysroot/include/sys/types.h",
            source: "include/sys/types.h"
          },
          {
            path: "/sysroot/include/tccdefs.h",
            source: "include/tccdefs.h"
          },
          {
            path: "/sysroot/include/tcclib.h",
            source: "tcclib.h"
          },
          {
            path: "/sysroot/include/tinyccca.h",
            source: "include/tinyccca.h"
          },
          {
            path: "/sysroot/include/tinycove.h",
            source: "include/tinycove.h"
          },
          {
            path: "/sysroot/include/tinycplat-cc.h",
            source: "include/tinycplat-cc.h"
          },
          {
            path: "/sysroot/include/tinycplat-ccflow.h",
            source: "include/tinycplat-ccflow.h"
          },
          {
            path: "/sysroot/include/tinycplat-display.h",
            source: "include/tinycplat-display.h"
          },
          {
            path: "/sysroot/include/tinycplat-ev.h",
            source: "include/tinycplat-ev.h"
          },
          {
            path: "/sysroot/include/tinycplat-fwenv.h",
            source: "include/tinycplat-fwenv.h"
          },
          {
            path: "/sysroot/include/tinycplat-heap.h",
            source: "include/tinycplat-heap.h"
          },
          {
            path: "/sysroot/include/tinycplat-input.h",
            source: "include/tinycplat-input.h"
          },
          {
            path: "/sysroot/include/tinycplat-pci.h",
            source: "include/tinycplat-pci.h"
          },
          {
            path: "/sysroot/include/tinycplat-stdio.h",
            source: "include/tinycplat-stdio.h"
          },
          {
            path: "/sysroot/include/tinycplat-wq.h",
            source: "include/tinycplat-wq.h"
          },
          {
            path: "/sysroot/include/tinycplat.h",
            source: "include/tinycplat.h"
          },
          {
            path: "/sysroot/include/tinycsec-fwenv.h",
            source: "include/tinycsec-fwenv.h"
          },
          {
            path: "/sysroot/include/tinycsec.h",
            source: "include/tinycsec.h"
          },
          {
            path: "/sysroot/include/tinycsecfw.h",
            source: "include/tinycsecfw.h"
          },
          {
            path: "/sysroot/include/tinycsev.h",
            source: "include/tinycsev.h"
          },
          {
            path: "/sysroot/include/tinycsha384.h",
            source: "include/tinycsha384.h"
          },
          {
            path: "/sysroot/include/tinycsnp-ld.h",
            source: "include/tinycsnp-ld.h"
          },
          {
            path: "/sysroot/include/tinycsvc-peer.h",
            source: "include/tinycsvc-peer.h"
          },
          {
            path: "/sysroot/include/tinycsvc-pipe.h",
            source: "include/tinycsvc-pipe.h"
          },
          {
            path: "/sysroot/include/tinycsvc-proto.h",
            source: "include/tinycsvc-proto.h"
          },
          {
            path: "/sysroot/include/tinyctdx.h",
            source: "include/tinyctdx.h"
          },
          {
            path: "/sysroot/include/tinycvirt-cove.h",
            source: "include/tinycvirt-cove.h"
          },
          {
            path: "/sysroot/include/tinycvirt-plat.h",
            source: "include/tinycvirt-plat.h"
          },
          {
            path: "/sysroot/include/tinycvirt-pt.h",
            source: "include/tinycvirt-pt.h"
          },
          {
            path: "/sysroot/include/tinycvirt-sev.h",
            source: "include/tinycvirt-sev.h"
          },
          {
            path: "/sysroot/include/tinycvirt-sgx.h",
            source: "include/tinycvirt-sgx.h"
          },
          {
            path: "/sysroot/include/tinycvirt-svc.h",
            source: "include/tinycvirt-svc.h"
          },
          {
            path: "/sysroot/include/tinycvirt-tdx.h",
            source: "include/tinycvirt-tdx.h"
          },
          {
            path: "/sysroot/include/tinycvirt.h",
            source: "include/tinycvirt.h"
          },
          {
            path: "/sysroot/include/tmmintrin.h",
            source: "include/tmmintrin.h"
          },
          {
            path: "/sysroot/include/unistd.h",
            source: "include/unistd.h"
          },
          {
            path: "/sysroot/include/varargs.h",
            source: "include/varargs.h"
          },
          {
            path: "/sysroot/include/wmmintrin.h",
            source: "include/wmmintrin.h"
          },
          {
            path: "/sysroot/include/xmmintrin.h",
            source: "include/xmmintrin.h"
          }
        ],
        libcIncludeRoot: "freestanding-include",
        builtinHeadersFirst: true,
        libFiles: [
          {
            binary: true,
            path: "/sysroot/lib/libtcc1.a",
            source: "lib/riscv64-none/libtcc1.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/libtinycplat.a",
            source: "lib/riscv64-none/libtinycplat.a"
          },
          {
            binary: true,
            path: "/sysroot/lib/flatstart.o",
            source: "lib/riscv64-none/flatstart.o"
          },
          {
            binary: true,
            path: "/sysroot/lib/service-riscv64-none.img",
            source: "lib/riscv64-none/service-riscv64-none.img"
          },
          {
            binary: true,
            path: "/sysroot/lib/libtcc.a",
            source: "lib/riscv64-none/libtcc.a"
          }
        ]
      };
    }
  });

  // sysroot-manifests.mjs
  function sysrootManifestForTarget(target) {
    return SYSROOT_MANIFESTS[target];
  }
  var sysrootManifest, SYSROOT_MANIFESTS;
  var init_sysroot_manifests = __esm({
    "sysroot-manifests.mjs"() {
      init_wasm32_wasi();
      init_x86_64_linux_gnu();
      init_aarch64_linux_gnu();
      init_riscv64_linux_gnu();
      init_x86_64_windows();
      init_aarch64_linux_android();
      init_x86_64_linux_android();
      init_arm64_apple_darwin();
      init_x86_64_apple_darwin();
      init_x86_64_none();
      init_aarch64_none();
      init_riscv64_none();
      sysrootManifest = wasm32_wasi_default;
      SYSROOT_MANIFESTS = Object.freeze({
        "wasm32-wasi": wasm32_wasi_default,
        "x86_64-linux-gnu": x86_64_linux_gnu_default,
        "aarch64-linux-gnu": aarch64_linux_gnu_default,
        "riscv64-linux-gnu": riscv64_linux_gnu_default,
        "x86_64-windows": x86_64_windows_default,
        "aarch64-linux-android": aarch64_linux_android_default,
        "x86_64-linux-android": x86_64_linux_android_default,
        "arm64-apple-darwin": arm64_apple_darwin_default,
        "x86_64-apple-darwin": x86_64_apple_darwin_default,
        "x86_64-none": x86_64_none_default,
        "aarch64-none": aarch64_none_default,
        "riscv64-none": riscv64_none_default
      });
    }
  });

  // runtime-shims.mjs
  function createDefaultShims(options = {}) {
    const { holder } = options;
    const io = options.io ?? {};
    const emitOut = typeof io.out === "function" ? io.out : () => {
    };
    const emitErr = typeof io.err === "function" ? io.err : () => {
    };
    const heapBase = options.heapBase ?? 65536;
    const memory = () => holder?.memory ?? null;
    const u8 = () => new Uint8Array(memory().buffer);
    const dv = () => new DataView(memory().buffer);
    const readU32 = (ptr) => dv().getUint32(ptr, true);
    const writeU32 = (ptr, v) => dv().setUint32(ptr, v >>> 0, true);
    const readBytes = (ptr, len) => u8().slice(ptr, ptr + len);
    const writeBytes = (ptr, data) => {
      u8().set(data, ptr);
    };
    const readCString = (ptr, max = 1 << 20) => {
      if (!ptr) return "";
      const m = u8();
      let end = ptr;
      while (end < m.length && end - ptr < max && m[end] !== 0) end++;
      return textDecoder.decode(m.slice(ptr, end));
    };
    const writeCStringBytes = (ptr, bytes) => {
      writeBytes(ptr, bytes);
      u8()[ptr + bytes.length] = 0;
      return bytes.length;
    };
    const ERRNO = {
      ENOENT: 2,
      EBADF: 9,
      ENOMEM: 12,
      EEXIST: 17,
      EINVAL: 22,
      ENOTDIR: 20,
      ENOSYS: 38
    };
    const errnoState = options.errnoState ?? { value: 0, cell: 0 };
    const setErrno = (code) => {
      errnoState.value = code;
      if (errnoState.cell) writeU32(errnoState.cell, code);
    };
    const H_ERRNO = { NETDB_INTERNAL: -1 };
    const hErrnoState = options.hErrnoState ?? { value: 0, cell: 0 };
    const setHErrno = (code) => {
      hErrnoState.value = code;
      if (hErrnoState.cell) writeU32(hErrnoState.cell, code);
    };
    const memoryAllocator = options.memoryAllocator === true;
    const HDR_HEAP_TOP = 512, HDR_FREE_HEAD = 516, HDR_ALLOC_LOCK = 520;
    const allocState = memoryAllocator ? {
      get heapTop() {
        return dv().getInt32(HDR_HEAP_TOP, true);
      },
      set heapTop(v) {
        dv().setInt32(HDR_HEAP_TOP, v | 0, true);
      },
      get freeHead() {
        return dv().getInt32(HDR_FREE_HEAD, true);
      },
      set freeHead(v) {
        dv().setInt32(HDR_FREE_HEAD, v | 0, true);
      }
    } : options.allocatorState ?? { heapTop: 0, freeHead: 0 };
    function allocLock() {
      if (!memoryAllocator) return;
      for (; ; ) {
        const words = new Int32Array(memory().buffer);
        if (Atomics.compareExchange(words, HDR_ALLOC_LOCK / 4, 0, 1) === 0)
          return;
      }
    }
    function allocUnlock() {
      if (!memoryAllocator) return;
      const words = new Int32Array(memory().buffer);
      Atomics.store(words, HDR_ALLOC_LOCK / 4, 0);
      Atomics.notify(words, HDR_ALLOC_LOCK / 4, 1);
    }
    function withAllocLock(fn) {
      if (!memoryAllocator) return fn();
      allocLock();
      try {
        return fn();
      } finally {
        allocUnlock();
      }
    }
    const moduleAllocator = () => {
      const ex = holder?.instance?.exports;
      return ex && typeof ex.malloc === "function" ? ex : null;
    };
    function ensureCapacity(end) {
      const mem = memory();
      if (!mem) return false;
      if (mem.buffer.byteLength >= end) return true;
      const pages = Math.ceil((end - mem.buffer.byteLength) / 65536);
      try {
        mem.grow(pages);
        return true;
      } catch {
        return false;
      }
    }
    function rawMallocImpl(size) {
      size = Math.max(8, size + 7 & ~7);
      let prev = 0;
      let cur = allocState.freeHead;
      while (cur) {
        const csize = readU32(cur);
        const cnext = readU32(cur + 4);
        if (csize >= size) {
          if (csize - size >= 16) {
            const rem = cur + 8 + size;
            writeU32(rem, csize - size - 8);
            writeU32(rem + 4, cnext);
            writeU32(cur, size);
            if (prev) writeU32(prev + 4, rem);
            else allocState.freeHead = rem;
          } else {
            if (prev) writeU32(prev + 4, cnext);
            else allocState.freeHead = cnext;
          }
          writeU32(cur + 4, ALLOC_USED);
          return cur + 8;
        }
        prev = cur;
        cur = cnext;
      }
      if (!allocState.heapTop) allocState.heapTop = heapBase;
      const header = allocState.heapTop;
      const end = header + 8 + size;
      if (!ensureCapacity(end)) return 0;
      writeU32(header, size);
      writeU32(header + 4, ALLOC_USED);
      allocState.heapTop = end;
      return header + 8;
    }
    function rawFreeImpl(ptr) {
      if (!ptr) return;
      const header = ptr - 8;
      if (readU32(header + 4) !== ALLOC_USED) return;
      writeU32(header + 4, allocState.freeHead);
      allocState.freeHead = header;
    }
    function reserveStaticImpl(size, align = 16) {
      if (!allocState.heapTop) allocState.heapTop = heapBase;
      const base = allocState.heapTop + (align - 1) & ~(align - 1);
      const end = base + size;
      if (!ensureCapacity(end))
        throw new Error(`tinyc: cannot grow linear memory to reserve ${size} bytes at ${base}`);
      allocState.heapTop = end;
      return base;
    }
    function rawMalloc(size) {
      return withAllocLock(() => rawMallocImpl(size));
    }
    function rawFree(ptr) {
      return withAllocLock(() => rawFreeImpl(ptr));
    }
    function reserveStatic(size, align) {
      return withAllocLock(() => reserveStaticImpl(size, align));
    }
    function malloc(size) {
      const own = moduleAllocator();
      const ptr = own ? own.malloc(size) : rawMalloc(size);
      if (!ptr && size) setErrno(ERRNO.ENOMEM);
      return ptr;
    }
    function free(ptr) {
      const own = moduleAllocator();
      if (own && typeof own.free === "function") {
        own.free(ptr);
        return;
      }
      rawFree(ptr);
    }
    function calloc(n, size) {
      const own = moduleAllocator();
      if (own && typeof own.calloc === "function") return own.calloc(n, size);
      const total = n * size;
      const ptr = malloc(total);
      if (ptr) writeBytes(ptr, new Uint8Array(total));
      return ptr;
    }
    function realloc(ptr, size) {
      if (!ptr) return malloc(size);
      if (size === 0) {
        free(ptr);
        return 0;
      }
      const own = moduleAllocator();
      if (own) {
        if (typeof own.realloc === "function") return own.realloc(ptr, size);
        const np2 = own.malloc(size);
        if (!np2) {
          setErrno(ERRNO.ENOMEM);
          return 0;
        }
        writeBytes(np2, readBytes(ptr, size));
        if (typeof own.free === "function") own.free(ptr);
        return np2;
      }
      const oldSize = readU32(ptr - 8);
      if (size <= oldSize) return ptr;
      const np = rawMalloc(size);
      if (!np) {
        setErrno(ERRNO.ENOMEM);
        return 0;
      }
      writeBytes(np, readBytes(ptr, oldSize));
      rawFree(ptr);
      return np;
    }
    function memcpy(dest, src, n) {
      writeBytes(dest, readBytes(src, n));
      return dest;
    }
    function memmove(dest, src, n) {
      writeBytes(dest, readBytes(src, n));
      return dest;
    }
    function memset(ptr, value, n) {
      u8().fill(value & 255, ptr, ptr + n);
      return ptr;
    }
    function memcmp(a, b, n) {
      const ma = u8();
      for (let i = 0; i < n; i++) {
        const d = ma[a + i] - ma[b + i];
        if (d !== 0) return d;
      }
      return 0;
    }
    function strlen(ptr) {
      const m = u8();
      let n = 0;
      while (m[ptr + n] !== 0) n++;
      return n;
    }
    function strcpy(dest, src) {
      writeBytes(dest, readBytes(src, strlen(src) + 1));
      return dest;
    }
    function strncpy(dest, src, n) {
      const m = u8();
      let i = 0;
      while (i < n && m[src + i] !== 0) {
        m[dest + i] = m[src + i];
        i++;
      }
      while (i < n) m[dest + i++] = 0;
      return dest;
    }
    function strcat(dest, src) {
      writeBytes(dest + strlen(dest), readBytes(src, strlen(src) + 1));
      return dest;
    }
    function strncat(dest, src, n) {
      const m = u8();
      const at = dest + strlen(dest);
      let i = 0;
      while (i < n && m[src + i] !== 0) {
        m[at + i] = m[src + i];
        i++;
      }
      m[at + i] = 0;
      return dest;
    }
    function strcmp(a, b) {
      const m = u8();
      let i = 0;
      for (; ; ) {
        const d = m[a + i] - m[b + i];
        if (d !== 0 || m[a + i] === 0) return d;
        i++;
      }
    }
    function strncmp(a, b, n) {
      const m = u8();
      for (let i = 0; i < n; i++) {
        const d = m[a + i] - m[b + i];
        if (d !== 0 || m[a + i] === 0) return d;
      }
      return 0;
    }
    function strchr(ptr, c) {
      const m = u8();
      const want = c & 255;
      let i = 0;
      for (; ; ) {
        if (m[ptr + i] === want) return ptr + i;
        if (m[ptr + i] === 0) return 0;
        i++;
      }
    }
    function strrchr(ptr, c) {
      const m = u8();
      const want = c & 255;
      let found = 0;
      let i = 0;
      for (; ; ) {
        if (m[ptr + i] === want) found = ptr + i;
        if (m[ptr + i] === 0) return found;
        i++;
      }
    }
    function strstr(haystack, needle) {
      const h = readCString(haystack);
      const ndl = readCString(needle);
      if (ndl === "") return haystack;
      const idx = h.indexOf(ndl);
      return idx < 0 ? 0 : haystack + textEncoder.encode(h.slice(0, idx)).length;
    }
    function strdup(ptr) {
      const copy = readBytes(ptr, strlen(ptr) + 1);
      const dest = malloc(copy.length);
      if (dest) writeBytes(dest, copy);
      return dest;
    }
    function memchr(ptr, c, n) {
      const m = u8();
      const want = c & 255;
      for (let i = 0; i < n; i++) {
        if (m[ptr + i] === want) return ptr + i;
      }
      return 0;
    }
    function strspn(ptr, acceptPtr) {
      const s = readCString(ptr);
      const accept = readCString(acceptPtr);
      let n = 0;
      while (n < s.length && accept.includes(s[n])) n++;
      return n;
    }
    function strcspn(ptr, rejectPtr) {
      const s = readCString(ptr);
      const reject = readCString(rejectPtr);
      let n = 0;
      while (n < s.length && !reject.includes(s[n])) n++;
      return n;
    }
    function strpbrk(ptr, acceptPtr) {
      const n = strcspn(ptr, acceptPtr);
      return n < strlen(ptr) ? ptr + n : 0;
    }
    let strtokSave = 0;
    function strtok(ptr, delimPtr) {
      const delim = readCString(delimPtr);
      let start;
      if (ptr) {
        start = ptr;
      } else {
        if (!strtokSave) return 0;
        start = strtokSave;
      }
      const m = u8();
      let i = start;
      while (m[i] !== 0 && delim.includes(String.fromCharCode(m[i]))) i++;
      if (m[i] === 0) {
        strtokSave = 0;
        return 0;
      }
      const token = i;
      while (m[i] !== 0 && !delim.includes(String.fromCharCode(m[i]))) i++;
      if (m[i] !== 0) {
        m[i] = 0;
        strtokSave = i + 1;
      } else {
        strtokSave = 0;
      }
      return token;
    }
    function strerrorText(errnum) {
      const table = {
        0: "Success",
        1: "Operation not permitted",
        2: "No such file or directory",
        9: "Bad file descriptor",
        12: "Cannot allocate memory",
        17: "File exists",
        22: "Invalid argument",
        38: "Function not implemented"
      };
      return table[errnum] ?? `Unknown error ${errnum | 0}`;
    }
    function strerror(errnum) {
      const bytes = textEncoder.encode(strerrorText(errnum));
      const buf = malloc(bytes.length + 1);
      if (buf) writeCStringBytes(buf, bytes);
      return buf;
    }
    function hstrerrorText(errnum) {
      if (errnum < 0) return "Resolver internal error";
      const table = {
        0: "Resolver Error 0 (no error)",
        1: "Unknown host",
        2: "Host name lookup failure",
        3: "Unknown server error",
        4: "No address associated with name"
      };
      return table[errnum] ?? "Unknown resolver error";
    }
    function hstrerror(errnum) {
      const bytes = textEncoder.encode(hstrerrorText(errnum));
      const buf = malloc(bytes.length + 1);
      if (buf) writeCStringBytes(buf, bytes);
      return buf;
    }
    function strcoll(a, b) {
      return strcmp(a, b);
    }
    function strxfrm(dest, src, n) {
      const len = strlen(src);
      if (dest && n > 0) {
        const take = Math.min(len, n - 1);
        writeBytes(dest, readBytes(src, take));
        u8()[dest + take] = 0;
      }
      return len;
    }
    const CT = (() => {
      const t = new Uint8Array(256);
      const U = 1, L = 2, D = 4, S = 8, P = 16, C = 32, X = 64, B = 128;
      for (let c = 0; c < 32; c++) t[c] |= C;
      t[127] |= C;
      for (let c = 48; c <= 57; c++) t[c] |= D | X;
      for (let c = 65; c <= 70; c++) t[c] |= X;
      for (let c = 97; c <= 102; c++) t[c] |= X;
      for (let c = 65; c <= 90; c++) t[c] |= U;
      for (let c = 97; c <= 122; c++) t[c] |= L;
      for (const c of [32, 9, 10, 11, 12, 13]) t[c] |= S;
      t[32] |= B;
      t[9] |= B;
      for (let c = 33; c <= 126; c++) {
        if (!(t[c] & (U | L | D))) t[c] |= P;
      }
      return { t, U, L, D, S, P, C, X, B };
    })();
    const ctFlag = (bit) => (c) => c >= 0 && c <= 255 ? CT.t[c] & bit ? 1 : 0 : 0;
    const isupper = ctFlag(CT.U);
    const islower = ctFlag(CT.L);
    const isdigit = ctFlag(CT.D);
    const isspace = ctFlag(CT.S);
    const ispunct = ctFlag(CT.P);
    const iscntrl = ctFlag(CT.C);
    const isxdigit = ctFlag(CT.X);
    const isblank = ctFlag(CT.B);
    const isalpha = (c) => isupper(c) || islower(c) ? 1 : 0;
    const isalnum = (c) => isalpha(c) || isdigit(c) ? 1 : 0;
    const isprint = (c) => c >= 32 && c <= 126 ? 1 : 0;
    const isgraph = (c) => c >= 33 && c <= 126 ? 1 : 0;
    const tolower = (c) => isupper(c) ? c + 32 : c;
    const toupper = (c) => islower(c) ? c - 32 : c;
    function scanInt(ptr, base) {
      const s = readCString(ptr);
      let i = 0;
      while (i < s.length && " 	\n\v\f\r".includes(s[i])) i++;
      let sign = 1n;
      if (s[i] === "+" || s[i] === "-") {
        if (s[i] === "-") sign = -1n;
        i++;
      }
      let b = base;
      if (b === 0) {
        if (s[i] === "0" && (s[i + 1] === "x" || s[i + 1] === "X")) b = 16;
        else if (s[i] === "0") b = 8;
        else b = 10;
      }
      if (b === 16 && s[i] === "0" && (s[i + 1] === "x" || s[i + 1] === "X")) i += 2;
      const digits = "0123456789abcdefghijklmnopqrstuvwxyz";
      let value = 0n;
      let any = false;
      while (i < s.length) {
        const d = digits.indexOf(s[i].toLowerCase());
        if (d < 0 || d >= b) break;
        value = value * BigInt(b) + BigInt(d);
        i++;
        any = true;
      }
      return { value: sign * value, consumed: any ? i : 0, any };
    }
    function finishEndptr(endptr, ptr, consumed) {
      if (endptr) writeU32(endptr, ptr + consumed);
    }
    const I32_MIN = -2147483648n;
    const I32_MAX = 2147483647n;
    const U32_MAX = 4294967295n;
    function clampBig(v, lo, hi) {
      return v < lo ? lo : v > hi ? hi : v;
    }
    function strtol(ptr, endptr, base) {
      const r = scanInt(ptr, base | 0);
      finishEndptr(endptr, ptr, r.consumed);
      return Number(clampBig(r.value, I32_MIN, I32_MAX));
    }
    function strtoul(ptr, endptr, base) {
      const r = scanInt(ptr, base | 0);
      finishEndptr(endptr, ptr, r.consumed);
      return Number(clampBig(r.value, 0n, U32_MAX)) >>> 0;
    }
    function strtoll(ptr, endptr, base) {
      const r = scanInt(ptr, base | 0);
      finishEndptr(endptr, ptr, r.consumed);
      return r.value;
    }
    function strtoull(ptr, endptr, base) {
      const r = scanInt(ptr, base | 0);
      finishEndptr(endptr, ptr, r.consumed);
      return r.value < 0n ? 0n : r.value;
    }
    function scanFloat(ptr) {
      const s = readCString(ptr);
      const m = /^[\s]*[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?/.exec(s) ?? /^[\s]*[+-]?(inf(inity)?|nan)/i.exec(s);
      if (!m) return { value: 0, consumed: 0 };
      return { value: parseFloat(m[0]), consumed: m[0].length };
    }
    function strtod(ptr, endptr) {
      const r = scanFloat(ptr);
      finishEndptr(endptr, ptr, r.consumed);
      return r.value;
    }
    function strtof(ptr, endptr) {
      return Math.fround(strtod(ptr, endptr));
    }
    function atoi(ptr) {
      return Number(clampBig(scanInt(ptr, 10).value, I32_MIN, I32_MAX));
    }
    function atol(ptr) {
      return atoi(ptr);
    }
    function atoll(ptr) {
      return scanInt(ptr, 10).value;
    }
    function atof(ptr) {
      return scanFloat(ptr).value;
    }
    const abs = (v) => Math.abs(v | 0);
    const labs = (v) => Math.abs(v | 0);
    const llabs = (v) => v < 0n ? -v : v;
    function div(numer, denom) {
      const q = Math.trunc(numer / denom);
      return [q | 0, numer - q * denom | 0];
    }
    const ldiv = div;
    function lldiv(sret, numer, denom) {
      const q = numer / denom;
      const view = dv();
      view.setBigInt64(sret, q, true);
      view.setBigInt64(sret + 8, numer - q * denom, true);
    }
    function comparatorFn(cmpPtr) {
      const table = options.processTable ?? holder?.instance?.exports?.__indirect_function_table;
      if (!table || typeof table.get !== "function") return null;
      const fn = table.get(cmpPtr);
      return typeof fn === "function" ? fn : null;
    }
    function qsort(base, nmemb, size, cmpPtr) {
      const cmp = comparatorFn(cmpPtr);
      if (!cmp || nmemb < 2 || size <= 0) return;
      const order = Array.from({ length: nmemb }, (_, i) => i);
      order.sort((ia, ib) => cmp(base + ia * size, base + ib * size) | 0);
      const items = order.map((i) => readBytes(base + i * size, size));
      for (let i = 0; i < nmemb; i++) writeBytes(base + i * size, items[i]);
    }
    function bsearch(key, base, nmemb, size, cmpPtr) {
      const cmp = comparatorFn(cmpPtr);
      if (!cmp) return 0;
      let lo = 0;
      let hi = nmemb - 1;
      while (lo <= hi) {
        const mid = lo + hi >> 1;
        const r = cmp(key, base + mid * size) | 0;
        if (r === 0) return base + mid * size;
        if (r < 0) hi = mid - 1;
        else lo = mid + 1;
      }
      return 0;
    }
    let randState = 1;
    function srand(seed) {
      randState = seed >>> 0 || 1;
    }
    function rand() {
      randState = Math.imul(randState, 1103515245) + 12345 & 2147483647;
      return randState >> 16 & 32767;
    }
    const atexitHandlers = [];
    function atexit(fnPtr) {
      atexitHandlers.push(fnPtr);
      return 0;
    }
    function exit(code) {
      const table = options.processTable ?? holder?.instance?.exports?.__indirect_function_table;
      if (table && typeof table.get === "function") {
        for (let i = atexitHandlers.length - 1; i >= 0; i--) {
          try {
            const fn = table.get(atexitHandlers[i]);
            if (typeof fn === "function") fn();
          } catch {
          }
        }
      }
      throw new ShimExit(code | 0);
    }
    function abort() {
      throw new ShimExit(134);
    }
    let stdinBuf = null;
    let stdinPos = 0;
    const pushback = [];
    if (options.stdin != null) {
      stdinBuf = typeof options.stdin === "string" ? textEncoder.encode(options.stdin) : options.stdin;
    }
    function stdinPull() {
      if (stdinBuf && stdinPos < stdinBuf.length) return true;
      if (typeof io.in === "function") {
        const chunk = io.in();
        if (chunk == null) return false;
        const b = typeof chunk === "string" ? textEncoder.encode(chunk) : chunk;
        if (!b || b.length === 0) return false;
        stdinBuf = b;
        stdinPos = 0;
        return true;
      }
      return false;
    }
    function stdinRead(n) {
      const parts = [];
      let got = 0;
      while (got < n) {
        if (pushback.length) {
          parts.push(Uint8Array.of(pushback.pop()));
          got++;
          continue;
        }
        if (!stdinPull()) break;
        const take = Math.min(n - got, stdinBuf.length - stdinPos);
        parts.push(stdinBuf.slice(stdinPos, stdinPos + take));
        stdinPos += take;
        got += take;
      }
      const result2 = new Uint8Array(got);
      let at = 0;
      for (const p of parts) {
        result2.set(p, at);
        at += p.length;
      }
      return result2;
    }
    function makeVa(vaPtr) {
      let cur = vaPtr;
      const alignTo = (n) => {
        cur = cur + n - 1 & ~(n - 1);
      };
      return {
        i32() {
          alignTo(4);
          const v = dv().getInt32(cur, true);
          cur += 4;
          return v;
        },
        u32() {
          alignTo(4);
          const v = dv().getUint32(cur, true);
          cur += 4;
          return v;
        },
        i64() {
          alignTo(8);
          const v = dv().getBigInt64(cur, true);
          cur += 8;
          return v;
        },
        u64() {
          alignTo(8);
          const v = dv().getBigUint64(cur, true);
          cur += 8;
          return v;
        },
        f64() {
          alignTo(8);
          const v = dv().getFloat64(cur, true);
          cur += 8;
          return v;
        }
      };
    }
    function padSpaces(s, width, left) {
      if (s.length >= width) return s;
      const p = " ".repeat(width - s.length);
      return left ? s + p : p + s;
    }
    function fmtInteger(digits, sign, prefix, flags, width, precision) {
      let body = digits;
      if (precision >= 0) body = body.padStart(precision, "0");
      const head = sign + prefix;
      if (flags.includes("0") && !flags.includes("-") && precision < 0) {
        const total = head.length + body.length;
        if (total < width) body = "0".repeat(width - total) + body;
        return head + body;
      }
      return padSpaces(head + body, width, flags.includes("-"));
    }
    function fmtFloatNumber(body, flags, width) {
      let sign = "";
      let rest = body;
      if (rest.startsWith("-")) {
        sign = "-";
        rest = rest.slice(1);
      } else if (flags.includes("+")) {
        sign = "+";
      } else if (flags.includes(" ")) {
        sign = " ";
      }
      const special = /^(inf|nan)/i.test(rest);
      if (flags.includes("0") && !flags.includes("-") && !special) {
        const total = sign.length + rest.length;
        if (total < width) rest = "0".repeat(width - total) + rest;
        return sign + rest;
      }
      return padSpaces(sign + rest, width, flags.includes("-"));
    }
    function expParts(s) {
      const [mant, exp] = s.split("e");
      const e = parseInt(exp, 10);
      return [mant, (e < 0 ? "-" : "+") + String(Math.abs(e)).padStart(2, "0")];
    }
    function fmtE(v, precision, upper) {
      if (Number.isNaN(v)) return upper ? "NAN" : "nan";
      if (!Number.isFinite(v)) return (v > 0 ? "" : "-") + (upper ? "INF" : "inf");
      const [mant, e] = expParts(v.toExponential(precision));
      return mant + (upper ? "E" : "e") + e;
    }
    function fmtF(v, precision, upper) {
      if (Number.isNaN(v)) return upper ? "NAN" : "nan";
      if (!Number.isFinite(v)) return (v > 0 ? "" : "-") + (upper ? "INF" : "inf");
      return v.toFixed(precision);
    }
    function fmtG(v, precision, upper, alt) {
      if (Number.isNaN(v) || !Number.isFinite(v)) return fmtF(v, 0, upper);
      const p = precision <= 0 ? 1 : precision;
      let s = v.toPrecision(p);
      if (!alt) {
        const strip = (m) => m.includes(".") ? m.replace(/0+$/, "").replace(/\.$/, "") : m;
        if (s.includes("e")) {
          const [m, e] = s.split("e");
          s = strip(m) + "e" + e;
        } else {
          s = strip(s);
        }
        s = s.replace(/e([+-])(\d)$/, "e$10$2");
      }
      return upper ? s.toUpperCase() : s;
    }
    function convert(conv, { flags, width, precision, length, va }, outLen) {
      switch (conv) {
        case "d":
        case "i": {
          let sign = "";
          let digits;
          if (length === "ll") {
            const v = va.i64();
            if (v < 0n) {
              sign = "-";
              digits = (-v).toString(10);
            } else digits = v.toString(10);
            if (v === 0n && precision === 0) digits = "";
          } else {
            let v = va.i32();
            if (length === "hh") v = v << 24 >> 24;
            else if (length === "h") v = v << 16 >> 16;
            if (v < 0) {
              sign = "-";
              digits = String(-v);
            } else digits = String(v);
            if (v === 0 && precision === 0) digits = "";
          }
          if (!sign && flags.includes("+")) sign = "+";
          else if (!sign && flags.includes(" ")) sign = " ";
          return fmtInteger(digits, sign, "", flags, width, precision);
        }
        case "u":
        case "x":
        case "X":
        case "o": {
          const radix = conv === "u" ? 10 : conv === "o" ? 8 : 16;
          let digits;
          let isZero;
          if (length === "ll") {
            const v = va.u64();
            isZero = v === 0n;
            digits = v.toString(radix);
            if (isZero && precision === 0) digits = "";
          } else {
            let v = va.u32();
            if (length === "hh") v &= 255;
            else if (length === "h") v &= 65535;
            isZero = v === 0;
            digits = v.toString(radix);
            if (isZero && precision === 0) digits = "";
          }
          if (conv === "X") digits = digits.toUpperCase();
          let prefix = "";
          if (flags.includes("#") && conv !== "u") {
            if (conv === "o") {
              if (!digits.startsWith("0")) prefix = "0";
            } else if (!isZero) {
              prefix = conv === "X" ? "0X" : "0x";
            }
          }
          return fmtInteger(digits, "", prefix, flags, width, precision);
        }
        case "c": {
          const ch = String.fromCharCode(va.i32() & 255);
          return padSpaces(ch, width, flags.includes("-"));
        }
        case "s": {
          const ptr = va.u32();
          let s = ptr ? readCString(ptr) : "(null)";
          if (precision >= 0) s = s.slice(0, precision);
          return padSpaces(s, width, flags.includes("-"));
        }
        case "p": {
          const ptr = va.u32();
          return padSpaces("0x" + ptr.toString(16), width, flags.includes("-"));
        }
        case "f":
        case "F":
          return fmtFloatNumber(
            fmtF(va.f64(), precision < 0 ? 6 : precision, conv === "F"),
            flags,
            width
          );
        case "e":
        case "E":
          return fmtFloatNumber(
            fmtE(va.f64(), precision < 0 ? 6 : precision, conv === "E"),
            flags,
            width
          );
        case "g":
        case "G":
          return fmtFloatNumber(
            fmtG(va.f64(), precision < 0 ? 6 : precision, conv === "G", flags.includes("#")),
            flags,
            width
          );
        case "a":
        case "A": {
          const v = va.f64();
          return fmtFloatNumber(String(v), flags, width);
        }
        case "n": {
          const ptr = va.u32();
          if (ptr) {
            if (length === "ll") dv().setBigInt64(ptr, BigInt(outLen), true);
            else dv().setInt32(ptr, outLen, true);
          }
          return "";
        }
        default:
          return "%" + conv;
      }
    }
    function formatString(fmtPtr, vaPtr) {
      const fmt = readCString(fmtPtr);
      const va = makeVa(vaPtr);
      let out = "";
      let i = 0;
      while (i < fmt.length) {
        if (fmt[i] !== "%") {
          out += fmt[i++];
          continue;
        }
        i++;
        if (fmt[i] === "%") {
          out += "%";
          i++;
          continue;
        }
        let flags = "";
        while (i < fmt.length && "-+ #0".includes(fmt[i])) flags += fmt[i++];
        let width = 0;
        if (fmt[i] === "*") {
          width = va.i32();
          i++;
          if (width < 0) {
            flags += "-";
            width = -width;
          }
        } else {
          while (i < fmt.length && fmt[i] >= "0" && fmt[i] <= "9") {
            width = width * 10 + (fmt.charCodeAt(i++) - 48);
          }
        }
        let precision = -1;
        if (fmt[i] === ".") {
          i++;
          if (fmt[i] === "*") {
            precision = va.i32();
            i++;
          } else {
            precision = 0;
            while (i < fmt.length && fmt[i] >= "0" && fmt[i] <= "9") {
              precision = precision * 10 + (fmt.charCodeAt(i++) - 48);
            }
          }
          if (precision < 0) precision = -1;
        }
        let length = "";
        if (fmt.startsWith("hh", i)) {
          length = "hh";
          i += 2;
        } else if (fmt.startsWith("ll", i)) {
          length = "ll";
          i += 2;
        } else if (i < fmt.length && "hlzjtL".includes(fmt[i])) {
          length = fmt[i++];
        }
        const conv = fmt[i++] ?? "";
        out += convert(conv, { flags, width, precision, length, va }, out.length);
      }
      return out;
    }
    function emitText(text, toErr) {
      const bytes = textEncoder.encode(text);
      (toErr ? emitErr : emitOut)(bytes);
      return bytes.length;
    }
    function printf(fmt, va) {
      return emitText(formatString(fmt, va), false);
    }
    function fprintf(stream, fmt, va) {
      return streamWriteText(stream, formatString(fmt, va));
    }
    function sprintf(dest, fmt, va) {
      const bytes = textEncoder.encode(formatString(fmt, va));
      return writeCStringBytes(dest, bytes);
    }
    function snprintf(dest, size, fmt, va) {
      const bytes = textEncoder.encode(formatString(fmt, va));
      if (size > 0) {
        const n = Math.min(bytes.length, size - 1);
        writeBytes(dest, bytes.subarray(0, n));
        u8()[dest + n] = 0;
      }
      return bytes.length;
    }
    let stdinEof = false;
    let fileStreamOps = null;
    const fileShims = typeof options.fileShimsFactory === "function" ? options.fileShimsFactory({
      u8,
      dv,
      readU32,
      writeU32,
      readBytes,
      writeBytes,
      readCString,
      writeCStringBytes,
      setErrno,
      ERRNO,
      malloc,
      free,
      rawMalloc,
      fileSystem: options.fileSystem,
      isStdinEof: () => stdinEof,
      setStdinEof: (v) => {
        stdinEof = v;
      }
    }) : null;
    if (fileShims) fileStreamOps = fileShims.streamOps;
    function streamGetByte(handle) {
      if (handle === 0) {
        const data = stdinRead(1);
        if (!data.length) stdinEof = true;
        return data.length ? data[0] : -1;
      }
      return fileStreamOps ? fileStreamOps.getByte(handle) : -1;
    }
    function streamUnget(handle, c) {
      if (handle === 0) {
        pushback.push(c & 255);
        stdinEof = false;
        return;
      }
      if (fileStreamOps) fileStreamOps.unget(handle, c);
    }
    function streamRead(handle, n) {
      if (handle === 0) {
        const data = stdinRead(n);
        if (data.length < n) stdinEof = true;
        return data;
      }
      return fileStreamOps ? fileStreamOps.read(handle, n) : new Uint8Array(0);
    }
    function streamWrite(handle, bytes) {
      if (handle === 1) {
        emitOut(bytes);
        return bytes.length;
      }
      if (handle === 2) {
        emitErr(bytes);
        return bytes.length;
      }
      return fileStreamOps ? fileStreamOps.write(handle, bytes) : 0;
    }
    function streamWriteText(handle, text) {
      return streamWrite(handle, textEncoder.encode(text));
    }
    function feof(handle) {
      return handle === 0 && stdinEof ? 1 : 0;
    }
    function ferror(_handle) {
      return 0;
    }
    function clearerr(handle) {
      if (handle === 0) stdinEof = false;
    }
    function fflush(_handle) {
      return 0;
    }
    function puts(ptr) {
      return streamWriteText(1, readCString(ptr) + "\n") >= 0 ? 0 : -1;
    }
    function putchar(c) {
      streamWrite(1, Uint8Array.of(c & 255));
      return c;
    }
    function fputs(ptr, stream) {
      const bytes = textEncoder.encode(readCString(ptr));
      return streamWrite(stream, bytes) === bytes.length ? 0 : -1;
    }
    function putc(c, stream) {
      return streamWrite(stream, Uint8Array.of(c & 255)) === 1 ? c : -1;
    }
    function fwrite(ptr, size, nmemb, stream) {
      const total = size * nmemb;
      if (total === 0) return 0;
      const written = streamWrite(stream, readBytes(ptr, total));
      return Math.floor(written / size);
    }
    function fread(ptr, size, nmemb, stream) {
      if (size === 0 || nmemb === 0) return 0;
      const data = streamRead(stream, size * nmemb);
      if (data.length) writeBytes(ptr, data);
      return Math.floor(data.length / size);
    }
    function fgetc(stream) {
      return streamGetByte(stream);
    }
    function ungetc(c, stream) {
      if (c < 0) return -1;
      streamUnget(stream, c);
      return c;
    }
    function fgets(s, size, stream) {
      if (size <= 0) return 0;
      if (size === 1) {
        u8()[s] = 0;
        return s;
      }
      const bytes = [];
      while (bytes.length < size - 1) {
        const c = streamGetByte(stream);
        if (c < 0) break;
        bytes.push(c);
        if (c === 10) break;
      }
      if (bytes.length === 0) return 0;
      writeBytes(s, Uint8Array.from(bytes));
      u8()[s + bytes.length] = 0;
      return s;
    }
    function __assert_fail(assertion, file, line) {
      streamWriteText(2, `assertion failed: ${readCString(assertion)} (${readCString(file)}:${line | 0})
`);
      abort();
    }
    function setvbuf(stream, buf, mode, size) {
      if (stream >= 0 && stream <= 2) return 0;
      if (fileStreamOps && fileStreamOps.noteBuffer(stream, buf, mode, size)) {
        return 0;
      }
      setErrno(ERRNO.EBADF);
      return -1;
    }
    function setbuf(stream, buf) {
      return setvbuf(stream, buf, buf ? 0 : 2, buf ? 1024 : 0);
    }
    function __errno_location() {
      if (!errnoState.cell) {
        errnoState.cell = rawMalloc(4);
        if (errnoState.cell) writeU32(errnoState.cell, errnoState.value);
      }
      return errnoState.cell;
    }
    function perror(sPtr) {
      const prefix = sPtr ? readCString(sPtr) : "";
      if (errnoState.cell) errnoState.value = readU32(errnoState.cell);
      const text = (prefix ? `${prefix}: ` : "") + strerrorText(errnoState.value) + "\n";
      streamWriteText(2, text);
    }
    function __h_errno_location() {
      if (!hErrnoState.cell) {
        hErrnoState.cell = rawMalloc(4);
        if (hErrnoState.cell) writeU32(hErrnoState.cell, hErrnoState.value);
      }
      return hErrnoState.cell;
    }
    function herror(sPtr) {
      const prefix = sPtr ? readCString(sPtr) : "";
      if (hErrnoState.cell) hErrnoState.value = readU32(hErrnoState.cell);
      const text = (prefix ? `${prefix}: ` : "") + hstrerrorText(hErrnoState.value) + "\n";
      streamWriteText(2, text);
    }
    function scanFrom(getByte, putBack, fmtPtr, vaPtr) {
      const fmt = readCString(fmtPtr);
      const va = makeVa(vaPtr);
      let assigned = 0;
      let consumed = 0;
      let inputEof = false;
      const held = [];
      const rd = () => {
        if (held.length) {
          consumed++;
          return held.pop();
        }
        const c = getByte();
        if (c < 0) inputEof = true;
        else consumed++;
        return c;
      };
      const un = (c) => {
        if (c >= 0) {
          held.push(c);
          consumed--;
        }
      };
      const pk = () => {
        const c = rd();
        if (c >= 0) un(c);
        return c;
      };
      const isWs = (c) => c === 32 || c >= 9 && c <= 13;
      const skipWs = () => {
        for (; ; ) {
          const c = rd();
          if (c < 0) return false;
          if (!isWs(c)) {
            un(c);
            return true;
          }
        }
      };
      const DIGITS = "0123456789abcdefghijklmnopqrstuvwxyz";
      function scanIntToken(conv, width) {
        let text = "";
        const room = () => width < 0 || text.length < width;
        if (room()) {
          const c = pk();
          if (c === 43 || c === 45) text += String.fromCharCode(rd());
        }
        let radix = conv === "x" || conv === "X" ? 16 : conv === "o" ? 8 : conv === "i" ? 0 : 10;
        if ((conv === "x" || conv === "X" || conv === "i") && room()) {
          const a = pk();
          if (a === 48) {
            rd();
            text += "0";
            const b = room() ? pk() : -1;
            if (b === 120 || b === 88) {
              rd();
              const d = pk();
              if (d >= 0 && DIGITS.indexOf(String.fromCharCode(d).toLowerCase()) < 16 && DIGITS.indexOf(String.fromCharCode(d).toLowerCase()) >= 0) {
                text += "x";
                radix = 16;
              } else {
                un(b);
              }
            }
          }
        }
        if (radix === 0) {
          radix = text.includes("x") ? 16 : text.replace(/^[+-]/, "").startsWith("0") ? 8 : 10;
        }
        let digits = 0;
        while (room()) {
          const c = pk();
          if (c < 0) break;
          const d = DIGITS.indexOf(String.fromCharCode(c).toLowerCase());
          if (d < 0 || d >= radix) break;
          text += String.fromCharCode(rd());
          digits++;
        }
        const digitText = text.replace(/^[+-]/, "").replace(/^0[xX]/, "");
        if (digitText.length === 0) {
          for (let i2 = text.length - 1; i2 >= 0; i2--) un(text.charCodeAt(i2));
          return { fail: inputEof && text.length === 0 ? "input" : "match" };
        }
        let v = 0n;
        const br = BigInt(radix);
        for (const ch of digitText) {
          v = v * br + BigInt(DIGITS.indexOf(ch.toLowerCase()));
        }
        if (text.startsWith("-")) v = -v;
        return { value: v };
      }
      function scanFloatToken(width) {
        let text = "";
        const room = () => width < 0 || text.length < width;
        if (room()) {
          const c = pk();
          if (c === 43 || c === 45) text += String.fromCharCode(rd());
        }
        const word = (w) => {
          const base = text;
          let t = text;
          for (const ch of w) {
            if (!room()) return false;
            const c = pk();
            if (c < 0 || String.fromCharCode(c).toLowerCase() !== ch) {
              for (let i2 = t.length - 1; i2 >= base.length; i2--) un(t.charCodeAt(i2));
              return false;
            }
            t += String.fromCharCode(rd());
          }
          text = t;
          return true;
        };
        if (word("inf")) {
          if (!word("inity")) {
          }
          return { value: text.startsWith("-") ? -Infinity : Infinity };
        }
        if (word("nan")) return { value: NaN };
        let sawDigit = false;
        let sawDot = false;
        while (room()) {
          const c = pk();
          if (c < 0) break;
          if (c >= 48 && c <= 57) {
            text += String.fromCharCode(rd());
            sawDigit = true;
          } else if (c === 46 && !sawDot) {
            text += String.fromCharCode(rd());
            sawDot = true;
          } else break;
        }
        if (!sawDigit) {
          for (let i2 = text.length - 1; i2 >= 0; i2--) un(text.charCodeAt(i2));
          return { fail: inputEof && text.length === 0 ? "input" : "match" };
        }
        if (room()) {
          const c = pk();
          if (c === 101 || c === 69) {
            rd();
            let exp = "e";
            if (room()) {
              const s = pk();
              if (s === 43 || s === 45) exp += String.fromCharCode(rd());
            }
            let expDigits = "";
            while (room()) {
              const d = pk();
              if (d < 48 || d > 57) break;
              expDigits += String.fromCharCode(rd());
            }
            if (expDigits) text += exp + expDigits;
            else {
              const tail = exp.slice(1);
              for (let i2 = tail.length - 1; i2 >= 0; i2--) un(tail.charCodeAt(i2));
              un(c);
            }
          }
        }
        return { value: parseFloat(text) };
      }
      function storeInt(ptr, value, length) {
        if (length === "ll" || length === "j") {
          dv().setBigInt64(ptr, value, true);
        } else if (length === "hh") {
          u8()[ptr] = Number(value & 0xffn);
        } else if (length === "h") {
          dv().setInt16(ptr, Number(BigInt.asIntN(16, value)), true);
        } else {
          dv().setInt32(ptr, Number(BigInt.asIntN(32, value)), true);
        }
      }
      let result2 = null;
      let i = 0;
      while (i < fmt.length && result2 === null) {
        const fc = fmt[i];
        if (isWs(fc.charCodeAt(0))) {
          while (i < fmt.length && isWs(fmt.charCodeAt(i))) i++;
          if (!skipWs()) {
            result2 = assigned > 0 ? assigned : -1;
          }
          continue;
        }
        if (fc !== "%") {
          const c = rd();
          if (c < 0) result2 = assigned > 0 ? assigned : -1;
          else if (c !== fc.charCodeAt(0)) {
            un(c);
            result2 = assigned;
          }
          i++;
          continue;
        }
        i++;
        if (fmt[i] === "%") {
          const c = rd();
          if (c < 0) result2 = assigned > 0 ? assigned : -1;
          else if (c !== 37) {
            un(c);
            result2 = assigned;
          }
          i++;
          continue;
        }
        let suppress = false;
        if (fmt[i] === "*") {
          suppress = true;
          i++;
        }
        let width = -1;
        if (i < fmt.length && fmt[i] >= "0" && fmt[i] <= "9") {
          width = 0;
          while (i < fmt.length && fmt[i] >= "0" && fmt[i] <= "9") {
            width = width * 10 + (fmt.charCodeAt(i++) - 48);
          }
        }
        let length = "";
        if (fmt.startsWith("hh", i)) {
          length = "hh";
          i += 2;
        } else if (fmt.startsWith("ll", i)) {
          length = "ll";
          i += 2;
        } else if (i < fmt.length && "hlzjtL".includes(fmt[i])) length = fmt[i++];
        const conv = fmt[i++] ?? "";
        const argPtr = suppress || conv === "%" ? 0 : va.i32();
        const fail = (kind) => {
          result2 = kind === "input" && assigned === 0 ? -1 : assigned;
        };
        switch (conv) {
          case "d":
          case "i":
          case "u":
          case "x":
          case "X":
          case "o": {
            if (!skipWs()) {
              fail("input");
              break;
            }
            const r = scanIntToken(conv === "d" || conv === "u" ? "d" : conv, width);
            if (r.fail) {
              fail(r.fail);
              break;
            }
            if (!suppress) {
              storeInt(argPtr, r.value, length);
              assigned++;
            }
            break;
          }
          case "f":
          case "e":
          case "E":
          case "g":
          case "G":
          case "a":
          case "A": {
            if (!skipWs()) {
              fail("input");
              break;
            }
            const r = scanFloatToken(width);
            if (r.fail) {
              fail(r.fail);
              break;
            }
            if (!suppress) {
              if (length === "l" || length === "L") {
                dv().setFloat64(argPtr, r.value, true);
              } else {
                dv().setFloat32(argPtr, Math.fround(r.value), true);
              }
              assigned++;
            }
            break;
          }
          case "c": {
            const want = width < 0 ? 1 : width;
            const bytes = [];
            while (bytes.length < want) {
              const c = rd();
              if (c < 0) break;
              bytes.push(c);
            }
            if (bytes.length === 0) {
              fail("input");
              break;
            }
            if (!suppress) {
              writeBytes(argPtr, Uint8Array.from(bytes));
              assigned++;
            }
            break;
          }
          case "s": {
            if (!skipWs()) {
              fail("input");
              break;
            }
            const bytes = [];
            while (width < 0 || bytes.length < width) {
              const c = pk();
              if (c < 0 || isWs(c)) break;
              bytes.push(rd());
            }
            if (bytes.length === 0) {
              fail(inputEof ? "input" : "match");
              break;
            }
            if (!suppress) {
              writeBytes(argPtr, Uint8Array.from(bytes));
              u8()[argPtr + bytes.length] = 0;
              assigned++;
            }
            break;
          }
          case "[": {
            let negate = false;
            if (fmt[i] === "^") {
              negate = true;
              i++;
            }
            const set = /* @__PURE__ */ new Set();
            let first = true;
            while (i < fmt.length && (fmt[i] !== "]" || first)) {
              first = false;
              if (fmt[i + 1] === "-" && fmt[i + 2] !== void 0 && fmt[i + 2] !== "]") {
                const lo = fmt.charCodeAt(i);
                const hi = fmt.charCodeAt(i + 2);
                for (let c = lo; c <= hi; c++) set.add(c);
                i += 3;
              } else {
                set.add(fmt.charCodeAt(i));
                i++;
              }
            }
            i++;
            const bytes = [];
            while (width < 0 || bytes.length < width) {
              const c = pk();
              if (c < 0) break;
              if (set.has(c) === negate) break;
              bytes.push(rd());
            }
            if (bytes.length === 0) {
              fail(inputEof ? "input" : "match");
              break;
            }
            if (!suppress) {
              writeBytes(argPtr, Uint8Array.from(bytes));
              u8()[argPtr + bytes.length] = 0;
              assigned++;
            }
            break;
          }
          case "p": {
            if (!skipWs()) {
              fail("input");
              break;
            }
            const r = scanIntToken("x", width);
            if (r.fail) {
              fail(r.fail);
              break;
            }
            if (!suppress) {
              dv().setInt32(argPtr, Number(BigInt.asIntN(32, r.value)), true);
              assigned++;
            }
            break;
          }
          case "n": {
            if (!suppress) storeInt(argPtr, BigInt(consumed), length);
            break;
          }
          default:
            result2 = assigned;
            break;
        }
      }
      for (let k = 0; k < held.length; k++) putBack(held[k]);
      return result2 === null ? assigned : result2;
    }
    function scanf(fmt, va) {
      return scanFrom(() => streamGetByte(0), (c) => streamUnget(0, c), fmt, va);
    }
    function fscanf(stream, fmt, va) {
      return scanFrom(
        () => streamGetByte(stream),
        (c) => streamUnget(stream, c),
        fmt,
        va
      );
    }
    function sscanf(str, fmt, va) {
      let idx = 0;
      const get = () => {
        const c = u8()[str + idx];
        if (c === 0) return -1;
        idx++;
        return c;
      };
      return scanFrom(get, () => {
      }, fmt, va);
    }
    const f64view = new DataView(new ArrayBuffer(8));
    const f64Bits = (x) => {
      f64view.setFloat64(0, x, true);
      return f64view.getBigUint64(0, true);
    };
    const bitsToF64 = (b) => {
      f64view.setBigUint64(0, b, true);
      return f64view.getFloat64(0, true);
    };
    const f32Bits = (x) => {
      f64view.setFloat32(0, x, true);
      return f64view.getUint32(0, true);
    };
    const bitsToF32 = (b) => {
      f64view.setUint32(0, b >>> 0, true);
      return f64view.getFloat32(0, true);
    };
    const F64_SIGN = 1n << 63n;
    const F64_FRAC = (1n << 52n) - 1n;
    function decomposeF64(x) {
      const bits = f64Bits(x);
      const neg = (bits & F64_SIGN) !== 0n;
      const be = Number(bits >> 52n & 0x7ffn);
      const frac = bits & F64_FRAC;
      if (be !== 0) return { neg, sig: frac | 1n << 52n, exp: be - 1075 };
      if (frac === 0n) return { neg, sig: 0n, exp: 0 };
      let sig = frac;
      let shift = 0;
      while ((sig & 1n << 52n) === 0n) {
        sig <<= 1n;
        shift++;
      }
      return { neg, sig, exp: -1074 - shift };
    }
    function composeF64(neg, sig, exp) {
      if (sig === 0n) return neg ? -0 : 0;
      let bits = sig.toString(2).length;
      if (bits > 53) {
        const drop = BigInt(bits - 53);
        const dropped = sig & (1n << drop) - 1n;
        const half = 1n << drop - 1n;
        sig >>= drop;
        exp += bits - 53;
        if (dropped > half || dropped === half && (sig & 1n) === 1n) {
          sig += 1n;
          if (sig === 1n << 53n) {
            sig >>= 1n;
            exp += 1;
          }
        }
        bits = 53;
      }
      const topExp = exp + bits - 1;
      if (topExp > 1023) return neg ? -Infinity : Infinity;
      const sign = neg ? F64_SIGN : 0n;
      if (topExp >= -1022) {
        const s = sig << BigInt(53 - bits);
        return bitsToF64(sign | BigInt(topExp + 1023) << 52n | s & F64_FRAC);
      }
      const sh = exp + 1074;
      let units;
      if (sh >= 0) {
        units = sig << BigInt(sh);
      } else if (-sh > bits) {
        units = 0n;
      } else {
        const drop = BigInt(-sh);
        const dropped = sig & (1n << drop) - 1n;
        const half = 1n << drop - 1n;
        units = sig >> drop;
        if (dropped > half || dropped === half && (units & 1n) === 1n) units += 1n;
      }
      return bitsToF64(sign | units);
    }
    function composeF32(neg, sig, exp) {
      if (sig === 0n) return neg ? -0 : 0;
      let bits = sig.toString(2).length;
      if (bits > 24) {
        const drop = BigInt(bits - 24);
        const dropped = sig & (1n << drop) - 1n;
        const half = 1n << drop - 1n;
        sig >>= drop;
        exp += bits - 24;
        if (dropped > half || dropped === half && (sig & 1n) === 1n) {
          sig += 1n;
          if (sig === 1n << 24n) {
            sig >>= 1n;
            exp += 1;
          }
        }
        bits = 24;
      }
      const topExp = exp + bits - 1;
      if (topExp > 127) return neg ? -Infinity : Infinity;
      const sign = neg ? 2147483648 : 0;
      if (topExp >= -126) {
        const s = Number(sig << BigInt(24 - bits));
        return bitsToF32((sign | topExp + 127 << 23 | s & 8388607) >>> 0);
      }
      const sh = exp + 149;
      let units;
      if (sh >= 0) {
        units = sig << BigInt(sh);
      } else if (-sh > bits) {
        units = 0n;
      } else {
        const drop = BigInt(-sh);
        const dropped = sig & (1n << drop) - 1n;
        const half = 1n << drop - 1n;
        units = sig >> drop;
        if (dropped > half || dropped === half && (units & 1n) === 1n) units += 1n;
      }
      return bitsToF32((sign | Number(units)) >>> 0);
    }
    function frexpCore(x) {
      if (x === 0 || !Number.isFinite(x)) return [x, 0];
      const d = decomposeF64(x);
      const m = (d.neg ? -1 : 1) * Number(d.sig) * 2 ** -53;
      return [m, d.exp + 53];
    }
    function frexp(x, eptr) {
      const [m, e] = frexpCore(x);
      dv().setInt32(eptr, e, true);
      return m;
    }
    function frexpf(x, eptr) {
      const [m, e] = frexpCore(x);
      dv().setInt32(eptr, e, true);
      return Math.fround(m);
    }
    function ilogbImpl(x) {
      if (Number.isNaN(x)) return 2147483647;
      if (x === 0) return -2147483647 - 1;
      if (!Number.isFinite(x)) return 2147483647;
      return decomposeF64(x).exp + 52;
    }
    function logbImpl(x) {
      if (Number.isNaN(x)) return NaN;
      if (x === 0) return -Infinity;
      if (!Number.isFinite(x)) return Infinity;
      return ilogbImpl(x);
    }
    function scalbnImpl(x, n) {
      if (x === 0 || !Number.isFinite(x) || n === 0) return x;
      const d = decomposeF64(x);
      return composeF64(d.neg, d.sig, d.exp + n);
    }
    function exp2Impl(x) {
      if (Number.isInteger(x) && x >= -1074 && x <= 1023) {
        if (x >= -1022) return bitsToF64(BigInt(x + 1023) << 52n);
        return bitsToF64(1n << BigInt(x + 1074));
      }
      return Math.pow(2, x);
    }
    function powImpl(x, y) {
      if (y === 0) return 1;
      if (x === 1) return 1;
      if (x === -1 && !Number.isFinite(y) && !Number.isNaN(y)) return 1;
      return Math.pow(x, y);
    }
    const TWO_POW_52 = 4503599627370496;
    function rintImpl(x) {
      if (!Number.isFinite(x) || x === 0) return x;
      const ax = Math.abs(x);
      if (ax >= TWO_POW_52) return x;
      const r = ax + TWO_POW_52 - TWO_POW_52;
      return x < 0 ? -r : r;
    }
    function roundImpl(x) {
      if (!Number.isFinite(x) || x === 0) return x;
      const r = Math.round(Math.abs(x));
      return x < 0 ? -r : r;
    }
    function toLongSat(x) {
      if (Number.isNaN(x)) return 0;
      if (x >= 2147483648) return 2147483647;
      if (x < -2147483648) return -2147483647 - 1;
      return x | 0;
    }
    function toLLongSat(x) {
      if (Number.isNaN(x)) return 0n;
      if (x >= 9223372036854776e3) return 9223372036854775807n;
      if (x < -9223372036854776e3) return -9223372036854775808n;
      return BigInt(x);
    }
    function modfCore(x) {
      if (Number.isNaN(x)) return [NaN, NaN];
      if (!Number.isFinite(x)) return [x < 0 ? -0 : 0, x];
      if (x === 0) return [x, x];
      const ip = Math.trunc(x);
      return [x - ip, ip];
    }
    function modf(x, iptr) {
      const [frac, ip] = modfCore(x);
      dv().setFloat64(iptr, ip, true);
      return frac;
    }
    function modff(x, iptr) {
      const [frac, ip] = modfCore(x);
      dv().setFloat32(iptr, Math.fround(ip), true);
      return Math.fround(frac);
    }
    function remainderCore(x, y) {
      const dx = decomposeF64(x);
      const dy = decomposeF64(y);
      const e = Math.min(dx.exp, dy.exp);
      const X = dx.sig << BigInt(dx.exp - e);
      const Y = dy.sig << BigInt(dy.exp - e);
      let q = X / Y;
      const rem = X % Y;
      const twice = rem * 2n;
      if (twice > Y || twice === Y && (q & 1n) === 1n) q += 1n;
      const rInt = X - q * Y;
      const r = composeF64(dx.neg !== rInt < 0n, rInt < 0n ? -rInt : rInt, e);
      return [r, dx.neg !== dy.neg ? -q : q];
    }
    function remainderImpl(x, y) {
      if (Number.isNaN(x) || Number.isNaN(y)) return NaN;
      if (!Number.isFinite(x) || y === 0) return NaN;
      if (!Number.isFinite(y) || x === 0) return x;
      return remainderCore(x, y)[0];
    }
    function remquoImpl(x, y, qptr) {
      if (Number.isNaN(x) || Number.isNaN(y) || !Number.isFinite(x) || y === 0) return NaN;
      if (!Number.isFinite(y) || x === 0) {
        dv().setInt32(qptr, 0, true);
        return x;
      }
      const [r, n] = remainderCore(x, y);
      dv().setInt32(qptr, Number(BigInt.asIntN(32, n)), true);
      return r;
    }
    function remquofImpl(x, y, qptr) {
      return Math.fround(remquoImpl(x, y, qptr));
    }
    function nextafterImpl(x, y) {
      if (Number.isNaN(x) || Number.isNaN(y)) return NaN;
      if (x === y) return y;
      if (x === 0) return bitsToF64(f64Bits(y) & F64_SIGN | 1n);
      let b = f64Bits(x);
      const up = y > x;
      if ((b & F64_SIGN) === 0n) b += up ? 1n : -1n;
      else b += up ? -1n : 1n;
      return bitsToF64(b);
    }
    function nextafterfImpl(x, y) {
      if (Number.isNaN(x) || Number.isNaN(y)) return NaN;
      if (x === y) return Math.fround(y);
      if (x === 0) return bitsToF32((f32Bits(y) & 2147483648 | 1) >>> 0);
      let b = f32Bits(x);
      const up = y > x;
      if ((b & 2147483648) === 0) b += up ? 1 : -1;
      else b += up ? -1 : 1;
      return bitsToF32(b >>> 0);
    }
    function copysignImpl(x, y) {
      return bitsToF64(f64Bits(x) & ~F64_SIGN | f64Bits(y) & F64_SIGN);
    }
    function copysignfImpl(x, y) {
      return bitsToF32((f32Bits(x) & 2147483647 | f32Bits(y) & 2147483648) >>> 0);
    }
    function fmaxImpl(a, b) {
      if (Number.isNaN(a)) return b;
      if (Number.isNaN(b)) return a;
      return Math.max(a, b);
    }
    function fminImpl(a, b) {
      if (Number.isNaN(a)) return b;
      if (Number.isNaN(b)) return a;
      return Math.min(a, b);
    }
    function fdimImpl(a, b) {
      if (Number.isNaN(a) || Number.isNaN(b)) return NaN;
      return a > b ? a - b : 0;
    }
    function fmaExact(x, y, z, decompose, compose) {
      const dx = decompose(x);
      const dy = decompose(y);
      const dz = decompose(z);
      const pSig = dx.sig * dy.sig;
      const pExp = dx.exp + dy.exp;
      const e = Math.min(pExp, dz.exp);
      let total = pSig << BigInt(pExp - e);
      if (dx.neg !== dy.neg) total = -total;
      let zTerm = dz.sig << BigInt(dz.exp - e);
      if (dz.neg) zTerm = -zTerm;
      total += zTerm;
      const neg = total < 0n;
      return compose(neg, neg ? -total : total, e);
    }
    function fmaImpl(x, y, z) {
      if (Number.isNaN(x) || Number.isNaN(y) || Number.isNaN(z)) return NaN;
      if (!Number.isFinite(x) || !Number.isFinite(y)) {
        const p = x * y;
        return Number.isNaN(p) ? NaN : p + z;
      }
      if (!Number.isFinite(z)) return z;
      if (x === 0 || y === 0) return x * y + z;
      if (z === 0) return x * y;
      return fmaExact(x, y, z, decomposeF64, composeF64);
    }
    function decomposeF32(x) {
      const bits = f32Bits(x);
      const neg = (bits & 2147483648) !== 0;
      const be = bits >> 23 & 255;
      const frac = BigInt(bits & 8388607);
      if (be !== 0) return { neg, sig: frac | 1n << 23n, exp: be - 150 };
      if (frac === 0n) return { neg, sig: 0n, exp: 0 };
      let sig = frac;
      let shift = 0;
      while ((sig & 1n << 23n) === 0n) {
        sig <<= 1n;
        shift++;
      }
      return { neg, sig, exp: -149 - shift };
    }
    function fmafImpl(x, y, z) {
      if (Number.isNaN(x) || Number.isNaN(y) || Number.isNaN(z)) return NaN;
      if (!Number.isFinite(x) || !Number.isFinite(y)) {
        const p = x * y;
        return Number.isNaN(p) ? NaN : Math.fround(p + z);
      }
      if (!Number.isFinite(z)) return Math.fround(z);
      if (x === 0 || y === 0) return Math.fround(x * y + z);
      if (z === 0) return Math.fround(x * y);
      return fmaExact(x, y, z, decomposeF32, composeF32);
    }
    const SQRT_PI = 1.772453850905516;
    function erfSeries(ax) {
      const z = ax * ax;
      let term = 1;
      let sum = 1;
      for (let k = 0; k < 300; k++) {
        term *= 2 * z / (2 * k + 3);
        sum += term;
        if (term < sum * 1e-18) break;
      }
      return 2 * ax / SQRT_PI * Math.exp(-z) * sum;
    }
    function erfcFraction(x) {
      const TINY = 1e-300;
      let f = TINY;
      let c = TINY;
      let d = 0;
      for (let n = 1; n <= 1e3; n++) {
        const a = n === 1 ? 1 : (n - 1) / 2;
        d = x + a * d;
        if (d === 0) d = TINY;
        d = 1 / d;
        c = x + a / c;
        if (c === 0) c = TINY;
        const delta = c * d;
        f *= delta;
        if (Math.abs(delta - 1) < 1e-17) break;
      }
      return Math.exp(-x * x) / SQRT_PI * f;
    }
    function erfImpl(x) {
      if (Number.isNaN(x)) return NaN;
      if (!Number.isFinite(x)) return x > 0 ? 1 : -1;
      const ax = Math.abs(x);
      if (ax >= 6) return x < 0 ? -1 : 1;
      const r = ax <= 2.5 ? erfSeries(ax) : 1 - erfcFraction(ax);
      return x < 0 ? -r : r;
    }
    function erfcImpl(x) {
      if (Number.isNaN(x)) return NaN;
      if (!Number.isFinite(x)) return x > 0 ? 0 : 2;
      if (x < 0) return 2 - erfcImpl(-x);
      if (x >= 27.5) return 0;
      return x < 0.75 ? 1 - erfSeries(x) : erfcFraction(x);
    }
    const LANCZOS = [
      0.9999999999998099,
      676.5203681218851,
      -1259.1392167224028,
      771.3234287776531,
      -176.6150291621406,
      12.507343278686905,
      -0.13857109526572012,
      9984369578019572e-21,
      15056327351493116e-23
    ];
    const HALF_LOG_2PI = 0.9189385332046727;
    function logGammaAbs(x) {
      if (x !== 0 && Math.abs(x) < 1e-8) {
        return -Math.log(Math.abs(x)) - 0.5772156649015329 * x;
      }
      if (x < 0.5) {
        return Math.log(Math.PI) - Math.log(Math.abs(Math.sin(Math.PI * x))) - logGammaAbs(1 - x);
      }
      const z = x - 1;
      let a = LANCZOS[0];
      for (let k = 1; k < LANCZOS.length; k++) a += LANCZOS[k] / (z + k);
      const t = z + 7.5;
      return HALF_LOG_2PI + (z + 0.5) * Math.log(t) - t + Math.log(a);
    }
    function lgammaImpl(x) {
      if (Number.isNaN(x)) return NaN;
      if (x === 0 || Number.isInteger(x) && x < 0) return Infinity;
      if (!Number.isFinite(x)) return Infinity;
      return logGammaAbs(x);
    }
    function tgammaImpl(x) {
      if (Number.isNaN(x)) return NaN;
      if (x === 0) return 1 / x;
      if (Number.isInteger(x) && x < 0) return NaN;
      if (!Number.isFinite(x)) return x > 0 ? Infinity : NaN;
      if (x < 0) {
        return Math.PI / (Math.sin(Math.PI * x) * Math.exp(logGammaAbs(1 - x)));
      }
      return Math.exp(logGammaAbs(x));
    }
    function nanPayload(tagPtr) {
      if (!tagPtr) return 0n;
      const t = readCString(tagPtr).replace(/^\s+/, "");
      try {
        if (/^0[xX][0-9a-fA-F]+$/.test(t)) return BigInt(t);
        if (/^0[0-7]+$/.test(t)) return BigInt(`0o${t.slice(1)}`);
        if (/^[0-9]+$/.test(t)) return BigInt(t);
      } catch {
        return 0n;
      }
      return 0n;
    }
    function nanImpl(tagPtr) {
      return bitsToF64(0x7ff8000000000000n | nanPayload(tagPtr) & (1n << 51n) - 1n);
    }
    function nanfImpl(tagPtr) {
      return bitsToF32(2143289344 | Number(nanPayload(tagPtr) & 0x3fffffn));
    }
    const asF32 = (fn) => (...args) => Math.fround(fn(...args));
    const processEnv = options.env ?? {};
    const getenvCache = /* @__PURE__ */ new Map();
    function getenv(namePtr) {
      const name = readCString(namePtr);
      if (!Object.prototype.hasOwnProperty.call(processEnv, name)) return 0;
      let ptr = getenvCache.get(name);
      if (ptr === void 0) {
        const bytes = textEncoder.encode(String(processEnv[name]));
        ptr = rawMalloc(bytes.length + 1);
        if (!ptr) {
          setErrno(ERRNO.ENOMEM);
          return 0;
        }
        writeCStringBytes(ptr, bytes);
        getenvCache.set(name, ptr);
      }
      return ptr;
    }
    function system(cmdPtr) {
      if (!cmdPtr) return 0;
      setErrno(ERRNO.ENOSYS);
      return -1;
    }
    const X_EBADF = 9, X_EAGAIN = 11, X_EINVAL = 22, X_ENOMEM = 12, X_ECONNREFUSED = 111, X_ECONNRESET = 104, X_EPIPE = 32, X_ENOTCONN = 107;
    const AF_INET_X = 2, AF_INET6_X = 10;
    function makeByteQueue() {
      const chunks = [];
      let length = 0, off = 0;
      return {
        get length() {
          return length;
        },
        push(b) {
          if (b && b.length) {
            chunks.push(b);
            length += b.length;
          }
        },
        take(n) {
          const out = new Uint8Array(Math.min(n, length));
          let w = 0;
          while (w < out.length) {
            const c = chunks[0];
            const k = Math.min(c.length - off, out.length - w);
            out.set(c.subarray(off, off + k), w);
            w += k;
            length -= k;
            off += k;
            if (off >= c.length) {
              chunks.shift();
              off = 0;
            }
          }
          return out;
        },
        drain() {
          return this.take(length);
        }
      };
    }
    const xport = {
      nextFd: 16,
      nextHostId: 1,
      hosts: /* @__PURE__ */ new Map(),
      // synthetic address key -> host name
      socks: /* @__PURE__ */ new Map(),
      // fd -> connection record
      hostent: null,
      // reusable gethostbyname allocation
      gaiStrings: /* @__PURE__ */ new Map()
      // gai_strerror cache: code -> ptr
    };
    function xFail(code) {
      setErrno(code);
      return -1;
    }
    function parseIPv4(text) {
      const m = /^(\d+)\.(\d+)\.(\d+)\.(\d+)$/.exec(text);
      if (!m) return null;
      const b = m.slice(1).map(Number);
      return b.some((v) => v > 255) ? null : b;
    }
    function parseIPv6(text) {
      const halves = text.split("::");
      if (halves.length > 2) return null;
      const parseSide = (s) => {
        if (!s) return [];
        const out = [];
        for (const part of s.split(":")) {
          if (part.includes(".")) {
            const v4 = parseIPv4(part);
            if (!v4) return null;
            out.push(v4[0] << 8 | v4[1], v4[2] << 8 | v4[3]);
          } else {
            if (!/^[0-9a-fA-F]{1,4}$/.test(part)) return null;
            out.push(parseInt(part, 16));
          }
        }
        return out;
      };
      const left = parseSide(halves[0]);
      const right = halves.length === 2 ? parseSide(halves[1]) : [];
      if (!left || !right) return null;
      let groups;
      if (halves.length === 2) {
        const missing = 8 - left.length - right.length;
        if (missing < 0) return null;
        groups = [...left, ...Array(missing).fill(0), ...right];
      } else {
        if (left.length !== 8) return null;
        groups = left;
      }
      const bytes = [];
      for (const g of groups) bytes.push(g >> 8, g & 255);
      return bytes;
    }
    function formatIPv6(bytes) {
      const groups = [];
      for (let i = 0; i < 16; i += 2) groups.push(bytes[i] << 8 | bytes[i + 1]);
      return groups.map((g) => g.toString(16)).join(":");
    }
    function xSyntheticAddr(host, family) {
      if (family === AF_INET_X) {
        const lit2 = parseIPv4(host);
        if (lit2) {
          xport.hosts.set(lit2.join("."), host);
          return lit2;
        }
        const id2 = xport.nextHostId++;
        const bytes2 = [10, 201, id2 >> 8 & 255, id2 & 255];
        xport.hosts.set(bytes2.join("."), host);
        return bytes2;
      }
      const lit = parseIPv6(host);
      if (lit) {
        xport.hosts.set(lit.join(","), host);
        return lit;
      }
      const id = xport.nextHostId++;
      const bytes = [
        253,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        id >> 16 & 255,
        id >> 8 & 255,
        id & 255,
        0
      ];
      xport.hosts.set(bytes.join(","), host);
      return bytes;
    }
    function xHostForAddr(family, bytes) {
      const key = family === AF_INET_X ? bytes.join(".") : bytes.join(",");
      const host = xport.hosts.get(key);
      if (host) return host;
      return family === AF_INET_X ? bytes.join(".") : formatIPv6(bytes);
    }
    function xWriteSockaddr(ptr, family, port, addrBytes) {
      const m = u8();
      const view = dv();
      view.setUint16(ptr, family, true);
      m[ptr + 2] = port >> 8 & 255;
      m[ptr + 3] = port & 255;
      if (family === AF_INET_X) {
        m.set(addrBytes, ptr + 4);
        m.fill(0, ptr + 8, ptr + 16);
        return 16;
      }
      view.setUint32(ptr + 4, 0, true);
      m.set(addrBytes, ptr + 8);
      view.setUint32(ptr + 24, 0, true);
      return 28;
    }
    function tinyc_xport_getaddrinfo(nodePtr, servPtr, hintsPtr, resPtr) {
      const node = nodePtr ? readCString(nodePtr) : null;
      const serv = servPtr ? readCString(servPtr) : null;
      if (!node && !serv) return -2;
      let port = 0;
      if (serv) {
        if (/^\d+$/.test(serv)) port = Number(serv) & 65535;
        else port = { http: 80, https: 443, ws: 80, wss: 443 }[serv] ?? 0;
      }
      let flags = 0, family = 0, socktype = 0, protocol = 0;
      if (hintsPtr) {
        const view = dv();
        flags = view.getInt32(hintsPtr, true);
        family = view.getInt32(hintsPtr + 4, true);
        socktype = view.getInt32(hintsPtr + 8, true);
        protocol = view.getInt32(hintsPtr + 12, true);
      }
      const families = family === AF_INET6_X ? [AF_INET6_X] : family === AF_INET_X ? [AF_INET_X] : [AF_INET_X];
      let head = 0, tail = 0;
      for (const fam of families) {
        const addrBytes = xSyntheticAddr(node ?? "0.0.0.0", fam);
        const ai = rawMalloc(32);
        const sa = rawMalloc(fam === AF_INET_X ? 16 : 28);
        if (!ai || !sa) {
          if (ai) rawFree(ai);
          if (sa) rawFree(sa);
          return -10;
        }
        const addrlen = xWriteSockaddr(sa, fam, port, addrBytes);
        let canon = 0;
        if (flags & 2 && !head && node) {
          const bytes = textEncoder.encode(node);
          canon = rawMalloc(bytes.length + 1);
          if (canon) writeCStringBytes(canon, bytes);
        }
        const view = dv();
        view.setInt32(ai, flags, true);
        view.setInt32(ai + 4, fam, true);
        view.setInt32(ai + 8, socktype, true);
        view.setInt32(ai + 12, protocol, true);
        view.setUint32(ai + 16, addrlen, true);
        view.setUint32(ai + 20, canon, true);
        view.setUint32(ai + 24, sa, true);
        view.setUint32(ai + 28, 0, true);
        if (!head) head = ai;
        else writeU32(tail + 28, ai);
        tail = ai;
      }
      writeU32(resPtr, head);
      return 0;
    }
    function tinyc_xport_freeaddrinfo(ptr) {
      let cur = ptr;
      while (cur) {
        const view = dv();
        const next = view.getUint32(cur + 28, true);
        const sa = view.getUint32(cur + 24, true);
        const canon = view.getUint32(cur + 20, true);
        if (sa) rawFree(sa);
        if (canon) rawFree(canon);
        rawFree(cur);
        cur = next;
      }
    }
    function tinyc_xport_gethostbyname(namePtr) {
      const name = readCString(namePtr);
      if (xport.hostent) {
        for (const p of xport.hostent.ptrs) rawFree(p);
        xport.hostent = null;
      }
      const addrBytes = xSyntheticAddr(name, AF_INET_X);
      const alloc = (n) => {
        const p = rawMalloc(n);
        if (p) ptrs.push(p);
        return p;
      };
      const ptrs = [];
      const he = alloc(20);
      const nameCopy = alloc(name.length + 1);
      const aliases = alloc(4);
      const addr = alloc(4);
      const addrList = alloc(8);
      if (!he || !nameCopy || !aliases || !addr || !addrList) {
        setErrno(ERRNO.ENOMEM);
        setHErrno(H_ERRNO.NETDB_INTERNAL);
        return 0;
      }
      writeCStringBytes(nameCopy, textEncoder.encode(name));
      writeU32(aliases, 0);
      u8().set(addrBytes, addr);
      writeU32(addrList, addr);
      writeU32(addrList + 4, 0);
      const view = dv();
      view.setUint32(he, nameCopy, true);
      view.setUint32(he + 4, aliases, true);
      view.setInt32(he + 8, AF_INET_X, true);
      view.setInt32(he + 12, 4, true);
      view.setUint32(he + 16, addrList, true);
      xport.hostent = { ptrs };
      return he;
    }
    function tinyc_xport_gai_strerror(code) {
      let ptr = xport.gaiStrings.get(code);
      if (ptr) return ptr;
      const texts = {
        0: "Success",
        "-2": "Name or service not known",
        "-10": "Memory allocation failure",
        "-11": "System error"
      };
      const bytes = textEncoder.encode(texts[code] ?? `gai error ${code}`);
      ptr = rawMalloc(bytes.length + 1);
      if (ptr) writeCStringBytes(ptr, bytes);
      xport.gaiStrings.set(code, ptr);
      return ptr;
    }
    function xNewConn(fd, kind) {
      return {
        fd,
        kind,
        family: 0,
        type: 0,
        protocol: 0,
        scheme: null,
        follow: 0,
        host: null,
        port: 0,
        inQ: makeByteQueue(),
        // stream bytes for recv
        // http state
        reqChunks: [],
        reqLen: 0,
        reqHeadLen: -1,
        reqDone: false,
        reqMethod: null,
        reqTarget: null,
        reqHeaders: null,
        reqBodyLen: -1,
        reqChunked: false,
        fetchState: 0,
        fetchPromise: null,
        fetchErr: 0,
        // websocket state
        ws: null,
        wsState: 0,
        hsChunks: [],
        hsLen: 0,
        hsDone: false,
        frameChunks: [],
        frameLen: 0,
        fragOp: 0,
        fragParts: null,
        msgQueue: [],
        wsWaiter: null,
        // socketpair state
        pairOut: null,
        pairState: null
      };
    }
    function tinyc_xport_socket(family, type, protocol) {
      const fd = xport.nextFd++;
      const conn = xNewConn(fd, "stream");
      conn.family = family;
      conn.type = type & 255;
      conn.protocol = protocol;
      xport.socks.set(fd, conn);
      return fd;
    }
    function tinyc_xport_socketpair(domain, type, protocol, svPtr) {
      const a = xNewConn(xport.nextFd++, "pair");
      const b = xNewConn(xport.nextFd++, "pair");
      const ab = makeByteQueue(), ba = makeByteQueue();
      const state = { aClosed: false, bClosed: false };
      a.family = b.family = domain;
      a.type = b.type = type & 255;
      a.inQ = ba;
      a.pairOut = ab;
      a.pairState = state;
      a.pairSide = "a";
      b.inQ = ab;
      b.pairOut = ba;
      b.pairState = state;
      b.pairSide = "b";
      xport.socks.set(a.fd, a);
      xport.socks.set(b.fd, b);
      writeU32(svPtr, a.fd);
      writeU32(svPtr + 4, b.fd);
      return 0;
    }
    function tinyc_xport_hint(fd, schemePtr, follow) {
      const conn = xport.socks.get(fd);
      if (!conn) return;
      conn.scheme = schemePtr ? readCString(schemePtr).toLowerCase() : null;
      conn.follow = follow | 0;
    }
    function tinyc_xport_connect(fd, addrPtr, addrLen) {
      const conn = xport.socks.get(fd);
      if (!conn) return xFail(X_EBADF);
      const m = u8();
      const family = dv().getUint16(addrPtr, true);
      const port = m[addrPtr + 2] << 8 | m[addrPtr + 3];
      let host;
      if (family === AF_INET_X) {
        host = xHostForAddr(family, [...m.subarray(addrPtr + 4, addrPtr + 8)]);
      } else if (family === AF_INET6_X) {
        host = xHostForAddr(family, [...m.subarray(addrPtr + 8, addrPtr + 24)]);
      } else {
        return xFail(X_EINVAL);
      }
      conn.family = family;
      conn.host = host;
      conn.port = port;
      conn.kind = conn.scheme === "ws" || conn.scheme === "wss" ? "ws" : "http";
      return 0;
    }
    const X_REASONS = {
      200: "OK",
      201: "Created",
      202: "Accepted",
      204: "No Content",
      301: "Moved Permanently",
      302: "Found",
      303: "See Other",
      304: "Not Modified",
      307: "Temporary Redirect",
      308: "Permanent Redirect",
      400: "Bad Request",
      401: "Unauthorized",
      403: "Forbidden",
      404: "Not Found",
      405: "Method Not Allowed",
      500: "Internal Server Error",
      502: "Bad Gateway",
      503: "Service Unavailable"
    };
    function xHttpParseHead(conn) {
      const all = new Uint8Array(conn.reqLen);
      let w = 0;
      for (const c of conn.reqChunks) {
        all.set(c, w);
        w += c.length;
      }
      let idx = -1;
      for (let i = 0; i + 3 < all.length; i++) {
        if (all[i] === 13 && all[i + 1] === 10 && all[i + 2] === 13 && all[i + 3] === 10) {
          idx = i;
          break;
        }
      }
      if (idx < 0) return;
      conn.reqHeadLen = idx + 4;
      const headText = textDecoder.decode(all.subarray(0, idx));
      const lines = headText.split("\r\n");
      const parts = lines[0].split(" ");
      conn.reqMethod = parts[0] ?? "GET";
      conn.reqTarget = parts[1] ?? "/";
      conn.reqHeaders = [];
      conn.reqBodyLen = 0;
      let expect100 = false;
      for (const line of lines.slice(1)) {
        const c = line.indexOf(":");
        if (c <= 0) continue;
        const name = line.slice(0, c).trim();
        const value = line.slice(c + 1).trim();
        const lower = name.toLowerCase();
        if (lower === "content-length") conn.reqBodyLen = parseInt(value, 10) || 0;
        else if (lower === "transfer-encoding" && /chunked/i.test(value)) conn.reqChunked = true;
        else if (lower === "expect" && /100-continue/i.test(value)) expect100 = true;
        if ([
          "host",
          "content-length",
          "connection",
          "expect",
          "transfer-encoding"
        ].includes(lower)) continue;
        conn.reqHeaders.push([name, value]);
      }
      if (expect100 && !conn.reqDone) {
        conn.inQ.push(textEncoder.encode("HTTP/1.1 100 Continue\r\n\r\n"));
      }
      xHttpMaybeDone(conn, all);
    }
    function xHttpBody(conn, all) {
      const body = all.subarray(conn.reqHeadLen);
      if (!conn.reqChunked) return body;
      const out = [];
      let pos = 0;
      for (; ; ) {
        let eol = -1;
        for (let i = pos; i + 1 < body.length; i++) {
          if (body[i] === 13 && body[i + 1] === 10) {
            eol = i;
            break;
          }
        }
        if (eol < 0) return null;
        const size = parseInt(textDecoder.decode(body.subarray(pos, eol)), 16);
        if (Number.isNaN(size)) return null;
        pos = eol + 2;
        if (size === 0) return new Uint8Array(out);
        if (pos + size > body.length) return null;
        for (let i = 0; i < size; i++) out.push(body[pos + i]);
        pos += size + 2;
      }
    }
    function xHttpMaybeDone(conn, all) {
      if (conn.reqHeadLen < 0 || conn.reqDone) return;
      const body = xHttpBody(conn, all);
      if (body === null) return;
      if (!conn.reqChunked && body.length < conn.reqBodyLen) return;
      conn.reqDone = true;
      conn.reqBody = conn.reqChunked ? body : body.subarray(0, conn.reqBodyLen);
    }
    function xHttpAuthority(conn) {
      const scheme = conn.scheme || "http";
      const def = scheme === "https" || scheme === "wss" ? 443 : 80;
      let host = conn.host ?? "";
      if (host.includes(":") && !host.startsWith("[")) host = `[${host}]`;
      return conn.port && conn.port !== def ? `${host}:${conn.port}` : host;
    }
    function xStartFetch(conn) {
      if (conn.fetchState !== 0) return conn.fetchPromise;
      conn.fetchState = 1;
      conn.fetchPromise = (async () => {
        const scheme = conn.scheme || "http";
        let url = conn.reqTarget;
        if (!/^[a-zA-Z][a-zA-Z0-9+.-]*:\/\//.test(url)) {
          url = `${scheme}://${xHttpAuthority(conn)}` + (url.startsWith("/") ? url : `/${url}`);
        }
        const init = { method: conn.reqMethod || "GET" };
        if (conn.reqHeaders && conn.reqHeaders.length) init.headers = conn.reqHeaders;
        if (conn.reqBody && conn.reqBody.length && init.method !== "GET" && init.method !== "HEAD") {
          init.body = conn.reqBody.slice();
        }
        init.redirect = conn.follow ? "follow" : "manual";
        try {
          const res = await fetch(url, init);
          if (res.type === "opaque-redirect" || res.status === 0) {
            conn.inQ.push(textEncoder.encode(
              "HTTP/1.1 302 Found\r\nContent-Length: 0\r\n\r\n"
            ));
            conn.fetchState = 2;
            return;
          }
          const body = new Uint8Array(await res.arrayBuffer());
          const lines = [`HTTP/1.1 ${res.status} ${res.statusText || X_REASONS[res.status] || ""}`];
          let hasLength = false;
          res.headers.forEach((v, k) => {
            const lower = k.toLowerCase();
            if (lower === "transfer-encoding" || lower === "content-encoding" || lower === "connection" || lower === "keep-alive") return;
            if (lower === "content-length") hasLength = true;
            lines.push(`${k}: ${v}`);
          });
          if (!hasLength) lines.push(`Content-Length: ${body.length}`);
          conn.inQ.push(textEncoder.encode(lines.join("\r\n") + "\r\n\r\n"));
          conn.inQ.push(body);
          conn.fetchState = 2;
        } catch (err) {
          conn.fetchState = 3;
          conn.fetchErr = err && (err.name === "TimeoutError" || err.name === "AbortError") ? 110 : X_ECONNREFUSED;
        }
      })();
      return conn.fetchPromise;
    }
    function xSha1Base64(text) {
      const bytes = textEncoder.encode(text);
      const ml = bytes.length;
      const buf = new Uint8Array(ml + 9 + 63 >> 6 << 6);
      buf.set(bytes);
      buf[ml] = 128;
      const view = new DataView(buf.buffer);
      view.setUint32(buf.length - 4, ml * 8, false);
      let h0 = 1732584193, h1 = 4023233417, h2 = 2562383102, h3 = 271733878, h4 = 3285377520;
      const w = new Int32Array(80);
      const rotl = (x, n) => x << n | x >>> 32 - n;
      for (let off = 0; off < buf.length; off += 64) {
        for (let i = 0; i < 16; i++) w[i] = view.getInt32(off + i * 4, false);
        for (let i = 16; i < 80; i++) w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        let a = h0, b = h1, c = h2, d = h3, e = h4;
        for (let i = 0; i < 80; i++) {
          let f, k;
          if (i < 20) {
            f = b & c | ~b & d;
            k = 1518500249;
          } else if (i < 40) {
            f = b ^ c ^ d;
            k = 1859775393;
          } else if (i < 60) {
            f = b & c | b & d | c & d;
            k = 2400959708;
          } else {
            f = b ^ c ^ d;
            k = 3395469782;
          }
          const tmp = rotl(a, 5) + f + e + k + w[i] | 0;
          e = d;
          d = c;
          c = rotl(b, 30);
          b = a;
          a = tmp;
        }
        h0 = h0 + a | 0;
        h1 = h1 + b | 0;
        h2 = h2 + c | 0;
        h3 = h3 + d | 0;
        h4 = h4 + e | 0;
      }
      const digest = new Uint8Array(20);
      const dv2 = new DataView(digest.buffer);
      dv2.setInt32(0, h0, false);
      dv2.setInt32(4, h1, false);
      dv2.setInt32(8, h2, false);
      dv2.setInt32(12, h3, false);
      dv2.setInt32(16, h4, false);
      let bin = "";
      for (const b of digest) bin += String.fromCharCode(b);
      return btoa(bin);
    }
    function xWsDeliver(conn, opcode, payload) {
      if (!conn.ws || conn.wsState !== 2) return;
      try {
        if (opcode === 2) conn.ws.send(payload.slice());
        else conn.ws.send(textDecoder.decode(payload));
      } catch {
      }
    }
    function xWsFrames(conn) {
      for (; ; ) {
        let total = 0;
        for (const c of conn.frameChunks) total += c.length;
        if (total < 2) return;
        const all = new Uint8Array(total);
        let w = 0;
        for (const c of conn.frameChunks) {
          all.set(c, w);
          w += c.length;
        }
        const fin = (all[0] & 128) !== 0;
        const opcode = all[0] & 15;
        const masked = (all[1] & 128) !== 0;
        let len = all[1] & 127;
        let pos = 2;
        if (len === 126) {
          if (total < 4) return;
          len = all[2] << 8 | all[3];
          pos = 4;
        } else if (len === 127) {
          if (total < 10) return;
          len = 0;
          for (let i = 0; i < 8; i++) len = len * 256 + all[2 + i];
          pos = 10;
        }
        const maskAt = pos;
        if (masked) pos += 4;
        if (total < pos + len) return;
        const payload = all.slice(pos, pos + len);
        if (masked) {
          for (let i = 0; i < payload.length; i++) payload[i] ^= all[maskAt + (i & 3)];
        }
        const rest = all.slice(pos + len);
        conn.frameChunks = rest.length ? [rest] : [];
        if (opcode === 8) {
          try {
            conn.ws?.close();
          } catch {
          }
          conn.wsState = 3;
        } else if (opcode === 9 || opcode === 10) {
        } else if (opcode === 0) {
          if (conn.fragParts) {
            conn.fragParts.push(payload);
            if (fin) {
              const whole = new Uint8Array(
                conn.fragParts.reduce((n, p) => n + p.length, 0)
              );
              let o = 0;
              for (const p of conn.fragParts) {
                whole.set(p, o);
                o += p.length;
              }
              xWsDeliver(conn, conn.fragOp, whole);
              conn.fragParts = null;
            }
          }
        } else if (opcode === 1 || opcode === 2) {
          if (fin) xWsDeliver(conn, opcode, payload);
          else {
            conn.fragOp = opcode;
            conn.fragParts = [payload];
          }
        }
      }
    }
    async function xWsHandshake(conn, headBytes, rest) {
      const headText = textDecoder.decode(headBytes);
      const lines = headText.split("\r\n");
      const target = lines[0].split(" ")[1] || "/";
      let key = "", protocols = [];
      for (const line of lines.slice(1)) {
        const c = line.indexOf(":");
        if (c <= 0) continue;
        const name = line.slice(0, c).trim().toLowerCase();
        const value = line.slice(c + 1).trim();
        if (name === "sec-websocket-key") key = value;
        if (name === "sec-websocket-protocol") {
          protocols = value.split(",").map((s) => s.trim()).filter(Boolean);
        }
      }
      const scheme = conn.scheme || "ws";
      let url = target;
      if (!/^[a-zA-Z][a-zA-Z0-9+.-]*:\/\//.test(url)) {
        url = `${scheme}://${xHttpAuthority(conn)}` + (url.startsWith("/") ? url : `/${url}`);
      }
      let opened = false;
      try {
        const ws = new WebSocket(url, protocols.length ? protocols : void 0);
        ws.binaryType = "arraybuffer";
        conn.ws = ws;
        ws.onmessage = (ev) => {
          const item = typeof ev.data === "string" ? { bytes: textEncoder.encode(ev.data), binary: false } : { bytes: new Uint8Array(ev.data), binary: true };
          if (conn.wsWaiter) {
            const waiter = conn.wsWaiter;
            conn.wsWaiter = null;
            waiter(item);
          } else conn.msgQueue.push(item);
        };
        ws.onclose = () => {
          conn.wsState = 3;
          if (conn.wsWaiter) {
            const waiter = conn.wsWaiter;
            conn.wsWaiter = null;
            waiter(null);
          }
        };
        ws.onerror = () => {
        };
        await new Promise((resolve, reject) => {
          ws.onopen = () => resolve();
          const prevClose = ws.onclose;
          ws.onclose = (ev) => {
            prevClose(ev);
            reject(new Error("websocket closed during handshake"));
          };
          const prevError = ws.onerror;
          ws.onerror = (ev) => {
            prevError(ev);
            reject(new Error("websocket error during handshake"));
          };
        });
        opened = true;
        conn.wsState = 2;
      } catch {
        conn.wsState = 3;
      }
      if (!opened) {
        conn.inQ.push(textEncoder.encode(
          "HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\n\r\n"
        ));
        conn.hsDone = true;
        return;
      }
      const accept = xSha1Base64(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
      conn.inQ.push(textEncoder.encode(
        `HTTP/1.1 101 Switching Protocols\r
Upgrade: websocket\r
Connection: Upgrade\r
Sec-WebSocket-Accept: ${accept}\r
\r
`
      ));
      conn.hsDone = true;
      if (rest.length) {
        conn.frameChunks.push(rest);
        xWsFrames(conn);
      }
    }
    async function tinyc_xport_send(fd, bufPtr, len, flags) {
      const conn = xport.socks.get(fd);
      if (!conn) return xFail(X_EBADF);
      const bytes = readBytes(bufPtr, len);
      if (conn.kind === "pair") {
        conn.pairOut.push(bytes);
        return len;
      }
      if (conn.kind === "ws") {
        if (conn.wsState === 3 && conn.hsDone) return xFail(X_EPIPE);
        if (!conn.hsDone) {
          conn.hsChunks.push(bytes);
          conn.hsLen += bytes.length;
          const all = new Uint8Array(conn.hsLen);
          let w = 0;
          for (const c of conn.hsChunks) {
            all.set(c, w);
            w += c.length;
          }
          let idx = -1;
          for (let i = 0; i + 3 < all.length; i++) {
            if (all[i] === 13 && all[i + 1] === 10 && all[i + 2] === 13 && all[i + 3] === 10) {
              idx = i;
              break;
            }
          }
          if (idx < 0) return len;
          conn.hsChunks = [];
          conn.hsLen = 0;
          await xWsHandshake(conn, all.subarray(0, idx), all.slice(idx + 4));
          return len;
        }
        conn.frameChunks.push(bytes);
        xWsFrames(conn);
        return len;
      }
      if (conn.fetchState === 2 && conn.reqDone && conn.inQ.length === 0) {
        conn.reqChunks = [];
        conn.reqLen = 0;
        conn.reqHeadLen = -1;
        conn.reqDone = false;
        conn.reqBody = null;
        conn.fetchState = 0;
        conn.fetchPromise = null;
      }
      conn.reqChunks.push(bytes);
      conn.reqLen += bytes.length;
      if (conn.reqHeadLen < 0) xHttpParseHead(conn);
      else {
        const all = new Uint8Array(conn.reqLen);
        let w = 0;
        for (const c of conn.reqChunks) {
          all.set(c, w);
          w += c.length;
        }
        xHttpMaybeDone(conn, all);
      }
      return len;
    }
    async function xWsNextMessage(conn) {
      for (; ; ) {
        if (conn.inQ.length > 0) return true;
        let item = conn.msgQueue.shift();
        if (!item) {
          if (conn.wsState === 3) return false;
          item = await new Promise((resolve) => {
            conn.wsWaiter = resolve;
          });
          if (!item) return conn.inQ.length > 0;
        }
        const payload = item.bytes;
        const head = [128 | (item.binary ? 2 : 1)];
        if (payload.length < 126) head.push(payload.length);
        else if (payload.length < 65536) {
          head.push(126, payload.length >> 8, payload.length & 255);
        } else {
          head.push(127);
          const lenBuf = new Uint8Array(8);
          let v = payload.length;
          for (let i = 7; i >= 0; i--) {
            lenBuf[i] = v & 255;
            v >>= 8;
          }
          conn.inQ.push(new Uint8Array([...head, ...lenBuf]));
          conn.inQ.push(payload);
          return true;
        }
        conn.inQ.push(new Uint8Array(head));
        conn.inQ.push(payload);
        return true;
      }
    }
    async function tinyc_xport_recv(fd, bufPtr, len, flags) {
      const conn = xport.socks.get(fd);
      if (!conn) return xFail(X_EBADF);
      if (conn.kind === "pair") {
        if (conn.inQ.length > 0) {
          const out2 = conn.inQ.take(len);
          writeBytes(bufPtr, out2);
          return out2.length;
        }
        const peerClosed = conn.pairSide === "a" ? conn.pairState.bClosed : conn.pairState.aClosed;
        if (peerClosed) return 0;
        return xFail(X_EAGAIN);
      }
      if (conn.kind === "ws") {
        if (conn.inQ.length === 0 && conn.hsDone && conn.wsState === 2) {
          const got = await xWsNextMessage(conn);
          if (!got && conn.inQ.length === 0) return 0;
        }
        if (conn.inQ.length === 0) {
          if (conn.wsState === 3) return 0;
          return xFail(X_EAGAIN);
        }
        const out2 = conn.inQ.take(len);
        writeBytes(bufPtr, out2);
        return out2.length;
      }
      if (conn.inQ.length === 0) {
        if (!conn.reqDone) return xFail(X_EAGAIN);
        if (conn.fetchState === 0 || conn.fetchState === 1) {
          await xStartFetch(conn);
        }
        if (conn.fetchState === 3) return xFail(conn.fetchErr || X_ECONNREFUSED);
        if (conn.inQ.length === 0) return 0;
      }
      const out = conn.inQ.take(len);
      writeBytes(bufPtr, out);
      return out.length;
    }
    function xReadable(conn, wantRead) {
      if (conn.kind === "pair") {
        const peerClosed = conn.pairSide === "a" ? conn.pairState.bClosed : conn.pairState.aClosed;
        return conn.inQ.length > 0 || peerClosed;
      }
      if (conn.kind === "ws") {
        return conn.inQ.length > 0 || conn.msgQueue.length > 0 || conn.wsState === 3 && conn.hsDone;
      }
      if (conn.inQ.length > 0) return true;
      if (!conn.reqDone) return false;
      if (conn.fetchState === 2 || conn.fetchState === 3) return true;
      return false;
    }
    function xWritable(conn) {
      if (conn.kind === "ws" && conn.wsState === 3 && conn.hsDone) return false;
      return true;
    }
    const xSleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
    async function tinyc_xport_poll(fdsPtr, nfds, timeoutMs) {
      const deadline = timeoutMs < 0 ? Infinity : Date.now() + timeoutMs;
      for (; ; ) {
        let count = 0;
        const view = dv();
        for (let i = 0; i < nfds; i++) {
          const at = fdsPtr + i * 8;
          const fd = view.getInt32(at, true);
          const events = view.getInt16(at + 4, true);
          const conn = xport.socks.get(fd);
          let revents = 0;
          if (!conn) revents = 32;
          else {
            if (events & 4 && xWritable(conn)) revents |= 4;
            if ((events & 5) !== 0 || events === 0) {
              if (conn.kind === "http" && conn.reqDone && conn.fetchState === 0 && events & 1) {
                await xStartFetch(conn);
              }
              if (xReadable(conn, true)) revents |= 1;
              if (conn.kind === "http" && conn.fetchState === 3) revents |= 8;
              if (conn.kind === "ws" && conn.wsState === 3 && conn.hsDone && conn.inQ.length === 0 && conn.msgQueue.length === 0) {
                revents |= 16;
              }
            }
          }
          view.setInt16(at + 6, revents, true);
          if (revents) count++;
        }
        if (count > 0) return count;
        const now = Date.now();
        if (now >= deadline) return 0;
        await xSleep(Math.min(25, Math.max(1, deadline - now)));
      }
    }
    async function tinyc_xport_select(nfds, readPtr, writePtr, exceptPtr, tvPtr) {
      let timeoutMs = -1;
      if (tvPtr) {
        const view = dv();
        timeoutMs = view.getInt32(tvPtr, true) * 1e3 + Math.floor(view.getInt32(tvPtr + 4, true) / 1e3);
      }
      const inSet = (ptr, fd) => {
        if (!ptr) return false;
        return (dv().getInt32(ptr + (fd >> 5) * 4, true) & 1 << (fd & 31)) !== 0;
      };
      const deadline = timeoutMs < 0 ? Infinity : Date.now() + timeoutMs;
      for (; ; ) {
        let count = 0;
        const readyR = [], readyW = [];
        for (let fd = 0; fd < nfds; fd++) {
          const conn = xport.socks.get(fd);
          if (!conn) continue;
          if (inSet(readPtr, fd) && xReadable(conn, true)) {
            readyR.push(fd);
            count++;
          }
          if (inSet(writePtr, fd) && xWritable(conn)) {
            readyW.push(fd);
            count++;
          }
        }
        if (count > 0 || Date.now() >= deadline) {
          const apply = (ptr, ready) => {
            if (!ptr) return;
            const words = Math.ceil(nfds / 32);
            for (let i = 0; i < words; i++) writeU32(ptr + i * 4, 0);
            for (const fd of ready) {
              const at = ptr + (fd >> 5) * 4;
              writeU32(at, readU32(at) | 1 << (fd & 31));
            }
          };
          apply(readPtr, readyR);
          apply(writePtr, readyW);
          if (exceptPtr) {
            const words = Math.ceil(nfds / 32);
            for (let i = 0; i < words; i++) writeU32(exceptPtr + i * 4, 0);
          }
          return count;
        }
        await xSleep(Math.min(25, Math.max(1, deadline - Date.now())));
      }
    }
    function tinyc_xport_getsockopt(fd, level, optname, valPtr, lenPtr) {
      const conn = xport.socks.get(fd);
      if (!conn) return xFail(X_EBADF);
      if (valPtr) writeU32(valPtr, optname === 3 ? conn.type : 0);
      if (lenPtr) writeU32(lenPtr, 4);
      return 0;
    }
    function tinyc_xport_setsockopt(fd, level, optname, valPtr, len) {
      const conn = xport.socks.get(fd);
      if (!conn) return xFail(X_EBADF);
      return 0;
    }
    function tinyc_xport_ioctl(fd, request, argPtr) {
      const conn = xport.socks.get(fd);
      if (!conn) return xFail(X_EBADF);
      return 0;
    }
    function xFillSockaddr(conn, ptr, lenPtr, peer) {
      const family = conn.family || AF_INET_X;
      let bytes, port = 0;
      if (family === AF_INET_X) {
        bytes = peer && conn.host ? parseIPv4(conn.host) ?? (() => {
          const k = [...xport.hosts.entries()].find(([, v]) => v === conn.host);
          return k ? parseIPv4(k[0]) : [127, 0, 0, 1];
        })() : [127, 0, 0, 1];
        if (!bytes) bytes = [127, 0, 0, 1];
        if (peer) port = conn.port || 0;
      } else {
        bytes = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1];
        if (peer) port = conn.port || 0;
      }
      const len = xWriteSockaddr(ptr, family, port, bytes);
      if (lenPtr) writeU32(lenPtr, len);
      return 0;
    }
    function tinyc_xport_getsockname(fd, addrPtr, lenPtr) {
      const conn = xport.socks.get(fd);
      if (!conn) return xFail(X_EBADF);
      return xFillSockaddr(conn, addrPtr, lenPtr, false);
    }
    function tinyc_xport_getpeername(fd, addrPtr, lenPtr) {
      const conn = xport.socks.get(fd);
      if (!conn) return xFail(X_EBADF);
      return xFillSockaddr(conn, addrPtr, lenPtr, true);
    }
    function tinyc_xport_close(fd) {
      const conn = xport.socks.get(fd);
      if (!conn) return xFail(X_EBADF);
      xport.socks.delete(fd);
      if (conn.kind === "pair" && conn.pairState) {
        if (conn.pairSide === "a") conn.pairState.aClosed = true;
        else conn.pairState.bClosed = true;
      }
      if (conn.kind === "ws" && conn.ws) {
        try {
          conn.ws.close();
        } catch {
        }
        conn.wsState = 3;
        if (conn.wsWaiter) {
          const waiter = conn.wsWaiter;
          conn.wsWaiter = null;
          waiter(null);
        }
      }
      return 0;
    }
    const env = {
      // memory / string
      memcpy,
      memmove,
      memset,
      memcmp,
      strlen,
      strcpy,
      strncpy,
      strcat,
      strncat,
      strcmp,
      strncmp,
      strchr,
      strrchr,
      strstr,
      strdup,
      memchr,
      strspn,
      strcspn,
      strpbrk,
      strtok,
      strerror,
      strcoll,
      strxfrm,
      // allocation
      malloc,
      calloc,
      realloc,
      free,
      // stdio
      printf,
      fprintf,
      vprintf: printf,
      vfprintf: fprintf,
      sprintf,
      vsprintf: sprintf,
      snprintf,
      vsnprintf: snprintf,
      puts,
      putchar,
      fputs,
      putc,
      fputc: putc,
      fwrite,
      fread,
      fgetc,
      getc: fgetc,
      getchar: () => fgetc(0),
      ungetc,
      fflush,
      feof,
      ferror,
      clearerr,
      __assert_fail,
      setbuf,
      setvbuf,
      perror,
      __errno_location,
      __h_errno_location,
      hstrerror,
      herror,
      // transport (see the tinyc_xport_* block above)
      tinyc_xport_socket,
      tinyc_xport_socketpair,
      tinyc_xport_connect,
      tinyc_xport_hint,
      tinyc_xport_send,
      tinyc_xport_recv,
      tinyc_xport_close,
      tinyc_xport_poll,
      tinyc_xport_select,
      tinyc_xport_getaddrinfo,
      tinyc_xport_freeaddrinfo,
      tinyc_xport_gethostbyname,
      tinyc_xport_gai_strerror,
      tinyc_xport_getsockopt,
      tinyc_xport_setsockopt,
      tinyc_xport_ioctl,
      tinyc_xport_getsockname,
      tinyc_xport_getpeername,
      fgets,
      scanf,
      fscanf,
      sscanf,
      vscanf: scanf,
      vfscanf: fscanf,
      vsscanf: sscanf,
      // stdlib
      exit,
      abort,
      atexit,
      atoi,
      atol,
      atoll,
      atof,
      strtol,
      strtoul,
      strtoll,
      strtoull,
      strtod,
      strtof,
      abs,
      labs,
      llabs,
      div,
      ldiv,
      lldiv,
      // <inttypes.h> imax family: intmax_t is long long on this
      // target, so these are the ll* implementations under their
      // standard names (declarations land with the header pass).
      imaxabs: llabs,
      imaxdiv: lldiv,
      strtoimax: strtoll,
      strtoumax: strtoull,
      bsearch,
      qsort,
      rand,
      srand,
      getenv,
      system,
      // ctype
      isalpha,
      isdigit,
      isspace,
      isalnum,
      isupper,
      islower,
      ispunct,
      iscntrl,
      isxdigit,
      isblank,
      isprint,
      isgraph,
      tolower,
      toupper,
      // math — the full <math.h> surface (see the implementation
      // block above). The l forms are the double implementations:
      // long double is double in this target's ABI.
      sin: Math.sin,
      sinf: asF32(Math.sin),
      sinl: Math.sin,
      cos: Math.cos,
      cosf: asF32(Math.cos),
      cosl: Math.cos,
      tan: Math.tan,
      tanf: asF32(Math.tan),
      tanl: Math.tan,
      asin: Math.asin,
      asinf: asF32(Math.asin),
      asinl: Math.asin,
      acos: Math.acos,
      acosf: asF32(Math.acos),
      acosl: Math.acos,
      atan: Math.atan,
      atanf: asF32(Math.atan),
      atanl: Math.atan,
      atan2: Math.atan2,
      atan2f: asF32(Math.atan2),
      atan2l: Math.atan2,
      sinh: Math.sinh,
      sinhf: asF32(Math.sinh),
      sinhl: Math.sinh,
      cosh: Math.cosh,
      coshf: asF32(Math.cosh),
      coshl: Math.cosh,
      tanh: Math.tanh,
      tanhf: asF32(Math.tanh),
      tanhl: Math.tanh,
      asinh: Math.asinh,
      asinhf: asF32(Math.asinh),
      asinhl: Math.asinh,
      acosh: Math.acosh,
      acoshf: asF32(Math.acosh),
      acoshl: Math.acosh,
      atanh: Math.atanh,
      atanhf: asF32(Math.atanh),
      atanhl: Math.atanh,
      exp: Math.exp,
      expf: asF32(Math.exp),
      expl: Math.exp,
      exp2: exp2Impl,
      exp2f: asF32(exp2Impl),
      exp2l: exp2Impl,
      expm1: Math.expm1,
      expm1f: asF32(Math.expm1),
      expm1l: Math.expm1,
      frexp,
      frexpf,
      frexpl: frexp,
      ilogb: ilogbImpl,
      ilogbf: ilogbImpl,
      ilogbl: ilogbImpl,
      ldexp: scalbnImpl,
      ldexpf: asF32(scalbnImpl),
      ldexpl: scalbnImpl,
      log: Math.log,
      logf: asF32(Math.log),
      logl: Math.log,
      log10: Math.log10,
      log10f: asF32(Math.log10),
      log10l: Math.log10,
      log1p: Math.log1p,
      log1pf: asF32(Math.log1p),
      log1pl: Math.log1p,
      log2: Math.log2,
      log2f: asF32(Math.log2),
      log2l: Math.log2,
      logb: logbImpl,
      logbf: logbImpl,
      logbl: logbImpl,
      modf,
      modff,
      modfl: modf,
      scalbn: scalbnImpl,
      scalbnf: asF32(scalbnImpl),
      scalbnl: scalbnImpl,
      scalbln: scalbnImpl,
      scalblnf: asF32(scalbnImpl),
      scalblnl: scalbnImpl,
      cbrt: Math.cbrt,
      cbrtf: asF32(Math.cbrt),
      cbrtl: Math.cbrt,
      fabs: Math.abs,
      fabsf: asF32(Math.abs),
      fabsl: Math.abs,
      hypot: Math.hypot,
      hypotf: asF32(Math.hypot),
      hypotl: Math.hypot,
      pow: powImpl,
      powf: asF32(powImpl),
      powl: powImpl,
      sqrt: Math.sqrt,
      sqrtf: asF32(Math.sqrt),
      sqrtl: Math.sqrt,
      erf: erfImpl,
      erff: asF32(erfImpl),
      erfl: erfImpl,
      erfc: erfcImpl,
      erfcf: asF32(erfcImpl),
      erfcl: erfcImpl,
      lgamma: lgammaImpl,
      lgammaf: asF32(lgammaImpl),
      lgammal: lgammaImpl,
      tgamma: tgammaImpl,
      tgammaf: asF32(tgammaImpl),
      tgammal: tgammaImpl,
      ceil: Math.ceil,
      ceilf: asF32(Math.ceil),
      ceill: Math.ceil,
      floor: Math.floor,
      floorf: asF32(Math.floor),
      floorl: Math.floor,
      nearbyint: rintImpl,
      nearbyintf: asF32(rintImpl),
      nearbyintl: rintImpl,
      rint: rintImpl,
      rintf: asF32(rintImpl),
      rintl: rintImpl,
      lrint: (x) => toLongSat(rintImpl(x)),
      lrintf: (x) => toLongSat(rintImpl(x)),
      lrintl: (x) => toLongSat(rintImpl(x)),
      llrint: (x) => toLLongSat(rintImpl(x)),
      llrintf: (x) => toLLongSat(rintImpl(x)),
      llrintl: (x) => toLLongSat(rintImpl(x)),
      round: roundImpl,
      roundf: asF32(roundImpl),
      roundl: roundImpl,
      lround: (x) => toLongSat(roundImpl(x)),
      lroundf: (x) => toLongSat(roundImpl(x)),
      lroundl: (x) => toLongSat(roundImpl(x)),
      llround: (x) => toLLongSat(roundImpl(x)),
      llroundf: (x) => toLLongSat(roundImpl(x)),
      llroundl: (x) => toLLongSat(roundImpl(x)),
      trunc: Math.trunc,
      truncf: asF32(Math.trunc),
      truncl: Math.trunc,
      fmod: (a, b) => a % b,
      fmodf: asF32((a, b) => a % b),
      fmodl: (a, b) => a % b,
      remainder: remainderImpl,
      remainderf: asF32(remainderImpl),
      remainderl: remainderImpl,
      remquo: remquoImpl,
      remquof: remquofImpl,
      remquol: remquoImpl,
      copysign: copysignImpl,
      copysignf: copysignfImpl,
      copysignl: copysignImpl,
      nan: nanImpl,
      nanf: nanfImpl,
      nanl: nanImpl,
      nextafter: nextafterImpl,
      nextafterf: nextafterfImpl,
      nextafterl: nextafterImpl,
      nexttoward: nextafterImpl,
      nexttowardf: nextafterfImpl,
      nexttowardl: nextafterImpl,
      fdim: fdimImpl,
      fdimf: asF32(fdimImpl),
      fdiml: fdimImpl,
      fmax: fmaxImpl,
      fmaxf: asF32(fmaxImpl),
      fmaxl: fmaxImpl,
      fmin: fminImpl,
      fminf: asF32(fminImpl),
      fminl: fminImpl,
      fma: fmaImpl,
      fmaf: fmafImpl,
      fmal: fmaImpl,
      // time
      time: (tloc) => {
        const sec = Math.floor(Date.now() / 1e3);
        if (tloc) writeU32(tloc, sec);
        return sec;
      },
      clock: () => Math.floor(performance.now() * 1e3),
      difftime: (a, b) => a - b,
      // TIME_UTC is the host wall clock — the same frame the
      // pthread layer's CLOCK_REALTIME abstimes use.
      timespec_get: (ts, base) => {
        if (base !== 1) return 0;
        const ms = Date.now();
        writeU32(ts, Math.floor(ms / 1e3));
        writeU32(ts + 4, ms % 1e3 * 1e6);
        return 1;
      }
    };
    if (fileShims) Object.assign(env, fileShims.env);
    const result = { env };
    Object.defineProperty(result, "reserveStatic", {
      value: reserveStatic,
      enumerable: false
    });
    Object.defineProperty(result, "asyncFileVariants", {
      value: fileShims ? { fopen: fileShims.fopenAsync } : {},
      enumerable: false
    });
    Object.defineProperty(result, "allocatorState", {
      value: allocState,
      enumerable: false
    });
    if (typeof errnoState.get !== "function") {
      Object.defineProperties(errnoState, {
        get: { value: () => errnoState.value },
        set: { value: (code) => setErrno(code) }
      });
    }
    Object.defineProperty(result, "errnoState", {
      value: errnoState,
      enumerable: false
    });
    if (typeof hErrnoState.get !== "function") {
      Object.defineProperties(hErrnoState, {
        get: { value: () => hErrnoState.value },
        set: { value: (code) => setHErrno(code) }
      });
    }
    Object.defineProperty(result, "hErrnoState", {
      value: hErrnoState,
      enumerable: false
    });
    return result;
  }
  var textEncoder, textDecoder, ShimExit, ALLOC_USED;
  var init_runtime_shims = __esm({
    "runtime-shims.mjs"() {
      textEncoder = new TextEncoder();
      textDecoder = new TextDecoder();
      ShimExit = class extends Error {
        constructor(code) {
          super(`tinyc: libc exit(${code})`);
          this.name = "ShimExit";
          this.exitCode = code;
        }
      };
      ALLOC_USED = 2702233105;
    }
  });

  // runtime-shims-files.mjs
  function createFileShims(ctx) {
    const textEncoder3 = new TextEncoder();
    const {
      u8,
      dv,
      readU32,
      writeU32,
      writeBytes,
      readCString,
      writeCStringBytes,
      setErrno,
      ERRNO,
      malloc,
      free,
      rawMalloc
    } = ctx;
    const backing = ctx.fileSystem ?? null;
    const memFiles = /* @__PURE__ */ new Map();
    const backingRead = backing ? (p) => backing.read(p) : (p) => memFiles.has(p) ? memFiles.get(p) : null;
    const backingWrite = backing ? (p, bytes) => backing.write(p, bytes) : (p, bytes) => {
      memFiles.set(p, bytes.slice());
    };
    const backingRemove = backing ? (p) => typeof backing.remove === "function" ? backing.remove(p) : false : (p) => memFiles.delete(p);
    const backingList = backing ? (p) => typeof backing.list === "function" ? backing.list(p) : null : (p) => {
      const prefix = p === "/" ? "/" : p + "/";
      return [...memFiles.keys()].filter((k) => k.startsWith(prefix));
    };
    function guestPath(ptr) {
      const raw = readCString(ptr);
      const parts = [];
      for (const seg of raw.split("/")) {
        if (seg === "" || seg === ".") continue;
        if (seg === "..") parts.pop();
        else parts.push(seg);
      }
      return "/" + parts.join("/");
    }
    const openFiles = /* @__PURE__ */ new Map();
    let nextHandle = 3;
    function flushStream(st) {
      backingWrite(st.path, st.data);
    }
    const streamOps = {
      getByte(handle) {
        const st = openFiles.get(handle);
        if (!st || !st.readable) return -1;
        if (st.unget.length) return st.unget.pop();
        if (st.pos >= st.data.length) {
          st.eof = true;
          return -1;
        }
        return st.data[st.pos++];
      },
      unget(handle, c) {
        const st = openFiles.get(handle);
        if (st) {
          st.unget.push(c & 255);
          st.eof = false;
        }
      },
      read(handle, n) {
        const st = openFiles.get(handle);
        if (!st || !st.readable) return new Uint8Array(0);
        const parts = [];
        let got = 0;
        while (got < n && st.unget.length) {
          parts.push(Uint8Array.of(st.unget.pop()));
          got++;
        }
        if (got < n) {
          const take = Math.min(n - got, st.data.length - st.pos);
          if (take > 0) {
            parts.push(st.data.slice(st.pos, st.pos + take));
            st.pos += take;
            got += take;
          }
        }
        if (got < n) st.eof = true;
        const out = new Uint8Array(got);
        let at = 0;
        for (const p of parts) {
          out.set(p, at);
          at += p.length;
        }
        return out;
      },
      write(handle, bytes) {
        const st = openFiles.get(handle);
        if (!st || !st.writable) return 0;
        if (st.append) st.pos = st.data.length;
        const end = st.pos + bytes.length;
        if (end > st.data.length) {
          const grown = new Uint8Array(end);
          grown.set(st.data);
          st.data = grown;
        }
        st.data.set(bytes, st.pos);
        st.pos = end;
        flushStream(st);
        return bytes.length;
      },
      // setvbuf's file arm: record the requested mode on the
      // stream (a no-op behaviorally — writes go through as
      // they happen); answers whether the handle is an open
      // file at all.
      noteBuffer(handle, buf, mode, size) {
        const st = openFiles.get(handle);
        if (!st) return false;
        st.bufMode = mode;
        st.bufPtr = buf;
        st.bufSize = size;
        return true;
      }
    };
    function fopen(pathPtr, modePtr) {
      const path = guestPath(pathPtr);
      const mode = readCString(modePtr);
      const base = mode[0];
      if (base !== "r" && base !== "w" && base !== "a") {
        setErrno(ERRNO.EINVAL);
        return 0;
      }
      const plus = mode.includes("+");
      if (base === "r") {
        const data = backingRead(path);
        if (data == null) {
          setErrno(ERRNO.ENOENT);
          return 0;
        }
        const handle2 = nextHandle++;
        openFiles.set(handle2, {
          path,
          data: data.slice(),
          pos: 0,
          readable: true,
          writable: plus,
          append: false,
          eof: false,
          err: false,
          unget: []
        });
        return handle2;
      }
      if (base === "w") {
        if (mode.includes("x") && backingRead(path) != null) {
          setErrno(ERRNO.EEXIST);
          return 0;
        }
        const handle2 = nextHandle++;
        const st = {
          path,
          data: new Uint8Array(0),
          pos: 0,
          readable: plus,
          writable: true,
          append: false,
          eof: false,
          err: false,
          unget: []
        };
        openFiles.set(handle2, st);
        flushStream(st);
        return handle2;
      }
      const existing = backingRead(path);
      const handle = nextHandle++;
      openFiles.set(handle, {
        path,
        data: existing ? existing.slice() : new Uint8Array(0),
        pos: existing ? existing.length : 0,
        readable: plus,
        writable: true,
        append: true,
        eof: false,
        err: false,
        unget: []
      });
      return handle;
    }
    async function fopenAsync(pathPtr, modePtr) {
      if (backing && typeof backing.readAsync === "function" && readCString(modePtr).startsWith("r")) {
        const path = guestPath(pathPtr);
        if (backingRead(path) == null) {
          await backing.readAsync(path);
        }
      }
      return fopen(pathPtr, modePtr);
    }
    function fclose(handle) {
      const st = openFiles.get(handle);
      if (!st) return handle >= 0 && handle <= 2 ? 0 : -1;
      if (st.temp) backingRemove(st.path);
      else flushStream(st);
      openFiles.delete(handle);
      return 0;
    }
    function fflush(handle) {
      if (handle === 0) {
        for (const st2 of openFiles.values()) flushStream(st2);
        return 0;
      }
      const st = openFiles.get(handle);
      if (st) flushStream(st);
      return 0;
    }
    function fseek(handle, offset, whence) {
      const st = openFiles.get(handle);
      if (!st) return -1;
      const base = whence === 0 ? 0 : whence === 1 ? st.pos : st.data.length;
      const np = base + offset;
      if (np < 0) {
        st.err = true;
        setErrno(ERRNO.EINVAL);
        return -1;
      }
      st.pos = np;
      st.eof = false;
      st.unget.length = 0;
      return 0;
    }
    function ftell(handle) {
      const st = openFiles.get(handle);
      return st ? st.pos : -1;
    }
    function rewind(handle) {
      const st = openFiles.get(handle);
      if (!st) return;
      st.pos = 0;
      st.eof = false;
      st.err = false;
      st.unget.length = 0;
    }
    function fgetpos(handle, posPtr) {
      const st = openFiles.get(handle);
      if (!st) return -1;
      dv().setBigInt64(posPtr, BigInt(st.pos), true);
      return 0;
    }
    function fsetpos(handle, posPtr) {
      return fseek(handle, Number(dv().getBigInt64(posPtr, true)), 0);
    }
    function feof(handle) {
      if (handle === 0) return ctx.isStdinEof() ? 1 : 0;
      const st = openFiles.get(handle);
      return st && st.eof ? 1 : 0;
    }
    function ferror(handle) {
      const st = openFiles.get(handle);
      return st && st.err ? 1 : 0;
    }
    function clearerr(handle) {
      if (handle === 0) {
        ctx.setStdinEof(false);
        return;
      }
      const st = openFiles.get(handle);
      if (st) {
        st.eof = false;
        st.err = false;
      }
    }
    function freopen(pathPtr, modePtr, handle) {
      if (!pathPtr) return handle;
      const st = openFiles.get(handle);
      if (st) {
        flushStream(st);
        openFiles.delete(handle);
      }
      const fresh = fopen(pathPtr, modePtr);
      if (!fresh) return 0;
      const nst = openFiles.get(fresh);
      openFiles.delete(fresh);
      openFiles.set(handle, nst);
      return handle;
    }
    function removeFile(pathPtr) {
      if (backingRemove(guestPath(pathPtr))) return 0;
      setErrno(ERRNO.ENOENT);
      return -1;
    }
    function renameFile(oldPtr, newPtr) {
      const data = backingRead(guestPath(oldPtr));
      if (data == null) {
        setErrno(ERRNO.ENOENT);
        return -1;
      }
      backingWrite(guestPath(newPtr), data);
      backingRemove(guestPath(oldPtr));
      return 0;
    }
    const STAT_SIZE = 52;
    const S_IFREG = 32768;
    const S_IFDIR = 16384;
    function dirChildren(p) {
      const files = backingList(p);
      if (files == null) return null;
      const prefix = p === "/" ? "/" : p + "/";
      const seen = /* @__PURE__ */ new Set();
      const names = [];
      for (const f of files) {
        if (!f.startsWith(prefix)) continue;
        const seg = f.slice(prefix.length).split("/")[0];
        if (seg && !seen.has(seg)) {
          seen.add(seg);
          names.push(seg);
        }
      }
      names.sort();
      return names;
    }
    function statPath(pathPtr, bufPtr) {
      const p = guestPath(pathPtr);
      const data = backingRead(p);
      writeBytes(bufPtr, new Uint8Array(STAT_SIZE));
      if (data != null) {
        writeU32(bufPtr + 8, S_IFREG | 420);
        writeU32(bufPtr + 12, 1);
        writeU32(bufPtr + 28, data.length);
        return 0;
      }
      if (p === "/" || (dirChildren(p)?.length ?? 0) > 0) {
        writeU32(bufPtr + 8, S_IFDIR | 493);
        writeU32(bufPtr + 12, 2);
        return 0;
      }
      setErrno(ERRNO.ENOENT);
      return -1;
    }
    const openDirs = /* @__PURE__ */ new Map();
    let nextDirId = 1;
    function opendir(pathPtr) {
      const p = guestPath(pathPtr);
      const names = dirChildren(p);
      if (names == null) {
        setErrno(ERRNO.ENOSYS);
        return 0;
      }
      if (p !== "/" && names.length === 0 && backingRead(p) == null) {
        setErrno(ERRNO.ENOENT);
        return 0;
      }
      const id = nextDirId++;
      const dirPtr = malloc(4);
      const direntPtr = malloc(12);
      if (!dirPtr || !direntPtr) {
        free(dirPtr);
        free(direntPtr);
        setErrno(ERRNO.ENOMEM);
        return 0;
      }
      writeU32(dirPtr, id);
      openDirs.set(id, {
        names: [".", "..", ...names],
        at: 0,
        direntPtr,
        namePtr: 0
      });
      return dirPtr;
    }
    function readdir(dirPtr) {
      const st = openDirs.get(readU32(dirPtr));
      if (!st) {
        setErrno(ERRNO.EBADF);
        return 0;
      }
      if (st.at >= st.names.length) return 0;
      const name = st.names[st.at++];
      if (st.namePtr) {
        free(st.namePtr);
        st.namePtr = 0;
      }
      const bytes = textEncoder3.encode(name);
      st.namePtr = malloc(bytes.length + 1);
      if (!st.namePtr) {
        setErrno(ERRNO.ENOMEM);
        return 0;
      }
      writeCStringBytes(st.namePtr, bytes);
      writeU32(st.direntPtr, 0);
      dv().setUint16(st.direntPtr + 4, 0, true);
      dv().setUint16(st.direntPtr + 6, bytes.length, true);
      writeU32(st.direntPtr + 8, st.namePtr);
      return st.direntPtr;
    }
    function closedir(dirPtr) {
      const id = readU32(dirPtr);
      const st = openDirs.get(id);
      if (!st) {
        setErrno(ERRNO.EBADF);
        return -1;
      }
      openDirs.delete(id);
      if (st.namePtr) free(st.namePtr);
      free(st.direntPtr);
      free(dirPtr);
      return 0;
    }
    function fdopen(fd, modePtr) {
      const base = readCString(modePtr)[0];
      if (base !== "r" && base !== "w" && base !== "a") {
        setErrno(ERRNO.EINVAL);
        return 0;
      }
      if (fd >= 0 && fd <= 2) return fd;
      if (!openFiles.has(fd)) {
        setErrno(ERRNO.EBADF);
        return 0;
      }
      return fd;
    }
    let tmpfileCounter = 0;
    function tmpfile() {
      let path;
      do {
        tmpfileCounter++;
        const rand = Math.floor(Math.random() * 4294967296).toString(36);
        path = `/tmpfile-${tmpfileCounter.toString(36)}-${rand}`;
      } while (backingRead(path) != null);
      const handle = nextHandle++;
      const st = {
        path,
        data: new Uint8Array(0),
        pos: 0,
        readable: true,
        writable: true,
        append: false,
        eof: false,
        err: false,
        unget: [],
        temp: true
      };
      openFiles.set(handle, st);
      flushStream(st);
      return handle;
    }
    let tmpnamCounter = 0;
    let tmpnamBuffer = 0;
    function tmpnam(s) {
      let path;
      do {
        tmpnamCounter++;
        const rand = Math.floor(Math.random() * 4294967296).toString(36);
        path = `/tmpnam-${tmpnamCounter.toString(36)}-${rand}`;
      } while (backingRead(path) != null);
      if (!s && !tmpnamBuffer) tmpnamBuffer = rawMalloc(64);
      const target = s || tmpnamBuffer;
      writeCStringBytes(target, textEncoder3.encode(path));
      return target;
    }
    return {
      env: {
        fopen,
        fclose,
        fflush,
        fseek,
        ftell,
        rewind,
        fgetpos,
        fsetpos,
        feof,
        ferror,
        clearerr,
        freopen,
        remove: removeFile,
        rename: renameFile,
        stat: statPath,
        lstat: statPath,
        opendir,
        readdir,
        closedir,
        fdopen,
        tmpfile,
        tmpnam
      },
      fopenAsync,
      streamOps
    };
  }
  function defaultFileBaseHref() {
    if (PAGE_DIR_HREF) return PAGE_DIR_HREF;
    if (SCRIPT_DIR_HREF) return SCRIPT_DIR_HREF;
    try {
      return new URL("./", MODULE_URL).href;
    } catch {
      return null;
    }
  }
  function fileRegistryBytes(path) {
    const reg = globalThis[FILE_REGISTRY];
    if (!reg || typeof reg !== "object") return null;
    const value = reg[path];
    if (value == null) return null;
    if (value instanceof Uint8Array) return value;
    if (typeof value === "string") {
      try {
        const bin = atob(value);
        const out = new Uint8Array(bin.length);
        for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
        return out;
      } catch {
        return null;
      }
    }
    if (Array.isArray(value)) return Uint8Array.from(value);
    return null;
  }
  async function retrieveFileBytes(url, vfsPath) {
    let protocol = null;
    try {
      protocol = new URL(url).protocol;
    } catch {
      return null;
    }
    if (protocol === "file:") {
      const seeded = fileRegistryBytes(vfsPath);
      if (seeded) return seeded;
      if (typeof document === "undefined" || !document.head) return null;
      await new Promise((resolve) => {
        const el = document.createElement("script");
        el.src = url;
        el.async = true;
        el.onload = () => {
          el.remove();
          resolve();
        };
        el.onerror = () => {
          el.remove();
          resolve();
        };
        document.head.appendChild(el);
      });
      return fileRegistryBytes(vfsPath);
    }
    try {
      const res = await fetch(url);
      if (!res.ok) return null;
      return new Uint8Array(await res.arrayBuffer());
    } catch {
      return null;
    }
  }
  function fileResolutionState(store) {
    let state = fileResolutionStates.get(store);
    if (!state) {
      state = { memory: /* @__PURE__ */ new Map(), inflight: /* @__PURE__ */ new Map() };
      fileResolutionStates.set(store, state);
    }
    return state;
  }
  function withFileResolution(store, options = {}) {
    let baseHref = options.baseHref || defaultFileBaseHref();
    if (baseHref && !baseHref.endsWith("/")) baseHref += "/";
    const { memory, inflight } = fileResolutionState(store);
    const read = (path) => {
      const local = store.read(path);
      if (local !== null && local !== void 0) return local;
      return memory.has(path) ? memory.get(path) : null;
    };
    const readAsync = (path) => {
      const local = store.read(path);
      if (local !== null && local !== void 0) {
        return Promise.resolve(local);
      }
      if (memory.has(path)) {
        const bytes = memory.get(path);
        try {
          const written = store.write(path, bytes);
          if (written && typeof written.then === "function") {
            written.then(() => {
              memory.delete(path);
            }, () => {
            });
          } else {
            memory.delete(path);
          }
        } catch {
        }
        return Promise.resolve(bytes);
      }
      if (!baseHref) return Promise.resolve(null);
      let pending = inflight.get(path);
      if (!pending) {
        pending = (async () => {
          try {
            const url = new URL(
              String(path).replace(/^\/+/, ""),
              baseHref
            ).href;
            const bytes = await retrieveFileBytes(url, path);
            if (bytes === null) return null;
            try {
              const written = store.write(path, bytes);
              if (written && typeof written.then === "function") {
                written.then(void 0, () => {
                  memory.set(path, bytes);
                });
              }
            } catch {
              memory.set(path, bytes);
            }
            return bytes;
          } catch {
            return null;
          } finally {
            inflight.delete(path);
          }
        })();
        inflight.set(path, pending);
      }
      return pending;
    };
    return {
      read,
      readAsync,
      write(path, data) {
        const result = store.write(path, data);
        memory.delete(path);
        return result;
      },
      remove(path) {
        const result = typeof store.remove === "function" ? store.remove(path) : false;
        memory.delete(path);
        return result;
      },
      list(prefix) {
        return typeof store.list === "function" ? store.list(prefix) : null;
      }
    };
  }
  var import_meta, SCRIPT_DIR_HREF, MODULE_URL, PAGE_DIR_HREF, FILE_REGISTRY, fileResolutionStates;
  var init_runtime_shims_files = __esm({
    "runtime-shims-files.mjs"() {
      import_meta = {};
      SCRIPT_DIR_HREF = (() => {
        try {
          const script = typeof document !== "undefined" ? document.currentScript : null;
          if (script && script.src) return new URL(".", script.src).href;
        } catch {
        }
        return null;
      })();
      MODULE_URL = (() => {
        try {
          return import_meta.url || null;
        } catch {
          return null;
        }
      })();
      PAGE_DIR_HREF = (() => {
        try {
          if (typeof location !== "undefined" && location.href) {
            return new URL(".", location.href).href;
          }
        } catch {
        }
        return null;
      })();
      FILE_REGISTRY = "__TINYC_FILE_REGISTRY__";
      fileResolutionStates = /* @__PURE__ */ new WeakMap();
    }
  });

  // wasi-fd-layer.mjs
  function createWasiFileLayer(ctx) {
    const textEncoder3 = new TextEncoder();
    const textDecoder3 = new TextDecoder();
    const { store, holder, fds, claimFd } = ctx;
    const iovecs = ctx.iovecs;
    const writeFdstat = ctx.writeFdstat;
    const E = ctx.consts.E;
    const WASI_FILETYPE2 = ctx.consts.WASI_FILETYPE;
    const WASI_FILE_RIGHTS2 = ctx.consts.WASI_FILE_RIGHTS;
    const WASI_DIR_RIGHTS2 = ctx.consts.WASI_DIR_RIGHTS;
    const WASI_DIR_RIGHTS_INHERITING2 = ctx.consts.WASI_DIR_RIGHTS_INHERITING;
    const mem = () => holder.memory;
    const view = () => new DataView(mem().buffer);
    const bytes = () => new Uint8Array(mem().buffer);
    fds.set(3, { kind: "dir", path: "/" });
    const dirs = /* @__PURE__ */ new Set(["/"]);
    const isFilePath = (p) => store !== null && store.read(p) !== null;
    function dirChildren(p) {
      const out = /* @__PURE__ */ new Map();
      if (!store) return out;
      const prefix = p === "/" ? "/" : `${p}/`;
      const listed = store.list(p) ?? [];
      for (const item of listed) {
        let rel = item.startsWith(prefix) ? item.slice(prefix.length) : item;
        if (!rel) continue;
        const slash = rel.indexOf("/");
        if (slash >= 0) {
          out.set(rel.slice(0, slash), true);
        } else if (!out.has(rel)) {
          out.set(rel, false);
        }
      }
      for (const d of dirs) {
        if (d === p) continue;
        const parent = d.slice(0, d.lastIndexOf("/")) || "/";
        if (parent === p) out.set(d.slice(d.lastIndexOf("/") + 1), true);
      }
      return out;
    }
    const isDirPath = (p) => store !== null && (p === "/" || dirs.has(p) || dirChildren(p).size > 0);
    function resolvePath(base, path) {
      const parts = base === "/" ? [] : base.split("/").filter(Boolean);
      const floor = parts.length;
      for (const seg of path.split("/")) {
        if (seg === "" || seg === ".") continue;
        if (seg === "..") {
          if (parts.length <= floor) return null;
          parts.pop();
        } else {
          parts.push(seg);
        }
      }
      return `/${parts.join("/")}`;
    }
    const readGuestString = (ptr, len) => textDecoder3.decode(bytes().subarray(ptr, ptr + len));
    function inoOf(p) {
      let h = 2166136261;
      for (let i = 0; i < p.length; i++) {
        h ^= p.charCodeAt(i);
        h = Math.imul(h, 16777619);
      }
      return h >>> 0;
    }
    function fileData(e) {
      if (e.data === null) {
        const b = store.read(e.path);
        e.data = b ? b.slice() : new Uint8Array(0);
      }
      return e.data;
    }
    function flushFile(e) {
      if (e.data !== null) store.write(e.path, e.data);
    }
    function writeFilestat(ptr, filetype, size, ino) {
      const v = view();
      const m = bytes();
      m.fill(0, ptr, ptr + 64);
      v.setBigUint64(ptr + 8, BigInt(ino), true);
      m[ptr + 16] = filetype;
      v.setBigUint64(ptr + 24, 1n, true);
      v.setBigUint64(ptr + 32, BigInt(size), true);
    }
    function readFileInto(e, iovs, iovsLen, at) {
      const m = bytes();
      const data = fileData(e);
      let pos = at === null ? e.offset : at;
      let total = 0;
      for (const [ptr, len] of iovecs(iovs, iovsLen)) {
        const n = Math.max(0, Math.min(len, data.length - pos));
        if (n > 0) m.set(data.subarray(pos, pos + n), ptr);
        pos += n;
        total += n;
        if (n < len) break;
      }
      if (at === null) e.offset = pos;
      return total;
    }
    function writeFileFrom(e, iovs, iovsLen, at) {
      const m = bytes();
      let pos = at === null ? e.append ? fileData(e).length : e.offset : at;
      let total = 0;
      for (const [ptr, len] of iovecs(iovs, iovsLen)) {
        if (len === 0) continue;
        let data = fileData(e);
        if (pos + len > data.length) {
          const grown = new Uint8Array(pos + len);
          grown.set(data);
          e.data = grown;
          data = grown;
        }
        data.set(m.subarray(ptr, ptr + len), pos);
        pos += len;
        total += len;
      }
      if (total > 0) flushFile(e);
      if (at === null) e.offset = pos;
      return total;
    }
    const entries = {
      fd_allocate(fd, offset, len) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (e.kind !== "file") return E.INVAL;
        const end = Number(offset) + Number(len);
        const data = fileData(e);
        if (end > data.length) {
          const grown = new Uint8Array(end);
          grown.set(data);
          e.data = grown;
          flushFile(e);
        }
        return E.SUCCESS;
      },
      fd_filestat_get(fd, ptr) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (!mem()) return E.FAULT;
        if (e.kind === "file") {
          writeFilestat(
            ptr,
            WASI_FILETYPE2.REGULAR_FILE,
            fileData(e).length,
            inoOf(e.path)
          );
        } else if (e.kind === "dir") {
          writeFilestat(ptr, WASI_FILETYPE2.DIRECTORY, 0, inoOf(e.path));
        } else {
          writeFilestat(ptr, WASI_FILETYPE2.CHARACTER_DEVICE, 0, 0);
        }
        return E.SUCCESS;
      },
      fd_filestat_set_size(fd, size) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (e.kind !== "file") return E.INVAL;
        const n = Number(size);
        const data = fileData(e);
        if (n !== data.length) {
          const next = new Uint8Array(n);
          next.set(data.subarray(0, Math.min(n, data.length)));
          e.data = next;
          flushFile(e);
        }
        if (e.offset > n) e.offset = n;
        return E.SUCCESS;
      },
      fd_pread(fd, iovs, iovsLen, offset, nreadPtr) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (!mem()) return E.FAULT;
        if (e.kind === "dir") return E.ISDIR;
        if (e.kind !== "file") return E.BADF;
        const n = readFileInto(e, iovs, iovsLen, Number(offset));
        view().setUint32(nreadPtr, n, true);
        return E.SUCCESS;
      },
      fd_pwrite(fd, iovs, iovsLen, offset, nwrittenPtr) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (!mem()) return E.FAULT;
        if (e.kind === "dir") return E.ISDIR;
        if (e.kind !== "file") return E.BADF;
        const n = writeFileFrom(e, iovs, iovsLen, Number(offset));
        view().setUint32(nwrittenPtr, n, true);
        return E.SUCCESS;
      },
      fd_readdir(fd, bufPtr, bufLen, cookie, bufusedPtr) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (!mem()) return E.FAULT;
        if (e.kind !== "dir") return E.NOTDIR;
        const children = dirChildren(e.path);
        const names = [".", "..", ...children.keys()];
        const v = view();
        const m = bytes();
        let written = 0;
        const start = Number(cookie);
        for (let i = start; i < names.length; i++) {
          const name = names[i];
          const isDir = name === "." || name === ".." || children.get(name) === true;
          const nameBytes = textEncoder3.encode(name);
          const need = 24 + nameBytes.length;
          if (written + need > bufLen) {
            if (written === 0 && bufLen > 24) {
              v.setBigUint64(bufPtr, BigInt(i + 1), true);
              v.setBigUint64(
                bufPtr + 8,
                BigInt(inoOf(`${e.path}/${name}`)),
                true
              );
              v.setUint32(bufPtr + 16, nameBytes.length, true);
              m[bufPtr + 20] = isDir ? WASI_FILETYPE2.DIRECTORY : WASI_FILETYPE2.REGULAR_FILE;
              m.set(nameBytes.subarray(0, bufLen - 24), bufPtr + 24);
              written = bufLen;
            }
            break;
          }
          const at = bufPtr + written;
          v.setBigUint64(at, BigInt(i + 1), true);
          v.setBigUint64(at + 8, BigInt(inoOf(`${e.path}/${name}`)), true);
          v.setUint32(at + 16, nameBytes.length, true);
          m[at + 20] = isDir ? WASI_FILETYPE2.DIRECTORY : WASI_FILETYPE2.REGULAR_FILE;
          m.set(nameBytes, at + 24);
          written += need;
        }
        v.setUint32(bufusedPtr, written, true);
        return E.SUCCESS;
      },
      path_create_directory(fd, pathPtr, pathLen) {
        if (!store) return E.NOSYS;
        const dir = fds.get(fd);
        if (!dir) return E.BADF;
        if (dir.kind !== "dir") return E.NOTDIR;
        if (!mem()) return E.FAULT;
        const resolved = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
        if (resolved === null) return E.NOTCAPABLE;
        if (isDirPath(resolved) || isFilePath(resolved)) return E.EXIST;
        dirs.add(resolved);
        return E.SUCCESS;
      },
      path_filestat_get(fd, _flags, pathPtr, pathLen, ptr) {
        if (!store) return E.NOSYS;
        const dir = fds.get(fd);
        if (!dir) return E.BADF;
        if (dir.kind !== "dir") return E.NOTDIR;
        if (!mem()) return E.FAULT;
        const resolved = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
        if (resolved === null) return E.NOTCAPABLE;
        if (isFilePath(resolved)) {
          writeFilestat(
            ptr,
            WASI_FILETYPE2.REGULAR_FILE,
            store.read(resolved).length,
            inoOf(resolved)
          );
          return E.SUCCESS;
        }
        if (isDirPath(resolved)) {
          writeFilestat(ptr, WASI_FILETYPE2.DIRECTORY, 0, inoOf(resolved));
          return E.SUCCESS;
        }
        return E.NOENT;
      },
      path_filestat_set_times(fd, _flags, pathPtr, pathLen, _atim, _mtim, _flags2) {
        if (!store) return E.NOSYS;
        const dir = fds.get(fd);
        if (!dir) return E.BADF;
        if (dir.kind !== "dir") return E.NOTDIR;
        if (!mem()) return E.FAULT;
        const resolved = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
        if (resolved === null) return E.NOTCAPABLE;
        return isFilePath(resolved) || isDirPath(resolved) ? E.SUCCESS : E.NOENT;
      },
      path_link(_fd1, _f1, _p1, _l1, _fd2, _f2, _p2, _l2) {
        return E.NOSYS;
      },
      path_open(dirfd, _dirflags, pathPtr, pathLen, oflags, _rightsBase, _rightsInheriting, fdflags, resultPtr) {
        if (!store) return E.NOSYS;
        const dir = fds.get(dirfd);
        if (!dir) return E.BADF;
        if (dir.kind !== "dir") return E.NOTDIR;
        if (!mem()) return E.FAULT;
        const resolved = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
        if (resolved === null) return E.NOTCAPABLE;
        const wantDir = (oflags & 2) !== 0;
        const existsFile = isFilePath(resolved);
        const existsDir = isDirPath(resolved);
        if (existsDir && !wantDir) return E.ISDIR;
        if (existsFile && wantDir) return E.NOTDIR;
        if (!existsFile && !existsDir) {
          if ((oflags & 1) === 0) return E.NOENT;
          if (wantDir) {
            dirs.add(resolved);
          } else {
            store.write(resolved, new Uint8Array(0));
          }
        } else if ((oflags & 1) !== 0 && (oflags & 4) !== 0) {
          return E.EXIST;
        }
        let fd;
        if (wantDir || existsDir) {
          fd = claimFd({ kind: "dir", path: resolved });
        } else {
          const entry = {
            kind: "file",
            path: resolved,
            offset: 0,
            append: (fdflags & 1) !== 0,
            data: null
          };
          fd = claimFd(entry);
          if ((oflags & 8) !== 0) {
            entry.data = new Uint8Array(0);
            flushFile(entry);
          }
        }
        view().setUint32(resultPtr, fd, true);
        return E.SUCCESS;
      },
      path_readlink(_fd, _p, _l, _buf, _bufLen, _nreadPtr) {
        return E.NOSYS;
      },
      path_remove_directory(fd, pathPtr, pathLen) {
        if (!store) return E.NOSYS;
        const dir = fds.get(fd);
        if (!dir) return E.BADF;
        if (dir.kind !== "dir") return E.NOTDIR;
        if (!mem()) return E.FAULT;
        const resolved = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
        if (resolved === null) return E.NOTCAPABLE;
        if (resolved === "/") return E.PERM;
        if (!isDirPath(resolved)) {
          return isFilePath(resolved) ? E.NOTDIR : E.NOENT;
        }
        if (dirChildren(resolved).size > 0) return E.NOTEMPTY;
        dirs.delete(resolved);
        return E.SUCCESS;
      },
      path_rename(fd, pathPtr, pathLen, newFd, newPathPtr, newPathLen) {
        if (!store) return E.NOSYS;
        const dir = fds.get(fd);
        const dir2 = fds.get(newFd);
        if (!dir || !dir2) return E.BADF;
        if (dir.kind !== "dir" || dir2.kind !== "dir") return E.NOTDIR;
        if (!mem()) return E.FAULT;
        const src = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
        const dst = resolvePath(dir2.path, readGuestString(newPathPtr, newPathLen));
        if (src === null || dst === null) return E.NOTCAPABLE;
        if (isFilePath(src)) {
          if (isDirPath(dst)) return E.ISDIR;
          store.write(dst, store.read(src));
          store.remove(src);
          return E.SUCCESS;
        }
        if (isDirPath(src)) {
          if (isFilePath(dst)) return E.NOTDIR;
          const prefix = `${src}/`;
          const moved = [];
          for (const key of store.list("/") ?? []) {
            if (key.startsWith(prefix)) moved.push(key);
          }
          for (const key of moved) {
            store.write(dst + key.slice(src.length), store.read(key));
            store.remove(key);
          }
          for (const d of [...dirs]) {
            if (d === src || d.startsWith(prefix)) {
              dirs.delete(d);
              dirs.add(dst + d.slice(src.length));
            }
          }
          return E.SUCCESS;
        }
        return E.NOENT;
      },
      path_symlink(_p1, _l1, _fd, _p2, _l2) {
        return E.NOSYS;
      },
      path_unlink_file(fd, pathPtr, pathLen) {
        if (!store) return E.NOSYS;
        const dir = fds.get(fd);
        if (!dir) return E.BADF;
        if (dir.kind !== "dir") return E.NOTDIR;
        if (!mem()) return E.FAULT;
        const resolved = resolvePath(dir.path, readGuestString(pathPtr, pathLen));
        if (resolved === null) return E.NOTCAPABLE;
        if (!isFilePath(resolved)) {
          return isDirPath(resolved) ? E.ISDIR : E.NOENT;
        }
        store.remove(resolved);
        return E.SUCCESS;
      }
    };
    async function pathOpenAsync(dirfd, dirflags, pathPtr, pathLen, oflags, fsRightsBase, fsRightsInheriting, fdFlags, resultPtr) {
      if (store && typeof store.readAsync === "function" && (Number(oflags) & 1) === 0) {
        const dir = fds.get(dirfd);
        if (dir && dir.kind === "dir" && mem()) {
          const resolved = resolvePath(
            dir.path,
            readGuestString(pathPtr, pathLen)
          );
          if (resolved !== null && resolved !== "/" && !isFilePath(resolved) && !isDirPath(resolved)) {
            await store.readAsync(resolved);
          }
        }
      }
      return entries.path_open(
        dirfd,
        dirflags,
        pathPtr,
        pathLen,
        oflags,
        fsRightsBase,
        fsRightsInheriting,
        fdFlags,
        resultPtr
      );
    }
    const hooks = {
      readInto: readFileInto,
      writeFrom: writeFileFrom,
      flush: flushFile,
      dataLength: (e) => fileData(e).length,
      // The dir/file arms of the core fd_fdstat_get.
      fdstat(e, ptr) {
        if (e.kind === "dir") {
          writeFdstat(
            ptr,
            WASI_FILETYPE2.DIRECTORY,
            0,
            WASI_DIR_RIGHTS2,
            WASI_DIR_RIGHTS_INHERITING2
          );
          return true;
        }
        if (e.kind === "file") {
          writeFdstat(
            ptr,
            WASI_FILETYPE2.REGULAR_FILE,
            e.append ? 1 : 0,
            WASI_FILE_RIGHTS2,
            0n
          );
          return true;
        }
        return false;
      }
    };
    return { entries, pathOpenAsync, pathOpen: entries.path_open, hooks };
  }
  var init_wasi_fd_layer = __esm({
    "wasi-fd-layer.mjs"() {
    }
  });

  // vfs-store.mjs
  function createFsStore(target, options = {}) {
    if (options.fsStore) return options.fsStore;
    if (typeof options.storeFactory === "function") {
      return options.storeFactory(target);
    }
    if (typeof globalThis.indexedDB !== "undefined" && globalThis.indexedDB) {
      return new IndexedDbFsStore(`tinyc-web-fs-${target}`);
    }
    return new MemoryFsStore();
  }
  async function openFsStore(target, options = {}) {
    const injected = Boolean(options.fsStore) || typeof options.storeFactory === "function";
    let store = await createFsStore(target, options);
    try {
      await store.open();
    } catch (err) {
      if (injected || store.kind !== "indexeddb") throw err;
      store = new MemoryFsStore();
      await store.open();
    }
    return store;
  }
  var MemoryFsStore, IndexedDbFsStore;
  var init_vfs_store = __esm({
    "vfs-store.mjs"() {
      MemoryFsStore = class {
        constructor() {
          this.kind = "memory";
          this._records = /* @__PURE__ */ new Map();
          this.index = /* @__PURE__ */ new Map();
        }
        async open() {
          this.index = /* @__PURE__ */ new Map();
          for (const [path, rec] of this._records) {
            this.index.set(path, { size: rec.size, mtime: rec.mtime });
          }
          return this.index;
        }
        async get(path) {
          const rec = this._records.get(path);
          return rec ? { bytes: rec.bytes, size: rec.size, mtime: rec.mtime } : null;
        }
        async put(path, record) {
          this._records.set(path, {
            bytes: record.bytes,
            size: record.size,
            mtime: record.mtime
          });
        }
        async delete(path) {
          this._records.delete(path);
        }
        async close() {
        }
      };
      IndexedDbFsStore = class {
        constructor(dbName) {
          this.kind = "indexeddb";
          this.dbName = dbName;
          this.index = /* @__PURE__ */ new Map();
          this._db = null;
        }
        _openDatabase() {
          return new Promise((resolve, reject) => {
            const req = globalThis.indexedDB.open(this.dbName, 1);
            req.onupgradeneeded = () => {
              const db = req.result;
              if (!db.objectStoreNames.contains("files")) db.createObjectStore("files");
            };
            req.onsuccess = () => resolve(req.result);
            req.onerror = () => reject(req.error);
          });
        }
        async open() {
          this._db = await this._openDatabase();
          this.index = /* @__PURE__ */ new Map();
          await new Promise((resolve, reject) => {
            const tx = this._db.transaction("files", "readonly");
            const req = tx.objectStore("files").openCursor();
            req.onsuccess = () => {
              const cursor = req.result;
              if (!cursor) {
                resolve();
                return;
              }
              const value = cursor.value;
              this.index.set(cursor.key, { size: value.size, mtime: value.mtime });
              cursor.continue();
            };
            req.onerror = () => reject(req.error);
            tx.onerror = () => reject(tx.error);
          });
          return this.index;
        }
        _request(request) {
          return new Promise((resolve, reject) => {
            request.onsuccess = () => resolve(request.result);
            request.onerror = () => reject(request.error);
          });
        }
        _transactionDone(tx) {
          return new Promise((resolve, reject) => {
            tx.oncomplete = () => resolve();
            tx.onerror = () => reject(tx.error);
            tx.onabort = () => reject(tx.error);
          });
        }
        async get(path) {
          const tx = this._db.transaction("files", "readonly");
          const rec = await this._request(tx.objectStore("files").get(path));
          return rec ?? null;
        }
        async put(path, record) {
          const tx = this._db.transaction("files", "readwrite");
          tx.objectStore("files").put(
            { bytes: record.bytes, size: record.size, mtime: record.mtime },
            path
          );
          await this._transactionDone(tx);
        }
        async delete(path) {
          const tx = this._db.transaction("files", "readwrite");
          tx.objectStore("files").delete(path);
          await this._transactionDone(tx);
        }
        async close() {
          if (this._db) {
            this._db.close();
            this._db = null;
          }
        }
      };
    }
  });

  // threads.mjs
  function jspiError(what) {
    return new Error(
      `tinyc: ${what}: the simulated thread tier needs to park a direct module's stack, which requires WebAssembly.promising (JSPI); this engine does not provide it`
    );
  }
  function isProcessExit(err) {
    return err && (err.name === "ShimExit" || err.name === "WasiExit") && typeof err.exitCode === "number";
  }
  function mutexAttempt(ctx, thread, m) {
    const proc = ctx.proc;
    const kind = proc._readI32(m + MUTEX_KIND);
    if (kind === -1) return { code: EINVAL };
    const state = proc._readI32(m + MUTEX_STATE);
    if (state === 0) {
      proc._writeI32(m + MUTEX_STATE, 1);
      proc._writeI32(m + MUTEX_OWNER, thread.id);
      proc._writeI32(m + MUTEX_COUNT, 1);
      return { code: 0 };
    }
    if (proc._readI32(m + MUTEX_OWNER) === thread.id) {
      if (kind === 2) {
        const count = proc._readI32(m + MUTEX_COUNT);
        if (count >= 2147483647) return { code: EDEADLK };
        proc._writeI32(m + MUTEX_COUNT, count + 1);
        return { code: 0 };
      }
      if (kind === 1) return { code: EDEADLK };
      return { block: true };
    }
    proc._writeI32(m + MUTEX_STATE, 2);
    return { block: true };
  }
  function mutexRelease(ctx, thread, m) {
    const proc = ctx.proc;
    const kind = proc._readI32(m + MUTEX_KIND);
    if (kind === -1) return EINVAL;
    if (proc._readI32(m + MUTEX_STATE) === 0) return EINVAL;
    if (proc._readI32(m + MUTEX_OWNER) !== thread.id) return EPERM;
    if (kind === 2) {
      const count = proc._readI32(m + MUTEX_COUNT) - 1;
      proc._writeI32(m + MUTEX_COUNT, count);
      if (count > 0) return 0;
    }
    proc._writeI32(m + MUTEX_STATE, 0);
    proc._writeI32(m + MUTEX_OWNER, 0);
    proc._writeI32(m + MUTEX_COUNT, 0);
    return 0;
  }
  function mutexWakeOne(ctx, m) {
    const sched = ctx.scheduler;
    const waiter = sched.dequeue(sched.mutexQueues, m);
    if (waiter) sched.wake(waiter, "mutex");
  }
  function abstimeToDateMs(proc, abstimePtr) {
    const sec = proc._readI32(abstimePtr);
    const nsec = proc._readI32(abstimePtr + 4);
    return sec * 1e3 + Math.floor(nsec / 1e6);
  }
  function schedPolicyValid(policy) {
    return policy === SCHED_OTHER || policy === SCHED_FIFO || policy === SCHED_RR || policy === SCHED_BATCH || policy === SCHED_IDLE || policy === SCHED_DEADLINE;
  }
  function schedCpuCount() {
    const n = Math.floor(globalThis.navigator?.hardwareConcurrency ?? 0);
    return n >= 1 ? Math.min(n, CPU_SETSIZE) : 1;
  }
  function createSchedShims(io) {
    const fail = io.fail;
    function checkPid(pid) {
      if (pid < 0) return EINVAL;
      if (pid > 0) return ESRCH;
      return 0;
    }
    return {
      sched_get_priority_max(policy) {
        if (!schedPolicyValid(policy)) return fail(EINVAL);
        return policy === SCHED_FIFO || policy === SCHED_RR ? 99 : 0;
      },
      sched_get_priority_min(policy) {
        if (!schedPolicyValid(policy)) return fail(EINVAL);
        return policy === SCHED_FIFO || policy === SCHED_RR ? 1 : 0;
      },
      sched_getscheduler(pid) {
        const bad = checkPid(pid);
        if (bad) return fail(bad);
        return SCHED_OTHER;
      },
      sched_setscheduler(pid, policy, paramPtr) {
        const bad = checkPid(pid);
        if (bad) return fail(bad);
        if (!paramPtr) return fail(EFAULT);
        if (!schedPolicyValid(policy)) return fail(EINVAL);
        if (policy === SCHED_FIFO || policy === SCHED_RR) {
          return fail(EPERM);
        }
        if (policy !== SCHED_OTHER) {
          return fail(EINVAL);
        }
        if (io.readI32(paramPtr) !== 0) return fail(EINVAL);
        return 0;
      },
      sched_getparam(pid, paramPtr) {
        const bad = checkPid(pid);
        if (bad) return fail(bad);
        if (!paramPtr) return fail(EFAULT);
        io.writeI32(paramPtr, 0);
        return 0;
      },
      sched_setparam(pid, paramPtr) {
        const bad = checkPid(pid);
        if (bad) return fail(bad);
        if (!paramPtr) return fail(EFAULT);
        if (io.readI32(paramPtr) !== 0) return fail(EINVAL);
        return 0;
      },
      sched_rr_get_interval(pid, intervalPtr) {
        const bad = checkPid(pid);
        if (bad) return fail(bad);
        if (!intervalPtr) return fail(EFAULT);
        io.writeI32(intervalPtr, 0);
        io.writeI32(intervalPtr + 4, 0);
        return 0;
      },
      sched_getaffinity(pid, cpusetsize, setPtr) {
        const bad = checkPid(pid);
        if (bad) return fail(bad);
        if (!setPtr) return fail(EFAULT);
        const count = schedCpuCount();
        if (cpusetsize < Math.ceil(count / 8)) return fail(EINVAL);
        const bytes = io.bytes();
        bytes.fill(0, setPtr, setPtr + cpusetsize);
        for (let cpu = 0; cpu < count; cpu++) {
          bytes[setPtr + (cpu >> 3)] |= 1 << (cpu & 7);
        }
        return 0;
      },
      sched_setaffinity(pid, cpusetsize, setPtr) {
        const bad = checkPid(pid);
        if (bad) return fail(bad);
        if (!setPtr) return fail(EFAULT);
        if (cpusetsize === 0) return fail(EINVAL);
        const count = schedCpuCount();
        const bytes = io.bytes();
        const span = Math.min(cpusetsize, Math.ceil(count / 8));
        let any = false;
        for (let i = 0; i < span && !any; i++) {
          let bits = bytes[setPtr + i];
          if (i === count >> 3 && count % 8 !== 0) {
            bits &= (1 << count % 8) - 1;
          }
          any = bits !== 0;
        }
        if (!any) return fail(EINVAL);
        return fail(ENOSYS);
      }
    };
  }
  function createSimPthreadShims(proc, scheduler) {
    const ctx = { proc, scheduler };
    const cur = () => scheduler.actingThread();
    const keyArray = (thread) => {
      if (!thread.keyValuesAddr) {
        thread.keyValuesAddr = proc._reserveStatic(PTHREAD_KEYS_MAX * 4, 4);
      }
      return thread.keyValuesAddr;
    };
    function mutexLockLoop(thread, m, deadlineMs) {
      const attempt = mutexAttempt(ctx, thread, m);
      if (!attempt.block) return attempt.code;
      scheduler.enqueue(scheduler.mutexQueues, m, thread);
      const info = { kind: "mutex", addr: m };
      const parked = deadlineMs === null ? scheduler.park(thread, info) : scheduler.parkTimed(thread, info, deadlineMs);
      return parked.then((wake) => {
        if (wake === "timeout") return ETIMEDOUT;
        return mutexLockLoop(thread, m, deadlineMs);
      });
    }
    function condWaitImpl(thread, c, m, deadlineMs) {
      const savedCount = proc._readI32(m + MUTEX_KIND) === 2 ? proc._readI32(m + MUTEX_COUNT) : 1;
      proc._writeI32(c + COND_WAITERS, proc._readI32(c + COND_WAITERS) + 1);
      proc._writeI32(m + MUTEX_STATE, 0);
      proc._writeI32(m + MUTEX_OWNER, 0);
      proc._writeI32(m + MUTEX_COUNT, 0);
      mutexWakeOne(ctx, m);
      scheduler.enqueue(scheduler.condQueues, c, thread);
      const info = { kind: "cond", addr: c, mutex: m };
      const parked = deadlineMs === null ? scheduler.park(thread, info) : scheduler.parkTimed(thread, info, deadlineMs);
      return parked.then((wake) => {
        proc._writeI32(c + COND_WAITERS, proc._readI32(c + COND_WAITERS) - 1);
        const code = mutexLockLoop(thread, m, null);
        const restore = () => {
          if (proc._readI32(m + MUTEX_KIND) === 2) {
            proc._writeI32(m + MUTEX_COUNT, savedCount);
          }
          return wake === "timeout" ? ETIMEDOUT : 0;
        };
        if (code && typeof code.then === "function") return code.then(restore);
        return restore();
      });
    }
    const SEM_VALUE = 0, SEM_WAITERS = 4, SEM_PSHARED = 8, SEM_STATE = 12;
    const SEM_VALUE_MAX = 2147483647;
    const RW_STATE = 0, RW_WRITER = 4, RW_WAITERS = 8, RW_KIND = 12;
    const BAR_COUNT = 0, BAR_SEQ = 4, BAR_WAITERS = 8, BAR_STATE = 12;
    function semFail(code) {
      const st = proc._errnoState;
      if (st) {
        st.value = code;
        if (st.cell) proc._writeI32(st.cell, code);
      }
      return -1;
    }
    const schedShims = createSchedShims({
      fail: semFail,
      readI32: (addr) => proc._readI32(addr),
      writeI32: (addr, v) => proc._writeI32(addr, v),
      bytes: () => new Uint8Array(proc.memory.buffer)
    });
    async function semWaitLoop(thread, s, deadlineMs) {
      for (; ; ) {
        if (proc._readI32(s + SEM_STATE) === -1) return semFail(EINVAL);
        if (proc._readI32(s + SEM_VALUE) > 0) {
          proc._writeI32(s + SEM_VALUE, proc._readI32(s + SEM_VALUE) - 1);
          return 0;
        }
        proc._writeI32(s + SEM_WAITERS, proc._readI32(s + SEM_WAITERS) + 1);
        scheduler.enqueue(scheduler.semQueues, s, thread);
        const info = { kind: "sem", addr: s };
        const outcome = deadlineMs === null ? await scheduler.park(thread, info) : await scheduler.parkTimed(thread, info, deadlineMs);
        proc._writeI32(s + SEM_WAITERS, proc._readI32(s + SEM_WAITERS) - 1);
        if (outcome === "timeout") return semFail(ETIMEDOUT);
      }
    }
    function rwTryAcquire(thread, rw, write) {
      if (proc._readI32(rw + RW_KIND) === -1) return EINVAL;
      const state = proc._readI32(rw + RW_STATE);
      if (write) {
        if (state === -1 && proc._readI32(rw + RW_WRITER) === thread.id) {
          return EDEADLK;
        }
        if (state !== 0) return null;
        proc._writeI32(rw + RW_STATE, -1);
        proc._writeI32(rw + RW_WRITER, thread.id);
        return 0;
      }
      if (state === -1) {
        if (proc._readI32(rw + RW_WRITER) === thread.id) return 0;
        return null;
      }
      proc._writeI32(rw + RW_STATE, state + 1);
      return 0;
    }
    function rwWakeNext(rw) {
      const writer = scheduler.dequeue(scheduler.rwWriteQueues, rw);
      if (writer) {
        scheduler.wake(writer, "rwlock");
        return;
      }
      for (; ; ) {
        const reader = scheduler.dequeue(scheduler.rwReadQueues, rw);
        if (!reader) return;
        scheduler.wake(reader, "rwlock");
      }
    }
    async function rwLockLoop(thread, rw, write, deadlineMs) {
      for (; ; ) {
        const got = rwTryAcquire(thread, rw, write);
        if (got !== null) return got;
        proc._writeI32(rw + RW_WAITERS, proc._readI32(rw + RW_WAITERS) + 1);
        scheduler.enqueue(
          write ? scheduler.rwWriteQueues : scheduler.rwReadQueues,
          rw,
          thread
        );
        const info = { kind: "rwlock", addr: rw };
        const outcome = deadlineMs === null ? await scheduler.park(thread, info) : await scheduler.parkTimed(thread, info, deadlineMs);
        proc._writeI32(rw + RW_WAITERS, proc._readI32(rw + RW_WAITERS) - 1);
        if (outcome === "timeout") return ETIMEDOUT;
      }
    }
    const SEM_REG_ENTRY = 96, SEM_REG_MAX = 32, SEM_NAME_BYTES = 64;
    const REG_STATE = 0, REG_REFS = 4, REG_UNLINKED = 8, REG_NAMELEN = 12, REG_SEM = 16, REG_NAME = 32;
    function semRegistry(create) {
      let reg = proc._readI32(HDR_SEM_REGISTRY);
      if (!reg && create) {
        reg = proc._reserveStatic(SEM_REG_MAX * SEM_REG_ENTRY + 4, 4);
        proc._writeI32(HDR_SEM_REGISTRY, reg);
      }
      return reg;
    }
    function regEntry(reg, i) {
      return reg + 4 + i * SEM_REG_ENTRY;
    }
    function regFind(reg, nameBytes) {
      for (let i = 0; i < SEM_REG_MAX; i += 1) {
        const e = regEntry(reg, i);
        if (proc._readI32(e + REG_STATE) !== 1) continue;
        if (proc._readI32(e + REG_UNLINKED) !== 0) continue;
        if (proc._readI32(e + REG_NAMELEN) !== nameBytes.length) continue;
        const mem = new Uint8Array(proc.memory.buffer);
        let same = true;
        for (let j = 0; j < nameBytes.length; j += 1) {
          if (mem[e + REG_NAME + j] !== nameBytes[j]) {
            same = false;
            break;
          }
        }
        if (same) return e;
      }
      return 0;
    }
    function regFreeSlot(reg) {
      for (let i = 0; i < SEM_REG_MAX; i += 1) {
        const e = regEntry(reg, i);
        if (proc._readI32(e + REG_STATE) === 0) return e;
      }
      return 0;
    }
    function regBySem(reg, s) {
      for (let i = 0; i < SEM_REG_MAX; i += 1) {
        const e = regEntry(reg, i);
        if (proc._readI32(e + REG_STATE) === 1 && e + REG_SEM === s) return e;
      }
      return 0;
    }
    const shims = {
      // -- threads --
      pthread_create(threadPtr, attrPtr, startSlot, arg) {
        if (scheduler.hostDriving) {
          throw new Error(
            "tinyc: pthread_create: the host context cannot create a thread (threads design \xA74.1)"
          );
        }
        if (!proc._jspi) throw jspiError("pthread_create");
        let detached = false;
        if (attrPtr) {
          const ds = proc._readI32(attrPtr);
          if (ds !== 0 && ds !== 1) return EINVAL;
          detached = ds === 1;
        }
        let id;
        try {
          id = proc._createThread(startSlot | 0, arg | 0, detached);
        } catch (err) {
          return EAGAIN;
        }
        proc._writeI32(threadPtr, id);
        return 0;
      },
      pthread_join(targetId, retvalPtr) {
        const thread = cur();
        const target = scheduler.threads.get(targetId | 0);
        if (!target) {
          return scheduler.joinedIds.has(targetId | 0) ? EINVAL : ESRCH;
        }
        if (target === thread) return EDEADLK;
        if (target.detached || target.joined) return EINVAL;
        target.joined = true;
        const finish = () => {
          if (retvalPtr) proc._writeI32(retvalPtr, target.exitValue);
          scheduler.joinedIds.add(target.id);
          scheduler._reapThread(target);
          return 0;
        };
        if (target.state === "exited") return finish();
        target.joiners.push(thread);
        return scheduler.park(thread, { kind: "join", target }).then(() => finish());
      },
      pthread_detach(targetId) {
        const target = scheduler.threads.get(targetId | 0);
        if (!target) return ESRCH;
        if (target.detached) return EINVAL;
        target.detached = true;
        if (target.state === "exited") scheduler._reapThread(target);
        return 0;
      },
      pthread_self() {
        return scheduler.actingThread().id;
      },
      pthread_equal(a, b) {
        return a === b ? 1 : 0;
      },
      pthread_exit(value) {
        if (scheduler.hostDriving) {
          throw new Error(
            "tinyc: pthread_exit: the host context has no thread to exit (threads design \xA74.1)"
          );
        }
        throw new ThreadExitSignal(value | 0);
      },
      // -- thread attributes: detach state is honored; the rest
      // round-trip without effect (§6.2) --
      pthread_attr_init(attr) {
        proc._writeI32(attr, 0);
        proc._writeI32(attr + 4, 0);
        proc._writeI32(attr + 8, 0);
        proc._writeI32(attr + 12, 0);
        return 0;
      },
      pthread_attr_destroy() {
        return 0;
      },
      pthread_attr_setdetachstate(attr, state) {
        if (state !== 0 && state !== 1) return EINVAL;
        proc._writeI32(attr, state);
        return 0;
      },
      pthread_attr_getdetachstate(attr, out) {
        proc._writeI32(out, proc._readI32(attr));
        return 0;
      },
      // -- mutexes --
      pthread_mutex_init(m, attrPtr) {
        let kind = 0;
        if (attrPtr) {
          kind = proc._readI32(attrPtr);
          if (kind < 0 || kind > 2) return EINVAL;
        }
        proc._writeI32(m + MUTEX_STATE, 0);
        proc._writeI32(m + MUTEX_OWNER, 0);
        proc._writeI32(m + MUTEX_COUNT, 0);
        proc._writeI32(m + MUTEX_KIND, kind);
        return 0;
      },
      pthread_mutex_destroy(m) {
        if (proc._readI32(m + MUTEX_KIND) === -1) return EINVAL;
        if (proc._readI32(m + MUTEX_STATE) !== 0) return EBUSY;
        const q = scheduler.mutexQueues.get(m);
        if (q && q.some((t) => t.state === "blocked")) return EBUSY;
        proc._writeI32(m + MUTEX_KIND, -1);
        return 0;
      },
      pthread_mutex_lock(m) {
        return mutexLockLoop(cur(), m, null);
      },
      pthread_mutex_trylock(m) {
        const thread = cur();
        const kind = proc._readI32(m + MUTEX_KIND);
        if (kind === -1) return EINVAL;
        if (proc._readI32(m + MUTEX_STATE) === 0) {
          proc._writeI32(m + MUTEX_STATE, 1);
          proc._writeI32(m + MUTEX_OWNER, thread.id);
          proc._writeI32(m + MUTEX_COUNT, 1);
          return 0;
        }
        if (proc._readI32(m + MUTEX_OWNER) === thread.id && kind === 2) {
          const count = proc._readI32(m + MUTEX_COUNT);
          if (count >= 2147483647) return EDEADLK;
          proc._writeI32(m + MUTEX_COUNT, count + 1);
          return 0;
        }
        return EBUSY;
      },
      pthread_mutex_timedlock(m, abstimePtr) {
        return mutexLockLoop(cur(), m, abstimeToDateMs(proc, abstimePtr));
      },
      pthread_mutex_unlock(m) {
        const thread = cur();
        const rc = mutexRelease(ctx, thread, m);
        if (rc === 0) mutexWakeOne(ctx, m);
        return rc;
      },
      pthread_mutexattr_init(attr) {
        proc._writeI32(attr, 0);
        return 0;
      },
      pthread_mutexattr_destroy() {
        return 0;
      },
      pthread_mutexattr_settype(attr, type) {
        if (type < 0 || type > 2) return EINVAL;
        proc._writeI32(attr, type);
        return 0;
      },
      pthread_mutexattr_gettype(attr, out) {
        proc._writeI32(out, proc._readI32(attr));
        return 0;
      },
      // -- condition variables --
      pthread_cond_init(c, attrPtr) {
        let clock = 0;
        if (attrPtr) {
          clock = proc._readI32(attrPtr);
          if (clock !== 0 && clock !== 1) return EINVAL;
        }
        proc._writeI32(c + COND_SEQ, 0);
        proc._writeI32(c + COND_WAITERS, 0);
        proc._writeI32(c + COND_CLOCK, clock);
        proc._writeI32(c + 12, 0);
        return 0;
      },
      pthread_cond_destroy(c) {
        if (proc._readI32(c + COND_WAITERS) > 0) return EBUSY;
        const q = scheduler.condQueues.get(c);
        if (q && q.some((t) => t.state === "blocked")) return EBUSY;
        return 0;
      },
      pthread_cond_wait(c, m) {
        return condWaitImpl(cur(), c, m, null);
      },
      pthread_cond_timedwait(c, m, abstimePtr) {
        const thread = cur();
        const sec = proc._readI32(abstimePtr);
        const nsec = proc._readI32(abstimePtr + 4);
        const abstimeMs = sec * 1e3 + nsec / 1e6;
        const clock = proc._readI32(c + COND_CLOCK);
        const deadlineMs = clock === 1 ? Date.now() + (abstimeMs - performance.now()) : abstimeMs;
        return condWaitImpl(thread, c, m, deadlineMs);
      },
      pthread_cond_signal(c) {
        proc._writeI32(c + COND_SEQ, proc._readI32(c + COND_SEQ) + 1);
        const waiter = scheduler.dequeue(scheduler.condQueues, c);
        if (waiter) transferCondWaiter(ctx, waiter);
        return 0;
      },
      pthread_cond_broadcast(c) {
        proc._writeI32(c + COND_SEQ, proc._readI32(c + COND_SEQ) + 1);
        let waiter;
        while (waiter = scheduler.dequeue(scheduler.condQueues, c)) {
          transferCondWaiter(ctx, waiter);
        }
        return 0;
      },
      pthread_condattr_init(attr) {
        proc._writeI32(attr, 0);
        return 0;
      },
      pthread_condattr_destroy() {
        return 0;
      },
      pthread_condattr_setclock(attr, clock) {
        if (clock !== 0 && clock !== 1) return EINVAL;
        proc._writeI32(attr, clock);
        return 0;
      },
      pthread_condattr_getclock(attr, out) {
        proc._writeI32(out, proc._readI32(attr));
        return 0;
      },
      // -- once --
      pthread_once(ctrl, initSlot) {
        const thread = cur();
        const state = proc._readI32(ctrl);
        if (state === 2) return 0;
        if (state === 0) {
          proc._writeI32(ctrl, 1);
          const fn = proc.table.get(initSlot);
          if (typeof fn === "function") fn();
          proc._writeI32(ctrl, 2);
          const q = scheduler.onceQueues.get(ctrl);
          if (q) {
            for (const w of q.splice(0)) scheduler.wake(w, "once");
          }
          return 0;
        }
        scheduler.enqueue(scheduler.onceQueues, ctrl, thread);
        return scheduler.park(thread, { kind: "once", addr: ctrl }).then(() => 0);
      },
      // -- spin locks --
      pthread_spin_init(s) {
        proc._writeI32(s, 0);
        return 0;
      },
      pthread_spin_destroy(s) {
        return proc._readI32(s) !== 0 ? EBUSY : 0;
      },
      pthread_spin_lock(s) {
        const thread = scheduler.actingThread();
        const spin = () => {
          const view = new Int32Array(proc.memory.buffer);
          let budget = SPIN_BUDGET;
          while (budget-- > 0) {
            if (Atomics.compareExchange(view, s / 4, 0, 1) === 0) return 0;
          }
          return scheduler.yieldThread(thread).then(() => spin());
        };
        return spin();
      },
      pthread_spin_trylock(s) {
        const view = new Int32Array(proc.memory.buffer);
        return Atomics.compareExchange(view, s / 4, 0, 1) === 0 ? 0 : EBUSY;
      },
      pthread_spin_unlock(s) {
        const view = new Int32Array(proc.memory.buffer);
        Atomics.store(view, s / 4, 0);
        return 0;
      },
      // -- thread-local storage (pthread_key) --
      pthread_key_create(keyPtr, dtorSlot) {
        const word = proc._readI32(HDR_KEY_COUNTER);
        if (word >= PTHREAD_KEYS_MAX) return EAGAIN;
        proc._writeI32(HDR_KEY_COUNTER, word + 1);
        scheduler.keyDtors[word] = dtorSlot | 0;
        scheduler.keyLive[word] = true;
        proc._writeI32(keyPtr, word);
        return 0;
      },
      pthread_key_delete(key) {
        key |= 0;
        if (key < 0 || key >= PTHREAD_KEYS_MAX || !scheduler.keyLive[key]) {
          return EINVAL;
        }
        scheduler.keyLive[key] = false;
        scheduler.keyDtors[key] = 0;
        return 0;
      },
      pthread_setspecific(key, value) {
        key |= 0;
        if (key < 0 || key >= PTHREAD_KEYS_MAX || !scheduler.keyLive[key]) {
          return EINVAL;
        }
        const thread = scheduler.actingThread();
        proc._writeI32(keyArray(thread) + key * 4, value | 0);
        return 0;
      },
      pthread_getspecific(key) {
        key |= 0;
        if (key < 0 || key >= PTHREAD_KEYS_MAX || !scheduler.keyLive[key]) {
          return 0;
        }
        const thread = scheduler.actingThread();
        return proc._readI32(keyArray(thread) + key * 4);
      },
      // -- semaphores (§6.7) --
      sem_init(s, pshared, value) {
        value |= 0;
        if (value < 0 || value > SEM_VALUE_MAX) return semFail(EINVAL);
        proc._writeI32(s + SEM_VALUE, value);
        proc._writeI32(s + SEM_WAITERS, 0);
        proc._writeI32(s + SEM_PSHARED, pshared | 0);
        proc._writeI32(s + SEM_STATE, 0);
        return 0;
      },
      sem_destroy(s) {
        if (proc._readI32(s + SEM_STATE) === -1) return semFail(EINVAL);
        if (proc._readI32(s + SEM_WAITERS) > 0) return semFail(EBUSY);
        const q = scheduler.semQueues.get(s);
        if (q && q.some((t) => t.state === "blocked")) return semFail(EBUSY);
        proc._writeI32(s + SEM_STATE, -1);
        return 0;
      },
      sem_wait(s) {
        const thread = scheduler.actingThread();
        return semWaitLoop(thread, s, null);
      },
      sem_trywait(s) {
        if (proc._readI32(s + SEM_STATE) === -1) return semFail(EINVAL);
        if (proc._readI32(s + SEM_VALUE) <= 0) return semFail(EAGAIN);
        proc._writeI32(s + SEM_VALUE, proc._readI32(s + SEM_VALUE) - 1);
        return 0;
      },
      sem_timedwait(s, abstimePtr) {
        const thread = scheduler.actingThread();
        return semWaitLoop(thread, s, abstimeToDateMs(proc, abstimePtr));
      },
      sem_post(s) {
        if (proc._readI32(s + SEM_STATE) === -1) return semFail(EINVAL);
        if (proc._readI32(s + SEM_VALUE) >= SEM_VALUE_MAX) {
          return semFail(EOVERFLOW);
        }
        proc._writeI32(s + SEM_VALUE, proc._readI32(s + SEM_VALUE) + 1);
        const waiter = scheduler.dequeue(scheduler.semQueues, s);
        if (waiter) scheduler.wake(waiter, "sem");
        return 0;
      },
      sem_getvalue(s, svalPtr) {
        if (proc._readI32(s + SEM_STATE) === -1) return semFail(EINVAL);
        const v = proc._readI32(s + SEM_VALUE);
        proc._writeI32(svalPtr, v > 0 ? v : 0);
        return 0;
      },
      sem_open(namePtr, oflag, vaPtr) {
        const O_CREAT = 64, O_EXCL = 128;
        const name = proc._readCString(namePtr);
        const nameBytes = new TextEncoder().encode(name);
        if (nameBytes.length === 0) return semFail(EINVAL);
        if (nameBytes.length > SEM_NAME_BYTES - 1) return semFail(ENAMETOOLONG);
        const reg = semRegistry(true);
        const found = regFind(reg, nameBytes);
        if (found) {
          if ((oflag & (O_CREAT | O_EXCL)) === (O_CREAT | O_EXCL)) {
            return semFail(EEXIST);
          }
          proc._writeI32(found + REG_REFS, proc._readI32(found + REG_REFS) + 1);
          return found + REG_SEM;
        }
        if (!(oflag & O_CREAT)) return semFail(ENOENT);
        const mode = proc._readI32(vaPtr);
        void mode;
        const value = proc._readI32(vaPtr + 4);
        if (value < 0 || value > SEM_VALUE_MAX) return semFail(EINVAL);
        const e = regFreeSlot(reg);
        if (!e) return semFail(ENOSPC);
        proc._writeI32(e + REG_STATE, 1);
        proc._writeI32(e + REG_REFS, 1);
        proc._writeI32(e + REG_UNLINKED, 0);
        proc._writeI32(e + REG_NAMELEN, nameBytes.length);
        proc._writeI32(e + REG_SEM + SEM_VALUE, value);
        proc._writeI32(e + REG_SEM + SEM_WAITERS, 0);
        proc._writeI32(e + REG_SEM + SEM_PSHARED, 1);
        proc._writeI32(e + REG_SEM + SEM_STATE, 0);
        const mem = new Uint8Array(proc.memory.buffer);
        mem.set(nameBytes, e + REG_NAME);
        mem[e + REG_NAME + nameBytes.length] = 0;
        return e + REG_SEM;
      },
      sem_close(s) {
        const reg = semRegistry(false);
        const e = reg ? regBySem(reg, s) : 0;
        if (!e) return semFail(EINVAL);
        const refs = proc._readI32(e + REG_REFS) - 1;
        proc._writeI32(e + REG_REFS, refs);
        if (refs <= 0 && proc._readI32(e + REG_UNLINKED) !== 0) {
          proc._writeI32(e + REG_STATE, 0);
        }
        return 0;
      },
      sem_unlink(namePtr) {
        const nameBytes = new TextEncoder().encode(proc._readCString(namePtr));
        const reg = semRegistry(false);
        const e = reg ? regFind(reg, nameBytes) : 0;
        if (!e) return semFail(ENOENT);
        if (proc._readI32(e + REG_REFS) > 0) {
          proc._writeI32(e + REG_UNLINKED, 1);
        } else {
          proc._writeI32(e + REG_STATE, 0);
        }
        return 0;
      },
      // -- read-write locks (§6.8) --
      pthread_rwlock_init(rw, attrPtr) {
        void attrPtr;
        proc._writeI32(rw + RW_STATE, 0);
        proc._writeI32(rw + RW_WRITER, 0);
        proc._writeI32(rw + RW_WAITERS, 0);
        proc._writeI32(rw + RW_KIND, 0);
        return 0;
      },
      pthread_rwlock_destroy(rw) {
        if (proc._readI32(rw + RW_KIND) === -1) return EINVAL;
        if (proc._readI32(rw + RW_STATE) !== 0 || proc._readI32(rw + RW_WAITERS) !== 0) return EBUSY;
        proc._writeI32(rw + RW_KIND, -1);
        return 0;
      },
      pthread_rwlock_rdlock(rw) {
        const thread = scheduler.actingThread();
        return rwLockLoop(thread, rw, false, null);
      },
      pthread_rwlock_tryrdlock(rw) {
        const thread = scheduler.actingThread();
        const got = rwTryAcquire(thread, rw, false);
        return got === null ? EBUSY : got;
      },
      pthread_rwlock_timedrdlock(rw, abstimePtr) {
        const thread = scheduler.actingThread();
        return rwLockLoop(thread, rw, false, abstimeToDateMs(proc, abstimePtr));
      },
      pthread_rwlock_wrlock(rw) {
        const thread = scheduler.actingThread();
        return rwLockLoop(thread, rw, true, null);
      },
      pthread_rwlock_trywrlock(rw) {
        const thread = scheduler.actingThread();
        const got = rwTryAcquire(thread, rw, true);
        return got === null ? EBUSY : got;
      },
      pthread_rwlock_timedwrlock(rw, abstimePtr) {
        const thread = scheduler.actingThread();
        return rwLockLoop(thread, rw, true, abstimeToDateMs(proc, abstimePtr));
      },
      pthread_rwlock_unlock(rw) {
        const thread = scheduler.actingThread();
        if (proc._readI32(rw + RW_KIND) === -1) return EINVAL;
        const state = proc._readI32(rw + RW_STATE);
        if (state === -1) {
          if (proc._readI32(rw + RW_WRITER) !== thread.id) return EPERM;
          proc._writeI32(rw + RW_WRITER, 0);
          proc._writeI32(rw + RW_STATE, 0);
          rwWakeNext(rw);
          return 0;
        }
        if (state > 0) {
          proc._writeI32(rw + RW_STATE, state - 1);
          if (state - 1 === 0) rwWakeNext(rw);
          return 0;
        }
        return EINVAL;
      },
      pthread_rwlockattr_init(attrPtr) {
        proc._writeI32(attrPtr, 0);
        return 0;
      },
      pthread_rwlockattr_destroy(attrPtr) {
        void attrPtr;
        return 0;
      },
      pthread_rwlockattr_setpshared(attrPtr, pshared) {
        if (pshared !== 0 && pshared !== 1) return EINVAL;
        proc._writeI32(attrPtr, pshared);
        return 0;
      },
      pthread_rwlockattr_getpshared(attrPtr, psharedPtr) {
        proc._writeI32(psharedPtr, proc._readI32(attrPtr));
        return 0;
      },
      // -- barriers (§6.9) --
      pthread_barrier_init(b, attrPtr, count) {
        count |= 0;
        if (count <= 0) return EINVAL;
        void attrPtr;
        proc._writeI32(b + BAR_COUNT, count);
        proc._writeI32(b + BAR_SEQ, 0);
        proc._writeI32(b + BAR_WAITERS, 0);
        proc._writeI32(b + BAR_STATE, 0);
        return 0;
      },
      pthread_barrier_destroy(b) {
        if (proc._readI32(b + BAR_STATE) === -1 || proc._readI32(b + BAR_COUNT) === 0) return EINVAL;
        if (proc._readI32(b + BAR_WAITERS) !== 0) return EBUSY;
        proc._writeI32(b + BAR_STATE, -1);
        return 0;
      },
      async pthread_barrier_wait(b) {
        const thread = scheduler.actingThread();
        if (proc._readI32(b + BAR_STATE) === -1 || proc._readI32(b + BAR_COUNT) === 0) return EINVAL;
        const count = proc._readI32(b + BAR_COUNT);
        const seq = proc._readI32(b + BAR_SEQ) + 1;
        proc._writeI32(b + BAR_SEQ, seq);
        if (seq % count === 0) {
          for (; ; ) {
            const waiter = scheduler.dequeue(scheduler.barrierQueues, b);
            if (!waiter) break;
            scheduler.wake(waiter, "barrier");
          }
          return -1;
        }
        proc._writeI32(b + BAR_WAITERS, proc._readI32(b + BAR_WAITERS) + 1);
        scheduler.enqueue(scheduler.barrierQueues, b, thread);
        await scheduler.park(thread, { kind: "barrier", addr: b });
        proc._writeI32(b + BAR_WAITERS, proc._readI32(b + BAR_WAITERS) - 1);
        return 0;
      },
      pthread_barrierattr_init(attrPtr) {
        proc._writeI32(attrPtr, 0);
        return 0;
      },
      pthread_barrierattr_destroy(attrPtr) {
        void attrPtr;
        return 0;
      },
      pthread_barrierattr_setpshared(attrPtr, pshared) {
        if (pshared !== 0 && pshared !== 1) return EINVAL;
        proc._writeI32(attrPtr, pshared);
        return 0;
      },
      pthread_barrierattr_getpshared(attrPtr, psharedPtr) {
        proc._writeI32(psharedPtr, proc._readI32(attrPtr));
        return 0;
      },
      // -- scheduling --
      sched_yield() {
        const thread = scheduler.current;
        if (thread instanceof ThreadRecord && !scheduler.hostDriving) {
          return scheduler.yieldThread(thread);
        }
        return 0;
      },
      ...schedShims
    };
    function transferCondWaiter(ctx2, waiter) {
      const m = waiter.waitInfo.mutex;
      waiter.waitInfo = { kind: "mutex", addr: m };
      if (proc._readI32(m + MUTEX_STATE) === 0) {
        scheduler.wake(waiter, "cond");
      } else {
        proc._writeI32(m + MUTEX_STATE, 2);
        scheduler.enqueue(scheduler.mutexQueues, m, waiter);
      }
    }
    return shims;
  }
  function createCoordinatorPthreadShims() {
    const shims = {};
    for (const name of PTHREAD_SURFACE_NAMES) {
      shims[name] = () => {
        throw new Error(
          `tinyc: ${name}: a thread primitive was reached on the coordinator's replica, which never runs program code (threads design \xA75.1)`
        );
      };
    }
    return shims;
  }
  function isExitSignal(err) {
    return err instanceof ShimExit || err && (err.name === "ShimExit" || err.name === "WasiExit") && typeof err.exitCode === "number";
  }
  function startThreadWorker(boot, helpers, port) {
    const rt = {
      boot,
      helpers,
      port,
      memory: boot.memory,
      table: new WebAssembly.Table({ initial: 2, element: "anyfunc" }),
      holder: null,
      records: /* @__PURE__ */ new Map(),
      // canonical -> replica record
      byHandle: /* @__PURE__ */ new Map(),
      // handle -> replica record
      byName: /* @__PURE__ */ new Map(),
      // unit file name -> replica record
      // (first loaded wins, as on the
      // coordinator: see _registerModuleName)
      got: /* @__PURE__ */ new Map(),
      // 'kind:name' -> { global, definer, offset }
      symbols: /* @__PURE__ */ new Map(),
      // name -> { wrec, entry }
      slotDesc: /* @__PURE__ */ new Map(),
      // slot -> descriptor
      lastTaskSeq: 0,
      lastCallSeq: 0,
      lastTask: null,
      // { seq, requester, handle, failed, error }
      pendingMainSp: [],
      // tasks whose baked tops the main
      // replica still has to adopt
      my: {
        id: boot.threadId,
        recordAddr: boot.recordAddr,
        keyArrayAddr: boot.keyArrayAddr || 0,
        proxyAddr: 0,
        // §5.7 proxy block, reserved lazily
        netAddr: 0,
        // net-request block, reserved lazily
        regions: boot.regions || {}
        // canonical -> { stackBase, tlsArea }
      },
      hostImports: new Set(boot.hostImports ?? []),
      // "module.name" keys
      joined: /* @__PURE__ */ new Set(),
      detachedLocal: /* @__PURE__ */ new Set(),
      dlerror: "",
      mainCanonical: null,
      alloc: null,
      // { reserve(size, align) }
      shimEnv: null,
      // module name -> { name -> fn }
      importTypesCache: /* @__PURE__ */ new Map()
    };
    rt.holder = { memory: rt.memory, instance: null };
    rt.readI32 = (addr) => new DataView(rt.memory.buffer).getInt32(addr, true);
    rt._readI32 = rt.readI32;
    rt.writeI32 = (addr, v) => new DataView(rt.memory.buffer).setInt32(addr, v | 0, true);
    rt.view = () => new Int32Array(rt.memory.buffer);
    const byteIO = {
      out: (bytes) => port.postMessage(
        { type: "io", stream: "out", bytes: new Uint8Array(bytes) }
      ),
      err: (bytes) => port.postMessage(
        { type: "io", stream: "err", bytes: new Uint8Array(bytes) }
      ),
      in: () => rtStdinPull(rt)
    };
    const errnoState = { value: 0, cell: 0 };
    const hErrnoState = { value: 0, cell: 0 };
    const def = createDefaultShims({
      memory: () => rt.memory,
      holder: rt.holder,
      io: byteIO,
      env: boot.env ?? {},
      memoryAllocator: true,
      processTable: rt.table,
      errnoState,
      hErrnoState,
      fileSystem: workerFileSystem(rt),
      fileShimsFactory: helpers.fileShimsFactory ?? null
    });
    rt.errnoState = errnoState;
    rt.hErrnoState = hErrnoState;
    rt.alloc = { reserve: (size, align) => def.reserveStatic(size, align) };
    const shimCtx = helpers.createShimContext(rt.holder, byteIO);
    const wasi = helpers.createWasiShim(
      { args: boot.args, env: boot.env, stdin: new Uint8Array(0) },
      rt.holder,
      byteIO
    );
    const pthreadEnv = createRealPthreadShims(rt);
    const dlfcnEnv = createWorkerDlfcn(rt);
    rt.shimEnv = {
      env: { ...def.env, ...pthreadEnv, ...dlfcnEnv },
      wasi_snapshot_preview1: wasi
    };
    for (const name of Object.keys(rt.shimEnv.env)) {
      if (name.startsWith("tinyc_xport_")) {
        rt.shimEnv.env[name] = (...args) => {
          const r = rtNetCall(rt, 8, { name, args });
          if (r.ret === -1 && typeof r.errno === "number") {
            def.errnoState.set(r.errno);
          }
          if (name === "tinyc_xport_gethostbyname" && r.ret === 0 && typeof r.h_errno === "number") {
            def.hErrnoState.set(r.h_errno);
          }
          return r.ret;
        };
      }
    }
    rt.shimCtx = shimCtx;
    const wrecs = [];
    try {
      for (const g of boot.got) rtApplyGot(rt, g);
      for (const s of boot.slots) rtBuildSlot(rt, s);
      for (const m of boot.modules) wrecs.push(rtAddReplica(rt, m));
      for (const wrec of wrecs) rtEnsureRegions(rt, wrec);
      rtRefreshGotTls(rt);
    } catch (err) {
      port.postMessage({
        type: "thread-fault",
        message: err && err.message ? err.message : String(err)
      });
      self.close();
      return;
    }
    const finishBootThreadExit = (value) => rtThreadExit(rt, value);
    try {
      if (boot.entry.kind === "main") {
        rt.mainCanonical = boot.entry.canonical;
        for (const wrec of wrecs) rtRunInit(rt, wrec);
        const main = rt.records.get(boot.entry.canonical);
        rt.holder.instance = main.instance;
        const result = rtRunMainEntry(rt, main, boot.entry.runOptions);
        port.postMessage({ type: "main-returned", result });
      } else {
        for (const wrec of wrecs) rtInstallThreadState(rt, wrec);
        const fn = rt.table.get(boot.entry.slot);
        const value = fn(boot.entry.arg);
        finishBootThreadExit(value);
      }
    } catch (err) {
      if (err instanceof ThreadExitSignal) {
        finishBootThreadExit(err.value);
      } else if (isExitSignal(err)) {
        port.postMessage({ type: "process-exit", code: err.exitCode | 0 });
        self.close();
      } else {
        port.postMessage({
          type: "thread-fault",
          message: err && err.message ? err.message : String(err)
        });
        self.close();
      }
    }
  }
  function rtStdinPull(rt) {
    const cb = rt.boot.controlAddr;
    const addr = rt.readI32(cb + CB_STDIN_ADDR);
    const len = rt.readI32(cb + CB_STDIN_LEN);
    if (!addr || len === 0) return null;
    const view = rt.view();
    const want = 4096;
    const start = Atomics.add(view, (cb + CB_STDIN_CURSOR) / 4, want);
    if (start >= len) return null;
    const take = Math.min(want, len - start);
    return new Uint8Array(rt.memory.buffer).slice(addr + start, addr + start + take);
  }
  function rtGotEntry(rt, kind, name) {
    const key = `${kind}:${name}`;
    let e = rt.got.get(key);
    if (!e) {
      e = {
        global: new WebAssembly.Global({ value: "i32", mutable: true }, 0),
        definer: null,
        offset: 0
      };
      rt.got.set(key, e);
    }
    return e;
  }
  function rtApplyGot(rt, g) {
    const e = rtGotEntry(rt, g.kind, g.name);
    if (g.kind === "tls") {
      if (!e.definer) {
        e.definer = g.definer;
        e.offset = g.offset;
      }
    } else if (e.global.value === 0) {
      e.global.value = g.value;
    }
  }
  function rtRefreshGotTls(rt) {
    for (const [key, e] of rt.got) {
      if (!key.startsWith("tls:") || !e.definer) continue;
      const definer = rt.records.get(e.definer);
      if (!definer) continue;
      e.global.value = rtTlsArea(rt, definer) + e.offset;
    }
  }
  function rtBuildSlot(rt, desc) {
    rt.slotDesc.set(desc.slot, desc);
    while (rt.table.length <= desc.slot) rt.table.grow(1);
    const type = { params: desc.params, results: desc.results };
    let raw;
    if (desc.kind === "shim") {
      raw = rt.shimEnv.env[desc.name] ?? rt.shimEnv.wasi_snapshot_preview1[desc.name];
    } else if (desc.kind === "host") {
      const key = `env.${desc.name}`;
      raw = (...args) => rtHostProxyCall(rt, key, type, args);
    }
    if (!raw) {
      raw = () => {
        throw new Error(`tinyc: call to unresolved function "${desc.name}"`);
      };
    }
    rt.table.set(
      desc.slot,
      rt.helpers.makeWrapperFunction(raw, type)
    );
  }
  function rtProxyBlock(rt) {
    if (!rt.my.proxyAddr) {
      rt.my.proxyAddr = rtRegionAlloc(rt, PX_SIZE, 8);
    }
    return rt.my.proxyAddr;
  }
  function rtHostProxyCall(rt, key, type, args) {
    if (type.params.length > PX_MAXARGS) {
      throw new Error(
        `tinyc: host function "${key}": ${type.params.length} parameters exceed the proxy limit of ${PX_MAXARGS}`
      );
    }
    if (type.results.length > 1) {
      throw new Error(
        `tinyc: host function "${key}": ${type.results.length} results exceed the proxy limit of 1`
      );
    }
    const codes = type.params.map((t) => PX_TYPE_CODES[t]);
    const resCode = type.results.length ? PX_TYPE_CODES[type.results[0]] : 0;
    if (codes.some((c) => !c) || type.results.length && !resCode) {
      throw new Error(
        `tinyc: host function "${key}": signature (${type.params.join(", ")}) -> (${type.results.join(", ")}) cannot cross the proxy`
      );
    }
    const keyBytes = rtEncoder.encode(key);
    if (keyBytes.length > PX_NAME_MAX) {
      throw new Error(`tinyc: host function "${key}": name too long to proxy`);
    }
    const base = rtProxyBlock(rt);
    const dv = new DataView(rt.memory.buffer);
    const m = new Uint8Array(rt.memory.buffer);
    const view = rt.view();
    const sidx = base / 4;
    if (Atomics.load(view, sidx) !== PX_IDLE) {
      throw new Error(
        `tinyc: host function "${key}": a proxy call is already outstanding on this thread`
      );
    }
    m.set(keyBytes, base + PX_NAME);
    dv.setInt32(base + PX_NAMELEN, keyBytes.length, true);
    dv.setInt32(base + PX_NARGS, args.length, true);
    dv.setInt32(base + PX_RESTYPE, resCode, true);
    for (let i = 0; i < args.length; i++) {
      m[base + PX_ARGTYPES + i] = codes[i];
      const at = base + PX_ARGS + i * 8;
      if (codes[i] === 1) dv.setInt32(at, args[i] | 0, true);
      else if (codes[i] === 2) dv.setBigInt64(at, BigInt(args[i]), true);
      else if (codes[i] === 3) dv.setFloat32(at, args[i], true);
      else dv.setFloat64(at, args[i], true);
    }
    const gen = rt.readI32(base + PX_GEN) + 1 | 0;
    dv.setInt32(base + PX_GEN, gen, true);
    Atomics.store(view, sidx, PX_REQUEST);
    rt.port.postMessage({ type: "host-call", slot: base, gen });
    const done = () => Atomics.load(view, sidx) === PX_DONE && rt.readI32(base + PX_GEN) === gen;
    while (!done()) {
      rtServiceLoads(rt);
      if (done()) break;
      const v = Atomics.load(view, sidx);
      if (v !== PX_DONE) Atomics.wait(view, sidx, v, POLL_MS);
    }
    const status = rt.readI32(base + PX_STATUS);
    let result;
    if (status === PX_ERROR) {
      const len = rt.readI32(base + PX_ERRLEN);
      const text = rtDecoder.decode(
        m.slice(base + PX_ERR, base + PX_ERR + len)
      );
      Atomics.store(view, sidx, PX_IDLE);
      throw new Error(`tinyc: host function "${key}" failed: ${text}`);
    }
    if (resCode === 1) result = dv.getInt32(base + PX_RESULT, true);
    else if (resCode === 2) result = dv.getBigInt64(base + PX_RESULT, true);
    else if (resCode === 3) result = dv.getFloat32(base + PX_RESULT, true);
    else if (resCode === 4) result = dv.getFloat64(base + PX_RESULT, true);
    Atomics.store(view, sidx, PX_IDLE);
    return result;
  }
  function rtNetBlock(rt) {
    if (!rt.my.netAddr) rt.my.netAddr = rtRegionAlloc(rt, NET_SIZE, 8);
    return rt.my.netAddr;
  }
  function rtNetCall(rt, op, desc) {
    const base = rtNetBlock(rt);
    const view = rt.view();
    const sidx = base / 4;
    if (Atomics.load(view, sidx) !== NET_IDLE) {
      throw new Error("tinyc: net: a net request is already outstanding on this thread");
    }
    const bytes = rtEncoder.encode(JSON.stringify(desc));
    const ptr = rt.shimEnv.env.malloc(bytes.length || 1);
    new Uint8Array(rt.memory.buffer).set(bytes, ptr);
    rt.writeI32(base + NET_OP, op);
    rt.writeI32(base + NET_DESC, ptr);
    rt.writeI32(base + NET_DESCLEN, bytes.length);
    Atomics.store(view, sidx, NET_REQUEST);
    rt.port.postMessage({ type: "net-request", addr: base });
    while (Atomics.load(view, sidx) !== NET_DONE) {
      rtServiceLoads(rt);
      if (Atomics.load(view, sidx) === NET_DONE) break;
      const v = Atomics.load(view, sidx);
      if (v !== NET_DONE) Atomics.wait(view, sidx, v, POLL_MS);
    }
    const rptr = rt.readI32(base + NET_RESULT);
    const rlen = rt.readI32(base + NET_RESULTLEN);
    const text = rtDecoder.decode(
      new Uint8Array(rt.memory.buffer).slice(rptr, rptr + rlen)
    );
    rt.shimEnv.env.free(rptr);
    rt.shimEnv.env.free(ptr);
    Atomics.store(view, sidx, NET_IDLE);
    const result = JSON.parse(text);
    if (!result.ok) throw new Error(result.error || "tinyc: net: request failed");
    return result;
  }
  function workerFileSystem(rt) {
    const CHUNK = 64 * 1024;
    const scratch = (n) => rt.shimEnv.env.malloc(Math.max(1, Math.min(CHUNK, n)));
    return {
      read: (p) => {
        const r = rtNetCall(rt, 9, { fs: "read", path: p });
        if (r.missing) return null;
        const out = new Uint8Array(r.bodyLen);
        try {
          if (r.bodyLen > 0) {
            const buf = scratch(r.bodyLen);
            try {
              for (let off = 0; off < r.bodyLen; off += CHUNK) {
                const len = Math.min(CHUNK, r.bodyLen - off);
                rtNetCall(rt, 6, { transfer: r.transfer, dest: buf, offset: off, len });
                out.set(new Uint8Array(rt.memory.buffer).slice(buf, buf + len), off);
              }
            } finally {
              rt.shimEnv.env.free(buf);
            }
          }
        } finally {
          rtNetCall(rt, 7, { transfer: r.transfer });
        }
        return out;
      },
      write: (p, bytes) => {
        const begin = rtNetCall(rt, 9, { fs: "writeBegin", path: p });
        try {
          if (bytes.length > 0) {
            const buf = scratch(bytes.length);
            try {
              for (let off = 0; off < bytes.length; off += CHUNK) {
                const len = Math.min(CHUNK, bytes.length - off);
                new Uint8Array(rt.memory.buffer).set(
                  bytes.subarray(off, off + len),
                  buf
                );
                rtNetCall(rt, 9, {
                  fs: "writeChunk",
                  writeId: begin.writeId,
                  ptr: buf,
                  len
                });
              }
            } finally {
              rt.shimEnv.env.free(buf);
            }
          }
        } catch (err) {
          try {
            rtNetCall(rt, 9, { fs: "writeAbort", writeId: begin.writeId });
          } catch {
          }
          throw err;
        }
        rtNetCall(rt, 9, { fs: "writeEnd", writeId: begin.writeId });
      },
      remove: (p) => rtNetCall(rt, 9, { fs: "remove", path: p }).removed,
      list: (p) => rtNetCall(rt, 9, { fs: "list", path: p }).names
    };
  }
  function rtNetServices(rt) {
    return {
      isAsync: false,
      http: (desc) => {
        const r = rtNetCall(rt, 1, desc);
        return { status: r.status, headers: r.headers, bodyLen: r.bodyLen, transfer: r.transfer };
      },
      readBody: (transfer, dest, offset, len) => {
        rtNetCall(rt, 6, { transfer, dest, offset, len });
      },
      dropBody: (transfer) => {
        rtNetCall(rt, 7, { transfer });
      },
      wsOpen: (url, protocols) => rtNetCall(rt, 2, { url, protocols }).conn,
      wsSend: (conn, ptr, len, binary) => {
        rtNetCall(rt, 3, { conn, ptr, len, binary: !!binary });
      },
      wsRecv: (conn, dest, capacity) => {
        const r = rtNetCall(rt, 4, { conn, dest, capacity });
        return { received: r.received, binary: r.binary, fin: r.fin, remaining: r.remaining };
      },
      wsClose: (conn) => {
        rtNetCall(rt, 5, { conn });
      }
    };
  }
  function rtJsCtx(rt, wrec) {
    if (wrec.jsCtx) return wrec.jsCtx;
    const ctx = { ...rt.shimCtx };
    ctx.alloc = (n) => rt.shimEnv.env.malloc(n | 0);
    ctx.free = (p) => {
      rt.shimEnv.env.free(p | 0);
    };
    ctx.callExport = (name, ...args) => {
      const sym = rt.symbols.get(name);
      const target = sym && sym.wrec.instance ? sym.wrec.instance.exports[name] : void 0;
      if (typeof target !== "function") {
        throw new Error(
          `tinyc: JS module "${wrec.canonical}": no function export named "${name}" to call`
        );
      }
      return target(...args);
    };
    ctx.callFunction = (ptr, ...args) => {
      const fn = rt.table.get(ptr | 0);
      if (typeof fn !== "function") {
        throw new Error(
          `tinyc: JS module "${wrec.canonical}": no function at table index ${ptr} to call`
        );
      }
      return fn(...args);
    };
    ctx.net = rtNetServices(rt);
    wrec.jsCtx = ctx;
    return ctx;
  }
  function rtBindJsPart(rt, wrec, wasmInstance) {
    const meta = wrec.meta;
    let raw;
    try {
      raw = rt.helpers.evaluateJsModule(meta.sourceText, wrec.canonical);
    } catch (err) {
      throw new Error(
        `tinyc: cannot load "${wrec.canonical}": its JS implementation failed to evaluate: ${err.message}`
      );
    }
    const ctx = rtJsCtx(rt, wrec);
    const out = {};
    for (const e of meta.exports) {
      if (e.origin !== "js") continue;
      const fn = raw[e.name];
      if (typeof fn !== "function") {
        throw new Error(
          `tinyc: cannot load "${wrec.canonical}": its JS implementation does not provide the declared export "${e.name}"`
        );
      }
      const bound = (...args) => fn(ctx, ...args);
      const wrapped = rt.helpers.makeWrapperFunction(bound, e.sig);
      rt.table.set(wrec.tableBase + e.value, wrapped);
      out[e.name] = wrapped;
    }
    return out;
  }
  function rtDirBlock(rt, tid, create) {
    const idx = tid >> 13;
    if (idx < 0 || idx >= DIR_BLOCKS) return 0;
    const view = rt.view();
    const at = rt.boot.dirAddr / 4 + idx;
    let block = Atomics.load(view, at);
    if (block || !create) return block;
    let fresh;
    try {
      fresh = rt.alloc.reserve(DIR_BLOCK_TIDS * 4, 4);
    } catch {
      return 0;
    }
    new Uint8Array(rt.memory.buffer).fill(0, fresh, fresh + DIR_BLOCK_TIDS * 4);
    const prev = Atomics.compareExchange(view, at, 0, fresh);
    return prev === 0 ? fresh : prev;
  }
  function rtDirGet(rt, tid) {
    const block = rtDirBlock(rt, tid, false);
    if (!block) return 0;
    return Atomics.load(rt.view(), block / 4 + (tid & DIR_BLOCK_TIDS - 1));
  }
  function rtDirSet(rt, tid, recordAddr) {
    const block = rtDirBlock(rt, tid, true);
    if (!block) return;
    Atomics.store(
      rt.view(),
      block / 4 + (tid & DIR_BLOCK_TIDS - 1),
      recordAddr
    );
  }
  function rtRegionLock(rt) {
    const view = rt.view();
    while (Atomics.compareExchange(view, ALLOC_LOCK_WORD / 4, 0, 1) !== 0) {
    }
  }
  function rtRegionUnlock(rt) {
    const view = rt.view();
    Atomics.store(view, ALLOC_LOCK_WORD / 4, 0);
    Atomics.notify(view, ALLOC_LOCK_WORD / 4, 1);
  }
  function rtRegionClass(rt, size, align, create) {
    const table = rt.boot.regionTableAddr;
    const dv = new DataView(rt.memory.buffer);
    const count = dv.getInt32(table, true);
    for (let i = 0; i < count; i++) {
      const at2 = table + 16 + i * 16;
      if (dv.getInt32(at2, true) === size && dv.getInt32(at2 + 4, true) === align) {
        return at2;
      }
    }
    if (!create || count >= REGION_CLASSES) return 0;
    const at = table + 16 + count * 16;
    dv.setInt32(at, size, true);
    dv.setInt32(at + 4, align, true);
    dv.setInt32(at + 8, 0, true);
    dv.setInt32(at + 12, 0, true);
    dv.setInt32(table, count + 1, true);
    return at;
  }
  function rtRegionAlloc(rt, size, align) {
    align = align || 4;
    let addr = 0;
    rtRegionLock(rt);
    try {
      const cls = rtRegionClass(rt, size, align, true);
      if (cls) {
        const head = rt.readI32(cls + 8);
        if (head) {
          addr = head;
          rt.writeI32(cls + 8, rt.readI32(head));
        }
      }
    } finally {
      rtRegionUnlock(rt);
    }
    if (!addr) return rt.alloc.reserve(size, align);
    if (size <= REGION_ZERO_MAX) {
      new Uint8Array(rt.memory.buffer).fill(0, addr, addr + size);
    }
    return addr;
  }
  function rtRegionFree(rt, addr, size, align) {
    if (!addr) return;
    align = align || 4;
    rtRegionLock(rt);
    try {
      const cls = rtRegionClass(rt, size, align, true);
      if (cls) {
        rt.writeI32(addr, rt.readI32(cls + 8));
        rt.writeI32(cls + 8, addr);
      }
    } finally {
      rtRegionUnlock(rt);
    }
  }
  function rtAddReplica(rt, m) {
    const meta = rt.helpers.manifestToLibrary(m.manifest, m.canonical).meta;
    const wrec = {
      canonical: m.canonical,
      memoryBase: m.memoryBase,
      tableBase: m.tableBase,
      handle: m.handle,
      global: Boolean(m.global),
      meta,
      manifest: m.manifest,
      bodyBytes: m.bodyBytes,
      // Needed entries arrive as the coordinator's resolved
      // canonical paths (both senders — boot data and load
      // tasks — resolve the recorded names through the
      // declaring module's manifest search_dirs before
      // sending); canonicalizing them here is a normalization
      // no-op for absolute paths, kept so visibility checks
      // against replica records compare like with like. The
      // meta.needed fallback (raw recorded names, resolved
      // against this module's own directory) covers a sender
      // that still passes spellings.
      needed: (m.needed ?? meta.needed ?? []).map((n) => rt.helpers.canonicalModulePath(
        n,
        m.canonical.slice(0, m.canonical.lastIndexOf("/")) || "/"
      )),
      exports: new Map(m.exports.map(([n, e]) => [n, e])),
      instance: null,
      tlsBaseGlobal: null,
      importTypes: null
    };
    let instance = null;
    if (meta.kind !== "js") {
      const compiled = new WebAssembly.Module(m.bodyBytes);
      wrec.importTypes = rt.helpers.parseImportTypes(m.bodyBytes);
      instance = new WebAssembly.Instance(
        compiled,
        rtReplicaImports(rt, wrec, compiled)
      );
      wrec.instance = instance;
    } else {
      wrec.importTypes = /* @__PURE__ */ new Map();
    }
    if (meta.kind !== "wasm") {
      const jsExports = rtBindJsPart(rt, wrec, instance);
      wrec.instance = instance ? { exports: { ...instance.exports, ...jsExports } } : { exports: {
        ...jsExports,
        __tinyc_dylink_init: () => 0,
        __tinyc_dylink_fini: () => {
        }
      } };
    }
    rt.records.set(wrec.canonical, wrec);
    rt.byHandle.set(wrec.handle, wrec);
    const base = wrec.canonical.slice(wrec.canonical.lastIndexOf("/") + 1);
    if (!rt.byName.has(base)) rt.byName.set(base, wrec);
    for (const [name, e] of wrec.exports) {
      if (!rt.symbols.has(name)) rt.symbols.set(name, { wrec, entry: e });
    }
    return wrec;
  }
  function rtEnsureRegions(rt, wrec) {
    let region = rt.my.regions[wrec.canonical];
    if (!region) {
      region = { stackBase: null, tlsArea: 0 };
      rt.my.regions[wrec.canonical] = region;
      if (rt.my.id !== 1 && wrec.meta.stackSize !== void 0) {
        region.stackBase = rtRegionAlloc(rt, wrec.meta.stackSize, 16);
      }
    }
    if (wrec.meta.tlsSize > 0 && !region.tlsArea) {
      region.tlsArea = rtTlsAlloc(rt, wrec);
    }
    return region;
  }
  function rtTlsAlloc(rt, wrec) {
    const addr = rtRegionAlloc(rt, wrec.meta.tlsSize, wrec.meta.tlsAlign || 4);
    const m = new Uint8Array(rt.memory.buffer);
    m.fill(0, addr, addr + wrec.meta.tlsSize);
    if (wrec.meta.tlsTemplate) m.set(wrec.meta.tlsTemplate, addr);
    return addr;
  }
  function rtTlsArea(rt, wrec) {
    const region = rtEnsureRegions(rt, wrec);
    return region.tlsArea;
  }
  function rtInstallThreadState(rt, wrec) {
    const region = rtEnsureRegions(rt, wrec);
    if (wrec.meta.stackSize !== void 0 && region.stackBase !== null) {
      wrec.instance.exports.__tinyc_dylink_swap_sp(
        region.stackBase + wrec.meta.stackSize
      );
    }
    if (wrec.tlsBaseGlobal) {
      wrec.tlsBaseGlobal.value = region.tlsArea;
    }
  }
  function rtRunInit(rt, wrec) {
    rtInstallThreadState(rt, wrec);
    const rc = wrec.instance.exports.__tinyc_dylink_init(wrec.handle);
    if (rc !== 0) {
      throw new Error(
        `tinyc: initialization of "${wrec.canonical}" failed: its DllMain returned FALSE`
      );
    }
  }
  function rtRunMainEntry(rt, main, runOptions) {
    const ex = main.instance.exports;
    if (runOptions.entry) {
      const fn = ex[runOptions.entry];
      if (typeof fn !== "function") {
        throw new Error(`tinyc: entry point "${runOptions.entry}" not found`);
      }
      return fn(...runOptions.callArgs ?? []);
    }
    if (typeof ex._start === "function") {
      ex._start();
      return { exitCode: 0 };
    }
    if (typeof ex.main === "function") {
      const args = rt.boot.args;
      const enc = rtEncoder;
      const ptrs = [];
      let size = 0;
      for (const a of args) {
        const n = enc.encode(a).length + 1;
        ptrs.push(n);
        size += n;
      }
      const argv = rt.alloc.reserve(size + (args.length + 1) * 4, 16);
      const m = new Uint8Array(rt.memory.buffer);
      const dv = new DataView(rt.memory.buffer);
      let at = argv + (args.length + 1) * 4;
      args.forEach((a, i) => {
        dv.setInt32(argv + i * 4, at, true);
        const b = enc.encode(a);
        m.set(b, at);
        m[at + b.length] = 0;
        at += b.length + 1;
      });
      dv.setInt32(argv + args.length * 4, 0, true);
      const rc = ex.main(args.length, argv);
      return { exitCode: rc | 0 };
    }
    throw new Error("tinyc: the main module exports no entry point");
  }
  function rtResolveFunction(rt, importer, name) {
    for (const cand of rt.records.values()) {
      if (!cand.global) continue;
      const e = cand.exports.get(name);
      if (e && e.kind === 0) return { wrec: cand, entry: e };
    }
    const seen = /* @__PURE__ */ new Set([importer.canonical]);
    const stack = [];
    const pushDeps = (rec) => {
      const deps = rec.needed ?? [];
      for (let i = deps.length - 1; i >= 0; i--) stack.push(deps[i]);
    };
    pushDeps(importer);
    while (stack.length > 0) {
      const canonical = stack.pop();
      if (seen.has(canonical)) continue;
      seen.add(canonical);
      const cand = rt.records.get(canonical);
      if (!cand) continue;
      const e = cand.exports.get(name);
      if (e && e.kind === 0) return { wrec: cand, entry: e };
      pushDeps(cand);
    }
    if (importer.meta.exports.some(
      (e) => e.name === name && e.kind === 0 && e.origin === "js"
    )) {
      const e = importer.exports.get(name);
      if (e && e.kind === 0) return { wrec: importer, entry: e };
    }
    return null;
  }
  function rtReplicaImports(rt, wrec, compiled) {
    const imports = {};
    const add = (mod, name, value) => {
      (imports[mod] ??= {})[name] = value;
    };
    for (const imp of WebAssembly.Module.imports(compiled)) {
      if (imp.module === "env" && imp.name === "memory") {
        add("env", "memory", rt.memory);
        continue;
      }
      if (imp.module === "env" && imp.name === "__indirect_function_table") {
        add("env", "__indirect_function_table", rt.table);
        continue;
      }
      if (imp.module === "env" && imp.name === "__memory_base") {
        add(
          "env",
          "__memory_base",
          new WebAssembly.Global({ value: "i32" }, wrec.memoryBase)
        );
        continue;
      }
      if (imp.module === "env" && imp.name === "__table_base") {
        add(
          "env",
          "__table_base",
          new WebAssembly.Global({ value: "i32" }, wrec.tableBase)
        );
        continue;
      }
      if (imp.module === "env" && imp.name === "__tls_base") {
        const g = new WebAssembly.Global({ value: "i32", mutable: true }, 0);
        wrec.tlsBaseGlobal = g;
        add("env", "__tls_base", g);
        continue;
      }
      if (imp.module === "GOT.func" || imp.module === "GOT.mem" || imp.module === "GOT.tls") {
        const kind = imp.module === "GOT.func" ? "func" : imp.module === "GOT.mem" ? "mem" : "tls";
        add(imp.module, imp.name, rtGotEntry(rt, kind, imp.name).global);
        continue;
      }
      if (imp.kind === "function") {
        add(imp.module, imp.name, rtFunctionImport(rt, wrec, imp));
        continue;
      }
      if (imp.kind === "global") {
        add(
          imp.module,
          imp.name,
          new WebAssembly.Global(
            { value: imp.type.value },
            imp.type.value === "i64" ? 0n : 0
          )
        );
        continue;
      }
      if (imp.kind === "memory") {
        add(imp.module, imp.name, rt.memory);
        continue;
      }
      if (imp.kind === "table") {
        add(imp.module, imp.name, rt.table);
        continue;
      }
      throw new Error(
        `tinyc: unsupported import kind "${imp.kind}" for "${imp.module}.${imp.name}" in a thread worker`
      );
    }
    return imports;
  }
  function rtFunctionImport(rt, wrec, imp) {
    const type = wrec.importTypes.get(`${imp.module}.${imp.name}`) ?? RT_DEFAULT_TYPE;
    if (rt.hostImports.has(`${imp.module}.${imp.name}`)) {
      const key = `${imp.module}.${imp.name}`;
      return rt.helpers.makeWrapperFunction(
        (...args) => rtHostProxyCall(rt, key, type, args),
        type
      );
    }
    const shimLayer = rt.shimEnv[imp.module];
    const raw = shimLayer ? shimLayer[imp.name] : void 0;
    if (raw !== void 0) {
      return typeof raw === "function" ? rt.helpers.makeWrapperFunction(raw, type) : raw;
    }
    const hit = rtResolveFunction(rt, wrec, imp.name);
    if (hit) {
      if (hit.wrec.instance) {
        const target = hit.wrec.instance.exports[imp.name];
        if (typeof target === "function") return target;
      }
      const name2 = imp.name;
      const owner = hit.wrec;
      return rt.helpers.makeWrapperFunction((...args) => {
        const target = owner.instance && owner.instance.exports[name2];
        if (typeof target !== "function") {
          throw new Error(`tinyc: call to unresolved function "${name2}"`);
        }
        return target(...args);
      }, type);
    }
    const name = imp.name;
    return rt.helpers.makeWrapperFunction((...args) => {
      const h = rtResolveFunction(rt, wrec, name);
      const target = h && h.wrec.instance ? h.wrec.instance.exports[name] : void 0;
      if (typeof target !== "function") {
        throw new Error(`tinyc: call to unresolved function "${name}"`);
      }
      return target(...args);
    }, type);
  }
  function rtWaitLoop(rt, cond) {
    const view = rt.view();
    const idx = rt.boot.controlAddr / 4;
    while (!cond()) {
      rtServicePending(rt);
      if (cond()) break;
      const v = Atomics.load(view, idx);
      Atomics.wait(view, idx, v, POLL_MS);
    }
  }
  function rtWaitStep(rt, cond) {
    rtServicePending(rt);
    if (cond()) return true;
    const view = rt.view();
    const idx = rt.boot.controlAddr / 4;
    const v = Atomics.load(view, idx);
    Atomics.wait(view, idx, v, POLL_MS);
    return cond();
  }
  function rtServicePending(rt) {
    rtServiceLoads(rt);
    if (rt.my.id === 1) {
      const cb = rt.boot.controlAddr;
      const cseq = rt.readI32(cb + CB_CALL_SEQ);
      if (cseq > rt.lastCallSeq) {
        rt.lastCallSeq = cseq;
        rtServiceCall(rt, rt.readI32(cb + CB_CALL_TASK_ADDR));
      }
    }
  }
  function rtServiceLoads(rt) {
    const cb = rt.boot.controlAddr;
    const seq = rt.readI32(cb + CB_LOAD_SEQ);
    if (seq > rt.lastTaskSeq) {
      const payloadAddr = rt.readI32(cb + CB_TASK_ADDR);
      if (rt.readI32(cb + CB_LOAD_FAILED) === seq) {
        const requester = rt.readI32(payloadAddr + 8);
        const errLen = rt.readI32(payloadAddr + 40);
        const errBytes = new Uint8Array(rt.memory.buffer).subarray(payloadAddr + 44, payloadAddr + 44 + errLen);
        rt.lastTask = {
          seq,
          requester,
          handle: 0,
          failed: true,
          error: rtDecoder.decode(errBytes.slice())
        };
        rt.lastTaskSeq = seq;
      } else {
        rtApplyLoadTask(rt, payloadAddr);
      }
    }
  }
  function rtApplyLoadTask(rt, payloadAddr) {
    const dv = new DataView(rt.memory.buffer);
    const m = new Uint8Array(rt.memory.buffer);
    let p = payloadAddr;
    const rd = () => {
      const v = dv.getInt32(p, true);
      p += 4;
      return v;
    };
    const rstr = () => {
      const len = rd();
      const s = rtDecoder.decode(m.slice(p, p + len));
      p += len + (4 - len % 4) % 4;
      return s;
    };
    const seq = rd();
    const initBy = rd();
    const requester = rd();
    const handle = rd();
    const moduleCount = rd();
    const tableFree = rd();
    const gotCount = rd();
    const slotCount = rd();
    rd();
    rd();
    rd();
    const gots = [];
    for (let i = 0; i < gotCount; i++) {
      const kindWord = rd();
      const name = rstr();
      const value = rd();
      const definer = rstr();
      const offset = rd();
      gots.push({
        kind: kindWord === 0 ? "func" : kindWord === 1 ? "mem" : "tls",
        name,
        value,
        definer,
        offset
      });
    }
    const slotDescs = [];
    for (let i = 0; i < slotCount; i++) {
      const slot = rd();
      const kindWord = rd();
      const name = rstr();
      const params = rstr();
      const results = rstr();
      slotDescs.push({
        slot,
        name,
        kind: kindWord === 0 ? "stub" : kindWord === 1 ? "shim" : "host",
        params: params ? params.split(",") : [],
        results: results ? results.split(",") : []
      });
    }
    const mods = [];
    for (let i = 0; i < moduleCount; i++) {
      const canonical = rstr();
      const memoryBase = rd();
      const tableBase = rd();
      const modHandle = rd();
      const global = rd();
      const manifestLen = rd();
      const manifest = JSON.parse(
        rtDecoder.decode(m.slice(p, p + manifestLen))
      );
      p += manifestLen + (4 - manifestLen % 4) % 4;
      const bodyLen = rd();
      const bodyBytes = m.slice(p, p + bodyLen);
      p += bodyLen + (4 - bodyLen % 4) % 4;
      const neededCount = rd();
      const needed = [];
      for (let i2 = 0; i2 < neededCount; i2++) needed.push(rstr());
      mods.push({
        canonical,
        memoryBase,
        tableBase,
        handle: modHandle,
        global,
        manifest,
        bodyBytes,
        exports: (Array.isArray(manifest.exports) ? manifest.exports : []).map((e) => [String(e.name), {
          kind: e.kind | 0,
          value: e.value | 0,
          tls: e.tls ? 1 : 0
        }]),
        needed
      });
    }
    const hostCount = rd();
    for (let i = 0; i < hostCount; i++) rt.hostImports.add(rstr());
    rt.lastTask = { seq, requester, handle, failed: false, error: "" };
    for (const g of gots) rtApplyGot(rt, g);
    for (const d of slotDescs) {
      if (!rt.slotDesc.has(d.slot)) rtBuildSlot(rt, d);
    }
    const newWrecs = [];
    for (const mod of mods) {
      if (!rt.records.has(mod.canonical)) newWrecs.push(rtAddReplica(rt, mod));
    }
    for (const wrec of newWrecs) {
      rtEnsureRegions(rt, wrec);
      if (rt.my.id !== 1) rtInstallThreadState(rt, wrec);
    }
    rtRefreshGotTls(rt);
    if (rt.my.recordAddr) {
      const view = rt.view();
      Atomics.store(view, (rt.my.recordAddr + TR_ACK) / 4, seq);
      Atomics.notify(view, (rt.my.recordAddr + TR_ACK) / 4);
    }
    rt.lastTaskSeq = seq;
    if (initBy === 1 && requester === rt.my.id) {
      const cb = rt.boot.controlAddr;
      rtWaitLoop(rt, () => rt.readI32(cb + CB_ACKS_DONE) >= seq);
      try {
        const topsAddr = rt.alloc.reserve(mods.length * 4, 4);
        mods.forEach((mod, i) => {
          const wrec = rt.records.get(mod.canonical);
          rtRunInit(rt, wrec);
          let baked = 0;
          const swap = wrec.instance.exports.__tinyc_dylink_swap_sp;
          if (typeof swap === "function") {
            baked = swap(0);
            if (rt.my.id !== 1) {
              const region = rtEnsureRegions(rt, wrec);
              swap(region.stackBase + wrec.meta.stackSize);
            } else {
              swap(baked);
            }
          }
          rt.writeI32(topsAddr + i * 4, baked);
        });
        rt.writeI32(payloadAddr + 36, topsAddr);
        const view = rt.view();
        Atomics.store(view, (cb + CB_LOAD_DONE) / 4, seq);
        Atomics.notify(view, (cb + CB_LOAD_DONE) / 4);
      } catch (err) {
        const bytes = rtEncoder.encode(
          err && err.message ? err.message : String(err)
        );
        const m2 = new Uint8Array(rt.memory.buffer);
        rt.writeI32(payloadAddr + 40, bytes.length);
        m2.set(bytes, payloadAddr + 44);
        const view = rt.view();
        Atomics.store(view, (rt.boot.controlAddr + CB_LOAD_FAILED) / 4, seq);
        Atomics.notify(view, (rt.boot.controlAddr + CB_LOAD_FAILED) / 4);
        rt.lastTask.failed = true;
        rt.lastTask.error = rtDecoder.decode(bytes.slice());
      }
    } else if (rt.my.id === 1) {
      rt.pendingMainSp.push({ seq, payloadAddr, mods });
    }
    rtAdoptPendingMainSp(rt);
  }
  function rtAdoptPendingMainSp(rt) {
    if (rt.my.id !== 1 || rt.pendingMainSp.length === 0) return;
    const cb = rt.boot.controlAddr;
    const done = rt.readI32(cb + CB_LOAD_DONE);
    rt.pendingMainSp = rt.pendingMainSp.filter((task) => {
      if (done < task.seq) return true;
      const topsAddr = rt.readI32(task.payloadAddr + 36);
      task.mods.forEach((mod, i) => {
        const wrec = rt.records.get(mod.canonical);
        if (!wrec || !topsAddr) return;
        const swap = wrec.instance.exports.__tinyc_dylink_swap_sp;
        if (typeof swap === "function") {
          swap(rt.readI32(topsAddr + i * 4));
        }
      });
      return false;
    });
  }
  function rtServiceCall(rt, payloadAddr) {
    const dv = new DataView(rt.memory.buffer);
    const m = new Uint8Array(rt.memory.buffer);
    let p = payloadAddr;
    const rd = () => {
      const v = dv.getInt32(p, true);
      p += 4;
      return v;
    };
    const rstr = () => {
      const len = rd();
      const s = rtDecoder.decode(m.slice(p, p + len));
      p += len + (4 - len % 4) % 4;
      return s;
    };
    const seq = rd();
    rd();
    const canonical = rstr();
    const name = rstr();
    const argc = rd();
    const args = [];
    for (let i = 0; i < argc; i++) args.push(rd());
    const wrec = rt.records.get(canonical);
    try {
      const fn = wrec && wrec.instance.exports[name];
      if (typeof fn !== "function") {
        throw new Error(`tinyc: export "${name}" not found in "${canonical}"`);
      }
      const value = fn(...args);
      rt.port.postMessage({ type: "call-done", seq, ok: true, value });
    } catch (err) {
      if (isExitSignal(err)) {
        rt.port.postMessage({ type: "process-exit", code: err.exitCode | 0 });
        self.close();
        return;
      }
      if (err instanceof ThreadExitSignal) {
        rtThreadExit(rt, err.value);
        return;
      }
      rt.port.postMessage({
        type: "call-done",
        seq,
        ok: false,
        message: err && err.message ? err.message : String(err)
      });
    }
  }
  function rtRunKeyDestructors(rt) {
    const keyTable = rt.boot.keyTableAddr;
    if (!rt.my.keyArrayAddr) return;
    const view = rt.view();
    for (let pass = 0; pass < PTHREAD_DESTRUCTOR_ITERATIONS; pass++) {
      let called = false;
      for (let k = 0; k < PTHREAD_KEYS_MAX; k++) {
        const value = rt.readI32(rt.my.keyArrayAddr + k * 4);
        if (value === 0) continue;
        const dtor = Atomics.load(view, (keyTable + k * 4) / 4);
        if (!dtor) continue;
        rt.writeI32(rt.my.keyArrayAddr + k * 4, 0);
        const fn = rt.table.get(dtor);
        if (typeof fn === "function") {
          fn(value);
          called = true;
        }
      }
      if (!called) break;
    }
  }
  function rtThreadExit(rt, value) {
    try {
      rtRunKeyDestructors(rt);
    } catch {
    }
    if (rt.my.id !== 1) {
      for (const wrec of rt.records.values()) {
        const region = rt.my.regions[wrec.canonical];
        if (!region) continue;
        if (region.stackBase) {
          rtRegionFree(rt, region.stackBase, wrec.meta.stackSize, 16);
          region.stackBase = null;
        }
        if (region.tlsArea) {
          rtRegionFree(
            rt,
            region.tlsArea,
            wrec.meta.tlsSize,
            wrec.meta.tlsAlign || 4
          );
          region.tlsArea = 0;
        }
      }
      if (rt.my.keyArrayAddr) {
        rtRegionFree(rt, rt.my.keyArrayAddr, PTHREAD_KEYS_MAX * 4, 4);
        rt.my.keyArrayAddr = 0;
      }
      if (rt.my.proxyAddr) {
        rtRegionFree(rt, rt.my.proxyAddr, PX_SIZE, 8);
        rt.my.proxyAddr = 0;
      }
    }
    if (rt.my.recordAddr) {
      const view = rt.view();
      Atomics.store(view, (rt.my.recordAddr + TR_EXIT) / 4, value | 0);
      Atomics.store(view, (rt.my.recordAddr + TR_STATE) / 4, 1);
      Atomics.notify(view, (rt.my.recordAddr + TR_STATE) / 4);
    }
    rt.port.postMessage(
      { type: "thread-exit", threadId: rt.my.id, exitValue: value | 0 }
    );
    self.close();
  }
  function createRealPthreadShims(rt) {
    const view = () => rt.view();
    const load = (addr) => Atomics.load(view(), addr / 4);
    const store = (addr, v) => Atomics.store(view(), addr / 4, v | 0);
    const cas = (addr, expect, repl) => Atomics.compareExchange(view(), addr / 4, expect, repl);
    function keyArray() {
      if (!rt.my.keyArrayAddr) {
        rt.my.keyArrayAddr = rtRegionAlloc(rt, PTHREAD_KEYS_MAX * 4, 4);
      }
      return rt.my.keyArrayAddr;
    }
    function mutexLockLoop(addr, deadline) {
      const kind = load(addr + 12);
      if (kind === -1) return EINVAL;
      for (; ; ) {
        rtServicePending(rt);
        const state = load(addr);
        if (state === 0) {
          if (cas(addr, 0, 1) === 0) {
            store(addr + 4, rt.my.id);
            store(addr + 8, 1);
            return 0;
          }
          continue;
        }
        if (load(addr + 4) === rt.my.id) {
          if (kind === 2) {
            const count = load(addr + 8) + 1;
            if (count <= 0) return EDEADLK;
            store(addr + 8, count);
            return 0;
          }
          if (kind === 1) return EDEADLK;
        } else if (state === 1) {
          cas(addr, 1, 2);
        }
        if (deadline !== null && Date.now() >= deadline) return ETIMEDOUT;
        const v = load(addr);
        Atomics.wait(view(), addr / 4, v, POLL_MS);
      }
    }
    function mutexRelease2(addr) {
      store(addr + 8, 0);
      store(addr + 4, 0);
      let prev = load(addr);
      for (; ; ) {
        const got = cas(addr, prev, 0);
        if (got === prev) break;
        prev = got;
      }
      if (prev === 2) Atomics.notify(view(), addr / 4, 1);
    }
    function mutexUnlockImpl(addr) {
      const kind = load(addr + 12);
      if (kind === -1) return EINVAL;
      if (load(addr) === 0) return EINVAL;
      if (load(addr + 4) !== rt.my.id) return EPERM;
      if (kind === 2) {
        const count = load(addr + 8) - 1;
        if (count > 0) {
          store(addr + 8, count);
          return 0;
        }
      }
      mutexRelease2(addr);
      return 0;
    }
    function condWaitImpl(condAddr, mutexAddr, deadline) {
      const mtxKind = load(mutexAddr + 12);
      const savedCount = mtxKind === 2 ? load(mutexAddr + 8) : 1;
      const seq0 = load(condAddr);
      Atomics.add(view(), (condAddr + 4) / 4, 1);
      mutexRelease2(mutexAddr);
      let timedOut = false;
      for (; ; ) {
        if (load(condAddr) !== seq0) break;
        if (deadline !== null && Date.now() >= deadline) {
          timedOut = load(condAddr) === seq0;
          break;
        }
        if (rtWaitStep(rt, () => load(condAddr) !== seq0)) break;
      }
      Atomics.sub(view(), (condAddr + 4) / 4, 1);
      const rc = mutexLockLoop(mutexAddr, null);
      if (rc !== 0) return rc;
      if (mtxKind === 2) store(mutexAddr + 8, savedCount);
      return timedOut ? ETIMEDOUT : 0;
    }
    const SEM_VALUE_MAX = 2147483647;
    function semFail(code) {
      const st = rt.errnoState;
      if (st) {
        st.value = code;
        if (st.cell) rt.writeI32(st.cell, code);
      }
      return -1;
    }
    const schedShims = createSchedShims({
      fail: semFail,
      readI32: load,
      writeI32: store,
      bytes: () => new Uint8Array(rt.memory.buffer)
    });
    function semWaitLoop(s, deadline) {
      for (; ; ) {
        rtServicePending(rt);
        if (load(s + 12) === -1) return semFail(EINVAL);
        const v = load(s);
        if (v > 0) {
          if (cas(s, v, v - 1) === v) return 0;
          continue;
        }
        if (deadline !== null && Date.now() >= deadline) {
          return semFail(ETIMEDOUT);
        }
        Atomics.add(view(), (s + 4) / 4, 1);
        if (load(s) === 0 && load(s + 12) !== -1) {
          Atomics.wait(view(), s / 4, 0, POLL_MS);
        }
        Atomics.sub(view(), (s + 4) / 4, 1);
      }
    }
    function rwTryAcquire(rw, write) {
      if (load(rw + 12) === -1) return EINVAL;
      const state = load(rw);
      if (write) {
        if (state === -1 && load(rw + 4) === rt.my.id) return EDEADLK;
        if (state !== 0) return null;
        if (cas(rw, 0, -1) !== 0) return null;
        store(rw + 4, rt.my.id);
        return 0;
      }
      if (state === -1) {
        return load(rw + 4) === rt.my.id ? 0 : null;
      }
      return cas(rw, state, state + 1) === state ? 0 : null;
    }
    function rwLockLoop(rw, write, deadline) {
      for (; ; ) {
        rtServicePending(rt);
        const got = rwTryAcquire(rw, write);
        if (got !== null) return got;
        if (deadline !== null && Date.now() >= deadline) return ETIMEDOUT;
        Atomics.add(view(), (rw + 8) / 4, 1);
        const v = load(rw);
        Atomics.wait(view(), rw / 4, v, POLL_MS);
        Atomics.sub(view(), (rw + 8) / 4, 1);
      }
    }
    const SEM_REG_ENTRY = 96, SEM_REG_MAX = 32, SEM_NAME_BYTES = 64;
    const REG_STATE = 0, REG_REFS = 4, REG_UNLINKED = 8, REG_NAMELEN = 12, REG_SEM = 16, REG_NAME = 32;
    function regLock(reg) {
      let spins = 0;
      for (; ; ) {
        if (cas(reg, 0, 1) === 0) return;
        if (++spins >= 2048) {
          spins = 0;
          rtServicePending(rt);
          const v = load(reg);
          if (v !== 0) Atomics.wait(view(), reg / 4, v, 1);
        }
      }
    }
    function regUnlock(reg) {
      store(reg, 0);
      Atomics.notify(view(), reg / 4, 1);
    }
    function semRegistry(create) {
      let reg = load(HDR_SEM_REGISTRY);
      if (!reg && create) {
        const candidate = rtRegionAlloc(rt, SEM_REG_MAX * SEM_REG_ENTRY + 4, 4);
        store(candidate, 0);
        for (let i = 0; i < SEM_REG_MAX; i += 1) {
          store(regEntry(candidate, i) + REG_STATE, 0);
        }
        if (cas(HDR_SEM_REGISTRY, 0, candidate) !== 0) {
          rtRegionFree(rt, candidate, SEM_REG_MAX * SEM_REG_ENTRY + 4, 4);
          reg = load(HDR_SEM_REGISTRY);
        } else {
          reg = candidate;
        }
      }
      return reg;
    }
    function regEntry(reg, i) {
      return reg + 4 + i * SEM_REG_ENTRY;
    }
    function regFind(reg, nameBytes) {
      for (let i = 0; i < SEM_REG_MAX; i += 1) {
        const e = regEntry(reg, i);
        if (load(e + REG_STATE) !== 1) continue;
        if (load(e + REG_UNLINKED) !== 0) continue;
        if (load(e + REG_NAMELEN) !== nameBytes.length) continue;
        const mem = new Uint8Array(rt.memory.buffer);
        let same = true;
        for (let j = 0; j < nameBytes.length; j += 1) {
          if (mem[e + REG_NAME + j] !== nameBytes[j]) {
            same = false;
            break;
          }
        }
        if (same) return e;
      }
      return 0;
    }
    function regFreeSlot(reg) {
      for (let i = 0; i < SEM_REG_MAX; i += 1) {
        const e = regEntry(reg, i);
        if (load(e + REG_STATE) === 0) return e;
      }
      return 0;
    }
    function regBySem(reg, s) {
      for (let i = 0; i < SEM_REG_MAX; i += 1) {
        const e = regEntry(reg, i);
        if (load(e + REG_STATE) === 1 && e + REG_SEM === s) return e;
      }
      return 0;
    }
    function readNameBytes(namePtr) {
      const mem = new Uint8Array(rt.memory.buffer);
      let end = namePtr;
      while (end < mem.length && mem[end] !== 0) end += 1;
      return mem.slice(namePtr, end);
    }
    const shims = {
      pthread_create(threadPtr, attr, startSlot, arg) {
        rtServicePending(rt);
        let detached = 0;
        if (attr) {
          detached = rt.readI32(attr);
          if (detached !== 0 && detached !== 1) return EINVAL;
        }
        let id, recordAddr, keyAddr;
        const regions = {};
        try {
          id = Atomics.add(view(), HDR_TID_COUNTER / 4, 1) + 1;
          recordAddr = rtRegionAlloc(rt, 32, 4);
          for (let i = 0; i < 32; i += 4) rt.writeI32(recordAddr + i, 0);
          if (detached) rt.writeI32(recordAddr + TR_DETACHED, 1);
          keyAddr = rtRegionAlloc(rt, PTHREAD_KEYS_MAX * 4, 4);
          for (const wrec of rt.records.values()) {
            const region = { stackBase: null, tlsArea: 0 };
            if (wrec.meta.stackSize !== void 0) {
              region.stackBase = rtRegionAlloc(rt, wrec.meta.stackSize, 16);
            }
            if (wrec.meta.tlsSize > 0) region.tlsArea = rtTlsAlloc(rt, wrec);
            regions[wrec.canonical] = region;
          }
          rtDirSet(rt, id, recordAddr);
        } catch {
          return EAGAIN;
        }
        rt.port.postMessage({
          type: "thread-spawn",
          threadId: id,
          slot: startSlot,
          arg,
          detached,
          recordAddr,
          keyArrayAddr: keyAddr,
          regions
        });
        rt.writeI32(threadPtr, id);
        return 0;
      },
      pthread_join(target, retvalPtr) {
        if (target === rt.my.id) return EDEADLK;
        if (rt.joined.has(target)) return EINVAL;
        const recordAddr = rtDirGet(rt, target);
        if (!recordAddr) return ESRCH;
        if (rt.detachedLocal.has(target) || rt.readI32(recordAddr + TR_DETACHED) !== 0) return EINVAL;
        if (cas(recordAddr + TR_JOIN_CLAIMED, 0, 1) !== 0) return EINVAL;
        rt.joined.add(target);
        rtWaitLoop(rt, () => load(recordAddr + TR_STATE) === 1);
        if (retvalPtr) rt.writeI32(retvalPtr, load(recordAddr + TR_EXIT));
        rt.port.postMessage({ type: "thread-reap", threadId: target });
        return 0;
      },
      pthread_detach(target) {
        const recordAddr = rtDirGet(rt, target);
        if (!recordAddr) return ESRCH;
        if (rt.detachedLocal.has(target)) return EINVAL;
        rt.detachedLocal.add(target);
        store(recordAddr + TR_DETACHED, 1);
        if (load(recordAddr + TR_STATE) === 1) {
          rt.port.postMessage({ type: "thread-reap", threadId: target });
        }
        return 0;
      },
      pthread_self() {
        return rt.my.id;
      },
      pthread_equal(a, b) {
        return a === b ? 1 : 0;
      },
      pthread_exit(value) {
        throw new ThreadExitSignal(value | 0);
      },
      pthread_mutex_init(addr, attr) {
        let kind = 0;
        if (attr) {
          kind = rt.readI32(attr);
          if (kind !== 0 && kind !== 1 && kind !== 2) return EINVAL;
        }
        store(addr, 0);
        store(addr + 4, 0);
        store(addr + 8, 0);
        store(addr + 12, kind);
        return 0;
      },
      pthread_mutex_destroy(addr) {
        if (load(addr) !== 0) return EBUSY;
        store(addr + 12, -1);
        return 0;
      },
      pthread_mutex_lock(addr) {
        return mutexLockLoop(addr, null);
      },
      pthread_mutex_timedlock(addr, abstimePtr) {
        if (!abstimePtr) return EINVAL;
        return mutexLockLoop(addr, abstimeToDateMs(rt, abstimePtr));
      },
      pthread_mutex_trylock(addr) {
        const kind = load(addr + 12);
        if (kind === -1) return EINVAL;
        const state = load(addr);
        if (state === 0) {
          if (cas(addr, 0, 1) === 0) {
            store(addr + 4, rt.my.id);
            store(addr + 8, 1);
            return 0;
          }
          return EBUSY;
        }
        if (load(addr + 4) === rt.my.id && kind === 2) {
          const count = load(addr + 8) + 1;
          if (count <= 0) return EDEADLK;
          store(addr + 8, count);
          return 0;
        }
        return EBUSY;
      },
      pthread_mutex_unlock(addr) {
        return mutexUnlockImpl(addr);
      },
      pthread_cond_init(addr, attr) {
        let clock = 0;
        if (attr) {
          clock = rt.readI32(attr);
          if (clock !== 0 && clock !== 1) return EINVAL;
        }
        store(addr, 0);
        store(addr + 4, 0);
        store(addr + 8, clock);
        store(addr + 12, 0);
        return 0;
      },
      pthread_cond_destroy(addr) {
        if (load(addr + 4) !== 0) return EBUSY;
        return 0;
      },
      pthread_cond_wait(condAddr, mutexAddr) {
        return condWaitImpl(condAddr, mutexAddr, null);
      },
      pthread_cond_timedwait(condAddr, mutexAddr, abstimePtr) {
        if (!abstimePtr) return EINVAL;
        const clock = load(condAddr + 8);
        const abstimeMs = abstimeToDateMs(rt, abstimePtr);
        const deadline = clock === 1 ? Date.now() + (abstimeMs - performance.now()) : abstimeMs;
        return condWaitImpl(condAddr, mutexAddr, deadline);
      },
      pthread_cond_signal(addr) {
        Atomics.add(view(), addr / 4, 1);
        Atomics.notify(view(), addr / 4, 1);
        return 0;
      },
      pthread_cond_broadcast(addr) {
        Atomics.add(view(), addr / 4, 1);
        Atomics.notify(view(), addr / 4, Number.MAX_SAFE_INTEGER);
        return 0;
      },
      pthread_once(addr, routineSlot) {
        const state = load(addr);
        if (state === 2) return 0;
        if (state === 0 && cas(addr, 0, 1) === 0) {
          const fn = rt.table.get(routineSlot);
          if (typeof fn === "function") fn();
          store(addr, 2);
          Atomics.notify(view(), addr / 4, Number.MAX_SAFE_INTEGER);
          return 0;
        }
        rtWaitLoop(rt, () => load(addr) === 2);
        return 0;
      },
      pthread_spin_init(addr) {
        store(addr, 0);
        return 0;
      },
      pthread_spin_destroy(addr) {
        if (load(addr) !== 0) return EBUSY;
        return 0;
      },
      pthread_spin_lock(addr) {
        let spins = 0;
        for (; ; ) {
          if (cas(addr, 0, 1) === 0) return 0;
          if (++spins >= 2048) {
            spins = 0;
            rtServicePending(rt);
            const v = load(addr);
            if (v !== 0) Atomics.wait(view(), addr / 4, v, 1);
          }
        }
      },
      pthread_spin_trylock(addr) {
        return cas(addr, 0, 1) === 0 ? 0 : EBUSY;
      },
      pthread_spin_unlock(addr) {
        store(addr, 0);
        return 0;
      },
      pthread_key_create(keyPtr, dtorSlot) {
        const idx = Atomics.add(view(), HDR_KEY_COUNTER / 4, 1);
        if (idx >= PTHREAD_KEYS_MAX) {
          Atomics.sub(view(), HDR_KEY_COUNTER / 4, 1);
          return EAGAIN;
        }
        if (dtorSlot) {
          Atomics.store(view(), (rt.boot.keyTableAddr + idx * 4) / 4, dtorSlot);
        }
        rt.writeI32(keyPtr, idx);
        return 0;
      },
      pthread_key_delete(key) {
        if (key < 0 || key >= PTHREAD_KEYS_MAX) return EINVAL;
        if (Atomics.load(view(), (rt.boot.keyTableAddr + key * 4) / 4) === 0 && key >= load(HDR_KEY_COUNTER)) return EINVAL;
        Atomics.store(view(), (rt.boot.keyTableAddr + key * 4) / 4, 0);
        return 0;
      },
      pthread_setspecific(key, value) {
        if (key < 0 || key >= PTHREAD_KEYS_MAX) return EINVAL;
        rt.writeI32(keyArray() + key * 4, value | 0);
        return 0;
      },
      pthread_getspecific(key) {
        if (key < 0 || key >= PTHREAD_KEYS_MAX) return 0;
        if (!rt.my.keyArrayAddr) return 0;
        return rt.readI32(rt.my.keyArrayAddr + key * 4);
      },
      pthread_attr_init(attr) {
        for (let i = 0; i < 16; i += 4) rt.writeI32(attr + i, 0);
        return 0;
      },
      pthread_attr_destroy() {
        return 0;
      },
      pthread_attr_setdetachstate(attr, value) {
        if (value !== 0 && value !== 1) return EINVAL;
        rt.writeI32(attr, value);
        return 0;
      },
      pthread_attr_getdetachstate(attr, ptr) {
        rt.writeI32(ptr, rt.readI32(attr) ? 1 : 0);
        return 0;
      },
      pthread_mutexattr_init(attr) {
        rt.writeI32(attr, 0);
        return 0;
      },
      pthread_mutexattr_destroy() {
        return 0;
      },
      pthread_mutexattr_settype(attr, kind) {
        if (kind !== 0 && kind !== 1 && kind !== 2) return EINVAL;
        rt.writeI32(attr, kind);
        return 0;
      },
      pthread_mutexattr_gettype(attr, ptr) {
        rt.writeI32(ptr, rt.readI32(attr));
        return 0;
      },
      pthread_condattr_init(attr) {
        rt.writeI32(attr, 0);
        return 0;
      },
      pthread_condattr_destroy() {
        return 0;
      },
      pthread_condattr_setclock(attr, clock) {
        if (clock !== 0 && clock !== 1) return EINVAL;
        rt.writeI32(attr, clock);
        return 0;
      },
      pthread_condattr_getclock(attr, ptr) {
        rt.writeI32(ptr, rt.readI32(attr));
        return 0;
      },
      // -- semaphores (§6.7) --
      sem_init(s, pshared, value) {
        value |= 0;
        if (value < 0 || value > SEM_VALUE_MAX) return semFail(EINVAL);
        store(s, value);
        store(s + 4, 0);
        store(s + 8, pshared | 0);
        store(s + 12, 0);
        return 0;
      },
      sem_destroy(s) {
        if (load(s + 12) === -1) return semFail(EINVAL);
        if (load(s + 4) > 0) return semFail(EBUSY);
        store(s + 12, -1);
        return 0;
      },
      sem_wait(s) {
        return semWaitLoop(s, null);
      },
      sem_trywait(s) {
        if (load(s + 12) === -1) return semFail(EINVAL);
        for (; ; ) {
          const v = load(s);
          if (v <= 0) return semFail(EAGAIN);
          if (cas(s, v, v - 1) === v) return 0;
        }
      },
      sem_timedwait(s, abstimePtr) {
        if (!abstimePtr) return semFail(EINVAL);
        return semWaitLoop(s, abstimeToDateMs(rt, abstimePtr));
      },
      sem_post(s) {
        if (load(s + 12) === -1) return semFail(EINVAL);
        for (; ; ) {
          const v = load(s);
          if (v >= SEM_VALUE_MAX) return semFail(EOVERFLOW);
          if (cas(s, v, v + 1) === v) {
            Atomics.notify(view(), s / 4, 1);
            return 0;
          }
        }
      },
      sem_getvalue(s, svalPtr) {
        if (load(s + 12) === -1) return semFail(EINVAL);
        const v = load(s);
        rt.writeI32(svalPtr, v > 0 ? v : 0);
        return 0;
      },
      sem_open(namePtr, oflag, vaPtr) {
        const O_CREAT = 64, O_EXCL = 128;
        const nameBytes = readNameBytes(namePtr);
        if (nameBytes.length === 0) return semFail(EINVAL);
        if (nameBytes.length > SEM_NAME_BYTES - 1) {
          return semFail(ENAMETOOLONG);
        }
        const reg = semRegistry(true);
        regLock(reg);
        try {
          const found = regFind(reg, nameBytes);
          if (found) {
            if ((oflag & (O_CREAT | O_EXCL)) === (O_CREAT | O_EXCL)) {
              return semFail(EEXIST);
            }
            Atomics.add(view(), (found + REG_REFS) / 4, 1);
            return found + REG_SEM;
          }
          if (!(oflag & O_CREAT)) return semFail(ENOENT);
          const value = rt.readI32(vaPtr + 4);
          if (value < 0 || value > SEM_VALUE_MAX) return semFail(EINVAL);
          const e = regFreeSlot(reg);
          if (!e) return semFail(ENOSPC);
          store(e + REG_STATE, 1);
          store(e + REG_REFS, 1);
          store(e + REG_UNLINKED, 0);
          store(e + REG_NAMELEN, nameBytes.length);
          store(e + REG_SEM, value);
          store(e + REG_SEM + 4, 0);
          store(e + REG_SEM + 8, 1);
          store(e + REG_SEM + 12, 0);
          const mem = new Uint8Array(rt.memory.buffer);
          mem.set(nameBytes, e + REG_NAME);
          mem[e + REG_NAME + nameBytes.length] = 0;
          return e + REG_SEM;
        } finally {
          regUnlock(reg);
        }
      },
      sem_close(s) {
        const reg = semRegistry(false);
        if (!reg) return semFail(EINVAL);
        regLock(reg);
        try {
          const e = regBySem(reg, s);
          if (!e) return semFail(EINVAL);
          const refs = Atomics.sub(view(), (e + REG_REFS) / 4, 1) - 1;
          if (refs <= 0 && load(e + REG_UNLINKED) !== 0) {
            store(e + REG_STATE, 0);
          }
          return 0;
        } finally {
          regUnlock(reg);
        }
      },
      sem_unlink(namePtr) {
        const nameBytes = readNameBytes(namePtr);
        const reg = semRegistry(false);
        if (!reg) return semFail(ENOENT);
        regLock(reg);
        try {
          const e = regFind(reg, nameBytes);
          if (!e) return semFail(ENOENT);
          if (load(e + REG_REFS) > 0) {
            store(e + REG_UNLINKED, 1);
          } else {
            store(e + REG_STATE, 0);
          }
          return 0;
        } finally {
          regUnlock(reg);
        }
      },
      // -- read-write locks (§6.8) --
      pthread_rwlock_init(rw, attrPtr) {
        void attrPtr;
        store(rw, 0);
        store(rw + 4, 0);
        store(rw + 8, 0);
        store(rw + 12, 0);
        return 0;
      },
      pthread_rwlock_destroy(rw) {
        if (load(rw + 12) === -1) return EINVAL;
        if (load(rw) !== 0 || load(rw + 8) !== 0) return EBUSY;
        store(rw + 12, -1);
        return 0;
      },
      pthread_rwlock_rdlock(rw) {
        return rwLockLoop(rw, false, null);
      },
      pthread_rwlock_tryrdlock(rw) {
        const got = rwTryAcquire(rw, false);
        return got === null ? EBUSY : got;
      },
      pthread_rwlock_timedrdlock(rw, abstimePtr) {
        if (!abstimePtr) return EINVAL;
        return rwLockLoop(rw, false, abstimeToDateMs(rt, abstimePtr));
      },
      pthread_rwlock_wrlock(rw) {
        return rwLockLoop(rw, true, null);
      },
      pthread_rwlock_trywrlock(rw) {
        const got = rwTryAcquire(rw, true);
        return got === null ? EBUSY : got;
      },
      pthread_rwlock_timedwrlock(rw, abstimePtr) {
        if (!abstimePtr) return EINVAL;
        return rwLockLoop(rw, true, abstimeToDateMs(rt, abstimePtr));
      },
      pthread_rwlock_unlock(rw) {
        if (load(rw + 12) === -1) return EINVAL;
        const state = load(rw);
        if (state === -1) {
          if (load(rw + 4) !== rt.my.id) return EPERM;
          store(rw + 4, 0);
          store(rw, 0);
          Atomics.notify(view(), rw / 4, 1);
          return 0;
        }
        if (state > 0) {
          for (; ; ) {
            const cur = load(rw);
            if (cur <= 0) return EINVAL;
            if (cas(rw, cur, cur - 1) === cur) {
              if (cur - 1 === 0) Atomics.notify(view(), rw / 4, 1);
              return 0;
            }
          }
        }
        return EINVAL;
      },
      pthread_rwlockattr_init(attr) {
        store(attr, 0);
        return 0;
      },
      pthread_rwlockattr_destroy(attr) {
        void attr;
        return 0;
      },
      pthread_rwlockattr_setpshared(attr, pshared) {
        if (pshared !== 0 && pshared !== 1) return EINVAL;
        store(attr, pshared);
        return 0;
      },
      pthread_rwlockattr_getpshared(attr, ptr) {
        rt.writeI32(ptr, load(attr));
        return 0;
      },
      // -- barriers (§6.9) --
      pthread_barrier_init(b, attrPtr, count) {
        count |= 0;
        if (count <= 0) return EINVAL;
        void attrPtr;
        store(b, count);
        store(b + 4, 0);
        store(b + 8, 0);
        store(b + 12, 0);
        return 0;
      },
      pthread_barrier_destroy(b) {
        if (load(b + 12) === -1 || load(b) === 0) return EINVAL;
        if (load(b + 8) !== 0) return EBUSY;
        store(b + 12, -1);
        return 0;
      },
      pthread_barrier_wait(b) {
        if (load(b + 12) === -1 || load(b) === 0) return EINVAL;
        const count = load(b);
        const seq = Atomics.add(view(), (b + 4) / 4, 1) + 1 >>> 0;
        if (seq % count === 0) {
          Atomics.notify(view(), (b + 4) / 4);
          return -1;
        }
        const releaseAt = (Math.floor((seq - 1) / count) + 1) * count;
        Atomics.add(view(), (b + 8) / 4, 1);
        for (; ; ) {
          rtServicePending(rt);
          if (load(b + 4) >>> 0 >= releaseAt) break;
          const v = load(b + 4);
          if (v >>> 0 >= releaseAt) break;
          Atomics.wait(view(), (b + 4) / 4, v, POLL_MS);
        }
        Atomics.sub(view(), (b + 8) / 4, 1);
        return 0;
      },
      pthread_barrierattr_init(attr) {
        store(attr, 0);
        return 0;
      },
      pthread_barrierattr_destroy(attr) {
        void attr;
        return 0;
      },
      pthread_barrierattr_setpshared(attr, pshared) {
        if (pshared !== 0 && pshared !== 1) return EINVAL;
        store(attr, pshared);
        return 0;
      },
      pthread_barrierattr_getpshared(attr, ptr) {
        rt.writeI32(ptr, load(attr));
        return 0;
      },
      sched_yield() {
        return 0;
      },
      ...schedShims
    };
    return shims;
  }
  function rtModuleByName(rt, name) {
    for (const form of rt.helpers.libraryNameForms(name)) {
      const wrec = rt.byName.get(form);
      if (wrec) return wrec;
    }
    return null;
  }
  function createWorkerDlfcn(rt) {
    const ctx = () => rt.shimCtx;
    function setDlerror(message) {
      rt.dlerror = message;
    }
    function writeDlerror() {
      const m = new Uint8Array(rt.memory.buffer);
      const bytes = rtEncoder.encode(rt.dlerror);
      const n = Math.min(bytes.length, 255);
      m.set(bytes.subarray(0, n), 256);
      m[256 + n] = 0;
    }
    return {
      dlopen(pathPtr, flags) {
        if (!pathPtr) {
          const main = rt.mainCanonical ? rt.records.get(rt.mainCanonical) : null;
          return main ? main.handle : 0;
        }
        const path = ctx().readCString(pathPtr);
        const existing = rtModuleByName(rt, path);
        if (existing) return existing.handle;
        const cb = rt.boot.controlAddr;
        const prevSeq = rt.readI32(cb + CB_LOAD_SEQ);
        rt.port.postMessage({
          type: "dlopen-request",
          path,
          flags,
          fromTid: rt.my.id
        });
        for (; ; ) {
          rtServicePending(rt);
          const task = rt.lastTask;
          if (task && task.seq > prevSeq && task.requester === rt.my.id) {
            if (task.failed) {
              setDlerror(task.error);
              return 0;
            }
            if (rt.readI32(cb + CB_LOAD_DONE) >= task.seq) {
              const wrec = rt.byHandle.get(task.handle) ?? rtModuleByName(rt, path);
              if (wrec) return wrec.handle;
              setDlerror(`tinyc: dlopen: "${path}" did not load`);
              return 0;
            }
          }
          const view = rt.view();
          const v = Atomics.load(view, cb / 4);
          Atomics.wait(view, cb / 4, v, POLL_MS);
        }
      },
      dlsym(handle, namePtr) {
        const name = ctx().readCString(namePtr);
        let found = null;
        if (handle === 0) {
          for (const wrec2 of rt.records.values()) {
            if (!wrec2.global && wrec2.canonical !== rt.mainCanonical) continue;
            const e = wrec2.exports.get(name);
            if (e) {
              found = { wrec: wrec2, entry: e };
              break;
            }
          }
        } else {
          const wrec2 = rt.byHandle.get(handle);
          const e = wrec2 && wrec2.exports.get(name);
          if (e) found = { wrec: wrec2, entry: e };
        }
        if (!found) {
          setDlerror(`tinyc: dlsym: symbol "${name}" not found`);
          return 0;
        }
        const { wrec, entry } = found;
        if (entry.tls) return rtTlsArea(rt, wrec) + entry.value;
        return entry.kind === 0 ? wrec.tableBase + entry.value : wrec.memoryBase + entry.value;
      },
      dlclose(handle) {
        rt.port.postMessage({ type: "dlclose-note", handle });
        return 0;
      },
      dlerror() {
        if (!rt.dlerror) return 0;
        writeDlerror();
        rt.dlerror = "";
        return 256;
      }
    };
  }
  var EPERM, ENOENT, ESRCH, EAGAIN, EFAULT, EBUSY, EEXIST, EINVAL, ENOSPC, EDEADLK, ENAMETOOLONG, ENOSYS, EOVERFLOW, ETIMEDOUT, HDR_KEY_COUNTER, HDR_TID_COUNTER, HDR_SEM_REGISTRY, PTHREAD_KEYS_MAX, PTHREAD_DESTRUCTOR_ITERATIONS, DESTRUCTOR_ITERATIONS, SLICE_MS, SPIN_BUDGET, ThreadExitSignal, nextLocalThreadKey, ThreadRecord, Scheduler, MUTEX_STATE, MUTEX_OWNER, MUTEX_COUNT, MUTEX_KIND, COND_SEQ, COND_WAITERS, COND_CLOCK, SCHED_OTHER, SCHED_FIFO, SCHED_RR, SCHED_BATCH, SCHED_IDLE, SCHED_DEADLINE, CPU_SETSIZE, PTHREAD_SURFACE_NAMES, CB_LOAD_SEQ, CB_ACKS_DONE, CB_LOAD_DONE, CB_TASK_ADDR, CB_CALL_SEQ, CB_CALL_TASK_ADDR, CB_STDIN_CURSOR, CB_STDIN_ADDR, CB_STDIN_LEN, CB_LOAD_FAILED, TR_STATE, TR_EXIT, TR_ACK, TR_DETACHED, TR_JOIN_CLAIMED, DIR_BLOCK_TIDS, DIR_BLOCKS, PX_GEN, PX_STATUS, PX_NARGS, PX_RESTYPE, PX_ARGTYPES, PX_NAMELEN, PX_NAME, PX_ERRLEN, PX_ERR, PX_ARGS, PX_RESULT, PX_SIZE, PX_MAXARGS, PX_NAME_MAX, PX_IDLE, PX_REQUEST, PX_DONE, PX_ERROR, PX_TYPE_CODES, NET_OP, NET_DESC, NET_DESCLEN, NET_RESULT, NET_RESULTLEN, NET_SIZE, NET_IDLE, NET_REQUEST, NET_DONE, REGION_CLASSES, REGION_TABLE_SIZE, REGION_ZERO_MAX, ALLOC_LOCK_WORD, POLL_MS, RT_DEFAULT_TYPE, rtEncoder, rtDecoder;
  var init_threads = __esm({
    "threads.mjs"() {
      init_runtime_shims();
      EPERM = 1;
      ENOENT = 2;
      ESRCH = 3;
      EAGAIN = 11;
      EFAULT = 14;
      EBUSY = 16;
      EEXIST = 17;
      EINVAL = 22;
      ENOSPC = 28;
      EDEADLK = 35;
      ENAMETOOLONG = 36;
      ENOSYS = 38;
      EOVERFLOW = 75;
      ETIMEDOUT = 110;
      HDR_KEY_COUNTER = 524;
      HDR_TID_COUNTER = 528;
      HDR_SEM_REGISTRY = 532;
      PTHREAD_KEYS_MAX = 128;
      PTHREAD_DESTRUCTOR_ITERATIONS = 4;
      DESTRUCTOR_ITERATIONS = 4;
      SLICE_MS = 16;
      SPIN_BUDGET = 2048;
      ThreadExitSignal = class extends Error {
        constructor(value) {
          super("tinyc: pthread_exit");
          this.name = "ThreadExitSignal";
          this.value = value | 0;
        }
      };
      nextLocalThreadKey = 1;
      ThreadRecord = class {
        constructor(id) {
          this.id = id;
          this.state = "runnable";
          this.detached = false;
          this.joined = false;
          this.exitValue = 0;
          this.joiners = [];
          this.waitInfo = null;
          this.parkResolve = null;
          this.wakeValue = void 0;
          this.timer = null;
          this.stepSettle = null;
          this.savedSp = /* @__PURE__ */ new Map();
          this.keyValuesAddr = 0;
          this.invoke = null;
          this.started = false;
          this.localKey = nextLocalThreadKey++;
        }
      };
      Scheduler = class {
        constructor(proc) {
          this.proc = proc;
          this.threads = /* @__PURE__ */ new Map();
          this.joinedIds = /* @__PURE__ */ new Set();
          this.runnable = [];
          this.hostOps = [];
          this.current = null;
          this.hostDriving = false;
          this.contextOwner = null;
          this.mainThread = null;
          this.mutexQueues = /* @__PURE__ */ new Map();
          this.condQueues = /* @__PURE__ */ new Map();
          this.onceQueues = /* @__PURE__ */ new Map();
          this.semQueues = /* @__PURE__ */ new Map();
          this.rwReadQueues = /* @__PURE__ */ new Map();
          this.rwWriteQueues = /* @__PURE__ */ new Map();
          this.barrierQueues = /* @__PURE__ */ new Map();
          this.keyDtors = new Array(PTHREAD_KEYS_MAX).fill(0);
          this.keyLive = new Array(PTHREAD_KEYS_MAX).fill(false);
          this.processEnd = null;
          this.drivingRun = false;
          this._completion = null;
          this._pumpRunning = false;
          this._nudgeResolve = null;
          this._sliceStart = 0;
        }
        // -- registry ---------------------------------------------------
        createMainThread() {
          const t = new ThreadRecord(1);
          this.mainThread = t;
          this.threads.set(1, t);
          this.contextOwner = t;
          return t;
        }
        /** The thread whose identity the current context acts with:
         *  the running thread, or the main thread while a host
         *  operation drives its context. Primitives that do not need
         *  to block work from either; park() is the single gate that
         *  fails by name when a host context would have to block
         *  (§4.1: the host has no stack to park). */
        actingThread() {
          if (this.current instanceof ThreadRecord) return this.current;
          return this.mainThread;
        }
        // -- pump ---------------------------------------------------------
        /** Start the pump if it is not running. The pump is a
         *  process-lifetime async loop; it idles on a nudge promise
         *  when there is nothing to do. */
        kick() {
          if (this._pumpRunning) return;
          this._pumpRunning = true;
          this._sliceStart = performance.now();
          (async () => {
            try {
              await this._pumpLoop();
            } catch (err) {
              if (!this.processEnd) {
                this.processEnd = { type: "fault", error: err };
              }
              this._settleRun();
            } finally {
              this._pumpRunning = false;
            }
          })();
        }
        _nudge() {
          const r = this._nudgeResolve;
          this._nudgeResolve = null;
          if (r) r();
        }
        _waitNudge() {
          return new Promise((res) => {
            this._nudgeResolve = res;
          });
        }
        async _pumpLoop() {
          for (; ; ) {
            if (this.processEnd) {
              this._settleRun();
              return;
            }
            const op = this.hostOps.shift();
            if (op) {
              await this._runHostOp(op);
              continue;
            }
            const thread = this.runnable.shift();
            if (thread) {
              if (thread.state === "runnable") {
                if (performance.now() - this._sliceStart > SLICE_MS) {
                  await new Promise((r) => setTimeout(r, 0));
                  this._sliceStart = performance.now();
                }
                await this._step(thread);
                continue;
              }
              continue;
            }
            if (this.drivingRun) {
              const cls = this._classifyStandstill();
              if (cls === "deadlock") {
                this.processEnd = { type: "deadlock", error: this._deadlockError() };
                this._settleRun();
                return;
              }
              if (cls === "all-exited") {
                this.processEnd = { type: "all-exited" };
                this._settleRun();
                return;
              }
            }
            await this._waitNudge();
          }
        }
        /** One rotation step: install the thread's context, start or
         *  resume it, and wait until it parks, yields or settles. */
        async _step(thread) {
          this.current = thread;
          thread.state = "running";
          this.proc._installThreadContext(thread);
          const stepPromise = new Promise((res) => {
            thread.stepSettle = res;
          });
          if (!thread.started) {
            thread.started = true;
            let p;
            try {
              p = thread.invoke();
            } catch (err) {
              p = Promise.reject(err);
            }
            Promise.resolve(p).then(
              (value) => this._entrySettled(thread, { ok: true, value }),
              (err) => this._entrySettled(thread, { ok: false, err })
            );
          } else {
            const res = thread.parkResolve;
            thread.parkResolve = null;
            const wake = thread.wakeValue;
            thread.wakeValue = void 0;
            if (res) res(wake);
          }
          await stepPromise;
          thread.stepSettle = null;
          this.current = null;
        }
        _settleStep(thread) {
          const s = thread.stepSettle;
          thread.stepSettle = null;
          if (s) s();
        }
        /** The entry invocation of a thread returned or threw. The
         *  outcome is classified here, once: exit() from any thread
         *  ends the process (rule 1), pthread_exit and plain returns
         *  are per-thread exits, the main thread's entry return ends
         *  the process (rule 2), anything else is a process fault. */
        _entrySettled(thread, outcome) {
          if (thread.state === "exited") {
            this._settleStep(thread);
            return;
          }
          if (!outcome.ok) {
            const err = outcome.err;
            if (err instanceof ThreadExitSignal) {
              this._exitThread(thread, err.value);
            } else if (isProcessExit(err)) {
              if (!this.processEnd) {
                this.processEnd = { type: "exit", code: err.exitCode | 0 };
              }
              thread.state = "exited";
              this._settleRun();
            } else {
              if (!this.processEnd) {
                this.processEnd = {
                  type: "fault",
                  error: err instanceof WebAssembly.RuntimeError ? new Error(`tinyc: thread ${thread.id} trapped: ${err.message}`) : err
                };
              }
              thread.state = "exited";
              this._settleRun();
            }
            this._settleStep(thread);
            return;
          }
          if (thread === this.mainThread && thread.mainEntry) {
            if (!this.processEnd) {
              this.processEnd = { type: "entry", result: outcome.value };
            }
            thread.state = "exited";
            this._settleRun();
            this._settleStep(thread);
            return;
          }
          this._exitThread(thread, outcome.value | 0);
          this._settleStep(thread);
        }
        /** Per-thread exit processing (§6.6), in order: TLS key
         *  destructors on the thread's own context, exit value
         *  stored, joiners woken, detached records reaped. */
        _exitThread(thread, value) {
          this.proc._installThreadContext(thread);
          this.current = thread;
          try {
            this._runKeyDestructors(thread);
          } catch (err) {
            if (!this.processEnd) {
              this.processEnd = { type: "fault", error: err };
            }
            this._settleRun();
          } finally {
            this.current = null;
          }
          thread.exitValue = value | 0;
          thread.state = "exited";
          const joiners = thread.joiners.splice(0);
          for (const j of joiners) this.wake(j, "joined");
          if (thread.detached) this._reapThread(thread);
          this._nudge();
        }
        _reapThread(thread) {
          this.threads.delete(thread.id);
          const proc = this.proc;
          for (const record of proc._loadOrder) {
            const stack = record.stackRegions?.get(thread.id);
            if (stack !== void 0) {
              proc._regionFree(stack, record.meta.stackSize, 16);
              record.stackRegions.delete(thread.id);
            }
            const tls = record.tlsAreas?.get(thread.id);
            if (tls !== void 0) {
              proc._regionFree(
                tls,
                record.meta.tlsSize,
                record.meta.tlsAlign || 4
              );
              record.tlsAreas.delete(thread.id);
            }
          }
          if (thread.keyValuesAddr) {
            proc._regionFree(thread.keyValuesAddr, PTHREAD_KEYS_MAX * 4, 4);
            thread.keyValuesAddr = 0;
          }
        }
        _runKeyDestructors(thread) {
          const proc = this.proc;
          if (!thread.keyValuesAddr) return;
          for (let pass = 0; pass < DESTRUCTOR_ITERATIONS; pass++) {
            let called = false;
            for (let key = 0; key < PTHREAD_KEYS_MAX; key++) {
              const dtor = this.keyDtors[key];
              if (!dtor) continue;
              const value = proc._readI32(thread.keyValuesAddr + key * 4);
              if (value === 0) continue;
              proc._writeI32(thread.keyValuesAddr + key * 4, 0);
              called = true;
              const fn = proc.table.get(dtor);
              if (typeof fn === "function") fn(value);
            }
            if (!called) break;
          }
        }
        // -- parking and waking ------------------------------------------
        /** Park the calling thread on a wait the caller has already
         *  queued it for. Returns the promise the blocking shim hands
         *  to the engine; it resolves with the wake value when the
         *  rotation selects the thread again. */
        park(thread, waitInfo) {
          if (this.hostDriving || !(thread instanceof ThreadRecord)) {
            throw new Error(
              "tinyc: a blocking primitive was reached from the host context, which has no stack to park (threads design \xA74.1)"
            );
          }
          if (!this.proc._jspi) throw jspiError("blocking primitive");
          thread.state = "blocked";
          thread.waitInfo = waitInfo;
          thread.parkToken = (thread.parkToken ?? 0) + 1;
          const p = new Promise((res) => {
            thread.parkResolve = res;
          });
          this._settleStep(thread);
          return p;
        }
        /** Park with a deadline: whichever of wake and timeout comes
         *  first resumes the thread; the wake value says which. The
         *  deadline survives queue transfers (a cond waiter moved to
         *  its mutex's queue keeps the same park token). */
        parkTimed(thread, waitInfo, deadlineMs) {
          const p = this.park(thread, waitInfo);
          const token = thread.parkToken;
          const delay = Math.max(0, deadlineMs - Date.now());
          thread.timer = setTimeout(() => {
            thread.timer = null;
            if (thread.state === "blocked" && thread.parkToken === token) {
              this._withdraw(thread);
              this.wake(thread, "timeout");
            }
          }, delay);
          return p;
        }
        /** Park on a host resource (a retrieval). The resource's
         *  completion wakes the thread; the pump counts the wait as
         *  outstanding, never as deadlock. */
        parkOnHost(thread, startResource) {
          const p = this.park(thread, { kind: "host" });
          let resource;
          try {
            resource = startResource();
          } catch (err) {
            resource = Promise.reject(err);
          }
          Promise.resolve(resource).then(
            () => this.wake(thread, "host"),
            () => this.wake(thread, "host")
          );
          return p;
        }
        /** Record a wake: the thread becomes runnable; the pump
         *  resumes it when the rotation reaches it. Never resumes
         *  inline (§4.1). */
        wake(thread, value) {
          if (thread.state !== "blocked") return;
          if (thread.timer) {
            clearTimeout(thread.timer);
            thread.timer = null;
          }
          thread.state = "runnable";
          thread.waitInfo = null;
          thread.wakeValue = value;
          this.runnable.push(thread);
          this._nudge();
        }
        /** A yield: the step ends and the thread re-queues at the
         *  tail (§4.4). The returned promise resolves when the
         *  rotation selects the thread again. */
        yieldThread(thread) {
          if (this.hostDriving || !(thread instanceof ThreadRecord)) {
            throw new Error(
              "tinyc: a yield was reached from the host context, which has no stack to park (threads design \xA74.1)"
            );
          }
          if (!this.proc._jspi) throw jspiError("sched_yield");
          thread.state = "runnable";
          this.runnable.push(thread);
          const p = new Promise((res) => {
            thread.parkResolve = res;
          });
          this._settleStep(thread);
          this._nudge();
          return p;
        }
        /** Remove a blocked thread from whatever queue holds it
         *  (timeout withdrawal, §6.3). Queue entries are cleaned
         *  lazily elsewhere; here the waitInfo identity is what
         *  matters. */
        _withdraw(thread) {
          const info = thread.waitInfo;
          if (!info) return;
          const queue = info.kind === "mutex" ? this.mutexQueues.get(info.addr) : info.kind === "cond" ? this.condQueues.get(info.addr) : info.kind === "once" ? this.onceQueues.get(info.addr) : info.kind === "sem" ? this.semQueues.get(info.addr) : info.kind === "barrier" ? this.barrierQueues.get(info.addr) : null;
          if (queue) {
            const i = queue.indexOf(thread);
            if (i >= 0) queue.splice(i, 1);
          }
          if (info.kind === "rwlock") {
            for (const map of [this.rwReadQueues, this.rwWriteQueues]) {
              const q = map.get(info.addr);
              if (!q) continue;
              const i = q.indexOf(thread);
              if (i >= 0) q.splice(i, 1);
            }
          }
          if (info.kind === "join" && info.target) {
            const i = info.target.joiners.indexOf(thread);
            if (i >= 0) info.target.joiners.splice(i, 1);
          }
        }
        enqueue(queueMap, addr, thread) {
          let q = queueMap.get(addr);
          if (!q) {
            q = [];
            queueMap.set(addr, q);
          }
          q.push(thread);
        }
        dequeue(queueMap, addr) {
          const q = queueMap.get(addr);
          if (!q) return null;
          while (q.length > 0) {
            const t = q.shift();
            if (t.state === "blocked" && t.waitInfo) return t;
          }
          return null;
        }
        // -- host operations (§4.1) ---------------------------------------
        /** Run a host operation that executes guest code through the
         *  rotation, on the main thread's context. Returns a promise
         *  for the operation's result. */
        enqueueHostOp(fn) {
          return new Promise((resolve, reject) => {
            if (this.processEnd) {
              reject(new Error("tinyc: the process has ended"));
              return;
            }
            this.hostOps.push({ fn, resolve, reject });
            this.kick();
            this._nudge();
          });
        }
        async _runHostOp(op) {
          const main = this.mainThread;
          this.current = main;
          this.hostDriving = true;
          this.proc._installThreadContext(main);
          try {
            const value = await op.fn();
            op.resolve(value);
          } catch (err) {
            if (isProcessExit(err) && !this.processEnd) {
              this.processEnd = { type: "exit", code: err.exitCode | 0 };
              this._settleRun();
            }
            op.reject(err);
          } finally {
            this.hostDriving = false;
            this.current = null;
          }
        }
        // -- run driving ----------------------------------------------------
        /** The promise a threaded runMainModule awaits: resolves
         *  with the processEnd record. */
        runCompletion() {
          if (!this._completion) {
            let resolve;
            const promise = new Promise((res) => {
              resolve = res;
            });
            this._completion = { promise, resolve };
          }
          return this._completion.promise;
        }
        _settleRun() {
          if (this._completion && this.processEnd) {
            const c = this._completion;
            this._completion = null;
            c.resolve(this.processEnd);
          }
          if (this.processEnd) {
            for (const op of this.hostOps.splice(0)) {
              op.reject(new Error("tinyc: the process has ended"));
            }
          }
          this._nudge();
        }
        // -- standstill classification (§4.6) -------------------------------
        _classifyStandstill() {
          let live = 0;
          let syncBlocked = 0;
          for (const t of this.threads.values()) {
            if (t.state === "exited") continue;
            live++;
            if (t.state === "blocked") {
              const kind = t.waitInfo?.kind;
              if (kind === "host" || t.timer) return "waiting";
              syncBlocked++;
            }
          }
          if (live === 0) return "all-exited";
          if (syncBlocked === live) return "deadlock";
          return "waiting";
        }
        _deadlockError() {
          const parts = [];
          for (const t of this.threads.values()) {
            if (t.state !== "blocked" || !t.waitInfo) continue;
            const info = t.waitInfo;
            if (info.kind === "mutex") {
              const owner = this.proc._readI32(info.addr + 4);
              parts.push(
                `thread ${t.id} waits on the mutex at 0x${info.addr.toString(16)} (owner: thread ${owner})`
              );
            } else if (info.kind === "cond") {
              parts.push(
                `thread ${t.id} waits on the condition variable at 0x${info.addr.toString(16)}`
              );
            } else if (info.kind === "join") {
              parts.push(`thread ${t.id} waits to join thread ${info.target.id}`);
            } else if (info.kind === "once") {
              parts.push(
                `thread ${t.id} waits on the pthread_once control at 0x${info.addr.toString(16)}`
              );
            } else if (info.kind === "sem") {
              parts.push(
                `thread ${t.id} waits on the semaphore at 0x${info.addr.toString(16)}`
              );
            } else if (info.kind === "rwlock") {
              parts.push(
                `thread ${t.id} waits for the read-write lock at 0x${info.addr.toString(16)}`
              );
            } else if (info.kind === "barrier") {
              parts.push(
                `thread ${t.id} waits at the barrier at 0x${info.addr.toString(16)}`
              );
            } else {
              parts.push(`thread ${t.id} waits (${info.kind})`);
            }
          }
          return new Error(
            `tinyc: deadlock: no thread can run and nothing is outstanding: ${parts.join("; ")}`
          );
        }
      };
      MUTEX_STATE = 0;
      MUTEX_OWNER = 4;
      MUTEX_COUNT = 8;
      MUTEX_KIND = 12;
      COND_SEQ = 0;
      COND_WAITERS = 4;
      COND_CLOCK = 8;
      SCHED_OTHER = 0;
      SCHED_FIFO = 1;
      SCHED_RR = 2;
      SCHED_BATCH = 3;
      SCHED_IDLE = 5;
      SCHED_DEADLINE = 6;
      CPU_SETSIZE = 1024;
      PTHREAD_SURFACE_NAMES = [
        "pthread_create",
        "pthread_join",
        "pthread_detach",
        "pthread_self",
        "pthread_equal",
        "pthread_exit",
        "pthread_attr_init",
        "pthread_attr_destroy",
        "pthread_attr_setdetachstate",
        "pthread_attr_getdetachstate",
        "pthread_mutex_init",
        "pthread_mutex_destroy",
        "pthread_mutex_lock",
        "pthread_mutex_trylock",
        "pthread_mutex_timedlock",
        "pthread_mutex_unlock",
        "pthread_mutexattr_init",
        "pthread_mutexattr_destroy",
        "pthread_mutexattr_settype",
        "pthread_mutexattr_gettype",
        "pthread_cond_init",
        "pthread_cond_destroy",
        "pthread_cond_wait",
        "pthread_cond_timedwait",
        "pthread_cond_signal",
        "pthread_cond_broadcast",
        "pthread_condattr_init",
        "pthread_condattr_destroy",
        "pthread_condattr_setclock",
        "pthread_condattr_getclock",
        "pthread_once",
        "pthread_spin_init",
        "pthread_spin_destroy",
        "pthread_spin_lock",
        "pthread_spin_trylock",
        "pthread_spin_unlock",
        "pthread_key_create",
        "pthread_key_delete",
        "pthread_setspecific",
        "pthread_getspecific",
        "sched_yield",
        "sched_get_priority_max",
        "sched_get_priority_min",
        "sched_getaffinity",
        "sched_getparam",
        "sched_getscheduler",
        "sched_rr_get_interval",
        "sched_setaffinity",
        "sched_setparam",
        "sched_setscheduler",
        "sem_init",
        "sem_destroy",
        "sem_wait",
        "sem_trywait",
        "sem_timedwait",
        "sem_post",
        "sem_getvalue",
        "sem_open",
        "sem_close",
        "sem_unlink",
        "pthread_rwlock_init",
        "pthread_rwlock_destroy",
        "pthread_rwlock_rdlock",
        "pthread_rwlock_tryrdlock",
        "pthread_rwlock_timedrdlock",
        "pthread_rwlock_wrlock",
        "pthread_rwlock_trywrlock",
        "pthread_rwlock_timedwrlock",
        "pthread_rwlock_unlock",
        "pthread_rwlockattr_init",
        "pthread_rwlockattr_destroy",
        "pthread_rwlockattr_setpshared",
        "pthread_rwlockattr_getpshared",
        "pthread_barrier_init",
        "pthread_barrier_destroy",
        "pthread_barrier_wait",
        "pthread_barrierattr_init",
        "pthread_barrierattr_destroy",
        "pthread_barrierattr_setpshared",
        "pthread_barrierattr_getpshared"
      ];
      CB_LOAD_SEQ = 0;
      CB_ACKS_DONE = 4;
      CB_LOAD_DONE = 8;
      CB_TASK_ADDR = 12;
      CB_CALL_SEQ = 16;
      CB_CALL_TASK_ADDR = 20;
      CB_STDIN_CURSOR = 28;
      CB_STDIN_ADDR = 32;
      CB_STDIN_LEN = 36;
      CB_LOAD_FAILED = 40;
      TR_STATE = 0;
      TR_EXIT = 4;
      TR_ACK = 8;
      TR_DETACHED = 12;
      TR_JOIN_CLAIMED = 16;
      DIR_BLOCK_TIDS = 8192;
      DIR_BLOCKS = 4096;
      PX_GEN = 4;
      PX_STATUS = 8;
      PX_NARGS = 12;
      PX_RESTYPE = 16;
      PX_ARGTYPES = 20;
      PX_NAMELEN = 36;
      PX_NAME = 40;
      PX_ERRLEN = 168;
      PX_ERR = 172;
      PX_ARGS = 688;
      PX_RESULT = 816;
      PX_SIZE = 1024;
      PX_MAXARGS = 16;
      PX_NAME_MAX = 128;
      PX_IDLE = 0;
      PX_REQUEST = 1;
      PX_DONE = 2;
      PX_ERROR = 1;
      PX_TYPE_CODES = { i32: 1, i64: 2, f32: 3, f64: 4 };
      NET_OP = 4;
      NET_DESC = 8;
      NET_DESCLEN = 12;
      NET_RESULT = 16;
      NET_RESULTLEN = 20;
      NET_SIZE = 256;
      NET_IDLE = 0;
      NET_REQUEST = 1;
      NET_DONE = 2;
      REGION_CLASSES = 64;
      REGION_TABLE_SIZE = 16 + REGION_CLASSES * 16;
      REGION_ZERO_MAX = 4096;
      ALLOC_LOCK_WORD = 520;
      POLL_MS = 4;
      RT_DEFAULT_TYPE = { params: ["i32", "i32", "i32", "i32"], results: ["i32"] };
      rtEncoder = new TextEncoder();
      rtDecoder = new TextDecoder();
    }
  });

  // runtime-core.mjs
  function dirHref(url) {
    return url.endsWith("/") ? url : url + "/";
  }
  function assetUrl(name, baseUrl) {
    const base = baseUrl ? dirHref(baseUrl) : SCRIPT_DIR_HREF2 ?? MODULE_URL2 ?? PAGE_DIR_HREF2;
    return base ? new URL(name, base).href : name;
  }
  function lineBuffered(sink) {
    let pending = "";
    const write = (text) => {
      pending += text;
      let idx;
      while ((idx = pending.indexOf("\n")) >= 0) {
        sink(pending.slice(0, idx));
        pending = pending.slice(idx + 1);
      }
    };
    write.flush = () => {
      if (pending.length > 0) {
        sink(pending);
        pending = "";
      }
    };
    return write;
  }
  function createDefaultIO() {
    return {
      out: lineBuffered((line) => console.log(line)),
      err: lineBuffered((line) => console.error(line)),
      in: defaultStdin
    };
  }
  function normalizeIO(partial, base) {
    const io = { ...base ?? createDefaultIO() };
    if (partial) {
      for (const key of ["out", "err", "in"]) {
        if (partial[key] !== void 0) {
          if (typeof partial[key] !== "function") {
            throw new TinycError(`tinyc: io.${key} must be a function`);
          }
          io[key] = partial[key];
        }
      }
    }
    return io;
  }
  function flushIO(io) {
    for (const key of ["out", "err"]) {
      if (typeof io[key]?.flush === "function") io[key].flush();
    }
  }
  function normalizeVfsPath(path) {
    if (typeof path !== "string" || path.length === 0) {
      throw new TinycError("tinyc: vfs path must be a non-empty string");
    }
    const parts = [];
    for (const seg of path.split("/")) {
      if (seg === "" || seg === ".") continue;
      if (seg === "..") parts.pop();
      else parts.push(seg);
    }
    return "/" + parts.join("/");
  }
  function createDefaultByteIO() {
    const outDec = new TextDecoder();
    const errDec = new TextDecoder();
    return {
      out: (bytes) => console.log(outDec.decode(bytes, { stream: true })),
      err: (bytes) => console.error(errDec.decode(bytes, { stream: true }))
    };
  }
  function createWasiShim(options, holder, io) {
    const argv = (options.args ?? []).map(String);
    const envPairs = Object.entries(options.env ?? {}).map(([k, v]) => `${k}=${v}`);
    let stdin = options.stdin ?? new Uint8Array(0);
    if (typeof stdin === "string") stdin = textEncoder2.encode(stdin);
    let stdinPos = 0;
    const store = options.fileSystem ?? null;
    const mem = () => holder.memory;
    const view = () => new DataView(mem().buffer);
    const bytes = () => new Uint8Array(mem().buffer);
    function writeStringTable(ptrAddr, bufAddr, strings) {
      const v = view();
      const m = bytes();
      let offset = 0;
      strings.forEach((s, i) => {
        const encoded = textEncoder2.encode(s + "\0");
        v.setUint32(ptrAddr + i * 4, bufAddr + offset, true);
        m.set(encoded, bufAddr + offset);
        offset += encoded.length;
      });
      return offset;
    }
    const stringTableSize = (strings) => strings.reduce((n, s) => n + textEncoder2.encode(s).length + 1, 0);
    const fds = /* @__PURE__ */ new Map();
    fds.set(0, { kind: "stdin" });
    fds.set(1, { kind: "stdout" });
    fds.set(2, { kind: "stderr" });
    let nextFd = 4;
    function claimFd(entry) {
      let fd = nextFd;
      while (fds.has(fd)) fd++;
      nextFd = fd + 1;
      fds.set(fd, entry);
      return fd;
    }
    let fileHooks = null;
    function writeFdstat(ptr, filetype, flags, rightsBase, rightsInheriting) {
      const v = view();
      const m = bytes();
      m.fill(0, ptr, ptr + 24);
      m[ptr] = filetype;
      v.setUint16(ptr + 2, flags, true);
      v.setBigUint64(ptr + 8, rightsBase, true);
      v.setBigUint64(ptr + 16, rightsInheriting, true);
    }
    function iovecs(iovs, iovsLen) {
      const v = view();
      const out = [];
      for (let i = 0; i < iovsLen; i++) {
        out.push([
          v.getUint32(iovs + i * 8, true),
          v.getUint32(iovs + i * 8 + 4, true)
        ]);
      }
      return out;
    }
    const E = WASI_ERRNO;
    const wasi = {
      args_sizes_get(argcPtr, argvBufSizePtr) {
        if (!mem()) return E.FAULT;
        const v = view();
        v.setUint32(argcPtr, argv.length, true);
        v.setUint32(argvBufSizePtr, stringTableSize(argv), true);
        return E.SUCCESS;
      },
      args_get(argvPtr, bufPtr) {
        if (!mem()) return E.FAULT;
        writeStringTable(argvPtr, bufPtr, argv);
        return E.SUCCESS;
      },
      environ_sizes_get(countPtr, sizePtr) {
        if (!mem()) return E.FAULT;
        const v = view();
        v.setUint32(countPtr, envPairs.length, true);
        v.setUint32(sizePtr, stringTableSize(envPairs), true);
        return E.SUCCESS;
      },
      environ_get(envPtr, bufPtr) {
        if (!mem()) return E.FAULT;
        writeStringTable(envPtr, bufPtr, envPairs);
        return E.SUCCESS;
      },
      clock_res_get(id, resultPtr) {
        if (!mem()) return E.FAULT;
        view().setBigUint64(resultPtr, id === 0 ? 1000000n : 1000n, true);
        return E.SUCCESS;
      },
      clock_time_get(id, _precision, resultPtr) {
        if (!mem()) return E.FAULT;
        const nowNs = id === 0 ? BigInt(Date.now()) * 1000000n : BigInt(Math.round(performance.now() * 1e6));
        view().setBigUint64(resultPtr, nowNs, true);
        return E.SUCCESS;
      },
      fd_advise(fd, _offset, _len, _advice) {
        return fds.has(fd) ? E.SUCCESS : E.BADF;
      },
      fd_close(fd) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (e.kind === "file" && fileHooks) fileHooks.flush(e);
        if (fd > 2) fds.delete(fd);
        return E.SUCCESS;
      },
      fd_datasync(fd) {
        return fds.has(fd) ? E.SUCCESS : E.BADF;
      },
      fd_fdstat_get(fd, ptr) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (!mem()) return E.FAULT;
        if (e.kind === "stdin") {
          writeFdstat(
            ptr,
            WASI_FILETYPE.CHARACTER_DEVICE,
            0,
            WASI_RIGHTS.FD_READ,
            0n
          );
        } else if (e.kind === "stdout" || e.kind === "stderr") {
          writeFdstat(
            ptr,
            WASI_FILETYPE.CHARACTER_DEVICE,
            0,
            WASI_RIGHTS.FD_WRITE,
            0n
          );
        } else if (!fileHooks || !fileHooks.fdstat(e, ptr)) {
          return E.BADF;
        }
        return E.SUCCESS;
      },
      fd_fdstat_set_flags(fd, flags) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (e.kind === "file") e.append = (flags & 1) !== 0;
        return E.SUCCESS;
      },
      fd_fdstat_set_rights(fd, _base, _inheriting) {
        return fds.has(fd) ? E.SUCCESS : E.BADF;
      },
      fd_filestat_set_times(fd, _atim, _mtim, _fstflags) {
        return fds.has(fd) ? E.SUCCESS : E.BADF;
      },
      fd_prestat_get(fd, ptr) {
        const e = fds.get(fd);
        if (!e || e.kind !== "dir" || fd !== 3) return E.BADF;
        if (!mem()) return E.FAULT;
        const v = view();
        bytes()[ptr] = 0;
        v.setUint32(ptr + 4, 1, true);
        return E.SUCCESS;
      },
      fd_prestat_dir_name(fd, pathPtr, _len) {
        const e = fds.get(fd);
        if (!e || e.kind !== "dir" || fd !== 3) return E.BADF;
        if (!mem()) return E.FAULT;
        bytes()[pathPtr] = 46;
        return E.SUCCESS;
      },
      fd_read(fd, iovs, iovsLen, nreadPtr) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (!mem()) return E.FAULT;
        const v = view();
        if (e.kind === "stdin") {
          const m = bytes();
          let total = 0;
          for (let i = 0; i < iovsLen && stdinPos < stdin.length; i++) {
            const ptr = v.getUint32(iovs + i * 8, true);
            const len = v.getUint32(iovs + i * 8 + 4, true);
            const n2 = Math.min(len, stdin.length - stdinPos);
            m.set(stdin.subarray(stdinPos, stdinPos + n2), ptr);
            stdinPos += n2;
            total += n2;
          }
          v.setUint32(nreadPtr, total, true);
          return E.SUCCESS;
        }
        if (e.kind === "dir") return E.ISDIR;
        if (e.kind !== "file" || !fileHooks) return E.BADF;
        const n = fileHooks.readInto(e, iovs, iovsLen, null);
        v.setUint32(nreadPtr, n, true);
        return E.SUCCESS;
      },
      fd_renumber(from, to) {
        const e = fds.get(from);
        if (!e) return E.BADF;
        if (from !== to) {
          fds.set(to, e);
          fds.delete(from);
          if (to >= nextFd) nextFd = to + 1;
        }
        return E.SUCCESS;
      },
      fd_seek(fd, offset, whence, newoffsetPtr) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (!mem()) return E.FAULT;
        const v = view();
        if (e.kind !== "file") {
          v.setBigUint64(newoffsetPtr, 0n, true);
          return E.SPIPE;
        }
        const base = whence === 0 ? 0 : whence === 1 ? e.offset : fileHooks.dataLength(e);
        const next = base + Number(offset);
        if (next < 0) return E.INVAL;
        e.offset = next;
        v.setBigUint64(newoffsetPtr, BigInt(next), true);
        return E.SUCCESS;
      },
      fd_sync(fd) {
        return fds.has(fd) ? E.SUCCESS : E.BADF;
      },
      fd_tell(fd, resultPtr) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (!mem()) return E.FAULT;
        if (e.kind !== "file") return E.SPIPE;
        view().setBigUint64(resultPtr, BigInt(e.offset), true);
        return E.SUCCESS;
      },
      fd_write(fd, iovs, iovsLen, nwrittenPtr) {
        const e = fds.get(fd);
        if (!e) return E.BADF;
        if (!mem()) return E.FAULT;
        const v = view();
        if (e.kind === "stdout" || e.kind === "stderr") {
          const m = bytes();
          const chunks = [];
          let total = 0;
          for (let i = 0; i < iovsLen; i++) {
            const ptr = v.getUint32(iovs + i * 8, true);
            const len = v.getUint32(iovs + i * 8 + 4, true);
            chunks.push(m.slice(ptr, ptr + len));
            total += len;
          }
          const merged = new Uint8Array(total);
          let at = 0;
          for (const c of chunks) {
            merged.set(c, at);
            at += c.length;
          }
          (e.kind === "stdout" ? io.out : io.err)(merged);
          v.setUint32(nwrittenPtr, total, true);
          return E.SUCCESS;
        }
        if (e.kind === "dir") return E.ISDIR;
        if (e.kind !== "file" || !fileHooks) return E.BADF;
        const n = fileHooks.writeFrom(e, iovs, iovsLen, null);
        v.setUint32(nwrittenPtr, n, true);
        return E.SUCCESS;
      },
      poll_oneoff(inPtr, outPtr, nsubscriptions, nEventsPtr) {
        if (!mem()) return E.FAULT;
        const v = view();
        const m = bytes();
        let events = 0;
        for (let i = 0; i < nsubscriptions; i++) {
          const sub = inPtr + i * 48;
          const userdata = v.getBigUint64(sub, true);
          const type = m[sub + 8];
          let error = 0;
          let nbytes = 0n;
          let complete = false;
          if (type === 0) {
            complete = true;
          } else if (type === 1 || type === 2) {
            const fd = v.getUint32(sub + 16, true);
            const e = fds.get(fd);
            if (!e) {
              error = E.BADF;
              complete = true;
            } else if (type === 1) {
              if (e.kind === "stdin") {
                complete = stdinPos < stdin.length;
                nbytes = BigInt(stdin.length - stdinPos);
              } else if (e.kind === "file") {
                complete = true;
                nbytes = BigInt(Math.max(0, fileHooks.dataLength(e) - e.offset));
              } else if (e.kind === "dir") {
                error = E.ISDIR;
                complete = true;
              } else {
                error = E.BADF;
                complete = true;
              }
            } else {
              if (e.kind === "stdout" || e.kind === "stderr" || e.kind === "file") {
                complete = true;
                nbytes = 1048576n;
              } else {
                error = E.BADF;
                complete = true;
              }
            }
          }
          if (!complete) continue;
          const out = outPtr + events * 32;
          v.setBigUint64(out, userdata, true);
          v.setUint16(out + 8, error, true);
          m[out + 10] = type;
          v.setBigUint64(out + 16, nbytes, true);
          v.setUint16(out + 24, 0, true);
          events++;
        }
        v.setUint32(nEventsPtr, events, true);
        return E.SUCCESS;
      },
      proc_exit(code) {
        throw new WasiExit(code);
      },
      proc_raise(_signal) {
        return E.NOSYS;
      },
      sched_yield() {
        return E.SUCCESS;
      },
      random_get(bufPtr, len) {
        if (!mem()) return E.FAULT;
        const m = bytes();
        const chunk = new Uint8Array(len);
        if (typeof globalThis.crypto?.getRandomValues === "function") {
          for (let at = 0; at < len; at += 65536) {
            globalThis.crypto.getRandomValues(
              chunk.subarray(at, Math.min(at + 65536, len))
            );
          }
        } else {
          for (let i = 0; i < len; i++) chunk[i] = Math.floor(Math.random() * 256);
        }
        m.set(chunk, bufPtr);
        return E.SUCCESS;
      },
      sock_accept(_fd, _flags, _resultPtr) {
        return E.NOSYS;
      },
      sock_recv(_fd, _iovs, _iovsLen, _flags, _nreadPtr, _flagsPtr) {
        return E.NOSYS;
      },
      sock_send(_fd, _iovs, _iovsLen, _flags, _nsentPtr) {
        return E.NOSYS;
      },
      sock_shutdown(_fd, _how) {
        return E.NOSYS;
      }
    };
    if (store && typeof options.fileLayerFactory === "function") {
      const layer = options.fileLayerFactory({
        store,
        holder,
        fds,
        claimFd,
        iovecs,
        writeFdstat,
        consts: {
          E,
          WASI_FILETYPE,
          WASI_FILE_RIGHTS,
          WASI_DIR_RIGHTS,
          WASI_DIR_RIGHTS_INHERITING
        }
      });
      Object.assign(wasi, layer.entries);
      Object.defineProperty(
        wasi,
        "pathOpenAsync",
        { value: layer.pathOpenAsync }
      );
      Object.defineProperty(
        wasi,
        "pathOpenSync",
        { value: layer.pathOpen }
      );
      fileHooks = layer.hooks;
    }
    return wasi;
  }
  function splitShimKey(key) {
    const dot = key.indexOf(".");
    if (dot < 0) return { module: "env", name: key };
    return { module: key.slice(0, dot), name: key.slice(dot + 1) };
  }
  function canonicalShimKey(key) {
    const { module, name } = splitShimKey(key);
    return `${module}.${name}`;
  }
  function setShimEntry(map, name, fn) {
    if (typeof name !== "string" || name.length === 0) {
      throw new TinycError("tinyc: shim name must be a non-empty string");
    }
    if (typeof fn !== "function") {
      throw new TinycError(`tinyc: shim "${name}" must be a function`);
    }
    map.set(canonicalShimKey(name), fn);
  }
  function shimEntriesOf(layer) {
    if (!layer) return [];
    if (layer instanceof Map) return [...layer.entries()];
    return Object.entries(layer);
  }
  function registerGlobalShim(name, fn) {
    setShimEntry(globalShimRegistry, name, fn);
  }
  function registerGlobalShims(shims) {
    for (const [name, fn] of shimEntriesOf(shims)) {
      setShimEntry(globalShimRegistry, name, fn);
    }
  }
  function unregisterGlobalShim(name) {
    globalShimRegistry.delete(canonicalShimKey(name));
  }
  function createShimContext(holder, byteIO) {
    return {
      memory: () => holder.memory,
      u8: () => new Uint8Array(holder.memory.buffer),
      readCString(ptr, maxLength = 1 << 16) {
        const m = new Uint8Array(holder.memory.buffer);
        let end = ptr;
        while (end < m.length && end - ptr < maxLength && m[end] !== 0) end++;
        return textDecoder2.decode(m.slice(ptr, end));
      },
      writeCString(ptr, str) {
        const bytes = textEncoder2.encode(str);
        const m = new Uint8Array(holder.memory.buffer);
        m.set(bytes, ptr);
        m[ptr + bytes.length] = 0;
        return bytes.length + 1;
      },
      readBytes(ptr, length) {
        return new Uint8Array(holder.memory.buffer).slice(ptr, ptr + length);
      },
      writeBytes(ptr, data) {
        new Uint8Array(holder.memory.buffer).set(data, ptr);
      },
      io: byteIO
    };
  }
  function buildWasmImports(options, holder) {
    const defaults = createDefaultByteIO();
    const byteIO = {
      out: options.io?.out ?? defaults.out,
      err: options.io?.err ?? defaults.err,
      in: options.io?.in
    };
    const imports = {};
    const put = (moduleName, name, value) => {
      (imports[moduleName] ??= {})[name] = value;
    };
    const wasi = createWasiShim(options, holder, byteIO);
    for (const [name, fn] of Object.entries(wasi)) {
      put("wasi_snapshot_preview1", name, fn);
    }
    if (options._jspiSuspend && wasi.pathOpenAsync && wasi.pathOpenSync) {
      for (const [name, fn] of Object.entries(wasi)) {
        if (fn === wasi.pathOpenSync) {
          put(
            "wasi_snapshot_preview1",
            name,
            new WebAssembly.Suspending(wasi.pathOpenAsync)
          );
        }
      }
    }
    if (options._libtcc1) {
      for (const [name, fn] of Object.entries(options._libtcc1)) {
        if (typeof fn === "function") put("env", name, fn);
      }
    }
    const defaultShims = createDefaultShims({
      io: byteIO,
      holder,
      args: options.args,
      env: options.env,
      stdin: options.stdin,
      heapBase: options.heapBase,
      fileSystem: options.fileSystem,
      fileShimsFactory: options.fileShimsFactory
    });
    const fopenAsync = defaultShims.asyncFileVariants?.fopen;
    for (const [moduleName, fns] of Object.entries(defaultShims)) {
      for (const [name, fn] of Object.entries(fns)) {
        let value = fn;
        if (options._jspiSuspend && moduleName === "env") {
          if (XPORT_ASYNC_SHIMS.has(name)) {
            value = new WebAssembly.Suspending(fn);
          } else if (name === "fopen" && fopenAsync) {
            value = new WebAssembly.Suspending(fopenAsync);
          }
        }
        put(moduleName, name, value);
      }
    }
    const ctx = createShimContext(holder, byteIO);
    for (const layer of [globalShimRegistry, options._instanceShims, options.shims]) {
      for (const [key, fn] of shimEntriesOf(layer)) {
        const { module: moduleName, name } = splitShimKey(key);
        put(moduleName, name, (...cArgs) => fn(ctx, ...cArgs));
      }
    }
    for (const [moduleName, fns] of Object.entries(options.imports ?? {})) {
      for (const [name, value] of Object.entries(fns)) put(moduleName, name, value);
    }
    return imports;
  }
  function assertAllImportsSatisfied(module, imports) {
    const missing = [];
    for (const imp of WebAssembly.Module.imports(module)) {
      const provided = imports[imp.module]?.[imp.name];
      const ok = imp.kind === "function" ? typeof provided === "function" || typeof WebAssembly.Suspending === "function" && provided instanceof WebAssembly.Suspending : provided !== void 0;
      if (!ok) missing.push(imp);
    }
    if (missing.length > 0) throw new TinycMissingImportError(missing);
  }
  function runWasmInstance(instance, options, holder) {
    holder.memory = instance.exports.memory ?? null;
    holder.instance = instance;
    const exports = instance.exports;
    if (options._jspiSuspend) {
      const onExit = (err) => {
        if (err instanceof WasiExit) return { exitCode: err.exitCode };
        if (err instanceof ShimExit) return { exitCode: err.exitCode };
        throw err;
      };
      if (options.entry !== void 0) {
        const fn = exports[options.entry];
        if (typeof fn !== "function") {
          throw new TinycError(`tinyc: wasm module does not export "${options.entry}"`);
        }
        return WebAssembly.promising(fn)(
          ...options.callArgs ?? options.args ?? []
        ).then(
          (value) => value,
          onExit
        );
      }
      if (typeof exports._start === "function") {
        return WebAssembly.promising(exports._start)().then(
          () => ({ exitCode: 0 }),
          onExit
        );
      }
      throw new TinycError(
        "tinyc: wasm module exports no _start; pass options.entry to call an exported function"
      );
    }
    try {
      if (options.entry !== void 0) {
        const fn = exports[options.entry];
        if (typeof fn !== "function") {
          throw new TinycError(`tinyc: wasm module does not export "${options.entry}"`);
        }
        return fn(...options.callArgs ?? options.args ?? []);
      }
      if (typeof exports._start === "function") {
        exports._start();
        return { exitCode: 0 };
      }
      throw new TinycError(
        "tinyc: wasm module exports no _start; pass options.entry to call an exported function"
      );
    } catch (err) {
      if (err instanceof WasiExit) return { exitCode: err.exitCode };
      if (err instanceof ShimExit) return { exitCode: err.exitCode };
      throw err;
    }
  }
  function jspiAvailable() {
    return typeof WebAssembly.promising === "function" && typeof WebAssembly.Suspending === "function";
  }
  async function runWasmModule(bytes, options = {}) {
    const holder = { memory: null, instance: null };
    const runOptions = jspiAvailable() ? { ...options, _jspiSuspend: true } : options;
    const imports = buildWasmImports(runOptions, holder);
    const module = bytes instanceof WebAssembly.Module ? bytes : await WebAssembly.compile(bytes);
    assertAllImportsSatisfied(module, imports);
    const instance = await WebAssembly.instantiate(module, imports);
    return runWasmInstance(instance, runOptions, holder);
  }
  function runWasmModuleSync(bytes, options = {}) {
    const holder = { memory: null, instance: null };
    const imports = buildWasmImports(options, holder);
    const module = bytes instanceof WebAssembly.Module ? bytes : new WebAssembly.Module(bytes);
    assertAllImportsSatisfied(module, imports);
    const instance = new WebAssembly.Instance(module, imports);
    return runWasmInstance(instance, options, holder);
  }
  function libtcc1ExportsFromUnit(unit) {
    let lib;
    try {
      lib = libraryFromBytes(
        "/sysroot/lib/libtcc1.tinyc.js",
        typeof unit === "string" ? textEncoder2.encode(unit) : unit
      );
    } catch {
      return null;
    }
    if (lib.meta.kind !== "wasm") return null;
    const memory = new WebAssembly.Memory({
      initial: Math.max(1, Math.ceil(lib.meta.memSize / 65536))
    });
    const table = new WebAssembly.Table({
      element: "anyfunc",
      initial: lib.meta.tableSize
    });
    let instance;
    try {
      instance = new WebAssembly.Instance(
        new WebAssembly.Module(lib.bodyBytes),
        {
          env: {
            memory,
            __indirect_function_table: table,
            __memory_base: new WebAssembly.Global({ value: "i32" }, 0),
            __table_base: new WebAssembly.Global({ value: "i32" }, 0)
          }
        }
      );
    } catch {
      return null;
    }
    let rc;
    try {
      rc = instance.exports.__tinyc_dylink_init(0);
    } catch {
      return null;
    }
    if (rc !== 0) return null;
    const exports = {};
    for (const e of lib.meta.exports) {
      if (e.kind === 0 && typeof instance.exports[e.name] === "function") {
        exports[e.name] = instance.exports[e.name];
      }
    }
    return exports;
  }
  function runStandaloneProduct(bytes, options = {}) {
    const io = options.io ? normalizeIO(options.io) : null;
    const module = bytes instanceof WebAssembly.Module ? bytes : new WebAssembly.Module(bytes);
    for (const imp of WebAssembly.Module.imports(module)) {
      if (isFileOpenImport(imp.module, imp.name)) {
        throw new TinycError(
          `tinyc: runStandaloneProduct: the module imports ${imp.module}.${imp.name}, whose file operations the standalone run path cannot serve: a file open resolves through the shared file resolution (the local store, the memory cache, retrieval from the product's directory), which only the process runtime carries \u2014 run the module through a process, or export it with exportRunnableJs, which classifies a file-opening product into the process form`
        );
      }
    }
    const names = new Set(
      WebAssembly.Module.exports(module).map((e) => e.name)
    );
    let entry;
    let callArgs;
    if (!names.has("_start")) {
      if (!names.has("main")) {
        throw new TinycError(
          "tinyc: standalone main module exports neither _start nor main"
        );
      }
      entry = "main";
      callArgs = [0, 0];
    }
    const result = runWasmModuleSync(module, {
      args: options.args,
      env: options.env,
      stdin: options.stdin,
      io: io ? textIOToByteIO(io) : void 0,
      _libtcc1: options.libtcc1 != null ? libtcc1ExportsFromUnit(options.libtcc1) ?? void 0 : void 0,
      entry,
      callArgs
    });
    if (io) flushIO(io);
    if (typeof result === "number") return result;
    return result?.exitCode ?? 0;
  }
  function textIOToByteIO(io) {
    const outDec = new TextDecoder();
    const errDec = new TextDecoder();
    return {
      out: (chunk) => io.out(outDec.decode(chunk, { stream: true })),
      err: (chunk) => io.err(errDec.decode(chunk, { stream: true }))
    };
  }
  function instanceFileSystem(tinyc) {
    let fs = instanceFileSystems.get(tinyc);
    if (fs) return fs;
    fs = {
      read: (p) => {
        try {
          return tinyc.fs.hasFile(p) ? tinyc.fs.readFile(p) : null;
        } catch {
          return null;
        }
      },
      write: (p, bytes) => {
        tinyc.fs.addFileSync(p, bytes);
      },
      remove: (p) => tinyc.fs.removeFile(p),
      list: (p) => {
        try {
          const prefix = p === "/" ? "/" : p + "/";
          return tinyc.fs.listFiles(prefix).filter((f) => f.startsWith(prefix));
        } catch {
          return null;
        }
      }
    };
    instanceFileSystems.set(tinyc, fs);
    return fs;
  }
  function withProductSysrootView(base, visibleUnitPaths) {
    const overlay = /* @__PURE__ */ new Map();
    const inSysroot = (p) => p === "/sysroot" || p.startsWith("/sysroot/");
    return {
      read: (p) => {
        if (overlay.has(p)) return overlay.get(p);
        if (inSysroot(p) && !visibleUnitPaths().has(p)) return null;
        return base.read(p);
      },
      // The asynchronous read carries the same gate: a sysroot
      // path outside the visible set is a miss here, so the
      // base space's retrieval leg never reaches for it either.
      // A visible path delegates to the base's full resolution
      // (local → memory → network → write-back into the base).
      readAsync: async (p) => {
        if (overlay.has(p)) return overlay.get(p);
        if (inSysroot(p) && !visibleUnitPaths().has(p)) return null;
        if (typeof base.readAsync === "function") return base.readAsync(p);
        return base.read(p);
      },
      write: (p, bytes) => {
        if (inSysroot(p)) {
          overlay.set(p, bytes.slice());
          return;
        }
        base.write(p, bytes);
      },
      remove: (p) => {
        if (inSysroot(p)) {
          overlay.delete(p);
          return;
        }
        base.remove(p);
      },
      list: (p) => {
        const baseList = base.list(p);
        const out = /* @__PURE__ */ new Set();
        if (baseList) {
          const visible = visibleUnitPaths();
          for (const f of baseList) {
            if (!inSysroot(f) || overlay.has(f) || visible.has(f)) {
              out.add(f);
            }
          }
        }
        const prefix = p === "/" ? "/" : p + "/";
        for (const f of overlay.keys()) {
          if (f.startsWith(prefix)) out.add(f);
        }
        return baseList == null && out.size === 0 ? baseList : [...out];
      }
    };
  }
  function createMemoryFileSystem() {
    const files = /* @__PURE__ */ new Map();
    return {
      read: (p) => files.has(p) ? files.get(p) : null,
      write: (p, bytes) => {
        files.set(p, bytes.slice());
      },
      remove: (p) => files.delete(p),
      list: (p) => {
        const prefix = p === "/" ? "/" : p + "/";
        return [...files.keys()].filter((k) => k.startsWith(prefix));
      }
    };
  }
  function sha256Hex(bytes) {
    const rotr = (x, n) => x >>> n | x << 32 - n;
    let h0 = 1779033703, h1 = 3144134277, h2 = 1013904242, h3 = 2773480762;
    let h4 = 1359893119, h5 = 2600822924, h6 = 528734635, h7 = 1541459225;
    const bitLen = bytes.length * 8;
    const padded = new Uint8Array(bytes.length + 9 + 63 >> 6 << 6);
    padded.set(bytes);
    padded[bytes.length] = 128;
    const pv = new DataView(padded.buffer);
    pv.setUint32(padded.length - 4, bitLen >>> 0);
    pv.setUint32(padded.length - 8, Math.floor(bitLen / 2 ** 32));
    const w = new Int32Array(64);
    for (let block = 0; block < padded.length; block += 64) {
      for (let t = 0; t < 16; t++) w[t] = pv.getInt32(block + t * 4);
      for (let t = 16; t < 64; t++) {
        const s0 = rotr(w[t - 15], 7) ^ rotr(w[t - 15], 18) ^ w[t - 15] >>> 3;
        const s1 = rotr(w[t - 2], 17) ^ rotr(w[t - 2], 19) ^ w[t - 2] >>> 10;
        w[t] = w[t - 16] + s0 + w[t - 7] + s1 | 0;
      }
      let a = h0, b = h1, c = h2, d = h3, e = h4, f = h5, g = h6, h = h7;
      for (let t = 0; t < 64; t++) {
        const s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const ch = e & f ^ ~e & g;
        const t1 = h + s1 + ch + SHA256_K[t] + w[t] | 0;
        const s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const maj = a & b ^ a & c ^ b & c;
        const t2 = s0 + maj | 0;
        h = g;
        g = f;
        f = e;
        e = d + t1 | 0;
        d = c;
        c = b;
        b = a;
        a = t1 + t2 | 0;
      }
      h0 = h0 + a | 0;
      h1 = h1 + b | 0;
      h2 = h2 + c | 0;
      h3 = h3 + d | 0;
      h4 = h4 + e | 0;
      h5 = h5 + f | 0;
      h6 = h6 + g | 0;
      h7 = h7 + h | 0;
    }
    return [h0, h1, h2, h3, h4, h5, h6, h7].map((x) => (x >>> 0).toString(16).padStart(8, "0")).join("");
  }
  function base64ToBytes(b64) {
    const bin = atob(String(b64).replace(/\s+/g, ""));
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }
  function scanJsonObjectEnd(text, start) {
    let depth = 0;
    let inString = false;
    let escaped = false;
    for (let i = start; i < text.length; i++) {
      const c = text[i];
      if (inString) {
        if (escaped) escaped = false;
        else if (c === "\\") escaped = true;
        else if (c === '"') inString = false;
        continue;
      }
      if (c === '"') inString = true;
      else if (c === "{") depth++;
      else if (c === "}") {
        depth--;
        if (depth === 0) return i + 1;
      }
    }
    return -1;
  }
  function parseManifestEnvelopes(text, where) {
    const marker = `${DYLINK_REGISTRY}[`;
    const out = [];
    let at = 0;
    for (; ; ) {
      const hit = text.indexOf(marker, at);
      if (hit < 0) break;
      let i = hit + marker.length;
      if (text[i] !== '"') {
        at = i;
        continue;
      }
      let keyEnd = i + 1;
      for (; ; ) {
        if (keyEnd >= text.length) break;
        if (text[keyEnd] === "\\") {
          keyEnd += 2;
          continue;
        }
        if (text[keyEnd] === '"') break;
        keyEnd++;
      }
      if (keyEnd >= text.length) break;
      let key;
      try {
        key = JSON.parse(text.slice(i, keyEnd + 1));
      } catch {
        at = keyEnd + 1;
        continue;
      }
      const eq = text.indexOf("=", keyEnd);
      const open = eq < 0 ? -1 : text.indexOf("{", eq);
      if (open < 0) break;
      const end = scanJsonObjectEnd(text, open);
      if (end < 0) break;
      let manifest;
      try {
        manifest = JSON.parse(text.slice(open, end));
      } catch (err) {
        throw new TinycDylinkError(
          `tinyc: manifest at ${where} does not parse: ${err.message}`
        );
      }
      out.push({ key, manifest });
      at = end;
    }
    if (!out.length) {
      throw new TinycDylinkError(
        `tinyc: manifest at ${where} is not in the envelope form`
      );
    }
    return out;
  }
  function selectManifest(envelopes, canonical) {
    const base = String(canonical).slice(
      String(canonical).lastIndexOf("/") + 1
    );
    for (const entry of envelopes) {
      const keyBase = entry.key.slice(entry.key.lastIndexOf("/") + 1);
      if (keyBase === base) return entry.manifest;
    }
    return envelopes[envelopes.length - 1].manifest;
  }
  function manifestEnvelopeText(canonical, manifest) {
    return `globalThis.${DYLINK_REGISTRY} ??= Object.create(null);
globalThis.${DYLINK_REGISTRY}[${JSON.stringify(canonical)}] = ${JSON.stringify(manifest)};
`;
  }
  function evaluateJsModule(sourceText, canonical) {
    const module = { exports: {} };
    const fn = new Function("module", "exports", sourceText);
    fn(module, module.exports);
    const out = module.exports;
    if (!out || typeof out !== "object") {
      throw new TinycDylinkError(
        `tinyc: the JS implementation of "${canonical}" did not register an export table (module.exports is not an object)`
      );
    }
    return out;
  }
  function manifestToLibrary(manifest, canonical) {
    if (!manifest || typeof manifest !== "object" || Array.isArray(manifest)) {
      throw new TinycDylinkError(`tinyc: manifest for "${canonical}" is not an object`);
    }
    if (manifest.version !== 1) {
      throw new TinycDylinkError(
        `tinyc: manifest for "${canonical}" has unsupported version ${manifest.version}`
      );
    }
    const kind = manifest.kind === void 0 ? "wasm" : String(manifest.kind);
    if (kind !== "wasm" && kind !== "js" && kind !== "mixed") {
      throw new TinycDylinkError(
        `tinyc: manifest for "${canonical}" has unsupported kind "${manifest.kind}"`
      );
    }
    let sourceText = null;
    if (kind !== "wasm") {
      if (typeof manifest.js !== "string") {
        throw new TinycDylinkError(
          `tinyc: manifest for "${canonical}" is kind "${kind}" but carries no JS implementation ("js")`
        );
      }
      const jsBytes = base64ToBytes(manifest.js);
      if (typeof manifest.js_hash === "string" && sha256Hex(jsBytes) !== manifest.js_hash) {
        throw new TinycDylinkError(
          `tinyc: manifest for "${canonical}": JS implementation fails its recorded SHA-256 hash`
        );
      }
      sourceText = textDecoder2.decode(jsBytes);
    }
    let bodyBytes;
    if (typeof manifest.body === "string") {
      bodyBytes = base64ToBytes(manifest.body);
      if (typeof manifest.hash === "string" && sha256Hex(bodyBytes) !== manifest.hash) {
        throw new TinycDylinkError(
          `tinyc: manifest for "${canonical}": body fails its recorded SHA-256 hash`
        );
      }
    } else if (kind === "js") {
      bodyBytes = base64ToBytes(manifest.js);
    } else {
      throw new TinycDylinkError(`tinyc: manifest for "${canonical}" carries no body`);
    }
    const exportEntries = (Array.isArray(manifest.exports) ? manifest.exports : []).map((e) => ({
      name: String(e.name),
      kind: e.kind | 0,
      value: e.value | 0,
      tls: e.tls ? 1 : 0,
      origin: e.origin === "js" ? "js" : "wasm",
      sig: e.sig && Array.isArray(e.sig.params) && Array.isArray(e.sig.results) ? { params: e.sig.params.map(String), results: e.sig.results.map(String) } : null,
      async: e.async ? 1 : 0
    }));
    {
      const origins = /* @__PURE__ */ new Map();
      for (const e of exportEntries) {
        const prev = origins.get(e.name);
        if (prev !== void 0 && prev !== e.origin) {
          throw new TinycDylinkError(
            `tinyc: manifest for "${canonical}": export "${e.name}" is defined twice, once by the wasm body and once by the JS implementation`
          );
        }
        origins.set(e.name, e.origin);
        if (e.origin === "js") {
          if (kind === "wasm") {
            throw new TinycDylinkError(
              `tinyc: manifest for "${canonical}": export "${e.name}" is declared with JS origin in a wasm-kind unit`
            );
          }
          if (!e.sig) {
            throw new TinycDylinkError(
              `tinyc: manifest for "${canonical}": JS export "${e.name}" declares no signature ("sig")`
            );
          }
        }
      }
      if (kind === "js") {
        for (const e of exportEntries) {
          if (e.origin !== "js") {
            throw new TinycDylinkError(
              `tinyc: manifest for "${canonical}": export "${e.name}" is declared with wasm origin in a js-kind unit`
            );
          }
        }
      }
    }
    const meta = {
      version: 1,
      kind,
      sourceText,
      flavor: manifest.flavor | 0,
      // The module's identity: two independent attributes the
      // link recorded (see wasm-link.c) — exe (the module may
      // be entered as a program) and dll (it may be loaded as
      // a library). Either may hold without the other;
      // -rdynamic records both. A unit file written before
      // the attributes were recorded separately carries a
      // single "dual" bit instead, which reads as both
      // attributes when set; a unit with neither spelling
      // carries the one attribute its flavor names.
      exe: "exe" in manifest || "dll" in manifest || "dual" in manifest ? manifest.exe || manifest.dual ? 1 : 0 : manifest.flavor === 2 ? 0 : 1,
      dll: "exe" in manifest || "dll" in manifest || "dual" in manifest ? manifest.dll || manifest.dual ? 1 : 0 : manifest.flavor === 1 ? 0 : 1,
      memSize: manifest.mem_size | 0,
      memAlign: manifest.mem_align || 16,
      bssOff: manifest.bss_off | 0,
      bssSize: manifest.bss_size | 0,
      tableSize: manifest.table_size | 0,
      // The threaded revision's fields (threads design §3.2,
      // §7.2): stackSize is undefined on a pre-revision module,
      // which a threaded process refuses by name; the tls fields
      // are present only when the module has __thread variables.
      stackSize: typeof manifest.stack_size === "number" ? manifest.stack_size | 0 : void 0,
      tlsSize: manifest.tls_size | 0,
      tlsAlign: manifest.tls_align || 4,
      tlsTemplate: typeof manifest.tls_template === "string" ? base64ToBytes(manifest.tls_template) : null,
      needed: Array.isArray(manifest.needed) ? manifest.needed.map(String) : [],
      // The module's library search directories (the manifest's
      // search_dirs, the DT_RUNPATH analogue): undefined when the
      // manifest carries none — the loader then applies its
      // documented default (DEFAULT_SEARCH_DIRS).
      searchDirs: Array.isArray(manifest.search_dirs) ? manifest.search_dirs.map(String) : void 0,
      dataGotFunc: Array.isArray(manifest.data_got_func) ? manifest.data_got_func.map(String) : [],
      exports: exportEntries
    };
    if (kind !== "js" && !(meta.memSize > 0)) {
      throw new TinycDylinkError(
        `tinyc: manifest for "${canonical}" has an invalid layout (mem_size)`
      );
    }
    return { meta, bodyBytes };
  }
  function libraryFromBytes(canonical, bytes) {
    const envelopes = parseManifestEnvelopes(
      textDecoder2.decode(bytes),
      `"${canonical}"`
    );
    const manifest = selectManifest(envelopes, canonical);
    const lib = manifestToLibrary(manifest, canonical);
    lib.manifest = manifest;
    return lib;
  }
  function libraryFromAnyBytes(canonical, bytes) {
    try {
      return libraryFromBytes(canonical, bytes);
    } catch (unitErr) {
      if (isWasmBytes(bytes)) return clangLibraryFromBytes(canonical, bytes);
      throw unitErr;
    }
  }
  function isDylinkUnit(bytes) {
    try {
      libraryFromBytes("/probe", bytes);
      return true;
    } catch {
      return false;
    }
  }
  function parseDylink0(bytes, canonical) {
    let p = 8;
    const uleb = () => {
      let v = 0, s = 0;
      for (; ; ) {
        if (p >= bytes.length) {
          throw new TinycDylinkError(
            `tinyc: module "${canonical}": truncated dylink.0 section`
          );
        }
        const c = bytes[p++];
        v += (c & 127) * 2 ** s;
        if (!(c & 128)) return v;
        s += 7;
      }
    };
    const readStr = () => {
      const n = uleb();
      if (p + n > bytes.length) {
        throw new TinycDylinkError(
          `tinyc: module "${canonical}": truncated dylink.0 section`
        );
      }
      const t = textDecoder2.decode(bytes.subarray(p, p + n));
      p += n;
      return t;
    };
    while (p < bytes.length) {
      const id = bytes[p++];
      const size = uleb();
      const end = p + size;
      if (id !== 0) {
        p = end;
        continue;
      }
      const name = readStr();
      if (name !== "dylink.0") {
        p = end;
        continue;
      }
      const out = { memSize: 0, memAlign: 0, tableSize: 0, tableAlign: 0, needed: [] };
      while (p < end) {
        const sub = bytes[p++];
        const subSize = uleb();
        const subEnd = p + subSize;
        if (sub === DYLINK0_SUB.MEM_INFO) {
          out.memSize = uleb();
          out.memAlign = uleb();
          out.tableSize = uleb();
          out.tableAlign = uleb();
        } else if (sub === DYLINK0_SUB.NEEDED) {
          const n = uleb();
          for (let i = 0; i < n; i++) out.needed.push(readStr());
        }
        p = subEnd;
      }
      return out;
    }
    return null;
  }
  function clangLibraryFromBytes(canonical, bytes) {
    if (bytes.length < 8 || bytes[0] !== 0 || bytes[1] !== 97 || bytes[2] !== 115 || bytes[3] !== 109) {
      throw new TinycDylinkError(
        `tinyc: "${canonical}" is not a wasm module`
      );
    }
    let wasmModule;
    try {
      wasmModule = new WebAssembly.Module(bytes);
    } catch (err) {
      throw new TinycDylinkError(
        `tinyc: "${canonical}" is not a valid wasm module: ${err.message}`
      );
    }
    const dylink = parseDylink0(bytes, canonical);
    if (!dylink) {
      throw new TinycDylinkError(
        `tinyc: "${canonical}" is a wasm module but not a clang/wasi side module: it has no "dylink.0" section`
      );
    }
    const imports = WebAssembly.Module.imports(wasmModule);
    if (!imports.some((i) => i.module === "env" && i.name === "memory" && i.kind === "memory")) {
      throw new TinycDylinkError(
        `tinyc: "${canonical}" is not a clang/wasi side module: it does not import its memory (env.memory)`
      );
    }
    const meta = {
      version: 1,
      kind: "wasm",
      sourceText: null,
      flavor: 0,
      // A clang side module is a library: it carries the dll
      // attribute and not the exe attribute — this loader loads
      // it as a library only, never enters it as a program.
      exe: 0,
      dll: 1,
      memSize: dylink.memSize,
      // dylink.0 carries alignments as log2; the unit manifest
      // carries them in bytes. A zero memSize is legitimate (a
      // module with no static data); the region is then empty
      // and only the bases matter.
      memAlign: dylink.memAlign > 0 ? 2 ** Math.min(dylink.memAlign, 16) : 16,
      bssOff: 0,
      bssSize: 0,
      tableSize: dylink.tableSize,
      stackSize: void 0,
      tlsSize: 0,
      tlsAlign: 4,
      tlsTemplate: null,
      needed: dylink.needed,
      searchDirs: void 0,
      dataGotFunc: [],
      // Filled in from the instance at load (see _loadClangModule);
      // the form carries no pre-instantiation export table.
      exports: []
    };
    return { meta, bodyBytes: bytes, clang: true, wasmModule };
  }
  function isWasmBytes(bytes) {
    return bytes.length >= 4 && bytes[0] === 0 && bytes[1] === 97 && bytes[2] === 115 && bytes[3] === 109;
  }
  function createTransport(option) {
    let kind = option ?? "auto";
    if (kind === "auto") {
      kind = "fetch";
      try {
        if (typeof location !== "undefined" && location.protocol === "file:" && typeof document !== "undefined") {
          kind = "script";
        }
      } catch {
      }
    }
    if (kind !== "fetch" && kind !== "script") {
      throw new TinycError(
        `tinyc: transport must be "auto", "fetch" or "script", not "${option}"`
      );
    }
    return {
      kind,
      /** Retrieve the manifest object served at `url` for the library
       *  whose canonical path (and registry key) is `canonical`. */
      async retrieveManifest(url, canonical) {
        if (kind === "script") {
          const reg = globalThis[DYLINK_REGISTRY];
          if (reg && reg[canonical] !== void 0) return reg[canonical];
          if (typeof document === "undefined" || !document.head) {
            throw new TinycDylinkError(
              `tinyc: the script transport needs a page main thread; cannot retrieve ${url}`
            );
          }
          const before = new Set(Object.keys(globalThis[DYLINK_REGISTRY] ?? {}));
          await new Promise((resolve, reject) => {
            const el = document.createElement("script");
            el.src = url;
            el.async = true;
            el.onload = () => {
              el.remove();
              resolve();
            };
            el.onerror = () => {
              el.remove();
              reject(new TinycDylinkError(
                `tinyc: cannot load library "${canonical}" from ${url} (script transport)`
              ));
            };
            document.head.appendChild(el);
          });
          const registry2 = globalThis[DYLINK_REGISTRY] ?? {};
          if (registry2[canonical] !== void 0) return registry2[canonical];
          const fresh = Object.keys(registry2).filter((k) => !before.has(k));
          const base = canonical.slice(canonical.lastIndexOf("/") + 1);
          const principalKey = fresh.includes(canonical) ? canonical : fresh.find((k) => k.slice(k.lastIndexOf("/") + 1) === base) ?? (fresh.length === 1 ? fresh[0] : null);
          if (principalKey === null) {
            throw new TinycDylinkError(
              `tinyc: manifest at ${url} did not register "${canonical}"`
            );
          }
          for (const k of fresh) {
            if (k === principalKey) continue;
            const carriedBase = k.slice(k.lastIndexOf("/") + 1);
            registry2[`/sysroot/lib/${carriedBase}`] ??= registry2[k];
          }
          registry2[canonical] = registry2[principalKey];
          return registry2[canonical];
        }
        let text;
        try {
          const res = await fetch(url);
          if (!res.ok) throw new Error(`HTTP ${res.status}`);
          text = await res.text();
        } catch (err) {
          throw new TinycDylinkError(
            `tinyc: cannot load library "${canonical}" from ${url}: ${err.message}`
          );
        }
        const envelopes = parseManifestEnvelopes(text, url);
        const principal = selectManifest(envelopes, canonical);
        const registry = globalThis[DYLINK_REGISTRY] ??= /* @__PURE__ */ Object.create(null);
        for (const entry of envelopes) {
          if (entry.manifest === principal) continue;
          const carriedBase = entry.key.slice(
            entry.key.lastIndexOf("/") + 1
          );
          registry[entry.key] ??= entry.manifest;
          registry[`/sysroot/lib/${carriedBase}`] ??= entry.manifest;
        }
        return principal;
      }
    };
  }
  function canonicalModulePath(path, baseDir = "/sysroot") {
    if (typeof path !== "string" || path.length === 0) {
      throw new TinycDylinkError("tinyc: module path must be a non-empty string");
    }
    return path.startsWith("/") ? normalizeVfsPath(path) : normalizeVfsPath(`${baseDir}/${path}`);
  }
  function libraryNameForms(name) {
    const forms = [name];
    const withExt = name.endsWith(".tinyc.js") ? name : `${name}.tinyc.js`;
    if (withExt !== name) forms.push(withExt);
    if (!name.startsWith("lib")) forms.push(`lib${withExt}`);
    return forms;
  }
  function wasmSimdSupported() {
    if (simdProbeCache === null) {
      try {
        simdProbeCache = WebAssembly.validate(SIMD_PROBE_BYTES);
      } catch {
        simdProbeCache = false;
      }
    }
    return simdProbeCache;
  }
  function simdVariantFile(fileName) {
    const variant = SIMD_VARIANT_FILES.get(fileName);
    if (variant === void 0) return null;
    return wasmSimdSupported() ? variant : null;
  }
  function searchDirsResolved(searchDirs, originDir) {
    const dirs = [];
    for (const entry of searchDirs ?? DEFAULT_SEARCH_DIRS) {
      let dir;
      if (entry === "$ORIGIN" || entry.startsWith("$ORIGIN/")) {
        if (originDir == null) continue;
        dir = entry === "$ORIGIN" ? originDir : `${originDir}/${entry.slice("$ORIGIN/".length)}`;
      } else if (entry.startsWith("/")) {
        dir = entry;
      } else {
        dir = `/sysroot/${entry}`;
      }
      dir = normalizeVfsPath(dir);
      if (!dirs.includes(dir)) dirs.push(dir);
    }
    return dirs;
  }
  function libraryCandidates(name, searchDirs, originDir, pathBase) {
    if (typeof name !== "string" || name.length === 0) {
      throw new TinycDylinkError("tinyc: module path must be a non-empty string");
    }
    if (name.includes("/")) {
      return [canonicalModulePath(name, pathBase ?? "/sysroot")];
    }
    const dirs = searchDirsResolved(searchDirs, originDir);
    const out = [];
    for (const form of libraryNameForms(name)) {
      for (const dir of dirs) {
        const candidate = normalizeVfsPath(`${dir}/${form}`);
        if (!out.includes(candidate)) out.push(candidate);
      }
    }
    return out;
  }
  function vfsDirname(p) {
    const i = p.lastIndexOf("/");
    return i <= 0 ? "/" : p.slice(0, i);
  }
  function parseImportTypes(bytes) {
    const out = /* @__PURE__ */ new Map();
    if (bytes.length < 8) return out;
    let p = 8;
    const uleb = () => {
      let v = 0, s = 0;
      for (; ; ) {
        const c = bytes[p++];
        v += (c & 127) * 2 ** s;
        if (!(c & 128)) return v;
        s += 7;
      }
    };
    const str = () => {
      const n = uleb();
      const t = textDecoder2.decode(bytes.subarray(p, p + n));
      p += n;
      return t;
    };
    let types = [];
    while (p < bytes.length) {
      const id = bytes[p++];
      const size = uleb();
      const end = p + size;
      if (id === 1) {
        const n = uleb();
        for (let i = 0; i < n; i++) {
          p++;
          const np = uleb();
          const params = [];
          for (let j = 0; j < np; j++) params.push(VALTYPE_NAMES[bytes[p++]] ?? "i32");
          const nr = uleb();
          const results = [];
          for (let j = 0; j < nr; j++) results.push(VALTYPE_NAMES[bytes[p++]] ?? "i32");
          types.push({ params, results });
        }
      } else if (id === 2) {
        const n = uleb();
        for (let i = 0; i < n; i++) {
          const m = str();
          const name = str();
          const kind = bytes[p++];
          if (kind === 0) {
            const t = types[uleb()];
            if (t) out.set(`${m}.${name}`, t);
          } else if (kind === 1 || kind === 3) {
            p++;
            if (kind === 3) p++;
          } else if (kind === 2) {
            p++;
            if (bytes[p - 1] & 1) p++;
          }
        }
      }
      p = end;
    }
    return out;
  }
  function ulebBytes(v) {
    const out = [];
    do {
      let c = v % 128;
      v = Math.floor(v / 128);
      if (v) c |= 128;
      out.push(c);
    } while (v);
    return out;
  }
  function patchSharedMemoryImport(bytes) {
    const readUleb = (p2) => {
      let v = 0, s = 0;
      for (; ; ) {
        const c = bytes[p2++];
        v += (c & 127) * 2 ** s;
        if (!(c & 128)) return [v, p2];
        s += 7;
      }
    };
    let p = 8;
    while (p < bytes.length) {
      const id = bytes[p];
      const [size, bodyStart] = readUleb(p + 1);
      if (id !== 2) {
        p = bodyStart + size;
        continue;
      }
      let q = bodyStart;
      const [count, afterCount] = readUleb(q);
      q = afterCount;
      for (let i = 0; i < count; i++) {
        const [mlen, mp] = readUleb(q);
        const mod = textDecoder2.decode(bytes.subarray(mp, mp + mlen));
        const [nlen, np] = readUleb(mp + mlen);
        const name = textDecoder2.decode(bytes.subarray(np, np + nlen));
        const kindAt = np + nlen;
        const kind = bytes[kindAt];
        if (kind === 2 && name === "memory") {
          const [flags, minAt] = readUleb(kindAt + 1);
          if (flags & 2) return bytes;
          const [min, afterMin] = readUleb(minAt);
          let entryEnd = afterMin;
          if (flags & 1) entryEnd = readUleb(afterMin)[1];
          const newEntry = [
            ...ulebBytes(mod.length),
            ...textEncoder2.encode(mod),
            ...ulebBytes(name.length),
            ...textEncoder2.encode(name),
            2,
            3,
            ...ulebBytes(min),
            ...ulebBytes(65536)
          ];
          const sectionBody = [
            ...bytes.subarray(bodyStart, q),
            ...newEntry,
            ...bytes.subarray(entryEnd, bodyStart + size)
          ];
          return new Uint8Array([
            ...bytes.subarray(0, p),
            2,
            ...ulebBytes(sectionBody.length),
            ...sectionBody,
            ...bytes.subarray(bodyStart + size)
          ]);
        }
        let e = kindAt + 1;
        if (kind === 0) {
          e = readUleb(e)[1];
        } else if (kind === 1) {
          e += 1;
          const [f, m1] = readUleb(e);
          e = readUleb(m1)[1];
          if (f & 1) e = readUleb(e)[1];
        } else if (kind === 2) {
          const [f, m1] = readUleb(e);
          e = readUleb(m1)[1];
          if (f & 1) e = readUleb(e)[1];
        } else if (kind === 3) {
          e += 2;
        }
        q = e;
      }
      return bytes;
    }
    return bytes;
  }
  function makeWrapperFunction(jsFn, type) {
    const section = (id, body) => [id, ...ulebBytes(body.length), ...body];
    const vec = (items) => [...ulebBytes(items.length), ...items.flat()];
    const typeBody = [
      96,
      ...vec(type.params.map((t) => [VALTYPE_BYTES[t] ?? 127])),
      ...vec(type.results.map((t) => [VALTYPE_BYTES[t] ?? 127]))
    ];
    const name = (s) => [...ulebBytes(s.length), ...[...s].map((c) => c.charCodeAt(0))];
    const importBody = [...name("t"), ...name("f"), 0, 0];
    const codeBody = [
      0,
      // no locals
      ...type.params.flatMap((_, i) => [32, ...ulebBytes(i)]),
      16,
      0,
      // call 0
      11
    ];
    const bytes = new Uint8Array([
      0,
      97,
      115,
      109,
      1,
      0,
      0,
      0,
      ...section(1, vec([typeBody])),
      ...section(2, vec([importBody])),
      ...section(3, vec([[0]])),
      ...section(7, vec([[...name("w"), 0, 1]])),
      ...section(10, vec([[...ulebBytes(codeBody.length), ...codeBody]]))
    ]);
    const inst = new WebAssembly.Instance(new WebAssembly.Module(bytes), { t: { f: jsFn } });
    return inst.exports.w;
  }
  function probeRealTier() {
    if (typeof SharedArrayBuffer !== "function") {
      return { ok: false, reason: "SharedArrayBuffer is not available in this context" };
    }
    try {
      new WebAssembly.Memory({ initial: 1, maximum: 65536, shared: true });
    } catch (err) {
      return {
        ok: false,
        reason: `a shared WebAssembly.Memory cannot be constructed (${err.message})`
      };
    }
    if (typeof Worker !== "function") {
      return { ok: false, reason: "the Worker constructor is not available in this context" };
    }
    return { ok: true };
  }
  function isFileOpenImport(module, name) {
    return module === "env" && name === "fopen" || module === "wasi_snapshot_preview1" && name === "path_open";
  }
  function createProcess(options = {}) {
    return new TinycProcess(options);
  }
  var import_meta2, SCRIPT_DIR_HREF2, MODULE_URL2, PAGE_DIR_HREF2, TinycError, defaultStdin, textEncoder2, textDecoder2, WasiExit, WASI_ERRNO, WASI_RIGHTS_FD_READ, WASI_RIGHTS_FD_WRITE, WASI_RIGHTS, WASI_FILE_RIGHTS, WASI_DIR_RIGHTS, WASI_DIR_RIGHTS_INHERITING, WASI_FILETYPE, globalShimRegistry, TinycMissingImportError, instanceFileSystems, TinycDylinkError, RTLD_LAZY, RTLD_NOW, RTLD_GLOBAL, RTLD_LOCAL, RTLD_KNOWN, SHA256_K, DYLINK_REGISTRY, DYLINK0_SUB, DEFAULT_SEARCH_DIRS, SIMD_VARIANT_FILES, SIMD_PROBE_BYTES, simdProbeCache, VALTYPE_NAMES, VALTYPE_BYTES, DEFAULT_CALL_TYPE, NULL_STUB_FN, CB_LOAD_SEQ2, CB_ACKS_DONE2, CB_LOAD_DONE2, CB_TASK_ADDR2, CB_CALL_SEQ2, CB_CALL_TASK_ADDR2, CB_STDIN_ADDR2, CB_STDIN_LEN2, CB_LOAD_FAILED2, TR_ACK2, TR_DETACHED2, DIR_BLOCK_TIDS2, DIR_BLOCKS2, PX_STATUS2, PX_NARGS2, PX_RESTYPE2, PX_ARGTYPES2, PX_NAMELEN2, PX_NAME2, PX_ERRLEN2, PX_ERR2, PX_ARGS2, PX_RESULT2, PX_ERR_MAX, PX_DONE2, PX_OK, PX_ERROR2, REGION_CLASSES2, REGION_TABLE_SIZE2, REGION_ZERO_MAX2, ALLOC_LOCK_WORD2, SIM_BLOCKING_SHIMS, XPORT_ASYNC_SHIMS, TinycProcess;
  var init_runtime_core = __esm({
    "runtime-core.mjs"() {
      init_runtime_shims();
      init_threads();
      import_meta2 = {};
      SCRIPT_DIR_HREF2 = (() => {
        try {
          const script = typeof document !== "undefined" ? document.currentScript : null;
          if (script && script.src) return new URL(".", script.src).href;
        } catch {
        }
        return null;
      })();
      MODULE_URL2 = (() => {
        try {
          return import_meta2.url || null;
        } catch {
          return null;
        }
      })();
      PAGE_DIR_HREF2 = (() => {
        try {
          if (typeof location !== "undefined" && location.href) {
            return new URL(".", location.href).href;
          }
        } catch {
        }
        return null;
      })();
      TinycError = class extends Error {
        constructor(message, code) {
          super(message);
          this.name = "TinycError";
          if (code !== void 0) this.code = code;
        }
      };
      defaultStdin = () => null;
      textEncoder2 = new TextEncoder();
      textDecoder2 = new TextDecoder();
      WasiExit = class extends Error {
        constructor(code) {
          super(`tinyc: wasi proc_exit(${code})`);
          this.name = "WasiExit";
          this.exitCode = code;
        }
      };
      WASI_ERRNO = {
        SUCCESS: 0,
        "2BIG": 1,
        ACCES: 2,
        ADDRINUSE: 3,
        ADDRNOTAVAIL: 4,
        AFNOSUPPORT: 5,
        AGAIN: 6,
        ALREADY: 7,
        BADF: 8,
        BADMSG: 9,
        BUSY: 10,
        CANCELED: 11,
        CHILD: 12,
        CONNABORTED: 13,
        CONNREFUSED: 14,
        CONNRESET: 15,
        DEADLK: 16,
        DESTADDRREQ: 17,
        DOM: 18,
        DQUOT: 19,
        EXIST: 20,
        FAULT: 21,
        FBIG: 22,
        HOSTUNREACH: 23,
        IDRM: 24,
        ILSEQ: 25,
        INPROGRESS: 26,
        INTR: 27,
        INVAL: 28,
        IO: 29,
        ISCONN: 30,
        ISDIR: 31,
        LOOP: 32,
        MFILE: 33,
        MLINK: 34,
        MSGSIZE: 35,
        MULTIHOP: 36,
        NAMETOOLONG: 37,
        NETDOWN: 38,
        NETRESET: 39,
        NETUNREACH: 40,
        NFILE: 41,
        NOBUFS: 42,
        NODEV: 43,
        NOENT: 44,
        NOEXEC: 45,
        NOLCK: 46,
        NOLINK: 47,
        NOMEM: 48,
        NOMSG: 49,
        NOPROTOOPT: 50,
        NOSPC: 51,
        NOSYS: 52,
        NOTCONN: 53,
        NOTDIR: 54,
        NOTEMPTY: 55,
        NOTRECOVERABLE: 56,
        NOTSOCK: 57,
        NOTSUP: 58,
        NOTTY: 59,
        NXIO: 60,
        OVERFLOW: 61,
        OWNERDEAD: 62,
        PERM: 63,
        PIPE: 64,
        PROTO: 65,
        PROTONOSUPPORT: 66,
        PROTOTYPE: 67,
        RANGE: 68,
        ROFS: 69,
        SPIPE: 70,
        SRCH: 71,
        STALE: 72,
        TIMEDOUT: 73,
        TXTBSY: 74,
        XDEV: 75,
        NOTCAPABLE: 76
      };
      WASI_RIGHTS_FD_READ = 1n << 1n;
      WASI_RIGHTS_FD_WRITE = 1n << 6n;
      WASI_RIGHTS = {
        FD_DATASYNC: 1n << 0n,
        FD_READ: 1n << 1n,
        FD_SEEK: 1n << 2n,
        FD_FDSTAT_SET_FLAGS: 1n << 3n,
        FD_SYNC: 1n << 4n,
        FD_TELL: 1n << 5n,
        FD_WRITE: 1n << 6n,
        FD_ADVISE: 1n << 7n,
        FD_ALLOCATE: 1n << 8n,
        PATH_CREATE_DIRECTORY: 1n << 9n,
        PATH_CREATE_FILE: 1n << 10n,
        PATH_LINK_SOURCE: 1n << 11n,
        PATH_LINK_TARGET: 1n << 12n,
        PATH_OPEN: 1n << 13n,
        FD_READDIR: 1n << 14n,
        PATH_READLINK: 1n << 15n,
        PATH_RENAME_SOURCE: 1n << 16n,
        PATH_RENAME_TARGET: 1n << 17n,
        PATH_FILESTAT_GET: 1n << 18n,
        PATH_FILESTAT_SET_SIZE: 1n << 19n,
        PATH_FILESTAT_SET_TIMES: 1n << 20n,
        FD_FILESTAT_GET: 1n << 21n,
        FD_FILESTAT_SET_SIZE: 1n << 22n,
        FD_FILESTAT_SET_TIMES: 1n << 23n,
        FD_FDSTAT_SET_RIGHTS: 1n << 24n,
        PATH_REMOVE_DIRECTORY: 1n << 25n,
        PATH_UNLINK_FILE: 1n << 26n,
        POLL_FD_READWRITE: 1n << 27n,
        SOCK_SHUTDOWN: 1n << 28n,
        SOCK_ACCEPT: 1n << 29n
      };
      WASI_FILE_RIGHTS = WASI_RIGHTS.FD_DATASYNC | WASI_RIGHTS.FD_READ | WASI_RIGHTS.FD_SEEK | WASI_RIGHTS.FD_FDSTAT_SET_FLAGS | WASI_RIGHTS.FD_SYNC | WASI_RIGHTS.FD_TELL | WASI_RIGHTS.FD_WRITE | WASI_RIGHTS.FD_ADVISE | WASI_RIGHTS.FD_ALLOCATE | WASI_RIGHTS.FD_FILESTAT_GET | WASI_RIGHTS.FD_FILESTAT_SET_SIZE | WASI_RIGHTS.FD_FILESTAT_SET_TIMES | WASI_RIGHTS.FD_FDSTAT_SET_RIGHTS | WASI_RIGHTS.POLL_FD_READWRITE;
      WASI_DIR_RIGHTS = WASI_RIGHTS.FD_FDSTAT_SET_FLAGS | WASI_RIGHTS.FD_SYNC | WASI_RIGHTS.FD_FILESTAT_GET | WASI_RIGHTS.FD_FDSTAT_SET_RIGHTS | WASI_RIGHTS.FD_READDIR;
      WASI_DIR_RIGHTS_INHERITING = WASI_DIR_RIGHTS | WASI_FILE_RIGHTS | WASI_RIGHTS.PATH_CREATE_DIRECTORY | WASI_RIGHTS.PATH_CREATE_FILE | WASI_RIGHTS.PATH_LINK_SOURCE | WASI_RIGHTS.PATH_LINK_TARGET | WASI_RIGHTS.PATH_OPEN | WASI_RIGHTS.PATH_READLINK | WASI_RIGHTS.PATH_RENAME_SOURCE | WASI_RIGHTS.PATH_RENAME_TARGET | WASI_RIGHTS.PATH_FILESTAT_GET | WASI_RIGHTS.PATH_FILESTAT_SET_SIZE | WASI_RIGHTS.PATH_FILESTAT_SET_TIMES | WASI_RIGHTS.PATH_REMOVE_DIRECTORY | WASI_RIGHTS.PATH_UNLINK_FILE;
      WASI_FILETYPE = {
        UNKNOWN: 0,
        BLOCK_DEVICE: 1,
        CHARACTER_DEVICE: 2,
        DIRECTORY: 3,
        REGULAR_FILE: 4,
        SOCKET_DGRAM: 5,
        SOCKET_STREAM: 6,
        SYMBOLIC_LINK: 7
      };
      globalShimRegistry = /* @__PURE__ */ new Map();
      TinycMissingImportError = class extends TinycError {
        constructor(missing) {
          const list = missing.map((m) => `${m.module}.${m.name}`);
          super(
            `tinyc: wasm module imports are not satisfied: ${list.join(", ")}. Provide them as shims: runWasmModule(bytes, { shims: { name: fn } }), instance.registerShim(name, fn) / instance.registerShims({ ... }), or registerGlobalShim(name, fn); use a "module.name" key for imports outside the default "env" module.`
          );
          this.name = "TinycMissingImportError";
          this.missing = list;
        }
      };
      instanceFileSystems = /* @__PURE__ */ new WeakMap();
      TinycDylinkError = class extends TinycError {
        constructor(message) {
          super(message);
          this.name = "TinycDylinkError";
        }
      };
      RTLD_LAZY = 1;
      RTLD_NOW = 2;
      RTLD_GLOBAL = 4;
      RTLD_LOCAL = 8;
      RTLD_KNOWN = RTLD_LAZY | RTLD_NOW | RTLD_GLOBAL | RTLD_LOCAL;
      SHA256_K = [
        1116352408,
        1899447441,
        3049323471,
        3921009573,
        961987163,
        1508970993,
        2453635748,
        2870763221,
        3624381080,
        310598401,
        607225278,
        1426881987,
        1925078388,
        2162078206,
        2614888103,
        3248222580,
        3835390401,
        4022224774,
        264347078,
        604807628,
        770255983,
        1249150122,
        1555081692,
        1996064986,
        2554220882,
        2821834349,
        2952996808,
        3210313671,
        3336571891,
        3584528711,
        113926993,
        338241895,
        666307205,
        773529912,
        1294757372,
        1396182291,
        1695183700,
        1986661051,
        2177026350,
        2456956037,
        2730485921,
        2820302411,
        3259730800,
        3345764771,
        3516065817,
        3600352804,
        4094571909,
        275423344,
        430227734,
        506948616,
        659060556,
        883997877,
        958139571,
        1322822218,
        1537002063,
        1747873779,
        1955562222,
        2024104815,
        2227730452,
        2361852424,
        2428436474,
        2756734187,
        3204031479,
        3329325298
      ];
      DYLINK_REGISTRY = "__TINYC_DYLINK_REGISTRY__";
      DYLINK0_SUB = { MEM_INFO: 1, NEEDED: 2, EXPORT_INFO: 3, IMPORT_INFO: 4 };
      DEFAULT_SEARCH_DIRS = ["$ORIGIN", "lib", "."];
      SIMD_VARIANT_FILES = /* @__PURE__ */ new Map([]);
      SIMD_PROBE_BYTES = new Uint8Array([
        0,
        97,
        115,
        109,
        1,
        0,
        0,
        0,
        1,
        5,
        1,
        96,
        0,
        1,
        123,
        3,
        2,
        1,
        0,
        7,
        5,
        1,
        1,
        102,
        0,
        0,
        10,
        22,
        1,
        20,
        0,
        253,
        12,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        11
      ]);
      simdProbeCache = null;
      VALTYPE_NAMES = {
        127: "i32",
        126: "i64",
        125: "f32",
        124: "f64",
        123: "v128",
        112: "funcref",
        111: "externref"
      };
      VALTYPE_BYTES = { i32: 127, i64: 126, f32: 125, f64: 124, v128: 123, funcref: 112, externref: 111 };
      DEFAULT_CALL_TYPE = { params: ["i32", "i32", "i32", "i32"], results: ["i32"] };
      NULL_STUB_FN = (() => {
        const bytes = new Uint8Array([
          0,
          97,
          115,
          109,
          1,
          0,
          0,
          0,
          1,
          4,
          1,
          96,
          0,
          0,
          3,
          2,
          1,
          0,
          7,
          5,
          1,
          1,
          116,
          0,
          0,
          10,
          5,
          1,
          3,
          0,
          0,
          11
        ]);
        return new WebAssembly.Instance(new WebAssembly.Module(bytes), {}).exports.t;
      })();
      CB_LOAD_SEQ2 = 0;
      CB_ACKS_DONE2 = 4;
      CB_LOAD_DONE2 = 8;
      CB_TASK_ADDR2 = 12;
      CB_CALL_SEQ2 = 16;
      CB_CALL_TASK_ADDR2 = 20;
      CB_STDIN_ADDR2 = 32;
      CB_STDIN_LEN2 = 36;
      CB_LOAD_FAILED2 = 40;
      TR_ACK2 = 8;
      TR_DETACHED2 = 12;
      DIR_BLOCK_TIDS2 = 8192;
      DIR_BLOCKS2 = 4096;
      PX_STATUS2 = 8;
      PX_NARGS2 = 12;
      PX_RESTYPE2 = 16;
      PX_ARGTYPES2 = 20;
      PX_NAMELEN2 = 36;
      PX_NAME2 = 40;
      PX_ERRLEN2 = 168;
      PX_ERR2 = 172;
      PX_ARGS2 = 688;
      PX_RESULT2 = 816;
      PX_ERR_MAX = 512;
      PX_DONE2 = 2;
      PX_OK = 0;
      PX_ERROR2 = 1;
      REGION_CLASSES2 = 64;
      REGION_TABLE_SIZE2 = 16 + REGION_CLASSES2 * 16;
      REGION_ZERO_MAX2 = 4096;
      ALLOC_LOCK_WORD2 = 520;
      SIM_BLOCKING_SHIMS = /* @__PURE__ */ new Set([
        "pthread_join",
        "pthread_mutex_lock",
        "pthread_mutex_timedlock",
        "pthread_cond_wait",
        "pthread_cond_timedwait",
        "pthread_once",
        "pthread_spin_lock",
        "sched_yield",
        "sem_wait",
        "sem_timedwait",
        "pthread_rwlock_rdlock",
        "pthread_rwlock_wrlock",
        "pthread_rwlock_timedrdlock",
        "pthread_rwlock_timedwrlock",
        "pthread_barrier_wait"
      ]);
      XPORT_ASYNC_SHIMS = /* @__PURE__ */ new Set([
        "tinyc_xport_send",
        "tinyc_xport_recv",
        "tinyc_xport_poll",
        "tinyc_xport_select"
      ]);
      TinycProcess = class {
        constructor(options = {}) {
          this._tinyc = options.tinyc ?? null;
          this._readModule = typeof options.readModule === "function" ? options.readModule : null;
          this._threaded = options.threads === true;
          this._jspi = typeof WebAssembly.promising === "function" && typeof WebAssembly.Suspending === "function";
          this.threadTier = null;
          this._scheduler = null;
          if (this._threaded) {
            const probe = probeRealTier();
            const forced = options.threadTier ?? null;
            if (forced === "real" && !probe.ok) {
              throw new TinycDylinkError(
                `tinyc: cannot create a real-tier threaded process: ${probe.reason}`
              );
            }
            if (forced !== null && forced !== "real" && forced !== "simulated") {
              throw new TinycDylinkError(
                `tinyc: threadTier must be "real" or "simulated", got "${forced}"`
              );
            }
            this.threadTier = forced ?? (probe.ok ? "real" : "simulated");
          }
          this._baseUrl = options.baseUrl ?? null;
          if (this._baseUrl !== null && !/^[a-zA-Z][a-zA-Z0-9+.-]*:/.test(this._baseUrl)) {
            const contextBase = SCRIPT_DIR_HREF2 ?? MODULE_URL2 ?? PAGE_DIR_HREF2;
            if (contextBase) {
              try {
                this._baseUrl = new URL(dirHref(this._baseUrl), contextBase).href;
              } catch {
              }
            }
          }
          this._transport = createTransport(options.transport);
          this._args = (options.args ?? []).map(String);
          this._envOption = options.env ?? null;
          this.memory = this.threadTier === "real" ? new WebAssembly.Memory({ initial: 1, maximum: 65536, shared: true }) : new WebAssembly.Memory({ initial: 1 });
          this.table = new WebAssembly.Table({ element: "anyfunc", initial: 2 });
          this.table.set(1, NULL_STUB_FN);
          this._tableFree = 2;
          this._holder = { memory: this.memory, instance: null };
          this._io = options.io ? normalizeIO(options.io) : null;
          this._byteIO = this._io ? textIOToByteIO(this._io) : createDefaultByteIO();
          this._fileSystem = this._tinyc ? instanceFileSystem(this._tinyc) : void 0;
          this._errnoState = { value: 0, cell: 0 };
          this._hErrnoState = { value: 0, cell: 0 };
          const rawStore = this._fileSystem ?? createMemoryFileSystem();
          const resolvedStore = typeof options.fileSystemResolver === "function" ? options.fileSystemResolver(
            rawStore,
            { baseHref: this._baseUrl ?? void 0 }
          ) : rawStore;
          this._processFileSystem = withProductSysrootView(
            resolvedStore,
            () => this._loadedUnitPaths()
          );
          this._fileLayerFactory = options.fileLayerFactory ?? null;
          this._fileShimsFactory = options.fileShimsFactory ?? null;
          this._wasi = createWasiShim(
            {
              args: this._args,
              env: options.env ?? {},
              stdin: options.stdin,
              fileSystem: this._processFileSystem,
              fileLayerFactory: this._fileLayerFactory
            },
            this._holder,
            this._byteIO
          );
          this._fsWrites = /* @__PURE__ */ new Map();
          this._nextFsWrite = 1;
          const def = createDefaultShims({
            io: this._byteIO,
            holder: this._holder,
            stdin: options.stdin,
            env: options.env ?? {},
            heapBase: 1024,
            memoryAllocator: true,
            processTable: this.table,
            fileSystem: this._processFileSystem,
            fileShimsFactory: this._fileShimsFactory,
            errnoState: this._errnoState,
            hErrnoState: this._hErrnoState
          });
          this._defaultEnv = def.env;
          this._asyncFileVariants = def.asyncFileVariants ?? null;
          this._allocatorState = def.allocatorState;
          this._reserveStatic = def.reserveStatic;
          this._defaultErrno = def.errnoState;
          this._defaultHErrno = def.hErrnoState;
          this._shimsOption = options.shims ?? null;
          this._importsOption = options.imports ?? null;
          this._hostProvidedFns = /* @__PURE__ */ new Map();
          this._regionTableAddr = 0;
          this._modules = /* @__PURE__ */ new Map();
          this._modulesByName = /* @__PURE__ */ new Map();
          this._handles = /* @__PURE__ */ new Map();
          this._nextHandle = 1;
          this._globalSymbols = /* @__PURE__ */ new Map();
          this._got = /* @__PURE__ */ new Map();
          this._stack = null;
          this._stubSlots = /* @__PURE__ */ new Map();
          this._shimSlots = /* @__PURE__ */ new Map();
          this._wrapperSlots = /* @__PURE__ */ new Map();
          this._libraries = /* @__PURE__ */ new Map();
          this._libraryErrors = /* @__PURE__ */ new Map();
          this._loadOrder = [];
          this._main = null;
          this._dlerror = null;
          this._ended = false;
          if (this._threaded) {
            this._writeI32(HDR_TID_COUNTER, 1);
            if (this.threadTier === "simulated") {
              this._scheduler = new Scheduler(this);
              this._scheduler.createMainThread();
              this._pthreadEnv = createSimPthreadShims(this, this._scheduler);
            } else {
              this._pthreadEnv = createCoordinatorPthreadShims();
              this._workerUrlOption = options.workerUrl ?? null;
              this._stdinOption = options.stdin ?? null;
              this._real = {
                workers: /* @__PURE__ */ new Map(),
                // tid -> { worker, recordAddr, alive, isMain }
                mainRun: null,
                // { resolve } while a run is driven
                mainExited: false,
                // main thread pthread_exited
                loadsInFlight: 0,
                loadQueue: [],
                // pending load requests (serialized)
                spawnQueue: [],
                // spawns gated on a load (§5.4)
                nextLoadSeq: 1,
                lastTaskIndex: 0,
                // _loadOrder length at the last task
                callWaiters: /* @__PURE__ */ new Map(),
                // call seq -> { resolve, reject }
                envMap: options.env ?? {},
                nextCallSeq: 1,
                control: 0,
                // control block address (0 until setup)
                keyTableAddr: 0,
                dirAddr: 0
                // thread record directory
              };
              this._slotDesc = /* @__PURE__ */ new Map();
            }
          }
        }
        /** The process's main module record, or null. */
        get mainModule() {
          return this._main;
        }
        /** The transport kind in use: "fetch" or "script". */
        get transportKind() {
          return this._transport.kind;
        }
        // -- memory / table frontiers -------------------------------------
        _ensureMemory(end) {
          const have = this.memory.buffer.byteLength;
          if (have < end) this.memory.grow(Math.ceil((end - have) / 65536));
        }
        _allocTable(n) {
          const base = this._tableFree;
          if (this.table.length < base + n) this.table.grow(base + n - this.table.length);
          this._tableFree = base + n;
          return base;
        }
        _allocTableSlot(fn) {
          const slot = this._allocTable(1);
          this.table.set(slot, fn);
          return slot;
        }
        _reserveForModule(meta, isMain) {
          if (isMain) {
            this._ensureMemory(meta.memSize);
            if (this._allocatorState.heapTop < meta.memSize) {
              this._allocatorState.heapTop = meta.memSize;
            }
            return 0;
          }
          return this._reserveStatic(meta.memSize, meta.memAlign || 16);
        }
        /** The process's dylink stack for foreign (clang) modules:
         *  one region reserved from the static frontier, and the
         *  mutable __stack_pointer global over its top. Created on
         *  first use. The bounds are also what the linker-provided
         *  GOT.mem symbols __stack_low/__stack_high resolve to for
         *  such modules. 1 MiB, the project's default stack size. */
        _dylinkStack() {
          if (!this._stack) {
            const size = 1048576;
            const low = this._reserveStatic(size, 16);
            this._stack = {
              low,
              high: low + size,
              global: new WebAssembly.Global(
                { value: "i32", mutable: true },
                low + size
              )
            };
          }
          return this._stack;
        }
        // -- memory words ---------------------------------------------------
        _readI32(addr) {
          return new DataView(this.memory.buffer).getInt32(addr, true);
        }
        _writeI32(addr, value) {
          new DataView(this.memory.buffer).setInt32(addr, value | 0, true);
        }
        // -- per-(thread, module) state (threads design §3.1, §7.2) ---------
        /** The thread's TLS area for a module, allocated and
         *  initialized (template bytes, zeroed tail) on first use —
         *  the later of thread creation and module load is when the
         *  callers invoke this. Areas come from the thread-region
         *  allocator (§3.1) and return to it when the thread is
         *  reaped. */
        _tlsAreaFor(tid, record) {
          let addr = record.tlsAreas.get(tid);
          if (addr === void 0) {
            addr = this._regionAlloc(record.meta.tlsSize, record.meta.tlsAlign || 4);
            const m = new Uint8Array(this.memory.buffer);
            m.fill(0, addr, addr + record.meta.tlsSize);
            if (record.meta.tlsTemplate) {
              m.set(
                record.meta.tlsTemplate.subarray(
                  0,
                  Math.min(record.meta.tlsTemplate.length, record.meta.tlsSize)
                ),
                addr
              );
            }
            record.tlsAreas.set(tid, addr);
          }
          return addr;
        }
        /** A created thread's stack region for a module (§3.1): the
         *  main thread uses the module's baked span and has no
         *  region. Regions come from the thread-region allocator
         *  and return to it when the thread is reaped. */
        _stackRegionFor(tid, record) {
          let base = record.stackRegions.get(tid);
          if (base === void 0) {
            base = this._regionAlloc(record.meta.stackSize, 16);
            record.stackRegions.set(tid, base);
          }
          return base;
        }
        /** Point every GOT.tls global at the given thread's areas:
         *  (the defining module's area for the thread) + (the
         *  symbol's offset in the definer's span). */
        _refreshGotTls(tid) {
          for (const [key, e] of this._got) {
            if (!key.startsWith("tls:") || !e.definer) continue;
            e.global.value = this._tlsAreaFor(tid, e.definer) + e.offset;
          }
        }
        /** The address a symbol-table entry names for the given
         *  thread: a TLS variable lives in the definer's per-thread
         *  area at its span offset; anything else is its recorded
         *  value. */
        _symbolAddress(entry, tid) {
          if (entry.tls) {
            const area = entry.record.tlsAreas.get(tid);
            return (area ?? 0) + entry.value;
          }
          return entry.value;
        }
        /** The thread id a host-side lookup acts for: the scheduler's
         *  context owner in a threaded process, else the single
         *  thread. */
        _actingTid() {
          return this._scheduler?.contextOwner?.id ?? 1;
        }
        /** Make a thread's execution state current (§4.3): for every
         *  loaded module, swap the instance's stack pointer to the
         *  thread's saved value (capturing the outgoing thread's),
         *  install its TLS base, and refresh the GOT.tls globals. */
        _installThreadContext(thread) {
          const sched = this._scheduler;
          if (!sched || sched.contextOwner === thread) return;
          const prev = sched.contextOwner;
          for (const record of this._loadOrder) {
            const inst = record.instance;
            if (!inst) continue;
            const swap = inst.exports.__tinyc_dylink_swap_sp;
            if (typeof swap === "function") {
              let incoming = thread.savedSp.get(record);
              if (incoming === void 0 && record.stackRegions.has(thread.id)) {
                incoming = record.stackRegions.get(thread.id) + record.meta.stackSize;
              }
              if (incoming !== void 0) {
                const prevSp = swap(incoming);
                if (prev && prev !== thread) prev.savedSp.set(record, prevSp);
              }
            }
            if (record.tlsBaseGlobal) {
              const area = record.tlsAreas.get(thread.id);
              if (area !== void 0) record.tlsBaseGlobal.value = area;
            }
          }
          this._refreshGotTls(thread.id);
          sched.contextOwner = thread;
        }
        /** Allocate a created thread's per-module state and queue it
         *  for the rotation (simulated tier). The thread's entry is
         *  the start routine reached through the process table. */
        _createThread(startSlot, arg, detached) {
          const sched = this._scheduler;
          const id = this._readI32(HDR_TID_COUNTER) + 1;
          this._writeI32(HDR_TID_COUNTER, id);
          const thread = new ThreadRecord(id);
          thread.detached = detached;
          thread.keyValuesAddr = this._regionAlloc(128 * 4, 4);
          for (const record of this._loadOrder) {
            if (record.meta.stackSize !== void 0 && id !== 1) {
              this._stackRegionFor(id, record);
            }
            if (record.meta.tlsSize > 0) this._tlsAreaFor(id, record);
          }
          thread.invoke = () => {
            const fn = this.table.get(startSlot);
            if (typeof fn !== "function") {
              throw new TinycDylinkError(
                `tinyc: pthread_create: table slot ${startSlot} does not hold a function`
              );
            }
            if (this._jspi) return WebAssembly.promising(fn)(arg);
            return Promise.resolve(fn(arg));
          };
          sched.threads.set(id, thread);
          sched.runnable.push(thread);
          sched.kick();
          sched._nudge();
          return id;
        }
        // -- dlerror --------------------------------------------------------
        _setDlerror(message) {
          this._dlerror = String(message);
          const bytes = textEncoder2.encode(this._dlerror.slice(0, 253));
          const m = new Uint8Array(this.memory.buffer);
          m.set(bytes, 256);
          m[256 + bytes.length] = 0;
        }
        _takeDlerrorPtr() {
          if (this._dlerror == null) return 0;
          this._dlerror = null;
          return 256;
        }
        _readCString(ptr, max = 1 << 16) {
          const m = new Uint8Array(this.memory.buffer);
          let end = ptr;
          while (end < m.length && end - ptr < max && m[end] !== 0) end++;
          return textDecoder2.decode(m.slice(ptr, end));
        }
        // -- library resolution (design §13) --------------------------------
        /** The canonical paths of the units this process's loader
         *  has materialized — resolved libraries and loaded module
         *  records. This is the product's own runtime-unit set: the
         *  only /sysroot paths its file space exposes (see
         *  withProductSysrootView). Read live at each file
         *  operation, so a unit joins the set the moment it loads. */
        _loadedUnitPaths() {
          const paths = /* @__PURE__ */ new Set();
          if (this._libraries) {
            for (const p of this._libraries.keys()) paths.add(p);
          }
          if (this._modules) {
            for (const p of this._modules.keys()) paths.add(p);
          }
          return paths;
        }
        /** The session memory cache of retrieved library units whose
         *  write-back into the virtual FS failed: canonical path ->
         *  unit-file envelope text (the exact text the write-back
         *  tried to store; its body was hash-verified at retrieval).
         *  The cache lives on the attached instance — the session
         *  owning the virtual FS — so all of the instance's processes
         *  share it. A standalone process has no virtual FS and never
         *  writes back, so it has no cache either. */
        _libraryMemCache() {
          const t = this._tinyc;
          if (!t) return null;
          return t._libraryMemCache ??= /* @__PURE__ */ new Map();
        }
        /** A library from local sources only — the resolved cache, the
         *  script registry, the attached instance's virtual FS, the
         *  readModule callback, the session memory cache of units
         *  whose write-back failed. A local file that fails its
         *  integrity check counts as absent; the reason is remembered
         *  for error messages. Returns null when nothing usable is
         *  local. */
        _libraryLocal(canonical) {
          const cached = this._libraries.get(canonical);
          if (cached) return cached;
          let lib = null;
          const reg = globalThis[DYLINK_REGISTRY];
          if (reg && reg[canonical] !== void 0) {
            try {
              lib = manifestToLibrary(reg[canonical], canonical);
              lib.manifest = reg[canonical];
            } catch (err) {
              this._libraryErrors.set(canonical, err.message);
            }
          }
          if (!lib && this._tinyc?.fs.hasFile(canonical)) {
            let bytes = null;
            try {
              bytes = this._tinyc.fs.readFile(canonical);
            } catch {
              bytes = null;
            }
            if (bytes) {
              try {
                lib = libraryFromAnyBytes(canonical, bytes);
              } catch (err) {
                this._libraryErrors.set(canonical, err.message);
              }
            }
          }
          if (!lib && this._tinyc) {
            let bytes = null;
            try {
              bytes = this._tinyc._exportFileRaw(canonical);
            } catch {
              bytes = null;
            }
            if (bytes) {
              try {
                lib = libraryFromAnyBytes(canonical, bytes);
              } catch (err) {
                this._libraryErrors.set(canonical, err.message);
              }
            }
          }
          if (!lib && this._readModule) {
            const bytes = this._readModule(canonical);
            if (bytes) {
              try {
                lib = libraryFromAnyBytes(canonical, bytes);
              } catch (err) {
                this._libraryErrors.set(canonical, err.message);
              }
            }
          }
          if (!lib) {
            const memCache = this._libraryMemCache();
            const text = memCache?.get(canonical);
            if (text !== void 0) {
              try {
                lib = libraryFromAnyBytes(canonical, textEncoder2.encode(text));
              } catch (err) {
                this._libraryErrors.set(canonical, err.message);
              }
              if (lib && this._tinyc) {
                try {
                  this._tinyc.fs.addFileSync(canonical, text);
                  memCache.delete(canonical);
                } catch {
                }
              }
            }
          }
          if (lib) {
            this._libraries.set(canonical, lib);
            this._libraryErrors.delete(canonical);
          }
          return lib;
        }
        /** The search scope of one module's needed entries: its own
         *  manifest's search_dirs, with $ORIGIN at its own directory.
         *  Each module's recorded names resolve through its own list
         *  (the DT_RUNPATH rule: the list applies to the carrying
         *  module's direct dependencies). */
        _neededScope(lib, canonical) {
          const dir = vfsDirname(canonical);
          return { searchDirs: lib.meta.searchDirs, originDir: dir, pathBase: dir };
        }
        /** The process's dlopen search scope: the main module's
         *  manifest search_dirs, with $ORIGIN at the main module's
         *  directory — a process's library search range follows its
         *  main module, whoever calls dlopen (a guest module, the
         *  host, a worker request). Before a main module exists the
         *  default list applies and $ORIGIN has no referent, so it
         *  contributes no candidate. (dlopen entries reject path
         *  spellings by name before resolving; a path spelling that
         *  still reaches resolution through this scope keeps its
         *  historical base, '/sysroot'.) */
        _processSearch() {
          const main = this._main;
          return {
            searchDirs: main?.meta.searchDirs,
            originDir: main ? vfsDirname(main.canonical) : null,
            pathBase: "/sysroot"
          };
        }
        /** Resolve a library name against local sources, through
         *  the given search scope. Returns the winning candidate's
         *  canonical path, or null when no candidate is local.
         *
         *  The one resolution rule, shared by needed entries and
         *  dlopen: the candidate name forms (libraryNameForms) are
         *  tried in order, and each form is looked up in two sources
         *  in order — first among the modules already loaded into
         *  this process, by file name (a module is registered under
         *  the file name of the unit it was loaded from, wherever
         *  that unit lives: see _registerModuleName), then on disk
         *  through the scope's search directories in order. The
         *  first hit wins, so an earlier name form found loaded
         *  beats a later form found on disk, and within one form a
         *  loaded module beats the disk. One refinement: a form
         *  naming a unit with a SIMD variant (SIMD_VARIANT_FILES)
         *  tries the variant file first, within the same form, when
         *  the engine supports v128 — the load-time rung of the
         *  acceleration ladder, shared by needed entries and
         *  dlopen alike. A spelling containing '/'
         *  is an old-format needed entry, not a name: it resolves
         *  to its single historical location (see
         *  libraryCandidates). */
        _resolveLibraryLocal(name, scope) {
          if (name.includes("/")) {
            const candidate = canonicalModulePath(name, scope.pathBase ?? "/sysroot");
            return this._libraryLocal(candidate) ? candidate : null;
          }
          const dirs = searchDirsResolved(scope.searchDirs, scope.originDir);
          for (const form of libraryNameForms(name)) {
            const variant = simdVariantFile(form);
            if (variant !== null) {
              const loadedV = this._modulesByName.get(variant);
              if (loadedV) return loadedV.canonical;
              for (const dir of dirs) {
                const candidate = normalizeVfsPath(`${dir}/${variant}`);
                if (this._libraryLocal(candidate)) return candidate;
              }
            }
            const loaded = this._modulesByName.get(form);
            if (loaded) return loaded.canonical;
            for (const dir of dirs) {
              const candidate = normalizeVfsPath(`${dir}/${form}`);
              if (this._libraryLocal(candidate)) return candidate;
            }
          }
          return null;
        }
        /** Resolve a library name, retrieving through the transport
         *  when nothing is local: the local rule runs first, in
         *  full; only when it misses everywhere are candidates
         *  retrieved, in the same candidate order — a retrieval is
         *  requested under the same relative layout (the candidate's
         *  path below the root, appended to the base URL, by
         *  _libraryFetched). Returns the winning canonical path;
         *  throws naming every location tried when none yields the
         *  library. */
        async _resolveLibraryFetched(name, scope) {
          const local = this._resolveLibraryLocal(name, scope);
          if (local !== null) return local;
          const base = libraryCandidates(
            name,
            scope.searchDirs,
            scope.originDir,
            scope.pathBase
          );
          const candidates = [];
          for (const candidate of base) {
            const baseName = candidate.slice(candidate.lastIndexOf("/") + 1);
            const variant = simdVariantFile(baseName);
            if (variant !== null) {
              const sibling = candidate.slice(0, candidate.lastIndexOf("/") + 1) + variant;
              if (!candidates.includes(sibling)) candidates.push(sibling);
            }
            if (!candidates.includes(candidate)) candidates.push(candidate);
          }
          let lastError = null;
          let invalidError = null;
          for (const candidate of candidates) {
            try {
              await this._libraryFetched(candidate);
              return candidate;
            } catch (err) {
              if (this._libraryErrors.has(candidate)) invalidError ??= err;
              else lastError = err;
            }
          }
          const chosen = invalidError ?? lastError;
          throw new TinycDylinkError(
            `tinyc: cannot find library "${name}" (searched: ${candidates.join(", ")})` + (chosen ? `: ${chosen.message}` : "")
          );
        }
        /** Resolve a dlopen-style library name through the process
         *  search scope, retrieving where needed, and prefetch its
         *  whole needed closure. Returns the canonical path. */
        async _prefetchByName(name) {
          const canonical = await this._resolveLibraryFetched(name, this._processSearch());
          await this._prefetchClosure(canonical);
          return canonical;
        }
        /** Whether a library and its whole needed closure are
         *  available from local sources — the guest dlopen fast path
         *  in a threaded process (§9.1). */
        _closureLocal(canonical, seen = /* @__PURE__ */ new Set()) {
          if (seen.has(canonical)) return true;
          seen.add(canonical);
          const lib = this._libraryLocal(canonical);
          if (!lib) return false;
          const scope = this._neededScope(lib, canonical);
          return lib.meta.needed.every((n) => {
            const dep = this._resolveLibraryLocal(n, scope);
            return dep !== null && this._closureLocal(dep, seen);
          });
        }
        /** A library, retrieving its manifest through the transport when
         *  no usable copy is local; a retrieval is written back into the
         *  virtual FS, best-effort — a failed write-back leaves the unit
         *  in the session memory cache instead (see _libraryLocal). */
        async _libraryFetched(canonical) {
          const local = this._libraryLocal(canonical);
          if (local) return local;
          const origin = canonical.startsWith("/sysroot/") ? canonical.slice("/sysroot/".length) : canonical.replace(/^\//, "");
          const url = assetUrl(origin, this._baseUrl ?? void 0);
          let manifest;
          try {
            manifest = await this._transport.retrieveManifest(url, canonical);
          } catch (err) {
            const why = this._libraryErrors.get(canonical);
            if (why) {
              throw new TinycDylinkError(`${err.message} (the local copy is unusable: ${why})`);
            }
            throw err;
          }
          const lib = manifestToLibrary(manifest, canonical);
          lib.manifest = manifest;
          this._libraries.set(canonical, lib);
          this._libraryErrors.delete(canonical);
          if (this._tinyc) {
            const text = manifestEnvelopeText(canonical, manifest);
            try {
              this._tinyc.fs.addFileSync(canonical, text);
              this._libraryMemCache()?.delete(canonical);
            } catch {
              this._libraryMemCache()?.set(canonical, text);
            }
          }
          return lib;
        }
        /** Resolve the whole needed closure of a root library through
         *  _libraryFetched, so the synchronous load below never waits.
         *  Each needed name resolves through its declaring module's
         *  search directories (see _resolveLibraryFetched). */
        async _prefetchClosure(rootCanonical) {
          const seen = /* @__PURE__ */ new Set();
          const walk = async (canonical) => {
            if (seen.has(canonical)) return;
            seen.add(canonical);
            const lib = await this._libraryFetched(canonical);
            const scope = this._neededScope(lib, canonical);
            for (const need of lib.meta.needed) {
              await walk(await this._resolveLibraryFetched(need, scope));
            }
          };
          await walk(rootCanonical);
        }
        // -- symbols --------------------------------------------------------
        _gotEntry(kind, name) {
          const key = `${kind}:${name}`;
          let e = this._got.get(key);
          if (!e) {
            e = {
              global: new WebAssembly.Global({ value: "i32", mutable: true }, 0),
              filled: false,
              definer: null
            };
            if (kind === "func") e.global.value = this._stubSlot(name);
            this._got.set(key, e);
          }
          return e;
        }
        /** A table slot holding a wasm wrapper of a JS function (the
         *  table accepts only wasm functions), typed for the calls the
         *  process's modules make through it. */
        _jsFunctionSlot(fn, type) {
          const typeKey = `${type.params.join(",")}->${type.results.join(",")}`;
          let byType = this._wrapperSlots.get(fn);
          if (!byType) {
            byType = /* @__PURE__ */ new Map();
            this._wrapperSlots.set(fn, byType);
          }
          let slot = byType.get(typeKey);
          if (slot === void 0) {
            slot = this._allocTableSlot(makeWrapperFunction(fn, type));
            byType.set(typeKey, slot);
          }
          return slot;
        }
        _stubSlot(name) {
          let slot = this._stubSlots.get(name);
          if (slot === void 0) {
            const trap = () => {
              throw new Error(`tinyc: call to unresolved function "${name}"`);
            };
            slot = this._jsFunctionSlot(trap, DEFAULT_CALL_TYPE);
            this._stubSlots.set(name, slot);
            if (this._slotDesc) {
              this._slotDesc.set(slot, {
                kind: "stub",
                name,
                params: [...DEFAULT_CALL_TYPE.params],
                results: [...DEFAULT_CALL_TYPE.results]
              });
            }
          }
          return slot;
        }
        _shimSlot(name, fn, requester = null, isHost = false) {
          let slot = this._shimSlots.get(name);
          if (slot === void 0) {
            let type = requester?.importTypes?.get(`env.${name}`) ?? null;
            if (!type) {
              for (const rec of this._modules.values()) {
                type = rec.importTypes?.get(`env.${name}`) ?? null;
                if (type) break;
              }
            }
            const t = type ?? DEFAULT_CALL_TYPE;
            slot = this._jsFunctionSlot(fn, t);
            this._shimSlots.set(name, slot);
            if (this._slotDesc) {
              this._slotDesc.set(slot, {
                kind: isHost ? "host" : "shim",
                name,
                params: [...t.params],
                results: [...t.results]
              });
            }
          }
          return slot;
        }
        /** Fill a GOT entry from a definition, first-wins: an entry that
         *  already holds a definition keeps it. */
        _fillGot(kind, name, value, definer) {
          const e = this._gotEntry(kind, name);
          if (!e.filled) {
            e.global.value = value;
            e.filled = true;
            e.definer = definer;
          }
        }
        _registerGlobals(record) {
          for (const [name, e] of record.exports) {
            if (!this._globalSymbols.has(name)) {
              this._globalSymbols.set(name, {
                kind: e.kind,
                value: e.value,
                record,
                tls: e.tls ? 1 : 0
              });
            }
          }
          record.global = true;
        }
        _withdrawGlobals(record) {
          for (const [name, e] of this._globalSymbols) {
            if (e.record === record) this._globalSymbols.delete(name);
          }
          for (const [name, e] of record.exports) {
            const entry = this._got.get(
              `${e.tls ? "tls" : e.kind === 0 ? "func" : "mem"}:${name}`
            );
            if (entry && entry.definer === record) {
              entry.global.value = e.kind === 0 && !e.tls ? this._stubSlot(name) : 0;
              entry.filled = false;
              entry.definer = null;
            }
          }
          record.global = false;
        }
        /** Modules a requester has opened and not yet closed. */
        _openedBy(requester) {
          const out = [];
          for (const rec of this._modules.values()) {
            if ((rec.handleHolders.get(requester) ?? 0) > 0) out.push(rec);
          }
          return out;
        }
        /** A record's visibility closure (design §9.4): itself, its
         *  needed closure transitively, and — for a module loaded by a
         *  runtime dlopen — its requester's exports, the requester's
         *  closure and the modules the requester has open. */
        _closureRecords(record) {
          const out = [];
          const seen = /* @__PURE__ */ new Set();
          const visit = (rec) => {
            if (!rec || seen.has(rec)) return;
            seen.add(rec);
            out.push(rec);
            for (const dep of rec.neededRecords) visit(dep);
            if (rec.scopeFrom) {
              visit(rec.scopeFrom);
              for (const dep of this._openedBy(rec.scopeFrom)) visit(dep);
            }
          };
          visit(record);
          return out;
        }
        _lookupClosure(name, record, includeSelf) {
          const records = this._closureRecords(record);
          for (const rec of records) {
            if (!includeSelf && rec === record) continue;
            const e = rec.exports.get(name);
            if (e) return { record: rec, entry: e };
          }
          return null;
        }
        /** The callable for a function symbol provided by a module:
         *  the exported function itself when the definer is
         *  instantiated, a call-time forwarding stub while it is still
         *  in flight (a dependency cycle). */
        _functionValue(record, name, requester) {
          const fn = record.instance?.exports?.[name];
          if (typeof fn === "function") return fn;
          return (...args) => {
            const f = record.instance?.exports?.[name];
            if (typeof f !== "function") {
              throw new Error(
                `tinyc: call to "${name}" of "${record.canonical}", which is not instantiated yet (imported by "${requester.canonical}")`
              );
            }
            return f(...args);
          };
        }
        // -- import assembly --------------------------------------------------
        _buildImports(record, wasmModule) {
          const imports = {};
          const provided = /* @__PURE__ */ new Map();
          const put = (m, n, v) => {
            (imports[m] ??= {})[n] = v;
            provided.set(`${m}.${n}`, v);
          };
          for (const [name, fn] of Object.entries(this._wasi)) {
            put("wasi_snapshot_preview1", name, fn);
          }
          if (this._scheduler && this._jspi && this._wasi.pathOpenAsync) {
            put(
              "wasi_snapshot_preview1",
              "path_open",
              new WebAssembly.Suspending(this._wasi.pathOpenAsync)
            );
          }
          if (this._pthreadEnv && typeof this._pthreadEnv.sched_yield === "function") {
            put(
              "wasi_snapshot_preview1",
              "sched_yield",
              SIM_BLOCKING_SHIMS.has("sched_yield") && this._scheduler && this._jspi ? new WebAssembly.Suspending(this._pthreadEnv.sched_yield) : this._pthreadEnv.sched_yield
            );
          }
          for (const [name, fn] of Object.entries(this._defaultEnv)) {
            const fopenAsync = name === "fopen" ? this._asyncFileVariants?.fopen : void 0;
            put("env", name, this._scheduler && this._jspi && (XPORT_ASYNC_SHIMS.has(name) || fopenAsync) ? new WebAssembly.Suspending(fopenAsync ?? fn) : fn);
          }
          const dl = this._dlfcnFor(record);
          for (const [name, fn] of Object.entries(dl)) {
            if (name === "dlopen" && this._scheduler && this._jspi) {
              put("env", name, new WebAssembly.Suspending(fn));
            } else {
              put("env", name, fn);
            }
          }
          if (this._pthreadEnv) {
            for (const [name, fn] of Object.entries(this._pthreadEnv)) {
              put("env", name, SIM_BLOCKING_SHIMS.has(name) && this._scheduler && this._jspi ? new WebAssembly.Suspending(fn) : fn);
            }
          }
          const ctx = createShimContext(this._holder, this._byteIO);
          const hostFns = /* @__PURE__ */ new Map();
          for (const layer of [globalShimRegistry, this._tinyc?._shims, this._shimsOption]) {
            if (!layer) continue;
            for (const [key, fn] of shimEntriesOf(layer)) {
              const { module: mn, name } = splitShimKey(key);
              const bound = (...a) => fn(ctx, ...a);
              put(mn, name, bound);
              hostFns.set(`${mn}.${name}`, bound);
            }
          }
          for (const [mn, fns] of Object.entries(this._importsOption ?? {})) {
            for (const [name, v] of Object.entries(fns)) {
              put(mn, name, v);
              if (typeof v === "function") hostFns.set(`${mn}.${name}`, v);
              else hostFns.delete(`${mn}.${name}`);
            }
          }
          this._hostProvidedFns = hostFns;
          put("env", "memory", this.memory);
          put("env", "__indirect_function_table", this.table);
          put(
            "env",
            "__memory_base",
            new WebAssembly.Global({ value: "i32", mutable: false }, record.memoryBase)
          );
          put(
            "env",
            "__table_base",
            new WebAssembly.Global({ value: "i32", mutable: false }, record.tableBase)
          );
          const moduleImports = WebAssembly.Module.imports(wasmModule);
          if (moduleImports.some((i) => i.module === "env" && i.name === "__stack_pointer" && i.kind === "global")) {
            put("env", "__stack_pointer", this._dylinkStack().global);
          }
          if (moduleImports.some((i) => i.module === "env" && i.name === "__tls_base" && i.kind === "global")) {
            const g = new WebAssembly.Global(
              { value: "i32", mutable: true },
              record.meta.tlsSize > 0 ? this._tlsAreaFor(this._actingTid(), record) : 0
            );
            record.tlsBaseGlobal = g;
            put("env", "__tls_base", g);
          }
          const unresolvedFunctions = [];
          const unresolvedGotMem = [];
          const unresolvedGotTls = [];
          const unresolvedOther = [];
          for (const imp of moduleImports) {
            const key = `${imp.module}.${imp.name}`;
            if (imp.kind === "global" && (imp.module === "GOT.func" || imp.module === "GOT.mem" || imp.module === "GOT.tls")) {
              const kind = imp.module === "GOT.func" ? "func" : imp.module === "GOT.mem" ? "mem" : "tls";
              const entry = this._gotEntry(kind, imp.name);
              if (!entry.filled) {
                if (kind === "tls") {
                  const hit = this._resolveGotTls(imp.name, record);
                  if (hit) this._fillGotTls(imp.name, hit.definer, hit.offset);
                  else unresolvedGotTls.push(imp.name);
                } else {
                  const hit = this._resolveGot(kind, imp.name, record, provided, hostFns);
                  if (hit) this._fillGot(kind, imp.name, hit.value, hit.definer);
                  else if (kind === "mem") unresolvedGotMem.push(imp.name);
                }
              }
              put(imp.module, imp.name, entry.global);
              continue;
            }
            if (provided.has(key)) continue;
            if (imp.kind === "function") {
              const g = this._globalSymbols.get(imp.name);
              if (g && g.kind === 0) {
                put(imp.module, imp.name, this._functionValue(g.record, imp.name, record));
                continue;
              }
              const hit = this._lookupClosure(imp.name, record, false);
              if (hit && hit.entry.kind === 0) {
                put(imp.module, imp.name, this._functionValue(hit.record, imp.name, record));
                continue;
              }
              const ownEntry = record.exports.get(imp.name);
              if (ownEntry && ownEntry.kind === 0 && record.meta.exports.some(
                (e) => e.name === imp.name && e.origin === "js"
              )) {
                put(imp.module, imp.name, this._functionValue(record, imp.name, record));
                continue;
              }
              unresolvedFunctions.push(imp.name);
              (imports[imp.module] ??= {})[imp.name] = () => {
                throw new Error(
                  `tinyc: call to unresolved function "${imp.name}" imported by "${record.canonical}"`
                );
              };
              continue;
            }
            unresolvedOther.push(key);
          }
          const unresolvedDataGotFunc = [];
          for (const name of record.meta.dataGotFunc ?? []) {
            const entry = this._got.get(`func:${name}`);
            if (!entry || !entry.filled) unresolvedDataGotFunc.push(name);
          }
          return {
            imports,
            unresolvedFunctions,
            unresolvedGotMem,
            unresolvedOther,
            unresolvedDataGotFunc,
            unresolvedGotTls
          };
        }
        /** A GOT value for a not-yet-filled entry, in the §5 order:
         *  shim layer (functions only), global table, requester closure. */
        _resolveGot(kind, name, record, provided, hostFns) {
          const wantKind = kind === "func" ? 0 : 1;
          if (kind === "func") {
            const shim = provided.get(`env.${name}`);
            if (typeof shim === "function") {
              return {
                value: this._shimSlot(
                  name,
                  shim,
                  record,
                  hostFns?.has(`env.${name}`) ?? false
                ),
                definer: "shim"
              };
            }
          }
          const g = this._globalSymbols.get(name);
          if (g && g.kind === wantKind) return { value: g.value, definer: g.record };
          const hit = this._lookupClosure(name, record, false);
          if (hit && hit.entry.kind === wantKind) {
            return { value: hit.entry.value, definer: hit.record };
          }
          return null;
        }
        // -- the load procedure (design §9) -----------------------------------
        /** Load the sysroot's runtime library unit — the wasm form
         *  of the libtcc1 archive native targets link into every
         *  product — ahead of a module load, in the global scope.
         *  The compiler emits calls to its helpers for long long
         *  division and remainder, variable-count 64-bit shifts and
         *  the __builtin_* fallbacks; with the unit resident, ordinary
         *  code using them resolves like any library call.  A sysroot
         *  without the unit (an older staging) leaves those names to
         *  fail as unresolved, as they did before the unit existed. */
        _loadLibtcc1() {
          const canonical = "/sysroot/lib/libtcc1.tinyc.js";
          if (this._modules.has(canonical)) return;
          if (!this._libraryLocal(canonical)) return;
          this._loadModule(canonical, { flags: RTLD_GLOBAL });
        }
        /** Load a clang side module (see clangLibraryFromBytes for
         *  the form). The reference accounting is _loadModule's; the
         *  procedure is the form's own:
         *   - the needed walk runs first: this form carries no
         *     pre-instantiation export table to bind a dependency
         *     cycle against, so a cycle's data back edge fails by
         *     name in the dependent's own load, and a function back
         *     edge binds the call-time forwarding stub;
         *   - imports assemble through the same _buildImports as a
         *     unit's, plus the linker-provided stack bounds — then,
         *     unlike a unit load (which defers function resolution
         *     under RTLD_LAZY), every import the module declares
         *     must reconcile here: the import list is the module's
         *     whole contract with the host, and an unprovided name
         *     fails the load naming it, with no half-built instance;
         *   - exports register from the instance: a data export's
         *     global holds its offset in the module's own region, so
         *     its address is memoryBase + value; a function export's
         *     slot is the one its element segments gave it in the
         *     module's table span, or a fresh slot the loader assigns;
         *   - initialization is the form's own entry points:
         *     __wasm_apply_data_relocs when exported, then
         *     _initialize, or __wasm_call_ctors when there is no
         *     _initialize.
         *  A real-tier threaded process refuses the form by name:
         *  the tier's replica protocol is built on the unit
         *  revision's per-module stack metadata, which a foreign
         *  module does not carry. The simulated tier instantiates in
         *  this context, like an unthreaded process, and accepts it. */
        _loadClangModule(canonical, opts) {
          const flags = opts.flags ?? RTLD_LOCAL;
          const requester = opts.requester ?? null;
          const holderKey = opts.holderKey ?? null;
          const lib = opts.lib;
          const meta = lib.meta;
          if (this.threadTier === "real") {
            throw new TinycDylinkError(
              `tinyc: cannot load "${canonical}" into a real-tier threaded process: a clang/wasi side module carries no per-thread stack metadata (threads design \xA73.3)`
            );
          }
          const record = {
            canonical,
            meta,
            lib,
            handle: this._nextHandle++,
            state: "loading",
            memoryBase: 0,
            tableBase: 0,
            instance: null,
            wasmModule: null,
            exports: /* @__PURE__ */ new Map(),
            neededRecords: [],
            handleHolders: /* @__PURE__ */ new Map(),
            scopeFrom: opts.runtimeEdge ? requester : null,
            refcount: 1,
            global: false,
            isMain: Boolean(opts.isMain),
            tlsAreas: /* @__PURE__ */ new Map(),
            stackRegions: /* @__PURE__ */ new Map(),
            tlsBaseGlobal: null,
            clang: true
          };
          if (holderKey !== null) record.handleHolders.set(holderKey, 1);
          this._modules.set(canonical, record);
          this._handles.set(record.handle, record);
          this._registerModuleName(record);
          try {
            const wasmModule = lib.wasmModule ?? new WebAssembly.Module(lib.bodyBytes);
            record.wasmModule = wasmModule;
            record.bodyBytes = lib.bodyBytes;
            record.importTypes = parseImportTypes(lib.bodyBytes);
            const childFlags = flags & RTLD_NOW ? RTLD_NOW : RTLD_LAZY;
            const scope = this._neededScope(lib, canonical);
            for (const need of meta.needed) {
              const depCanonical = this._resolveLibraryLocal(need, scope);
              if (depCanonical === null) {
                const searched = libraryCandidates(
                  need,
                  scope.searchDirs,
                  scope.originDir,
                  scope.pathBase
                );
                for (const cand of searched) {
                  const why = this._libraryErrors.get(cand);
                  if (why) {
                    throw new TinycDylinkError(
                      `tinyc: cannot load "${canonical}": its needed library "${need}" is present at ${cand} but invalid: ${why}`
                    );
                  }
                }
                throw new TinycDylinkError(
                  `tinyc: cannot load "${canonical}": its needed library "${need}" is not present locally (searched: ${searched.join(", ")}; a host loadModule call retrieves libraries from the base URL first)`
                );
              }
              const dep = this._loadModule(depCanonical, {
                flags: childFlags,
                requester: record
              });
              record.neededRecords.push(dep);
            }
            record.memoryBase = this._reserveForModule(meta, false);
            record.tableBase = this._allocTable(meta.tableSize);
            const moduleImports = WebAssembly.Module.imports(wasmModule);
            if (moduleImports.some((i) => i.module === "env" && i.name === "__stack_pointer" || i.module === "GOT.mem" && (i.name === "__stack_low" || i.name === "__stack_high"))) {
              const stack = this._dylinkStack();
              this._fillGot("mem", "__stack_low", stack.low, "host");
              this._fillGot("mem", "__stack_high", stack.high, "host");
            }
            const missingWasi = [];
            for (const imp of moduleImports) {
              if (imp.module === "wasi_snapshot_preview1" && imp.kind === "function" && !(imp.name in this._wasi)) {
                missingWasi.push(`wasi_snapshot_preview1.${imp.name}`);
              }
            }
            const selfFuncs = /* @__PURE__ */ new Set();
            const selfMems = /* @__PURE__ */ new Set();
            for (const exp of WebAssembly.Module.exports(wasmModule)) {
              if (exp.kind === "function") selfFuncs.add(exp.name);
              else if (exp.kind === "global") selfMems.add(exp.name);
            }
            const {
              imports,
              unresolvedFunctions,
              unresolvedGotMem,
              unresolvedOther,
              unresolvedDataGotFunc,
              unresolvedGotTls
            } = this._buildImports(record, wasmModule);
            const problems = [];
            const quoted = (ns) => ns.map((n) => `"${n}"`).join(", ");
            if (missingWasi.length > 0) {
              problems.push(`unprovided WASI import(s) ${missingWasi.join(", ")}`);
            }
            if (unresolvedFunctions.length > 0) {
              problems.push(`unresolved function(s) ${quoted(unresolvedFunctions)}`);
            }
            const unfilledGotMem = unresolvedGotMem.filter((n) => !selfMems.has(n));
            if (unfilledGotMem.length > 0) {
              problems.push(
                `unresolved variable(s) ${quoted(unfilledGotMem)} (GOT.mem references bind eagerly)`
              );
            }
            const unfilledGotFunc = [];
            for (const imp of moduleImports) {
              if (imp.module !== "GOT.func" || imp.kind !== "global") continue;
              const entry = this._got.get(`func:${imp.name}`);
              if ((!entry || !entry.filled) && !selfFuncs.has(imp.name)) {
                unfilledGotFunc.push(imp.name);
              }
            }
            if (unfilledGotFunc.length > 0) {
              problems.push(
                `unresolved function(s) ${quoted(unfilledGotFunc)} (GOT.func references bind eagerly)`
              );
            }
            if (unresolvedGotTls.length > 0) {
              problems.push(
                `unresolved TLS variable(s) ${quoted(unresolvedGotTls)} (GOT.tls references bind eagerly)`
              );
            }
            if (unresolvedDataGotFunc.length > 0) {
              problems.push(
                `unresolved function(s) ${quoted(unresolvedDataGotFunc)} (GOT.func references from static data bind eagerly)`
              );
            }
            if (unresolvedOther.length > 0) {
              problems.push(`unsupported import(s) ${unresolvedOther.join(", ")}`);
            }
            if (problems.length > 0) {
              throw new TinycDylinkError(
                `tinyc: cannot load "${canonical}": ${problems.join("; ")}`
              );
            }
            let instance;
            try {
              instance = new WebAssembly.Instance(wasmModule, imports);
            } catch (err) {
              throw new TinycDylinkError(
                `tinyc: cannot instantiate "${canonical}": ${err.message}`
              );
            }
            record.instance = instance;
            for (const exp of WebAssembly.Module.exports(wasmModule)) {
              if (exp.kind === "function") {
                const fn = instance.exports[exp.name];
                if (typeof fn !== "function") continue;
                let slot = -1;
                for (let s = record.tableBase; s < record.tableBase + meta.tableSize; s++) {
                  if (this.table.get(s) === fn) {
                    slot = s;
                    break;
                  }
                }
                if (slot < 0) slot = this._allocTableSlot(fn);
                record.exports.set(exp.name, { kind: 0, value: slot, tls: 0 });
                this._fillGot("func", exp.name, slot, record);
              } else if (exp.kind === "global") {
                const g = instance.exports[exp.name];
                if (!g || typeof g.value !== "number") continue;
                const value = record.memoryBase + g.value;
                record.exports.set(exp.name, { kind: 1, value, tls: 0 });
                this._fillGot("mem", exp.name, value, record);
              }
            }
            if (flags & RTLD_GLOBAL || record.isMain) {
              this._registerGlobals(record);
            }
            record.state = "initializing";
            try {
              if (typeof instance.exports.__wasm_apply_data_relocs === "function") {
                instance.exports.__wasm_apply_data_relocs();
              }
              if (typeof instance.exports._initialize === "function") {
                instance.exports._initialize();
              } else if (typeof instance.exports.__wasm_call_ctors === "function") {
                instance.exports.__wasm_call_ctors();
              }
            } catch (err) {
              throw new TinycDylinkError(
                `tinyc: initialization of "${canonical}" trapped: ${err.message}`
              );
            }
            record.state = "loaded";
            this._loadOrder.push(record);
            this._afterModuleLoaded(record);
            return record;
          } catch (err) {
            this._rollbackLoad(record);
            throw err;
          }
        }
        /** Load (or re-reference) a module by canonical path.
         *  opts: { flags, requester, runtimeEdge, hostEdge, isMain, lib }.
         *  Reference accounting: the call itself is one reference — a
         *  needed edge, a dlopen handle reference, or the process's main
         *  reference. Throws TinycDylinkError on failure, with the
         *  partial load rolled back. */
        _loadModule(canonical, opts = {}) {
          const flags = opts.flags ?? RTLD_LOCAL;
          const requester = opts.requester ?? null;
          const holderKey = opts.runtimeEdge || opts.hostEdge ? requester ?? "host" : null;
          const existing = this._modules.get(canonical);
          if (existing) {
            existing.refcount++;
            if (holderKey !== null) {
              existing.handleHolders.set(
                holderKey,
                (existing.handleHolders.get(holderKey) ?? 0) + 1
              );
            }
            if (flags & RTLD_GLOBAL && !existing.global) {
              this._registerGlobals(existing);
            }
            return existing;
          }
          if (this._ended) {
            throw new TinycDylinkError("tinyc: the process has ended");
          }
          if (canonical !== "/sysroot/lib/libtcc1.tinyc.js") {
            this._loadLibtcc1();
          }
          const lib = opts.lib ?? this._libraryLocal(canonical);
          if (lib && !this._libraries.has(canonical)) {
            this._libraries.set(canonical, lib);
          }
          if (!lib) {
            const why = this._libraryErrors.get(canonical);
            throw new TinycDylinkError(why ? `tinyc: cannot load "${canonical}": ${why}` : `tinyc: cannot load "${canonical}": not present locally (a host loadModule call retrieves it from the base URL first)`);
          }
          const meta = lib.meta;
          if (opts.isMain && !meta.exe) {
            throw new TinycDylinkError(
              `tinyc: cannot run "${canonical}" as a program: the module is a pure library (linked -shared without -rdynamic), so its recorded identity does not allow being entered as an executable \u2014 load it as a library, or link it -rdynamic so it carries both attributes`
            );
          }
          if (!opts.isMain && !meta.dll) {
            throw new TinycDylinkError(
              `tinyc: cannot load "${canonical}" as a library: the module is a pure executable (linked without -rdynamic), so its recorded identity does not allow being loaded as a library \u2014 run it as a program, or link it -rdynamic so it carries both attributes`
            );
          }
          if (lib.clang) {
            return this._loadClangModule(
              canonical,
              { ...opts, lib, flags, requester, holderKey }
            );
          }
          if (this._threaded && meta.kind !== "js" && meta.stackSize === void 0) {
            throw new TinycDylinkError(
              `tinyc: cannot load "${canonical}" into a threaded process: the module's metadata carries no stack_size; it predates the threaded module revision (threads design \xA73.3)`
            );
          }
          const record = {
            canonical,
            meta,
            lib,
            handle: this._nextHandle++,
            state: "loading",
            memoryBase: 0,
            tableBase: 0,
            instance: null,
            wasmModule: null,
            exports: /* @__PURE__ */ new Map(),
            neededRecords: [],
            handleHolders: /* @__PURE__ */ new Map(),
            scopeFrom: opts.runtimeEdge ? requester : null,
            refcount: 1,
            global: false,
            isMain: Boolean(opts.isMain),
            tlsAreas: /* @__PURE__ */ new Map(),
            // thread id -> TLS area address
            stackRegions: /* @__PURE__ */ new Map(),
            // thread id -> stack region base
            tlsBaseGlobal: null
            // the env.__tls_base global, if imported
          };
          if (holderKey !== null) record.handleHolders.set(holderKey, 1);
          this._modules.set(canonical, record);
          this._handles.set(record.handle, record);
          this._registerModuleName(record);
          try {
            record.memoryBase = this._reserveForModule(meta, record.isMain);
            record.tableBase = this._allocTable(meta.tableSize);
            for (const e of meta.exports) {
              if (record.exports.has(e.name)) continue;
              const value = e.kind === 0 ? record.tableBase + e.value : e.tls ? e.value : record.memoryBase + e.value;
              record.exports.set(e.name, { kind: e.kind, value, tls: e.tls ? 1 : 0 });
            }
            for (const [name, e] of record.exports) {
              if (e.tls) this._fillGotTls(name, record, e.value);
              else this._fillGot(e.kind === 0 ? "func" : "mem", name, e.value, record);
            }
            if (flags & RTLD_GLOBAL || record.isMain) this._registerGlobals(record);
            const childFlags = flags & RTLD_NOW ? RTLD_NOW : RTLD_LAZY;
            const scope = this._neededScope(lib, canonical);
            for (const need of meta.needed) {
              const depCanonical = this._resolveLibraryLocal(need, scope);
              if (depCanonical === null) {
                const searched = libraryCandidates(
                  need,
                  scope.searchDirs,
                  scope.originDir,
                  scope.pathBase
                );
                for (const cand of searched) {
                  const why = this._libraryErrors.get(cand);
                  if (why) {
                    throw new TinycDylinkError(
                      `tinyc: cannot load "${canonical}": its needed library "${need}" is present at ${cand} but invalid: ${why}`
                    );
                  }
                }
                throw new TinycDylinkError(
                  `tinyc: cannot load "${canonical}": its needed library "${need}" is not present locally (searched: ${searched.join(", ")}; a host loadModule call retrieves libraries from the base URL first)`
                );
              }
              const dep = this._loadModule(depCanonical, {
                flags: childFlags,
                requester: record
              });
              record.neededRecords.push(dep);
            }
            let instance = null;
            if (meta.kind !== "js") {
              const bodyBytes = this.threadTier === "real" ? patchSharedMemoryImport(lib.bodyBytes) : lib.bodyBytes;
              record.bodyBytes = bodyBytes;
              const wasmModule = this.threadTier === "real" ? new WebAssembly.Module(bodyBytes) : lib.wasmModule ?? new WebAssembly.Module(bodyBytes);
              record.wasmModule = wasmModule;
              record.importTypes = parseImportTypes(bodyBytes);
              const {
                imports,
                unresolvedFunctions,
                unresolvedGotMem,
                unresolvedOther,
                unresolvedDataGotFunc,
                unresolvedGotTls
              } = this._buildImports(record, wasmModule);
              if (unresolvedGotMem.length > 0) {
                throw new TinycDylinkError(
                  `tinyc: cannot load "${canonical}": unresolved variable(s) ${unresolvedGotMem.map((n) => `"${n}"`).join(", ")} (GOT.mem references bind eagerly)`
                );
              }
              if (unresolvedGotTls.length > 0) {
                throw new TinycDylinkError(
                  `tinyc: cannot load "${canonical}": unresolved TLS variable(s) ${unresolvedGotTls.map((n) => `"${n}"`).join(", ")} (GOT.tls references bind eagerly)`
                );
              }
              if (unresolvedDataGotFunc.length > 0) {
                throw new TinycDylinkError(
                  `tinyc: cannot load "${canonical}": unresolved function(s) ${unresolvedDataGotFunc.map((n) => `"${n}"`).join(", ")} (GOT.func references from static data bind eagerly)`
                );
              }
              if (flags & RTLD_NOW && unresolvedFunctions.length > 0) {
                throw new TinycDylinkError(
                  `tinyc: cannot load "${canonical}": unresolved function(s) ${unresolvedFunctions.map((n) => `"${n}"`).join(", ")} under RTLD_NOW`
                );
              }
              if (unresolvedOther.length > 0) {
                throw new TinycDylinkError(
                  `tinyc: cannot load "${canonical}": unsupported import(s) ` + unresolvedOther.join(", ")
                );
              }
              try {
                instance = new WebAssembly.Instance(wasmModule, imports);
              } catch (err) {
                throw new TinycDylinkError(
                  `tinyc: cannot instantiate "${canonical}": ${err.message}`
                );
              }
              record.instance = instance;
            } else {
              record.bodyBytes = lib.bodyBytes;
              record.importTypes = /* @__PURE__ */ new Map();
            }
            if (meta.kind !== "wasm") {
              const jsExports = this._instantiateJsPart(record, instance);
              record.instance = instance ? { exports: { ...instance.exports, ...jsExports } } : { exports: {
                ...jsExports,
                __tinyc_dylink_init: () => 0,
                __tinyc_dylink_fini: () => {
                }
              } };
              instance = record.instance;
            }
            if (typeof instance.exports.__tinyc_dylink_init !== "function" || typeof instance.exports.__tinyc_dylink_fini !== "function") {
              throw new TinycDylinkError(
                `tinyc: module "${canonical}" does not export __tinyc_dylink_init/__tinyc_dylink_fini; it is not a loadable dylink module`
              );
            }
            if (this._threaded && meta.kind !== "js" && typeof instance.exports.__tinyc_dylink_swap_sp !== "function") {
              throw new TinycDylinkError(
                `tinyc: module "${canonical}" does not export __tinyc_dylink_swap_sp; a threaded process requires it (threads design \xA73.1)`
              );
            }
            if (this.threadTier === "real") {
              record.state = "instantiated";
              this._loadOrder.push(record);
              this._afterModuleLoaded(record);
              return record;
            }
            this._initRecord(record);
            this._loadOrder.push(record);
            this._afterModuleLoaded(record);
            return record;
          } catch (err) {
            this._rollbackLoad(record);
            throw err;
          }
        }
        /** Evaluate a js-kind (or the JS part of a mixed) module's
         *  implementation in this context and bind its exports:
         *  each declared JS export is wrapped per the shim convention
         *  (fn(ctx, ...cArgs)), typed by its declared signature through
         *  makeWrapperFunction, and placed in the process table at the
         *  module's slot, so guest code can call it and take its
         *  address like any wasm function. An export declared async is
         *  Suspending-wrapped where the context has JSPI (the sim tier
         *  runs it through the promising entries); without JSPI the
         *  wrapper refuses by name when called — in the real tier the
         *  coordinator's copy is never called, the workers' replicas
         *  run the implementation through their own net channel.
         *  Returns the wrapped export set for the merged instance. */
        _instantiateJsPart(record, wasmInstance) {
          const meta = record.meta;
          let raw;
          try {
            raw = evaluateJsModule(meta.sourceText, record.canonical);
          } catch (err) {
            throw new TinycDylinkError(
              `tinyc: cannot load "${record.canonical}": its JS implementation failed to evaluate: ${err.message}`
            );
          }
          const ctx = this._jsModuleCtx(record);
          const out = {};
          for (const e of meta.exports) {
            if (e.origin !== "js") continue;
            const fn = raw[e.name];
            if (typeof fn !== "function") {
              throw new TinycDylinkError(
                `tinyc: cannot load "${record.canonical}": its JS implementation does not provide the declared export "${e.name}"`
              );
            }
            let bound = (...args) => fn(ctx, ...args);
            if (e.async) {
              if (typeof WebAssembly.Suspending === "function") {
                bound = new WebAssembly.Suspending(bound);
              } else {
                const name = e.name, canonical = record.canonical;
                bound = () => {
                  throw new TinycDylinkError(
                    `tinyc: "${name}" of "${canonical}" is an asynchronous export; this context has no JSPI (WebAssembly.Suspending) to run it`
                  );
                };
              }
            }
            const wrapped = makeWrapperFunction(bound, e.sig);
            this.table.set(record.tableBase + e.value, wrapped);
            out[e.name] = wrapped;
          }
          return out;
        }
        /** The ctx a JS implementation runs against in this context:
         *  the shim context (memory access, C string helpers, io) plus
         *  the process allocator (alloc/free — library state lives in
         *  the shared guest memory, so it is the same state in every
         *  context), callExport (invoke a function export of this
         *  module or of the global symbol table by name, through the
         *  process table), and the net services (fetch / WebSocket
         *  through the platform; async — the exports that use them are
         *  declared async). One ctx per module record per context. */
        _jsModuleCtx(record) {
          if (record.jsCtx) return record.jsCtx;
          const ctx = createShimContext(this._holder, this._byteIO);
          const env = this._defaultEnv;
          ctx.alloc = (n) => env.malloc(n | 0);
          ctx.free = (p) => {
            env.free(p | 0);
          };
          ctx.callExport = (name, ...args) => {
            const entry = record.exports.get(name) ?? this._globalSymbols.get(name);
            if (!entry || entry.kind !== 0) {
              throw new Error(
                `tinyc: JS module "${record.canonical}": no function export named "${name}" to call`
              );
            }
            const fn = this.table.get(entry.value);
            if (typeof fn !== "function") {
              throw new Error(
                `tinyc: JS module "${record.canonical}": the export "${name}" has no callable in the process table`
              );
            }
            return fn(...args);
          };
          ctx.callFunction = (ptr, ...args) => {
            const fn = this.table.get(ptr | 0);
            if (typeof fn !== "function") {
              throw new Error(
                `tinyc: JS module "${record.canonical}": no function at table index ${ptr} to call`
              );
            }
            return fn(...args);
          };
          ctx.net = this._netServicesFor(ctx);
          record.jsCtx = ctx;
          return ctx;
        }
        // ---- net services (fetch / WebSocket) for JS modules ----
        //
        // Response bodies and inbound WebSocket messages are held
        // host-side under numeric ids; a consumer copies body bytes
        // into the process memory explicitly (readBody) and receives
        // message bytes into a guest buffer (wsRecv). The same service
        // object backs this context's own JS modules (direct calls)
        // and, through the net-request protocol (_serveNetRequest),
        // the real tier's workers, whose JS replicas run the library
        // code locally and send only the transport operations here.
        /** The ctx.net surface for a JS module evaluated in this
         *  context. Async throughout: http/wsOpen/wsRecv return
         *  promises; the exports behind them are declared async. */
        _netServicesFor(ctx) {
          const host = this._netHost();
          return {
            isAsync: true,
            http: (desc) => host.http(desc),
            readBody: (transfer, dest, offset, len) => host.readBodyInto(transfer, ctx.u8(), dest, offset, len),
            dropBody: (transfer) => {
              host.transfers.delete(transfer);
            },
            wsOpen: (url, protocols) => host.wsOpen(url, protocols),
            wsSend: (conn, ptr, len, binary) => host.wsSend(conn, ctx.readBytes(ptr, len), binary),
            wsRecv: async (conn, dest, capacity) => {
              const r = await host.wsRecv(conn, capacity);
              if (r.received > 0) ctx.writeBytes(dest, r.bytes);
              return { received: r.received, binary: r.binary, fin: r.fin, remaining: r.remaining };
            },
            wsClose: (conn) => {
              host.wsClose(conn);
            }
          };
        }
        /** The per-process net host state: body transfers and live
         *  WebSocket connections, shared by every JS module and every
         *  worker channel of this process. */
        _netHost() {
          if (this._netHostState) return this._netHostState;
          const transfers = /* @__PURE__ */ new Map();
          const conns = /* @__PURE__ */ new Map();
          let nextId = 1;
          const host = {
            transfers,
            async http(desc) {
              const init = { method: desc.method || "GET" };
              if (Array.isArray(desc.headers) && desc.headers.length > 0) {
                init.headers = desc.headers;
              }
              if (desc.body !== null && desc.body !== void 0) {
                init.body = base64ToBytes(desc.body);
              }
              if (desc.follow) init.redirect = "follow";
              else init.redirect = "manual";
              const res = await fetch(desc.url, init);
              const body = new Uint8Array(await res.arrayBuffer());
              const id = nextId++;
              transfers.set(id, body);
              const headers = [];
              res.headers.forEach((v, k) => headers.push([k, v]));
              return { status: res.status, headers, bodyLen: body.length, transfer: id };
            },
            readBodyInto(transfer, u8, dest, offset, len) {
              const body = transfers.get(transfer);
              if (!body) throw new Error(`tinyc: net: unknown body transfer ${transfer}`);
              const n = Math.max(0, Math.min(len, body.length - offset));
              u8.set(body.subarray(offset, offset + n), dest);
              return n;
            },
            /** Hold bytes as a body transfer, for a caller that
             *  already has them (the file-space read, op 9). */
            holdBody(bytes) {
              const id = nextId++;
              transfers.set(id, bytes);
              return id;
            },
            wsOpen(url, protocols) {
              return new Promise((resolve, reject) => {
                let ws;
                try {
                  ws = new WebSocket(url, protocols && protocols.length ? protocols : void 0);
                } catch (err) {
                  reject(err);
                  return;
                }
                ws.binaryType = "arraybuffer";
                const conn = {
                  ws,
                  queue: [],
                  waiter: null,
                  pending: null,
                  closed: false,
                  error: null
                };
                const id = nextId++;
                conns.set(id, conn);
                ws.onmessage = (ev) => {
                  const bytes = typeof ev.data === "string" ? textEncoder2.encode(ev.data) : new Uint8Array(ev.data);
                  const item = { bytes, binary: typeof ev.data !== "string" };
                  if (conn.waiter) {
                    const w = conn.waiter;
                    conn.waiter = null;
                    w(item);
                  } else {
                    conn.queue.push(item);
                  }
                };
                ws.onclose = () => {
                  conn.closed = true;
                  if (conn.waiter) {
                    const w = conn.waiter;
                    conn.waiter = null;
                    w(null);
                  }
                };
                ws.onerror = () => {
                  conn.error = new Error(`tinyc: net: WebSocket error for ${url}`);
                  if (conn.waiter) {
                    const w = conn.waiter;
                    conn.waiter = null;
                    w(null);
                  }
                };
                ws.onopen = () => resolve(id);
              });
            },
            wsSend(id, bytes, binary) {
              const conn = conns.get(id);
              if (!conn || conn.closed) {
                throw new Error(`tinyc: net: WebSocket connection ${id} is not open`);
              }
              if (binary) conn.ws.send(bytes);
              else conn.ws.send(textDecoder2.decode(bytes));
            },
            // Take up to `capacity` bytes of the next message (or of
            // the message currently being drained), waiting for one
            // if none is at hand. Resolves {received: 0, ...} when the
            // connection is closed and drained.
            async wsRecv(id, capacity) {
              const conn = conns.get(id);
              if (!conn) throw new Error(`tinyc: net: unknown WebSocket connection ${id}`);
              if (!conn.pending) {
                let item = conn.queue.shift();
                if (!item) {
                  if (conn.closed) return { received: 0, binary: true, fin: true, remaining: 0 };
                  item = await new Promise((resolve) => {
                    conn.waiter = resolve;
                  });
                  if (!item) return { received: 0, binary: true, fin: true, remaining: 0 };
                }
                conn.pending = { bytes: item.bytes, binary: item.binary, offset: 0 };
              }
              const p = conn.pending;
              const n = Math.min(capacity, p.bytes.length - p.offset);
              const out = p.bytes.subarray(p.offset, p.offset + n);
              p.offset += n;
              const fin = p.offset >= p.bytes.length;
              const remaining = p.bytes.length - p.offset;
              if (fin) conn.pending = null;
              return { received: n, bytes: out, binary: p.binary, fin, remaining };
            },
            wsClose(id) {
              const conn = conns.get(id);
              if (!conn) return;
              conns.delete(id);
              try {
                conn.ws.close();
              } catch {
              }
            },
            conn(id) {
              return conns.get(id);
            }
          };
          this._netHostState = host;
          return host;
        }
        /** Serve one worker net request (real tier): the worker's JS
         *  replica sent a transport operation; it runs here, against
         *  the coordinator's net host, and the result descriptor is
         *  written back through shared memory. The protocol is the
         *  NET_* block in threads.mjs: the worker wrote a JSON
         *  descriptor (op-specific) and waits on the state word; body
         *  and message bytes move through the shared memory itself —
         *  wsSend's bytes are read from it, readBody's and wsRecv's
         *  bytes are written into it — only descriptors cross as JSON.
         *  A wsRecv with no message at hand completes when one
         *  arrives; the waiting worker services load tasks meanwhile,
         *  as it does in a host-proxy wait. */
        async _serveNetRequest(tid, msg) {
          const addr = msg.addr | 0;
          const u8 = () => new Uint8Array(this.memory.buffer);
          const i32 = () => new Int32Array(this.memory.buffer);
          const readJson = (ptr, len) => (
            // Copy before decoding: the memory is shared with the
            // workers, and TextDecoder refuses shared views.
            JSON.parse(textDecoder2.decode(u8().slice(ptr, ptr + len)))
          );
          const finish = (result) => {
            const bytes = textEncoder2.encode(JSON.stringify(result));
            const ptr = this._defaultEnv.malloc(bytes.length || 1);
            u8().set(bytes, ptr);
            i32()[addr / 4 + 4] = ptr;
            i32()[addr / 4 + 5] = bytes.length;
            Atomics.store(i32(), addr / 4, 2);
            Atomics.notify(i32(), addr / 4);
          };
          try {
            const desc = readJson(i32()[addr / 4 + 2], i32()[addr / 4 + 3]);
            const op = i32()[addr / 4 + 1];
            const host = this._netHost();
            let result;
            if (op === 1) {
              result = { ok: true, ...await host.http(desc) };
            } else if (op === 6) {
              const n = host.readBodyInto(desc.transfer, u8(), desc.dest, desc.offset, desc.len);
              result = { ok: true, written: n };
            } else if (op === 7) {
              host.transfers.delete(desc.transfer);
              result = { ok: true };
            } else if (op === 2) {
              result = { ok: true, conn: await host.wsOpen(desc.url, desc.protocols) };
            } else if (op === 3) {
              host.wsSend(
                desc.conn,
                u8().slice(desc.ptr, desc.ptr + desc.len),
                desc.binary
              );
              result = { ok: true };
            } else if (op === 4) {
              const r = await host.wsRecv(desc.conn, desc.capacity);
              if (r.received > 0) u8().set(r.bytes, desc.dest);
              result = { ok: true, received: r.received, binary: r.binary, fin: r.fin, remaining: r.remaining };
            } else if (op === 5) {
              host.wsClose(desc.conn);
              result = { ok: true };
            } else if (op === 8) {
              const name = desc.name;
              const fn = typeof name === "string" && name.startsWith("tinyc_xport_") ? this._defaultEnv[name] : null;
              if (typeof fn !== "function") {
                throw new Error(`tinyc: net: unknown transport shim "${name}"`);
              }
              result = {
                ok: true,
                ret: await fn(...desc.args ?? []),
                errno: this._defaultErrno.get(),
                h_errno: this._defaultHErrno.get()
              };
            } else if (op === 9) {
              result = await this._serveFsRequest(desc, u8());
            } else {
              result = { ok: false, error: `tinyc: net: unknown op ${op}` };
            }
            finish(result);
          } catch (err) {
            finish({ ok: false, error: String(err?.message ?? err) });
          }
        }
        /** One stdio-file operation from a thread worker (net-request
         *  op 9). The process's file space lives with the coordinator
         *  — the transport state's arrangement, applied to files — so
         *  a file one thread writes is the file the others read. A
         *  read hands its bytes back as a body transfer (pulled with
         *  ops 6/7); a write arrives in shared-memory chunks under a
         *  write id and commits whole at writeEnd, the shim layer's
         *  write-through granularity. A read runs the shared file
         *  resolution (the store's readAsync): a file no thread has
         *  staged can still arrive from the process's base
         *  directory, so the worker side needs no retrieval logic
         *  of its own — its synchronous proxy read is answered with
         *  the resolved bytes. */
        async _serveFsRequest(desc, u8) {
          const store = this._processFileSystem;
          switch (desc.fs) {
            case "read": {
              const bytes = typeof store.readAsync === "function" ? await store.readAsync(desc.path) : store.read(desc.path);
              if (bytes === null || bytes === void 0) {
                return { ok: true, missing: true };
              }
              const transfer = this._netHost().holdBody(bytes.slice());
              return { ok: true, transfer, bodyLen: bytes.length };
            }
            case "writeBegin": {
              const id = this._nextFsWrite++;
              this._fsWrites.set(id, { path: desc.path, chunks: [] });
              return { ok: true, writeId: id };
            }
            case "writeChunk": {
              const w = this._fsWrites.get(desc.writeId);
              if (!w) throw new Error(`tinyc: fs: unknown write ${desc.writeId}`);
              w.chunks.push(u8.slice(desc.ptr, desc.ptr + desc.len));
              return { ok: true };
            }
            case "writeEnd": {
              const w = this._fsWrites.get(desc.writeId);
              if (!w) throw new Error(`tinyc: fs: unknown write ${desc.writeId}`);
              this._fsWrites.delete(desc.writeId);
              const total = w.chunks.reduce((n, c) => n + c.length, 0);
              const bytes = new Uint8Array(total);
              let off = 0;
              for (const c of w.chunks) {
                bytes.set(c, off);
                off += c.length;
              }
              store.write(w.path, bytes);
              return { ok: true };
            }
            case "writeAbort":
              this._fsWrites.delete(desc.writeId);
              return { ok: true };
            case "remove":
              return { ok: true, removed: !!store.remove(desc.path) };
            case "list": {
              const names = typeof store.list === "function" ? store.list(desc.path) : null;
              return { ok: true, names: names ?? null };
            }
            default:
              throw new Error(`tinyc: fs: unknown operation ${desc.fs}`);
          }
        }
        /** Run a record's init on this context's instance — the
         *  single-context path, and the coordinator's replica for a
         *  host-initiated load in the real tier (§5.4). */
        _initRecord(record) {
          record.state = "initializing";
          let rc;
          try {
            rc = record.instance.exports.__tinyc_dylink_init(record.handle);
          } catch (err) {
            throw new TinycDylinkError(
              `tinyc: initialization of "${record.canonical}" trapped: ${err.message}`
            );
          }
          if (rc !== 0) {
            throw new TinycDylinkError(
              `tinyc: initialization of "${record.canonical}" failed: its DllMain returned FALSE`
            );
          }
          record.state = "loaded";
        }
        /** Per-(thread, module) state for a freshly loaded module
         *  (threads design §3.1, §7.2): TLS areas for every live
         *  thread (the module-load side of the later-of-two-events
         *  rule), stack regions for live created threads, and the
         *  __tls_base installation for the current context. In a
         *  non-threaded process the same machinery runs with the
         *  single thread. */
        _afterModuleLoaded(record) {
          const meta = record.meta;
          const tids = this._scheduler ? [...this._scheduler.threads.keys()] : [1];
          if (meta.tlsSize > 0) {
            for (const tid of tids) this._tlsAreaFor(tid, record);
            if (record.tlsBaseGlobal) {
              const area = record.tlsAreas.get(this._actingTid());
              if (area !== void 0) record.tlsBaseGlobal.value = area;
            }
          }
          if (!this._scheduler) return;
          for (const tid of tids) {
            if (tid !== 1 && meta.stackSize !== void 0) {
              this._stackRegionFor(tid, record);
            }
          }
          const owner = this._scheduler.contextOwner;
          if (owner && owner.id !== 1 && meta.stackSize !== void 0 && !owner.savedSp.has(record)) {
            const swap = record.instance?.exports?.__tinyc_dylink_swap_sp;
            if (typeof swap === "function") {
              const top = this._stackRegionFor(owner.id, record) + meta.stackSize;
              const baked = swap(top);
              this._scheduler.mainThread.savedSp.set(record, baked);
              owner.savedSp.set(record, top);
            }
          }
          this._refreshGotTls(this._actingTid());
        }
        /** Fill a GOT.tls entry from a TLS definition, first-wins.
         *  The entry records the definer and the span offset; its
         *  global's value is the acting thread's address and is
         *  refreshed at every context install (§7.2). */
        _fillGotTls(name, definer, offset) {
          const e = this._gotEntry("tls", name);
          if (!e.filled) {
            e.filled = true;
            e.definer = definer;
            e.offset = offset;
            e.global.value = this._tlsAreaFor(this._actingTid(), definer) + offset;
          }
        }
        /** A GOT.tls resolution: the global table, then the
         *  requester's closure — TLS entries only. */
        _resolveGotTls(name, record) {
          const g = this._globalSymbols.get(name);
          if (g && g.tls) return { definer: g.record, offset: g.value };
          const hit = this._lookupClosure(name, record, false);
          if (hit && hit.entry.tls) {
            return { definer: hit.record, offset: hit.entry.value };
          }
          return null;
        }
        /** Register a freshly loaded module under its unit file
         *  name — the file-name part of its canonical path, whatever
         *  spelling or location it was loaded through — so later
         *  name lookups find it by name (see _resolveLibraryLocal).
         *  First loaded wins: a name already registered is not
         *  taken over by a later module with the same file name
         *  (that module is still reachable by its canonical path). */
        _registerModuleName(record) {
          const base = record.canonical.slice(record.canonical.lastIndexOf("/") + 1);
          if (!this._modulesByName.has(base)) {
            this._modulesByName.set(base, record);
          }
        }
        _unregisterModuleName(record) {
          const base = record.canonical.slice(record.canonical.lastIndexOf("/") + 1);
          if (this._modulesByName.get(base) === record) {
            this._modulesByName.delete(base);
          }
        }
        /** Undo a failed load: release the references the record took,
         *  withdraw its registrations, discard the record. Its memory
         *  region and table slots are retired, never reused. */
        _rollbackLoad(record) {
          const deps = record.neededRecords;
          record.neededRecords = [];
          for (let i = deps.length - 1; i >= 0; i--) this._releaseRef(deps[i]);
          this._withdrawGlobals(record);
          this._modules.delete(record.canonical);
          this._unregisterModuleName(record);
          this._handles.delete(record.handle);
          record.state = "discarded";
        }
        _releaseRef(record) {
          record.refcount--;
          if (record.refcount > 0 || record.isMain) return;
          this._closeModule(record);
        }
        /** Close a module whose count reached zero (design §8/§9.5):
         *  finalize, withdraw its symbols, then release its own
         *  references — needed edges in reverse order, then the modules
         *  it had opened. The instance and its regions persist. */
        _closeModule(record) {
          if (record.state === "loaded") {
            record.state = "closed";
            try {
              const fini = record.instance.exports.__tinyc_dylink_fini;
              if (typeof fini === "function") fini(record.handle, 0);
            } catch (err) {
              this._setDlerror(
                `tinyc: finalizer of "${record.canonical}" trapped: ${err.message}`
              );
            }
          }
          this._withdrawGlobals(record);
          this._modules.delete(record.canonical);
          this._unregisterModuleName(record);
          this._handles.delete(record.handle);
          const li = this._loadOrder.indexOf(record);
          if (li >= 0) this._loadOrder.splice(li, 1);
          const deps = record.neededRecords;
          record.neededRecords = [];
          for (let i = deps.length - 1; i >= 0; i--) this._releaseRef(deps[i]);
          for (const dep of this._openedBy(record)) {
            const n = dep.handleHolders.get(record) ?? 0;
            dep.handleHolders.delete(record);
            for (let i = 0; i < n; i++) this._releaseRef(dep);
          }
        }
        // -- dlfcn --------------------------------------------------------------
        _dlsym(handle, name) {
          const tid = this._actingTid();
          if (!handle) {
            const g = this._globalSymbols.get(name);
            if (g) return this._symbolAddress(g, tid);
            this._setDlerror(
              `tinyc: dlsym: symbol "${name}" not found in the global scope`
            );
            return 0;
          }
          const record = this._handles.get(handle);
          if (!record) {
            this._setDlerror(`tinyc: dlsym: unknown handle ${handle}`);
            return 0;
          }
          const own = record.exports.get(name);
          if (own) return this._symbolAddress({ ...own, record }, tid);
          const hit = this._lookupClosure(name, record, false);
          if (hit) return this._symbolAddress({ ...hit.entry, record: hit.record }, tid);
          this._setDlerror(
            `tinyc: dlsym: symbol "${name}" not found in "${record.canonical}" or its dependency closure`
          );
          return 0;
        }
        _consumeHolder(record, requester) {
          const holders = record.handleHolders;
          const key = requester ?? "host";
          if ((holders.get(key) ?? 0) > 0) {
            const n = holders.get(key) - 1;
            if (n === 0) holders.delete(key);
            else holders.set(key, n);
            return true;
          }
          for (const [k, n] of holders) {
            if (n > 0) {
              if (n === 1) holders.delete(k);
              else holders.set(k, n - 1);
              return true;
            }
          }
          return false;
        }
        _dlclose(handle, requester) {
          const record = this._handles.get(handle);
          if (!record) {
            this._setDlerror(`tinyc: dlclose: unknown handle ${handle}`);
            return -1;
          }
          if (record.isMain) {
            this._consumeHolder(record, requester);
            return 0;
          }
          if (!this._consumeHolder(record, requester)) {
            this._setDlerror(
              `tinyc: dlclose: handle ${handle} ("${record.canonical}") has no outstanding dlopen reference`
            );
            return -1;
          }
          this._releaseRef(record);
          return 0;
        }
        /** The dlfcn shim set for one requesting module: its dlopen
         *  calls carry the requester for scoping and edge accounting. */
        _dlfcnFor(requester) {
          const proc = this;
          return {
            dlopen(pathPtr, flags) {
              flags = flags | 0;
              if (pathPtr === 0) {
                if (proc._main) return proc._main.handle;
                proc._setDlerror("tinyc: dlopen(NULL): the process has no main module");
                return 0;
              }
              const bad = flags & ~RTLD_KNOWN;
              if (bad) {
                proc._setDlerror(
                  `tinyc: dlopen: unsupported flag bit(s) 0x${(bad >>> 0).toString(16)}`
                );
                return 0;
              }
              const path = proc._readCString(pathPtr);
              if (path.includes("/")) {
                proc._setDlerror(
                  `tinyc: dlopen: "${path}": dlopen takes a library name, not a path \u2014 where a name is found is decided by the main module's manifest search_dirs`
                );
                return 0;
              }
              const scope = proc._processSearch();
              let canonical;
              try {
                canonical = proc._resolveLibraryLocal(path, scope);
              } catch (err) {
                proc._setDlerror(err.message);
                return 0;
              }
              const load = () => {
                if (canonical === null) {
                  const searched = libraryCandidates(
                    path,
                    scope.searchDirs,
                    scope.originDir,
                    scope.pathBase
                  );
                  throw new TinycDylinkError(
                    `tinyc: dlopen: "${path}" is not present locally (searched: ${searched.join(", ")})`
                  );
                }
                return proc._loadModule(canonical, {
                  flags,
                  requester,
                  runtimeEdge: true
                });
              };
              if (proc._scheduler && (canonical === null || !proc._closureLocal(canonical))) {
                if (!proc._jspi) {
                  throw new Error(
                    `tinyc: dlopen: loading "${path}" requires a retrieval, which suspends the calling thread; that needs WebAssembly.promising (JSPI), which this engine does not provide (threads design \xA74.2)`
                  );
                }
                const thread = proc._scheduler.actingThread();
                let resolvedCanonical = canonical;
                return proc._scheduler.parkOnHost(thread, async () => {
                  if (resolvedCanonical === null) {
                    resolvedCanonical = await proc._prefetchByName(path);
                  } else {
                    await proc._prefetchClosure(resolvedCanonical);
                  }
                }).then(() => {
                  try {
                    canonical = resolvedCanonical;
                    return load().handle;
                  } catch (err) {
                    proc._setDlerror(err.message);
                    return 0;
                  }
                });
              }
              try {
                return load().handle;
              } catch (err) {
                proc._setDlerror(err.message);
                return 0;
              }
            },
            dlsym(handle, namePtr) {
              return proc._dlsym(handle | 0, proc._readCString(namePtr));
            },
            dlclose(handle) {
              return proc._dlclose(handle | 0, requester);
            },
            dlerror() {
              return proc._takeDlerrorPtr();
            }
          };
        }
        // -- host surface -------------------------------------------------------
        /** Load a library and its whole needed closure, retrieving
         *  manifests through the transport where no usable copy is
         *  local. Returns the module's handle. The host names the
         *  unit explicitly: a path spelling is taken as the unit's
         *  canonical location (the host is the placement authority),
         *  while a bare name is searched — and retrieved — through
         *  the process's search scope, like a needed entry. */
        async loadModule(path, flags = RTLD_LOCAL) {
          if (this._ended) throw new TinycDylinkError("tinyc: the process has ended");
          let canonical;
          if (typeof path === "string" && path.includes("/")) {
            canonical = canonicalModulePath(path, "/sysroot");
            await this._prefetchClosure(canonical);
          } else {
            canonical = await this._prefetchByName(path);
          }
          if (this._scheduler && this._scheduler.drivingRun && !this._scheduler.hostDriving) {
            return this._scheduler.enqueueHostOp(() => {
              return this._loadModule(canonical, { flags, hostEdge: true }).handle;
            });
          }
          if (this.threadTier === "real") {
            this._realSetup();
            const before = this._loadOrder.length;
            const rec2 = this._loadModule(canonical, { flags, hostEdge: true });
            const delta = this._loadOrder.slice(before);
            if (delta.length > 0) {
              if (this._real.workers.size > 0) {
                await this._realBroadcastLoad(delta, "coordinator", 0);
              } else {
                for (const r of delta) this._initRecord(r);
              }
            }
            return rec2.handle;
          }
          const rec = this._loadModule(canonical, { flags, hostEdge: true });
          return rec.handle;
        }
        /** Synchronous dlopen: the library and its closure must already
         *  be local (see loadModule for the retrieving form). Returns
         *  the handle; throws TinycDylinkError on failure. Like the
         *  guest dlopen, this takes a library *name*, searched through
         *  the process's search scope; a path spelling fails by name.
         *  In a threaded process the synchronous form does not exist —
         *  a load can run constructors on another context and wait for
         *  replicas — and it fails by name (§2.3). */
        dlopen(path, flags = RTLD_LAZY) {
          if (this._threaded) {
            throw new TinycDylinkError(
              "tinyc: dlopen: a threaded process loads asynchronously; use loadModule (threads design \xA72.3)"
            );
          }
          if (typeof path === "string" && path.includes("/")) {
            throw new TinycDylinkError(
              `tinyc: dlopen: "${path}": dlopen takes a library name, not a path \u2014 where a name is found is decided by the main module's manifest search_dirs`
            );
          }
          const scope = this._processSearch();
          const canonical = this._resolveLibraryLocal(path, scope);
          if (canonical === null) {
            const searched = libraryCandidates(
              path,
              scope.searchDirs,
              scope.originDir,
              scope.pathBase
            );
            throw new TinycDylinkError(
              `tinyc: dlopen: "${path}" is not present locally (searched: ${searched.join(", ")})`
            );
          }
          return this._loadModule(canonical, { flags, hostEdge: true }).handle;
        }
        /** The handle of an already-loaded module, by canonical path
         *  or by library name (the same name resolution as dlopen,
         *  without loading anything), or 0. */
        moduleHandle(path) {
          if (typeof path === "string" && path.includes("/")) {
            const rec = this._modules.get(canonicalModulePath(path, "/sysroot"));
            return rec ? rec.handle : 0;
          }
          const scope = this._processSearch();
          const dirs = searchDirsResolved(scope.searchDirs, scope.originDir);
          for (const form of libraryNameForms(path)) {
            const byName = this._modulesByName.get(form);
            if (byName) return byName.handle;
            for (const dir of dirs) {
              const rec = this._modules.get(normalizeVfsPath(`${dir}/${form}`));
              if (rec) return rec.handle;
            }
          }
          return 0;
        }
        dlsym(handle, name) {
          const value = this._dlsym(handle, name);
          if (value === 0) {
            const msg = this._dlerror ?? "tinyc: dlsym failed";
            this._dlerror = null;
            throw new TinycDylinkError(msg);
          }
          return value;
        }
        dlclose(handle) {
          const rc = this._dlclose(handle, null);
          if (rc !== 0) {
            const msg = this._dlerror ?? "tinyc: dlclose failed";
            this._dlerror = null;
            throw new TinycDylinkError(msg);
          }
          return 0;
        }
        /** Call an exported function of a loaded module by handle and
         *  name — the host counterpart of a guest function pointer.
         *  In a threaded process the call executes guest code, so it
         *  returns a promise: through the scheduler as a host
         *  operation in the simulated tier, delegated to the main
         *  thread's worker in the real tier (§2.3). */
        callExport(handle, name, ...args) {
          const record = this._handles.get(handle);
          if (!record?.instance) {
            throw new TinycDylinkError(`tinyc: callExport: unknown handle ${handle}`);
          }
          const fn = record.instance.exports[name];
          if (typeof fn !== "function") {
            throw new TinycDylinkError(
              `tinyc: module "${record.canonical}" does not export "${name}"`
            );
          }
          if (this._scheduler) {
            return this._scheduler.enqueueHostOp(async () => {
              if (this._jspi) return WebAssembly.promising(fn)(...args);
              return fn(...args);
            });
          }
          if (this._threaded) return this._realCallExport(record, name, args);
          return fn(...args);
        }
        /** Read a variable exported by a loaded module, as an i32.
         *  A TLS variable reads the acting thread's area (§7.2). */
        readExportI32(handle, name) {
          const record = this._handles.get(handle);
          if (!record) throw new TinycDylinkError(`tinyc: readExportI32: unknown handle ${handle}`);
          const e = record.exports.get(name);
          if (!e || e.kind !== 1) {
            throw new TinycDylinkError(
              `tinyc: module "${record.canonical}" does not export variable "${name}"`
            );
          }
          const addr = this._symbolAddress({ ...e, record }, this._actingTid());
          return new DataView(this.memory.buffer).getInt32(addr, true);
        }
        writeExportI32(handle, name, value) {
          const record = this._handles.get(handle);
          if (!record) throw new TinycDylinkError(`tinyc: writeExportI32: unknown handle ${handle}`);
          const e = record.exports.get(name);
          if (!e || e.kind !== 1) {
            throw new TinycDylinkError(
              `tinyc: module "${record.canonical}" does not export variable "${name}"`
            );
          }
          const addr = this._symbolAddress({ ...e, record }, this._actingTid());
          new DataView(this.memory.buffer).setInt32(addr, value | 0, true);
        }
        /** Load raw module bytes as the process's main module and run
         *  it. This is the process machinery's own entry: the package's
         *  run paths (TinycState.run, Tinyc.callMain, Tinyc.runWasmFile,
         *  the product runtime) call it with the product bytes they
         *  produced or read inside the package; embedders run products
         *  through those paths and through instance.createProcess's
         *  path-based loading (dlopen, loadModule) instead. Two forms
         *  arrive here, because the output form derives
         *  from the link content: a dylink main module (unit envelope),
         *  whose exports enter the global symbol table, and a
         *  standalone module (raw wasm), which runs on its own memory
         *  with this process's io, args, shims and imports. The entry
         *  is options.entry when given, else _start, else main(argc,
         *  argv) with the process's args (a standalone main is called
         *  as main(0, 0): it has no argv area). Running the main
         *  module ends the process: every loaded dylink module is
         *  finalized in reverse load order. Returns the entry's return
         *  value, or { exitCode } for a _start / main entry. In a
         *  threaded process a dylink main's result comes back as a
         *  promise for the same shape (§2.3); a standalone module in a
         *  threaded process with JSPI also returns a promise (its
         *  async transport shims suspend through JSPI), and runs
         *  synchronously only in an unthreaded process. */
        runMainModule(bytes, options = {}) {
          if (!isDylinkUnit(bytes)) {
            const result = this._runStandaloneModule(bytes, options);
            return this._threaded ? Promise.resolve(result) : result;
          }
          if (this._threaded) {
            if (this.threadTier === "real") {
              return this._runMainModuleReal(bytes, options);
            }
            return this._runMainModuleSim(bytes, options);
          }
          return this._runMainModuleSync(bytes, options);
        }
        /** Run a standalone main module (raw wasm, no envelope) with
         *  this process's io, args, shims and imports. The module owns
         *  its memory and exports; nothing enters the process's global
         *  symbol table and no other module is loaded or finalized. */
        _runStandaloneModule(bytes, options = {}) {
          if (this._main) {
            throw new TinycDylinkError("tinyc: this process already has a main module");
          }
          const module = bytes instanceof WebAssembly.Module ? bytes : new WebAssembly.Module(bytes);
          const names = new Set(WebAssembly.Module.exports(module).map((e) => e.name));
          let entry = options.entry;
          let callArgs = options.callArgs;
          let wrap = false;
          if (entry === void 0 && !names.has("_start")) {
            if (!names.has("main")) {
              throw new TinycDylinkError(
                "tinyc: standalone main module exports neither _start nor main"
              );
            }
            entry = "main";
            callArgs = [0, 0];
            wrap = true;
          }
          const runOptions = {
            args: this._args,
            env: this._envOption ?? void 0,
            shims: this._shimsOption ?? void 0,
            imports: this._importsOption ?? void 0,
            stdin: this._stdinOption ?? void 0,
            io: this._byteIO,
            fileSystem: this._processFileSystem,
            fileLayerFactory: this._fileLayerFactory,
            fileShimsFactory: this._fileShimsFactory,
            _libtcc1: this._standaloneLibtcc1(),
            entry,
            callArgs
          };
          if (this._threaded && this._jspi) {
            return Promise.resolve(runWasmModule(module, runOptions)).then((result2) => {
              if (this._io) flushIO(this._io);
              return wrap && typeof result2 === "number" ? { exitCode: result2 } : result2;
            });
          }
          const result = runWasmModuleSync(module, runOptions);
          if (this._io) flushIO(this._io);
          return wrap && typeof result === "number" ? { exitCode: result } : result;
        }
        /** The libtcc1 helper exports for a standalone main: the
         *  attached instance's pre-instantiated unit when there is
         *  one, else the exports of the unit this process's loader
         *  places first (the same _loadLibtcc1 step a dylink main
         *  gets), harvested from its instance. Undefined when no
         *  unit is available: helper imports then fail as
         *  unresolved, as they do for a dylink main without the
         *  unit. The standalone guest runs in this context and
         *  calls this context's instance directly, so a record
         *  whose init is still deferred (the real tier defers it
         *  to the §5.4 protocol, which only dylink runs drive) is
         *  initialized here first: without its init the unit's
         *  stack pointer is still 0 and the first helper call
         *  traps. This is the coordinator-as-initiator case of
         *  §5.4, the same completion the host loadModule performs
         *  when no worker exists. */
        _standaloneLibtcc1() {
          if (this._tinyc?._libtcc1Exports) return this._tinyc._libtcc1Exports;
          try {
            this._loadLibtcc1();
          } catch {
          }
          const rec = this._modules.get("/sysroot/lib/libtcc1.tinyc.js");
          if (rec && rec.state === "instantiated") this._initRecord(rec);
          const ex = rec?.instance?.exports;
          if (!ex) return void 0;
          const out = {};
          for (const [k, v] of Object.entries(ex)) {
            if (typeof v === "function") out[k] = v;
          }
          return Object.keys(out).length ? out : void 0;
        }
        /** The main thread's step in a simulated-tier process: load
         *  the main module and run its entry on a parkable stack
         *  (§4.2), so even load-time constructors may block or
         *  dlopen. Resolves with the runMainModule result shape. */
        _invokeMainThread(bytes, options) {
          if (this._main) {
            throw new TinycDylinkError("tinyc: this process already has a main module");
          }
          if (this._modules.size > 0) {
            throw new TinycDylinkError(
              "tinyc: a main module must be the first module loaded into a process"
            );
          }
          const canonical = canonicalModulePath(options.path ?? "/a.out", "/");
          const lib = libraryFromBytes(canonical, bytes);
          this._libraries.set(canonical, lib);
          const record = this._loadModule(canonical, {
            flags: RTLD_GLOBAL | RTLD_NOW,
            isMain: true,
            lib
          });
          this._main = record;
          this._holder.instance = record.instance;
          const mainThread = this._scheduler?.mainThread;
          if (mainThread && !mainThread.keyValuesAddr) {
            mainThread.keyValuesAddr = this._regionAlloc(128 * 4, 4);
          }
          const exports = record.instance.exports;
          const invoke = (fn, args) => this._jspi ? WebAssembly.promising(fn)(...args) : Promise.resolve(fn(...args));
          if (options.entry !== void 0) {
            const fn = exports[options.entry];
            if (typeof fn !== "function") {
              throw new TinycDylinkError(
                `tinyc: main module does not export "${options.entry}"`
              );
            }
            return invoke(fn, options.callArgs ?? []);
          }
          if (typeof exports._start === "function") {
            return invoke(exports._start, []).then(() => ({ exitCode: 0 }));
          }
          if (typeof exports.main === "function") {
            const { argc, argv } = this._mainArgv(options);
            return invoke(exports.main, [argc, argv]).then((rc) => ({ exitCode: rc | 0 }));
          }
          throw new TinycDylinkError(
            "tinyc: main module exports neither _start nor main"
          );
        }
        /** Drive a simulated-tier run to process end (§2.3's three
         *  rules, classified by the scheduler), then finalize in
         *  reverse load order on the main thread's context. */
        async _runMainModuleSim(bytes, options) {
          const sched = this._scheduler;
          const main = sched.mainThread;
          main.mainEntry = true;
          main.invoke = () => this._invokeMainThread(bytes, options);
          sched.drivingRun = true;
          sched.runnable.push(main);
          const completion = sched.runCompletion();
          sched.kick();
          const end = await completion;
          sched.drivingRun = false;
          sched.contextOwner = null;
          this._installThreadContext(main);
          this._teardown();
          if (this._io) flushIO(this._io);
          switch (end.type) {
            case "exit":
              return { exitCode: end.code };
            case "entry":
              return end.result;
            case "all-exited":
              return { exitCode: 0 };
            case "fault":
              throw end.error;
            case "deadlock":
              throw end.error;
            default:
              throw new TinycDylinkError("tinyc: the run ended abnormally");
          }
        }
        // -- the real tier: coordinator (threads design §5) ------------------
        _workerUrl() {
          if (this._real.workerUrl) return this._real.workerUrl;
          this._real.workerUrl = this._workerUrlOption ?? new URL("./worker.mjs", import_meta2.url).href;
          return this._real.workerUrl;
        }
        /** Shared-memory setup for the real tier, done once, lazily:
         *  the control block, the pthread key destructor table
         *  (§7.1), the thread-record directory, and the stdin byte
         *  string with its atomic cursor (§5.6). */
        _realSetup() {
          const R = this._real;
          if (R.control) return;
          R.control = this._reserveStatic(64, 4);
          R.keyTableAddr = this._reserveStatic(128 * 4, 4);
          R.dirAddr = this._reserveStatic(DIR_BLOCKS2 * 4, 4);
          this._regionTable();
          const stdin = this._stdinOption;
          if (stdin !== null && stdin !== void 0) {
            const bytes = typeof stdin === "string" ? textEncoder2.encode(stdin) : stdin;
            const addr = this._reserveStatic(bytes.length, 4);
            new Uint8Array(this.memory.buffer).set(bytes, addr);
            this._writeI32(R.control + CB_STDIN_ADDR2, addr);
            this._writeI32(R.control + CB_STDIN_LEN2, bytes.length);
          }
          R.mainRecordAddr = this._allocThreadRecord(1);
        }
        _allocThreadRecord(tid) {
          const addr = this._reserveStatic(32, 4);
          const dv = new DataView(this.memory.buffer);
          for (let i = 0; i < 32; i += 4) dv.setInt32(addr + i, 0, true);
          this._dirSet(tid, addr);
          return addr;
        }
        /** The directory block covering `tid` (§6.6), or 0 when the
         *  tid is past the table's arithmetic cap. With `create`, a
         *  missing block is reserved, zeroed and published by CAS —
         *  the same protocol the workers use (threads.mjs), so a
         *  race between a worker registering its thread and the
         *  coordinator registering the main record has one winner
         *  and the loser discards its block. */
        _dirBlock(tid, create) {
          const idx = tid >> 13;
          if (idx < 0 || idx >= DIR_BLOCKS2) return 0;
          const view = new Int32Array(this.memory.buffer);
          const at = this._real.dirAddr / 4 + idx;
          let block = Atomics.load(view, at);
          if (block || !create) return block;
          const fresh = this._reserveStatic(DIR_BLOCK_TIDS2 * 4, 4);
          new Uint8Array(this.memory.buffer).fill(0, fresh, fresh + DIR_BLOCK_TIDS2 * 4);
          const prev = Atomics.compareExchange(view, at, 0, fresh);
          return prev === 0 ? fresh : prev;
        }
        _dirSet(tid, recordAddr) {
          const block = this._dirBlock(tid, true);
          if (!block) return;
          Atomics.store(
            new Int32Array(this.memory.buffer),
            block / 4 + (tid & DIR_BLOCK_TIDS2 - 1),
            recordAddr
          );
        }
        _dirClear(tid) {
          const block = this._dirBlock(tid, false);
          if (!block) return;
          Atomics.store(
            new Int32Array(this.memory.buffer),
            block / 4 + (tid & DIR_BLOCK_TIDS2 - 1),
            0
          );
        }
        // -- the thread-region allocator (§3.1) ---------------------
        /** The shared class table for thread-region size classes,
         *  reserved once per threaded process. */
        _regionTable() {
          if (!this._regionTableAddr) {
            const addr = this._reserveStatic(REGION_TABLE_SIZE2, 16);
            new Uint8Array(this.memory.buffer).fill(0, addr, addr + REGION_TABLE_SIZE2);
            this._regionTableAddr = addr;
          }
          return this._regionTableAddr;
        }
        _regionLock() {
          const view = new Int32Array(this.memory.buffer);
          while (Atomics.compareExchange(view, ALLOC_LOCK_WORD2 / 4, 0, 1) !== 0) {
          }
        }
        _regionUnlock() {
          const view = new Int32Array(this.memory.buffer);
          Atomics.store(view, ALLOC_LOCK_WORD2 / 4, 0);
          Atomics.notify(view, ALLOC_LOCK_WORD2 / 4, 1);
        }
        /** Find (or create) the class entry for (size, align); the
         *  caller holds the region lock. */
        _regionClass(size, align, create) {
          const table = this._regionTableAddr;
          const dv = new DataView(this.memory.buffer);
          const count = dv.getInt32(table, true);
          for (let i = 0; i < count; i++) {
            const at2 = table + 16 + i * 16;
            if (dv.getInt32(at2, true) === size && dv.getInt32(at2 + 4, true) === align) return at2;
          }
          if (!create || count >= REGION_CLASSES2) return 0;
          const at = table + 16 + count * 16;
          dv.setInt32(at, size, true);
          dv.setInt32(at + 4, align, true);
          dv.setInt32(at + 8, 0, true);
          dv.setInt32(at + 12, 0, true);
          dv.setInt32(table, count + 1, true);
          return at;
        }
        /** Allocate a thread region of an exact size class: a
         *  reaped thread's region of the same class is recycled
         *  before the bump frontier advances. In a non-threaded
         *  process there is nothing to reclaim — the single thread
         *  lives to process end — and the plain reserve serves, so
         *  the 0.4.0 layout is untouched. */
        _regionAlloc(size, align) {
          align = align || 4;
          if (!this._threaded) return this._reserveStatic(size, align);
          this._regionTable();
          let addr = 0;
          this._regionLock();
          try {
            const cls = this._regionClass(size, align, true);
            if (cls) {
              const head = this._readI32(cls + 8);
              if (head) {
                addr = head;
                this._writeI32(cls + 8, this._readI32(head));
              }
            }
          } finally {
            this._regionUnlock();
          }
          if (!addr) return this._reserveStatic(size, align);
          if (size <= REGION_ZERO_MAX2) {
            new Uint8Array(this.memory.buffer).fill(0, addr, addr + size);
          }
          return addr;
        }
        /** Return a thread region to its class free list. */
        _regionFree(addr, size, align) {
          if (!addr || !this._threaded) return;
          align = align || 4;
          this._regionTable();
          this._regionLock();
          try {
            const cls = this._regionClass(size, align, true);
            if (cls) {
              this._writeI32(addr, this._readI32(cls + 8));
              this._writeI32(cls + 8, addr);
            }
          } finally {
            this._regionUnlock();
          }
        }
        _bootData(tid, entry, extra = {}) {
          const R = this._real;
          const modules = this._loadOrder.map((record) => ({
            canonical: record.canonical,
            memoryBase: record.memoryBase,
            tableBase: record.tableBase,
            handle: record.handle,
            global: record.global ? 1 : 0,
            manifest: record.lib.manifest,
            bodyBytes: record.bodyBytes ?? record.lib.bodyBytes,
            exports: [...record.exports].map(([name, e]) => [name, { kind: e.kind, value: e.value, tls: e.tls ? 1 : 0 }]),
            // Workers receive the coordinator's *resolved* canonical
            // paths for the needed edges, never the recorded names:
            // name resolution (the declaring module's search_dirs)
            // happens once, here, so a replica's visibility checks
            // compare canonical paths with canonical paths.
            needed: record.neededRecords.map((r) => r.canonical)
          }));
          const got = [];
          for (const [key, e] of this._got) {
            if (!e.filled) continue;
            const [kind, name] = [key.slice(0, key.indexOf(":")), key.slice(key.indexOf(":") + 1)];
            got.push(kind === "tls" ? { kind, name, definer: e.definer?.canonical ?? "", offset: e.offset } : { kind, name, value: e.global.value });
          }
          const slots = [...this._slotDesc].map(([slot, d]) => ({ slot, ...d }));
          return {
            type: "tinyc-thread-boot",
            threadId: tid,
            isMain: tid === 1,
            memory: this.memory,
            controlAddr: R.control,
            keyTableAddr: R.keyTableAddr,
            dirAddr: R.dirAddr,
            regionTableAddr: this._regionTableAddr,
            hostImports: [...this._hostProvidedFns.keys()],
            recordAddr: extra.recordAddr ?? 0,
            keyArrayAddr: extra.keyArrayAddr ?? 0,
            args: [...this._args],
            env: { ...R.envMap },
            tableFree: this._tableFree,
            modules,
            got,
            slots,
            entry,
            regions: extra.regions ?? {}
          };
        }
        _spawnWorker(tid, boot, info = {}) {
          const worker = new Worker(this._workerUrl(), { type: "module" });
          const entry = {
            worker,
            recordAddr: info.recordAddr ?? 0,
            alive: true,
            isMain: Boolean(info.isMain)
          };
          this._real.workers.set(tid, entry);
          worker.addEventListener("message", (ev) => this._onWorkerMessage(tid, ev.data));
          worker.addEventListener("error", (ev) => {
            this._settleMainRun({
              type: "fault",
              error: new Error(
                `tinyc: thread ${tid}'s worker failed: ${ev.message ?? "unknown error"}`
              )
            });
          });
          if (entry.recordAddr) {
            this._writeI32(entry.recordAddr + TR_ACK2, this._real.nextLoadSeq - 1);
          }
          worker.postMessage(boot);
          return entry;
        }
        _settleMainRun(end) {
          const R = this._real;
          if (!R || !R.mainRun) return;
          const { resolve } = R.mainRun;
          R.mainRun = null;
          resolve(end);
        }
        /** Drive a real-tier run: lay out the main module, boot the
         *  main thread's worker with it, and wait for the process
         *  end the workers report (§2.3). Finalization runs on the
         *  coordinator's replicas (§5.5). */
        async _runMainModuleReal(bytes, options) {
          if (this._main) {
            throw new TinycDylinkError("tinyc: this process already has a main module");
          }
          if (this._modules.size > 0) {
            throw new TinycDylinkError(
              "tinyc: a main module must be the first module loaded into a process"
            );
          }
          const canonical = canonicalModulePath(options.path ?? "/a.out", "/");
          const lib = libraryFromBytes(canonical, bytes);
          this._libraries.set(canonical, lib);
          const record = this._loadModule(canonical, {
            flags: RTLD_GLOBAL | RTLD_NOW,
            isMain: true,
            lib
          });
          this._main = record;
          this._holder.instance = record.instance;
          this._realSetup();
          const regions = {};
          for (const rec of this._loadOrder) {
            regions[rec.canonical] = {
              stackBase: null,
              tlsArea: rec.meta.tlsSize > 0 ? this._tlsAreaFor(1, rec) : 0
            };
          }
          const boot = this._bootData(1, {
            kind: "main",
            canonical,
            runOptions: {
              entry: options.entry ?? null,
              callArgs: options.callArgs ?? []
            }
          }, { recordAddr: this._real.mainRecordAddr, regions });
          const settled = new Promise((resolve) => {
            this._real.mainRun = { resolve };
          });
          this._spawnWorker(1, boot, { isMain: true, recordAddr: this._real.mainRecordAddr });
          const end = await settled;
          this._realTeardown();
          if (this._io) flushIO(this._io);
          switch (end.type) {
            case "exit":
              return { exitCode: end.code };
            case "entry":
              return end.result;
            case "all-exited":
              return { exitCode: 0 };
            case "fault":
              throw end.error;
            default:
              throw new TinycDylinkError("tinyc: the run ended abnormally");
          }
        }
        /** Process end in the real tier is a coordinator act (§5.5):
         *  finalize every module on the coordinator's replica — with
         *  the module's stack top installed through the swap export
         *  first (§5.1) — in reverse load order, then terminate the
         *  remaining workers. */
        _realTeardown() {
          if (this._ended) return;
          this._ended = true;
          for (let i = this._loadOrder.length - 1; i >= 0; i--) {
            const rec = this._loadOrder[i];
            if (rec.state !== "loaded" && rec.state !== "instantiated") continue;
            rec.state = "closed";
            try {
              const swap = rec.instance.exports.__tinyc_dylink_swap_sp;
              if (typeof swap === "function") {
                swap(rec.memoryBase + rec.meta.memSize);
              }
              rec.instance.exports.__tinyc_dylink_fini(rec.handle, 1);
            } catch {
            }
          }
          for (const { worker } of this._real.workers.values()) {
            try {
              worker.terminate();
            } catch {
            }
          }
          this._real.workers.clear();
        }
        /** §5.4: broadcast a load delta to every live worker and
         *  collect acknowledgements. initBy 'coordinator' runs the
         *  inits here once all replicas exist; 'requester' leaves
         *  init to the requesting worker, which signals through the
         *  load-done word. Resolves when the load is complete
         *  process-wide. */
        async _realBroadcastLoad(delta, initBy, requesterTid) {
          const R = this._real;
          const seq = R.nextLoadSeq++;
          const payloadAddr = this._writeLoadTask(seq, delta, initBy, requesterTid);
          const view = new Int32Array(this.memory.buffer);
          Atomics.store(view, (R.control + CB_TASK_ADDR2) / 4, payloadAddr);
          Atomics.store(view, (R.control + CB_LOAD_SEQ2) / 4, seq);
          Atomics.notify(view, (R.control + CB_LOAD_SEQ2) / 4);
          for (; ; ) {
            let done = true;
            for (const [tid, w] of R.workers) {
              if (!w.alive) continue;
              if (!w.recordAddr) continue;
              if (this._readI32(w.recordAddr + TR_ACK2) < seq) {
                done = false;
                break;
              }
            }
            if (done) break;
            await new Promise((r) => setTimeout(r, 2));
          }
          Atomics.store(view, (R.control + CB_ACKS_DONE2) / 4, seq);
          Atomics.notify(view, (R.control + CB_ACKS_DONE2) / 4);
          if (initBy === "coordinator") {
            const topsAddr = this._reserveStatic(delta.length * 4, 4);
            delta.forEach((rec, i) => {
              this._initRecord(rec);
              const swap = rec.instance.exports.__tinyc_dylink_swap_sp;
              let baked = 0;
              if (typeof swap === "function") {
                baked = swap(0);
                swap(baked);
              }
              this._writeI32(topsAddr + i * 4, baked);
            });
            this._writeI32(payloadAddr + 36, topsAddr);
            Atomics.store(view, (R.control + CB_LOAD_DONE2) / 4, seq);
            Atomics.notify(view, (R.control + CB_LOAD_DONE2) / 4);
          } else {
            while (this._readI32(R.control + CB_LOAD_DONE2) < seq) {
              if (this._readI32(R.control + CB_LOAD_FAILED2) === seq) {
                throw new TinycDylinkError(this._readTaskError(payloadAddr));
              }
              await new Promise((r) => setTimeout(r, 2));
            }
            for (const rec of delta) rec.state = "loaded";
          }
          R.lastTaskIndex = this._loadOrder.length;
          for (const spawn of R.spawnQueue.splice(0)) {
            this._spawnWorker(
              spawn.tid,
              this._bootData(
                spawn.tid,
                { kind: "start", slot: spawn.slot, arg: spawn.arg },
                {
                  recordAddr: spawn.recordAddr,
                  regions: spawn.regions,
                  keyArrayAddr: spawn.keyArrayAddr
                }
              ),
              { recordAddr: spawn.recordAddr }
            );
          }
        }
        _readTaskError(payloadAddr) {
          const dv = new DataView(this.memory.buffer);
          const len = dv.getInt32(payloadAddr + 40, true);
          const bytes = new Uint8Array(this.memory.buffer).subarray(payloadAddr + 44, payloadAddr + 44 + len);
          return `tinyc: load failed in the requesting worker: ` + textDecoder2.decode(bytes);
        }
        /** Serialize a load task into shared memory (see threads.mjs
         *  for the reader). Returns the payload address. */
        _writeLoadTask(seq, delta, initBy, requesterTid) {
          const enc = textEncoder2;
          const chunks = [];
          let size = 44;
          const push = (bytes) => {
            chunks.push(bytes);
            size += bytes.length;
          };
          const gotEntries = [];
          for (const [key, e] of this._got) {
            if (!e.filled) continue;
            const idx = key.indexOf(":");
            gotEntries.push({
              kind: key.slice(0, idx),
              name: key.slice(idx + 1),
              value: e.global.value,
              definer: e.definer?.canonical ?? "",
              offset: e.offset ?? 0
            });
          }
          const head = new DataView(new ArrayBuffer(44));
          const requested = delta[delta.length - 1];
          head.setInt32(0, seq, true);
          head.setInt32(4, initBy === "requester" ? 1 : 0, true);
          head.setInt32(8, requesterTid, true);
          head.setInt32(12, requested ? requested.handle : 0, true);
          head.setInt32(16, delta.length, true);
          head.setInt32(20, this._tableFree, true);
          head.setInt32(24, gotEntries.length, true);
          head.setInt32(28, this._slotDesc.size, true);
          push(new Uint8Array(head.buffer));
          const w32 = (v) => {
            const b = new Uint8Array(4);
            new DataView(b.buffer).setInt32(0, v | 0, true);
            push(b);
          };
          const wstr = (s) => {
            const bytes = enc.encode(s);
            w32(bytes.length);
            push(bytes);
            const pad = (4 - bytes.length % 4) % 4;
            if (pad) push(new Uint8Array(pad));
          };
          for (const g of gotEntries) {
            w32(g.kind === "func" ? 0 : g.kind === "mem" ? 1 : 2);
            wstr(g.name);
            w32(g.value);
            wstr(g.definer);
            w32(g.offset);
          }
          for (const [slot, d] of this._slotDesc) {
            w32(slot);
            w32(d.kind === "stub" ? 0 : d.kind === "shim" ? 1 : 2);
            wstr(d.name);
            wstr(d.params.join(","));
            wstr(d.results.join(","));
          }
          for (const rec of delta) {
            wstr(rec.canonical);
            w32(rec.memoryBase);
            w32(rec.tableBase);
            w32(rec.handle);
            w32(rec.global ? 1 : 0);
            const manifestJson = enc.encode(JSON.stringify(rec.lib.manifest));
            w32(manifestJson.length);
            push(manifestJson);
            const pad = (4 - manifestJson.length % 4) % 4;
            if (pad) push(new Uint8Array(pad));
            const body = rec.bodyBytes ?? rec.lib.bodyBytes;
            w32(body.length);
            push(body);
            const pad2 = (4 - body.length % 4) % 4;
            if (pad2) push(new Uint8Array(pad2));
            const needed = rec.neededRecords.map((r) => r.canonical);
            w32(needed.length);
            for (const n of needed) wstr(n);
          }
          const hostImports = [...this._hostProvidedFns.keys()];
          w32(hostImports.length);
          for (const key of hostImports) wstr(key);
          const addr = this._reserveStatic(size, 4);
          const m = new Uint8Array(this.memory.buffer);
          let at = addr;
          for (const c of chunks) {
            m.set(c, at);
            at += c.length;
          }
          return addr;
        }
        /** A guest dlopen from a worker (§5.4): resolve and lay out
         *  here, broadcast, and let the requesting worker run init
         *  and complete its own call. Serialized with other loads. */
        async _realGuestLoad(msg) {
          const R = this._real;
          R.loadQueue.push(msg);
          if (R.loadsInFlight > 0) return;
          while (R.loadQueue.length > 0) {
            const req = R.loadQueue[0];
            R.loadsInFlight++;
            try {
              if (typeof req.path === "string" && req.path.includes("/")) {
                throw new TinycDylinkError(
                  `tinyc: dlopen: "${req.path}": dlopen takes a library name, not a path \u2014 where a name is found is decided by the main module's manifest search_dirs`
                );
              }
              const canonical = await this._prefetchByName(req.path);
              const before = this._loadOrder.length;
              this._loadModule(canonical, {
                flags: req.flags,
                requester: null,
                runtimeEdge: true
              });
              const delta = this._loadOrder.slice(before);
              await this._realBroadcastLoad(delta, "requester", req.fromTid);
            } catch (err) {
              const seq = R.nextLoadSeq;
              const bytes = textEncoder2.encode(err.message);
              const addr = this._reserveStatic(44 + bytes.length + 4, 4);
              const dv = new DataView(this.memory.buffer);
              dv.setInt32(addr + 8, req.fromTid, true);
              dv.setInt32(addr + 40, bytes.length, true);
              new Uint8Array(this.memory.buffer).set(bytes, addr + 44);
              const view = new Int32Array(this.memory.buffer);
              Atomics.store(view, (R.control + CB_TASK_ADDR2) / 4, addr);
              Atomics.store(view, (R.control + CB_LOAD_SEQ2) / 4, seq);
              Atomics.store(view, (R.control + CB_LOAD_FAILED2) / 4, seq);
              Atomics.notify(view, (R.control + CB_LOAD_SEQ2) / 4);
              R.nextLoadSeq++;
            } finally {
              R.loadsInFlight--;
              R.loadQueue.shift();
            }
          }
        }
        /** Delegate a host callExport to the main thread's worker
         *  (§5.5): the call runs on the main thread's context at its
         *  next wait point, and the result returns by message. */
        _realCallExport(record, name, args) {
          const R = this._real;
          const main = R.workers.get(1);
          if (!main || !main.alive) {
            throw new TinycDylinkError(
              "tinyc: callExport: a real-tier process delegates calls to its main thread worker, and none is live"
            );
          }
          for (const a of args) {
            if (typeof a !== "number") {
              throw new TinycDylinkError(
                "tinyc: callExport: real-tier delegation carries i32 arguments only"
              );
            }
          }
          const seq = R.nextCallSeq++;
          const enc = textEncoder2;
          const cBytes = enc.encode(record.canonical);
          const nBytes = enc.encode(name);
          const size = 16 + cBytes.length + 4 + nBytes.length + 4 + args.length * 4;
          const addr = this._reserveStatic(size + 8, 4);
          const dv = new DataView(this.memory.buffer);
          const m = new Uint8Array(this.memory.buffer);
          let at = addr;
          dv.setInt32(at, seq, true);
          at += 4;
          dv.setInt32(at, 0, true);
          at += 4;
          dv.setInt32(at, cBytes.length, true);
          at += 4;
          m.set(cBytes, at);
          at += cBytes.length;
          at += (4 - cBytes.length % 4) % 4;
          dv.setInt32(at, nBytes.length, true);
          at += 4;
          m.set(nBytes, at);
          at += nBytes.length;
          at += (4 - nBytes.length % 4) % 4;
          dv.setInt32(at, args.length, true);
          at += 4;
          for (const a of args) {
            dv.setInt32(at, a | 0, true);
            at += 4;
          }
          const view = new Int32Array(this.memory.buffer);
          Atomics.store(view, (R.control + CB_CALL_TASK_ADDR2) / 4, addr);
          Atomics.store(view, (R.control + CB_CALL_SEQ2) / 4, seq);
          Atomics.notify(view, (R.control + CB_CALL_SEQ2) / 4);
          return new Promise((resolve, reject) => {
            R.callWaiters.set(seq, { resolve, reject });
          });
        }
        /** Reap a created thread in the real tier (§6.6). The
         *  exiting worker has already returned the thread's big
         *  regions — its per-module stacks and TLS areas and its
         *  key array — before its exit became observable; what
         *  remains here is the record itself, freed last, and its
         *  directory entry. The main thread's record is never
         *  reaped; it lives to teardown. */
        _reapRealThread(tid) {
          const w = this._real?.workers.get(tid);
          if (!w || w.reaped || !w.recordAddr) return;
          w.reaped = true;
          this._regionFree(w.recordAddr, 32, 4);
          this._dirClear(tid);
        }
        /** Execute one proxied host call (§5.7). The worker that
         *  owns the block is blocked on its futex word; the
         *  coordinator never blocks — a synchronous result is
         *  written back at once, a thenable's when it settles, and
         *  in both cases the answer lands in the block before the
         *  word is set and notified. Blocks are per thread, so
         *  concurrent calls from different workers proceed and
         *  complete in any order. A throw or a rejection crosses
         *  back as the error text the worker's stub rethrows. */
        _realHostCall(msg) {
          const base = msg.slot;
          if (!base) return;
          const dv = new DataView(this.memory.buffer);
          const m = new Uint8Array(this.memory.buffer);
          const view = new Int32Array(this.memory.buffer);
          const finish = (status, apply) => {
            try {
              if (apply) apply();
            } finally {
              dv.setInt32(base + PX_STATUS2, status, true);
              Atomics.store(view, base / 4, PX_DONE2);
              Atomics.notify(view, base / 4);
            }
          };
          const fail = (text) => finish(PX_ERROR2, () => {
            const bytes = textEncoder2.encode(String(text)).subarray(0, PX_ERR_MAX);
            m.set(bytes, base + PX_ERR2);
            dv.setInt32(base + PX_ERRLEN2, bytes.length, true);
          });
          try {
            const nameLen = dv.getInt32(base + PX_NAMELEN2, true);
            const key = textDecoder2.decode(
              m.slice(base + PX_NAME2, base + PX_NAME2 + nameLen)
            );
            const fn = this._hostProvidedFns.get(key);
            if (typeof fn !== "function") {
              fail(`tinyc: host function "${key}" is not registered with this process`);
              return;
            }
            const nargs = dv.getInt32(base + PX_NARGS2, true);
            const args = [];
            for (let i = 0; i < nargs; i++) {
              const code = m[base + PX_ARGTYPES2 + i];
              const at = base + PX_ARGS2 + i * 8;
              if (code === 1) args.push(dv.getInt32(at, true));
              else if (code === 2) args.push(dv.getBigInt64(at, true));
              else if (code === 3) args.push(dv.getFloat32(at, true));
              else if (code === 4) args.push(dv.getFloat64(at, true));
              else {
                fail(`tinyc: host function "${key}": argument ${i} carries an unknown type code ${code}`);
                return;
              }
            }
            const resCode = dv.getInt32(base + PX_RESTYPE2, true);
            const writeResult = (value) => finish(PX_OK, () => {
              const at = base + PX_RESULT2;
              if (resCode === 1) dv.setInt32(at, value | 0, true);
              else if (resCode === 2) {
                let b;
                try {
                  b = typeof value === "bigint" ? value : BigInt(value);
                } catch {
                  b = BigInt(Math.trunc(Number(value) || 0));
                }
                dv.setBigInt64(at, b, true);
              } else if (resCode === 3) dv.setFloat32(at, Number(value), true);
              else if (resCode === 4) dv.setFloat64(at, Number(value), true);
            });
            const out = fn(...args);
            if (out && typeof out.then === "function") {
              out.then(
                writeResult,
                (err) => fail(err && err.message ? err.message : String(err))
              );
            } else {
              writeResult(out);
            }
          } catch (err) {
            fail(err && err.message ? err.message : String(err));
          }
        }
        _onWorkerMessage(tid, msg) {
          const R = this._real;
          if (!R || !msg || typeof msg !== "object") return;
          switch (msg.type) {
            case "io": {
              const bytes = msg.bytes instanceof Uint8Array ? msg.bytes : new Uint8Array(msg.bytes);
              if (msg.stream === "err") this._byteIO.err(bytes);
              else this._byteIO.out(bytes);
              break;
            }
            case "thread-spawn": {
              const spawn = {
                tid: msg.threadId,
                slot: msg.slot,
                arg: msg.arg,
                recordAddr: msg.recordAddr,
                regions: msg.regions,
                keyArrayAddr: msg.keyArrayAddr
              };
              if (R.loadsInFlight > 0) {
                R.spawnQueue.push(spawn);
                break;
              }
              this._spawnWorker(
                spawn.tid,
                this._bootData(
                  spawn.tid,
                  { kind: "start", slot: spawn.slot, arg: spawn.arg },
                  {
                    recordAddr: spawn.recordAddr,
                    regions: spawn.regions,
                    keyArrayAddr: spawn.keyArrayAddr
                  }
                ),
                { recordAddr: spawn.recordAddr }
              );
              break;
            }
            case "thread-exit": {
              const w = R.workers.get(tid);
              if (w) w.alive = false;
              if (tid === 1) R.mainExited = true;
              if (w && tid !== 1) {
                w.exited = true;
                const detached = w.recordAddr && this._readI32(w.recordAddr + TR_DETACHED2) !== 0;
                if (detached || w.reapAsked) this._reapRealThread(tid);
              }
              if (R.mainRun && R.mainExited) {
                let anyAlive = false;
                for (const o of R.workers.values()) if (o.alive) anyAlive = true;
                if (!anyAlive) this._settleMainRun({ type: "all-exited" });
              }
              break;
            }
            case "thread-reap": {
              const w = R.workers.get(msg.threadId);
              if (w && msg.threadId !== 1) {
                w.reapAsked = true;
                if (w.exited) this._reapRealThread(msg.threadId);
              }
              break;
            }
            case "host-call": {
              this._realHostCall(msg);
              break;
            }
            case "main-returned":
              this._settleMainRun({ type: "entry", result: msg.result });
              break;
            case "process-exit":
              this._settleMainRun({ type: "exit", code: msg.code | 0 });
              break;
            case "thread-fault":
              this._settleMainRun({
                type: "fault",
                error: new Error(`tinyc: thread ${tid}: ${msg.message}`)
              });
              break;
            case "dlopen-request":
              void this._realGuestLoad(msg);
              break;
            case "net-request":
              void this._serveNetRequest(tid, msg);
              break;
            case "dlclose-note": {
              const record = this._handles.get(msg.handle);
              if (record) {
                try {
                  this._dlclose(msg.handle, null);
                } catch {
                }
              }
              break;
            }
            case "call-done": {
              const waiter = R.callWaiters.get(msg.seq);
              if (waiter) {
                R.callWaiters.delete(msg.seq);
                if (msg.ok) waiter.resolve(msg.value);
                else waiter.reject(new TinycDylinkError(msg.message));
              }
              break;
            }
            default:
              break;
          }
        }
        _runMainModuleSync(bytes, options = {}) {
          if (this._main) {
            throw new TinycDylinkError("tinyc: this process already has a main module");
          }
          if (this._modules.size > 0) {
            throw new TinycDylinkError(
              "tinyc: a main module must be the first module loaded into a process"
            );
          }
          const canonical = canonicalModulePath(options.path ?? "/a.out", "/");
          const lib = libraryFromBytes(canonical, bytes);
          this._libraries.set(canonical, lib);
          const record = this._loadModule(canonical, {
            flags: RTLD_GLOBAL | RTLD_NOW,
            isMain: true,
            lib
          });
          this._main = record;
          this._holder.instance = record.instance;
          const exports = record.instance.exports;
          let result;
          try {
            if (options.entry !== void 0) {
              const fn = exports[options.entry];
              if (typeof fn !== "function") {
                throw new TinycDylinkError(
                  `tinyc: main module does not export "${options.entry}"`
                );
              }
              result = fn(...options.callArgs ?? []);
            } else if (typeof exports._start === "function") {
              exports._start();
              result = { exitCode: 0 };
            } else if (typeof exports.main === "function") {
              result = { exitCode: this._callMain(record, options) };
            } else {
              throw new TinycDylinkError(
                "tinyc: main module exports neither _start nor main"
              );
            }
          } catch (err) {
            if (err instanceof WasiExit || err instanceof ShimExit) {
              result = { exitCode: err.exitCode };
            } else {
              this._teardown();
              throw err;
            }
          }
          this._teardown();
          if (this._io) flushIO(this._io);
          return result;
        }
        /** Build the (argc, argv) pair for a main entry in the
         *  process's memory. */
        _mainArgv(options) {
          const args = (options.args ?? this._args).map(String);
          const strBytes = args.map((a) => textEncoder2.encode(a + "\0"));
          const total = strBytes.reduce((n, b) => n + b.length, 0) + (args.length + 1) * 4;
          const block = this._reserveStatic(total, 4);
          const m = new Uint8Array(this.memory.buffer);
          const dv = new DataView(this.memory.buffer);
          let sp = block + (args.length + 1) * 4;
          args.forEach((a, i) => {
            dv.setUint32(block + i * 4, sp, true);
            m.set(strBytes[i], sp);
            sp += strBytes[i].length;
          });
          dv.setUint32(block + args.length * 4, 0, true);
          return { argc: args.length, argv: block };
        }
        _callMain(record, options) {
          const { argc, argv } = this._mainArgv(options);
          return record.instance.exports.main(argc, argv);
        }
        /** End the process: finalize every loaded module in reverse
         *  load order with the reserved flag set (process ending). */
        _teardown() {
          if (this._ended) return;
          this._ended = true;
          for (let i = this._loadOrder.length - 1; i >= 0; i--) {
            const rec = this._loadOrder[i];
            if (rec.state !== "loaded") continue;
            rec.state = "closed";
            try {
              rec.instance.exports.__tinyc_dylink_fini(rec.handle, 1);
            } catch {
            }
          }
        }
        dispose() {
          if (this.threadTier === "real") {
            for (const { worker } of this._real.workers.values()) {
              try {
                worker.terminate();
              } catch {
              }
            }
            this._real.workers.clear();
          }
          this._teardown();
        }
      };
    }
  });

  // worker.mjs
  var worker_exports = {};
  __export(worker_exports, {
    TinycWorker: () => TinycWorker,
    TinycWorkerState: () => TinycWorkerState,
    default: () => worker_default
  });
  function shimBoundaryError(method) {
    return new Error(
      `tinyc: TinycWorker.${method} cannot work: JS functions cannot cross postMessage, so a shim function cannot be sent to the worker. Pass shimModules: [url, ...] to the TinycWorker constructor instead \u2014 each module's default export must be a shim map object ({ name: fn }), which the worker imports and registers on its instance.`
    );
  }
  function stdinBoundaryError(where) {
    return new Error(
      `tinyc: ${where} cannot serve a custom io.in: guest stdin reads happen synchronously inside the worker and cannot round-trip to a main-thread function, so stdin in the worker reads as EOF \u2014 the default io.in's behavior. Drop the custom in, or pass stdin bytes through the run call's stdin option.`
    );
  }
  function checkWorkerStdin(io, where) {
    if (io && typeof io.in === "function" && io.in !== createDefaultIO().in) {
      throw stdinBoundaryError(where);
    }
  }
  function validateTinycWorkerOptions(options) {
    if (options === null || typeof options !== "object" || Array.isArray(options)) {
      throw new Error("tinyc: TinycWorker options must be an object");
    }
    for (const key of Object.keys(options)) {
      if (Object.hasOwn(UNPOSTABLE_OPTIONS, key)) {
        throw new Error(
          `tinyc: TinycWorker option "${key}" cannot work: ${UNPOSTABLE_OPTIONS[key]}.`
        );
      }
      if (!TINYC_WORKER_OPTIONS.has(key)) {
        throw new Error(
          `tinyc: TinycWorker got an unknown option "${key}" \u2014 supported options are: ${[...TINYC_WORKER_OPTIONS].join(", ")}`
        );
      }
    }
    if (options.io !== void 0 && (options.io === null || typeof options.io !== "object")) {
      throw new Error('tinyc: TinycWorker option "io" must be an object with out/err functions');
    }
    checkWorkerStdin(options.io, "the TinycWorker constructor");
    const { sysroot, shimModules } = options;
    if (sysroot && typeof sysroot === "object" && typeof sysroot.fetchImpl === "function") {
      throw new Error(
        'tinyc: TinycWorker option "sysroot.fetchImpl" cannot work: a fetch function cannot cross postMessage; the worker loads the sysroot with its own fetch.'
      );
    }
    if (shimModules !== void 0 && (!Array.isArray(shimModules) || shimModules.some((u) => typeof u !== "string"))) {
      throw new Error(
        'tinyc: TinycWorker option "shimModules" must be an array of module URL strings'
      );
    }
  }
  function checkNoFetchImpl(method, opts) {
    if (opts && typeof opts.fetchImpl === "function") {
      throw new Error(
        `tinyc: TinycWorker.${method} cannot take a fetchImpl option: a fetch function cannot cross postMessage; the worker fetches with its own fetch.`
      );
    }
  }
  function checkRunOptions(method, options, allowed, unpostable) {
    for (const key of Object.keys(options)) {
      if (Object.hasOwn(unpostable, key)) {
        throw new Error(`tinyc: TinycWorker.${method} cannot take the "${key}" option: ${unpostable[key]}.`);
      }
      if (!allowed.has(key)) {
        throw new Error(
          `tinyc: TinycWorker.${method} got an unknown option "${key}" \u2014 supported options are: ${[...allowed].join(", ")}`
        );
      }
    }
  }
  var import_meta3, TINYC_WORKER_OPTIONS, UNPOSTABLE_OPTIONS, RUN_UNPOSTABLE, TinycWorker, TinycWorkerState, isDedicatedWorker, worker_default;
  var init_worker = __esm({
    "worker.mjs"() {
      init_index();
      init_threads();
      init_runtime_shims_files();
      import_meta3 = {};
      TINYC_WORKER_OPTIONS = /* @__PURE__ */ new Set([
        "workerUrl",
        "target",
        "sysroot",
        "baseUrl",
        "transport",
        "io",
        "shimModules"
      ]);
      UNPOSTABLE_OPTIONS = {
        fsStore: "an FsStore is an object with methods, which cannot cross postMessage. The worker-side instance selects its store itself, with the same defaults as loadTinyc: one IndexedDB database per target, or the in-memory backend where IndexedDB does not exist",
        storeFactory: "a factory function cannot cross postMessage. The worker-side instance selects its store itself, with the same defaults as loadTinyc: one IndexedDB database per target, or the in-memory backend where IndexedDB does not exist",
        loadModule: "a loader function cannot cross postMessage. The worker loads the package envelopes itself; steer it with the baseUrl and transport options instead"
      };
      RUN_UNPOSTABLE = {
        io: "IO functions cannot cross postMessage; guest output already arrives through the TinycWorker io channel",
        shims: "shim functions cannot cross postMessage; register shims inside the worker through the constructor's shimModules option",
        imports: "import values carry functions, which cannot cross postMessage; register shims inside the worker through the constructor's shimModules option"
      };
      TinycWorker = class {
        constructor(options = {}) {
          validateTinycWorkerOptions(options);
          const { workerUrl, sysroot, target, io, shimModules, baseUrl, transport } = options;
          if (typeof Worker === "undefined") {
            throw new Error("tinyc: TinycWorker needs the Worker API (browser main thread)");
          }
          this._worker = new Worker(
            workerUrl ?? new URL("./worker.mjs", import_meta3.url),
            { type: "module" }
          );
          this._initPayload = { sysroot, target, shimModules, baseUrl, transport };
          this._io = normalizeIO(io);
          this._pending = /* @__PURE__ */ new Map();
          this._nextId = 1;
          this._initPromise = null;
          this._info = null;
          this._worker.addEventListener("message", (ev) => this._onMessage(ev.data));
          this._worker.addEventListener("error", (ev) => this._onError(ev));
        }
        /** The module filesystem backend the worker-side instance ended
         *  up with: 'opfs' or 'memory', decided inside the worker by the
         *  same runtime availability rules as a direct loadTinyc (the
         *  OPFS flavor module in a cross-origin isolated worker, the
         *  memory backend on any failure). Undefined until init()
         *  resolves; from then on it reports the actual backend, exactly
         *  the contract of Tinyc.fsBackend on a direct instance. */
        get fsBackend() {
          return this._info?.fsBackend;
        }
        _onMessage(msg) {
          if (!msg || typeof msg !== "object") return;
          if (msg.type === "io") {
            const fn = msg.stream === "err" ? this._io.err : this._io.out;
            fn(msg.text);
            return;
          }
          const entry = this._pending.get(msg.id);
          if (!entry) return;
          this._pending.delete(msg.id);
          if (msg.ok) entry.resolve(msg.result);
          else {
            const err = new Error(msg.error?.message ?? "tinyc worker error");
            err.name = msg.error?.name ?? "TinycWorkerError";
            entry.reject(err);
          }
        }
        _onError(ev) {
          const err = new Error(ev.message ?? "tinyc worker failed");
          for (const entry of this._pending.values()) entry.reject(err);
          this._pending.clear();
        }
        _request(type, payload) {
          const id = this._nextId++;
          return new Promise((resolve, reject) => {
            this._pending.set(id, { resolve, reject });
            this._worker.postMessage({ id, type, payload });
          });
        }
        /** Load the WASM module inside the worker. Idempotent. Resolves
         *  to the worker-side instance's info: { ready, fsBackend,
         *  target, canRun, nativeMode } — the same facts a direct
         *  instance exposes as properties. */
        init() {
          if (!this._initPromise) {
            this._initPromise = this._request("init", this._initPayload).then((info) => {
              this._info = info ?? null;
              return info;
            });
          }
          return this._initPromise;
        }
        /** Replace the IO the pushed native output is dispatched to
         *  (out/err only — a custom in is rejected, as in the
         *  constructor). Mirrors Tinyc.setIO. */
        setIO(partial) {
          checkWorkerStdin(partial, "TinycWorker.setIO");
          this._io = normalizeIO(partial, this._io);
          return this;
        }
        async compileString(source, opts) {
          await this.init();
          return this._request("compileString", { source: String(source), opts });
        }
        /** content: string (sent as-is) or Uint8Array (sent as ArrayBuffer). */
        async compileFile(path, content) {
          await this.init();
          return this._request("compileFile", { path, content });
        }
        async addFile(path, content) {
          await this.init();
          return this._request("addFile", { path, content });
        }
        /** Fetch a URL into the worker-side virtual FS at path (the
         *  Tinyc.addFileFromUrl surface; the fetch runs inside the
         *  worker, so a fetchImpl option is rejected by name). */
        async addFileFromUrl(path, url, opts = {}) {
          checkNoFetchImpl("addFileFromUrl", opts);
          await this.init();
          return this._request("addFileFromUrl", { path, url: String(url) });
        }
        async registerIncludeDir(path) {
          await this.init();
          return this._request("registerIncludeDir", { path });
        }
        async hasFile(path) {
          await this.init();
          return this._request("hasFile", { path });
        }
        /** The file's bytes from the worker-side virtual FS (store
         *  included, like Tinyc.readFileAsync); rejects by name when the
         *  path is not there. */
        async readFile(path) {
          await this.init();
          return this._request("readFile", { path });
        }
        async readTextFile(path) {
          await this.init();
          return this._request("readTextFile", { path });
        }
        async removeFile(path) {
          await this.init();
          return this._request("removeFile", { path });
        }
        async clearFiles() {
          await this.init();
          return this._request("clearFiles", {});
        }
        async listFiles(prefix = "/") {
          await this.init();
          return this._request("listFiles", { prefix });
        }
        /** Resolve once the worker-side virtual FS's queued store
         *  writes and deletes have landed (Tinyc.whenIdle). */
        async whenIdle() {
          await this.init();
          return this._request("whenIdle", {});
        }
        /** Read a file out of the worker-side virtual FS, store
         *  included — the Tinyc.exportFileAsync surface, including its
         *  module-form gate: on the wasm32 target a compiled product
         *  leaves only as the runnable JS bundle (exportRunnableJs).
         *  Rejects by name when the path is not there, and when a read
         *  genuinely fails, exactly as on a direct instance. */
        async exportFile(path) {
          await this.init();
          return this._request("exportFile", { path });
        }
        /** exportFile as a Blob (built on the main thread from the
         *  exported bytes), mirroring Tinyc.exportBlob. */
        async exportBlob(path, type = "application/octet-stream") {
          const bytes = await this.exportFile(path);
          return new Blob([bytes], { type });
        }
        /** Export a compiled wasm32 product as a JS product file
         *  (Tinyc.exportRunnableJs): resolves to the file's text.
         *  The options object crosses with the request, so it is
         *  limited to data: a transport or runtime option carrying
         *  functions or live objects cannot cross, and the direct
         *  instance is the surface for those. */
        async exportRunnableJs(path, options) {
          await this.init();
          return this._request("exportRunnableJs", { path, options });
        }
        /** Command-line mode inside the worker; resolves to the exit code. */
        async runCli(args = []) {
          await this.init();
          return this._request("callMain", { args: args.map(String) });
        }
        /** The asynchronous command line (Tinyc.callMainAsync): URL
         *  arguments — include/library directories, input files, zip
         *  packages — are fetched inside the worker before compiling,
         *  so the URL forms runCli's synchronous callMain rejects by
         *  name work here. Resolves to the exit code. */
        async callMainAsync(args = []) {
          await this.init();
          return this._request("callMainAsync", { args: args.map(String) });
        }
        /** Run a standalone product held in the worker-side virtual FS
         *  (Tinyc.runWasmFile): resolves to the entry's return value.
         *  Only data-carrying options cross — args, entry, callArgs,
         *  env, stdin (bytes or string), heapBase; io / shims / imports
         *  are rejected by name. */
        async runWasmFile(path, options = {}) {
          options ??= {};
          checkRunOptions(
            "runWasmFile",
            options,
            /* @__PURE__ */ new Set(["args", "entry", "callArgs", "env", "stdin", "heapBase"]),
            RUN_UNPOSTABLE
          );
          await this.init();
          return this._request("runWasmFile", {
            path,
            args: (options.args ?? []).map(String),
            entry: options.entry,
            callArgs: options.callArgs,
            env: options.env,
            stdin: options.stdin,
            heapBase: options.heapBase
          });
        }
        /** Create a fine-grained state inside the worker and return its
         *  main-thread proxy (TinycWorkerState). The worker keeps the
         *  real TinycState under a handle; release it with the proxy's
         *  delete() (or terminate()). */
        async createState() {
          await this.init();
          const { stateId } = await this._request("createState", {});
          return new TinycWorkerState(this, stateId);
        }
        /** Execute compiled product bytes inside the worker (the
         *  execution behind TinycState.run's 'subprocess' mode): the
         *  worker runs them on its own instance, and this resolves to
         *  a status object { kind: 'exited', exitCode }. A guest
         *  failure that kills the worker-side run rejects instead -
         *  the browser has no signal to report. */
        async runProduct(bytes, { args = [], path = "main.wasm" } = {}) {
          await this.init();
          const result = await this._request("runProduct", {
            bytes: bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes),
            args: args.map(String),
            path
          });
          return { kind: "exited", exitCode: result.exitCode };
        }
        /** Shims cannot be registered from the main thread on a
         *  TinycWorker: the function would have to cross postMessage.
         *  Use the constructor's shimModules option instead. */
        registerShim() {
          throw shimBoundaryError("registerShim");
        }
        registerShims() {
          throw shimBoundaryError("registerShims");
        }
        terminate() {
          this._worker.terminate();
          for (const entry of this._pending.values()) {
            entry.reject(new Error("tinyc: worker terminated"));
          }
          this._pending.clear();
        }
      };
      TinycWorkerState = class {
        constructor(worker, stateId) {
          this._worker = worker;
          this._stateId = stateId;
          this._deleted = false;
        }
        async _call(method, args) {
          if (this._deleted) {
            throw new Error(
              `tinyc: TinycWorkerState.${method}: this state has been deleted`
            );
          }
          return this._worker._request("stateCall", {
            stateId: this._stateId,
            method,
            args
          });
        }
        setLibPath(path) {
          return this._call("setLibPath", [path]);
        }
        setOptions(str) {
          return this._call("setOptions", [String(str)]);
        }
        addIncludePath(path) {
          return this._call("addIncludePath", [path]);
        }
        addSysincludePath(path) {
          return this._call("addSysincludePath", [path]);
        }
        addLibraryPath(path) {
          return this._call("addLibraryPath", [path]);
        }
        addLibrary(name) {
          return this._call("addLibrary", [name]);
        }
        defineSymbol(sym, value = "1") {
          return this._call("defineSymbol", [sym, value]);
        }
        undefineSymbol(sym) {
          return this._call("undefineSymbol", [sym]);
        }
        setOutputType(type) {
          return this._call("setOutputType", [type]);
        }
        addFile(path) {
          return this._call("addFile", [path]);
        }
        compileString(source) {
          return this._call("compileString", [String(source)]);
        }
        compileFile(path) {
          return this._call("compileFile", [path]);
        }
        outputFile(path) {
          return this._call("outputFile", [path]);
        }
        relocate() {
          return this._call("relocate", []);
        }
        getSymbol(name) {
          return this._call("getSymbol", [name]);
        }
        async addIncludePathFromUrl(url, opts = {}) {
          checkNoFetchImpl("addIncludePathFromUrl", opts);
          return this._call("addIncludePathFromUrl", [String(url)]);
        }
        async addSysincludePathFromUrl(url, opts = {}) {
          checkNoFetchImpl("addSysincludePathFromUrl", opts);
          return this._call("addSysincludePathFromUrl", [String(url)]);
        }
        async addLibraryPathFromUrl(url, opts = {}) {
          checkNoFetchImpl("addLibraryPathFromUrl", opts);
          return this._call("addLibraryPathFromUrl", [String(url)]);
        }
        async addFileFromUrl(url, opts = {}) {
          checkNoFetchImpl("addFileFromUrl", opts);
          return this._call("addFileFromUrl", [String(url)]);
        }
        async compileStringAsync(source, opts = {}) {
          checkNoFetchImpl("compileStringAsync", opts);
          return this._call("compileStringAsync", [String(source)]);
        }
        async compileFileAsync(path, opts = {}) {
          checkNoFetchImpl("compileFileAsync", opts);
          return this._call("compileFileAsync", [path]);
        }
        async addLibraryAsync(name, opts = {}) {
          checkNoFetchImpl("addLibraryAsync", opts);
          return this._call("addLibraryAsync", [name]);
        }
        /** Run the compiled program inside the hosting worker (the
         *  direct state's in-process mode, one worker further in).
         *  Data options cross — entry, callArgs, env, stdin, heapBase,
         *  outputPath; io / shims / imports and mode: 'subprocess' are
         *  rejected by name. Resolves to the exit code or the entry's
         *  return value, as TinycState.run does. */
        async run(args = [], options = {}) {
          options ??= {};
          if (options.mode === "subprocess") {
            throw new Error(
              `tinyc: TinycWorkerState.run cannot take mode "subprocess": the run already executes inside the TinycWorker's worker; a nested delegation worker is not part of the worker protocol. Drop the mode \u2014 the run is in-process there \u2014 or run the product from the main thread with TinycWorker.runProduct.`
            );
          }
          checkRunOptions(
            "run",
            options,
            /* @__PURE__ */ new Set(["mode", "entry", "callArgs", "env", "stdin", "heapBase", "outputPath"]),
            {
              ...RUN_UNPOSTABLE,
              workerUrl: "it only selects the worker for a subprocess run, which the worker protocol does not offer (see the mode note)"
            }
          );
          return this._call("run", [args.map(String), {
            entry: options.entry,
            callArgs: options.callArgs,
            env: options.env,
            stdin: options.stdin,
            heapBase: options.heapBase,
            outputPath: options.outputPath
          }]);
        }
        /** A state's IO is functions; they cannot cross postMessage.
         *  Guest output already arrives through the TinycWorker's io
         *  channel — set it there (constructor or TinycWorker.setIO). */
        setIO() {
          throw new Error(
            "tinyc: TinycWorkerState.setIO cannot work: IO functions cannot cross postMessage. Guest output from states inside the worker arrives through the TinycWorker io channel; set it on the TinycWorker (constructor io option or TinycWorker.setIO)."
          );
        }
        async delete() {
          if (this._deleted) return;
          await this._worker._request("deleteState", { stateId: this._stateId });
          this._deleted = true;
        }
        [Symbol.asyncDispose]() {
          return this.delete();
        }
      };
      isDedicatedWorker = typeof DedicatedWorkerGlobalScope !== "undefined" && typeof self !== "undefined" && self instanceof DedicatedWorkerGlobalScope;
      if (isDedicatedWorker) {
        let instancePromise = null;
        const workerIO = {
          out: (text) => self.postMessage({ type: "io", stream: "out", text }),
          err: (text) => self.postMessage({ type: "io", stream: "err", text }),
          in: () => null
        };
        async function getInstance(payload) {
          if (!instancePromise) {
            instancePromise = (async () => {
              const opts = {
                io: workerIO,
                sysroot: payload?.sysroot,
                target: payload?.target,
                baseUrl: payload?.baseUrl,
                transport: payload?.transport
              };
              const instance = await loadTinyc(opts);
              if (Array.isArray(payload?.shimModules)) {
                for (const url of payload.shimModules) {
                  const mod = await import(
                    /* @vite-ignore */
                    url
                  );
                  if (mod?.default && typeof mod.default === "object") {
                    instance.registerShims(mod.default);
                  }
                }
              }
              return instance;
            })();
          }
          return instancePromise;
        }
        const hostedStates = /* @__PURE__ */ new Map();
        let nextStateId = 1;
        const STATE_CALLS = {
          setLibPath: (s, a) => s.setLibPath(a[0]),
          setOptions: (s, a) => s.setOptions(a[0]),
          addIncludePath: (s, a) => s.addIncludePath(a[0]),
          addSysincludePath: (s, a) => s.addSysincludePath(a[0]),
          addLibraryPath: (s, a) => s.addLibraryPath(a[0]),
          addLibrary: (s, a) => s.addLibrary(a[0]),
          defineSymbol: (s, a) => s.defineSymbol(a[0], a[1]),
          undefineSymbol: (s, a) => s.undefineSymbol(a[0]),
          setOutputType: (s, a) => s.setOutputType(a[0]),
          addFile: (s, a) => s.addFile(a[0]),
          compileString: (s, a) => s.compileString(a[0]),
          compileFile: (s, a) => s.compileFile(a[0]),
          addIncludePathFromUrl: (s, a) => s.addIncludePathFromUrl(a[0]),
          addSysincludePathFromUrl: (s, a) => s.addSysincludePathFromUrl(a[0]),
          addLibraryPathFromUrl: (s, a) => s.addLibraryPathFromUrl(a[0]),
          addFileFromUrl: (s, a) => s.addFileFromUrl(a[0]),
          compileStringAsync: (s, a) => s.compileStringAsync(a[0]),
          compileFileAsync: (s, a) => s.compileFileAsync(a[0]),
          addLibraryAsync: (s, a) => s.addLibraryAsync(a[0]),
          outputFile: (s, a) => s.outputFile(a[0]),
          relocate: (s) => s.relocate(),
          getSymbol: (s, a) => s.getSymbol(a[0]),
          run: (s, a) => s.run(a[0] ?? [], a[1] ?? {})
        };
        const handlers = {
          async init(payload) {
            const instance = await getInstance(payload);
            return {
              ready: true,
              fsBackend: instance.fsBackend,
              target: instance.target,
              canRun: instance.canRun,
              nativeMode: instance.nativeMode
            };
          },
          async addFile(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            if (typeof payload.content === "string") {
              return instance.addFileSync(payload.path, payload.content);
            }
            return instance.addFileSync(payload.path, new Uint8Array(payload.content));
          },
          async addFileFromUrl(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.addFileFromUrl(payload.path, payload.url);
          },
          async registerIncludeDir(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.registerIncludeDir(payload.path);
          },
          async hasFile(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.hasFile(payload.path);
          },
          async readFile(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.readFileAsync(payload.path);
          },
          async readTextFile(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.readTextFileAsync(payload.path);
          },
          async removeFile(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.removeFile(payload.path);
          },
          async clearFiles(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.clearFiles();
          },
          async listFiles(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.listFiles(payload.prefix ?? "/");
          },
          async whenIdle(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            await instance.whenIdle();
            return null;
          },
          async exportFile(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.exportFileAsync(payload.path);
          },
          async exportRunnableJs(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.exportRunnableJs(payload.path, payload.options ?? {});
          },
          async compileString(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.compileString(payload.source, payload.opts ?? {});
          },
          async compileFile(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            if (payload.content !== void 0) {
              if (typeof payload.content === "string") {
                instance.addFileSync(payload.path, payload.content);
              } else {
                instance.addFileSync(payload.path, new Uint8Array(payload.content));
              }
            }
            const state = instance.createState();
            try {
              return state.compileFile(payload.path);
            } finally {
              state.delete();
            }
          },
          async callMain(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.callMain(payload.args ?? []);
          },
          async callMainAsync(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.callMainAsync(payload.args ?? []);
          },
          async runWasmFile(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            return instance.runWasmFile(payload.path, {
              args: payload.args ?? [],
              entry: payload.entry,
              callArgs: payload.callArgs,
              env: payload.env,
              stdin: payload.stdin,
              heapBase: payload.heapBase
            });
          },
          async createState(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            const state = instance.createState();
            const stateId = nextStateId++;
            hostedStates.set(stateId, state);
            return { stateId };
          },
          async stateCall(payload, payloadInit) {
            await getInstance(payloadInit);
            const state = hostedStates.get(payload.stateId);
            if (!state) {
              throw new Error(
                `tinyc: stateCall for unknown or deleted state id: ${payload.stateId}`
              );
            }
            const fn = STATE_CALLS[payload.method];
            if (!fn) {
              throw new Error(
                `tinyc: TinycWorkerState method is not part of the worker protocol: ${payload.method}`
              );
            }
            return fn(state, payload.args ?? []);
          },
          async deleteState(payload, payloadInit) {
            await getInstance(payloadInit);
            const state = hostedStates.get(payload.stateId);
            if (state) {
              hostedStates.delete(payload.stateId);
              state.delete();
            }
            return null;
          },
          async runProduct(payload, payloadInit) {
            const instance = await getInstance(payloadInit);
            const bytes = payload.bytes instanceof Uint8Array ? payload.bytes : new Uint8Array(payload.bytes);
            const exitCode = await executeProductBytes(instance, bytes, {
              path: payload.path ?? "main.wasm",
              args: (payload.args ?? []).map(String),
              io: normalizeIO(workerIO)
            });
            return { exitCode };
          }
        };
        let initPayload = null;
        let threadMode = false;
        self.addEventListener("message", async (ev) => {
          if (ev.data && ev.data.type === "tinyc-thread-boot") {
            threadMode = true;
            startThreadWorker(ev.data, {
              manifestToLibrary,
              libraryFromBytes,
              parseImportTypes,
              makeWrapperFunction,
              createWasiShim,
              createShimContext,
              canonicalModulePath,
              libraryNameForms,
              evaluateJsModule,
              fileShimsFactory: createFileShims
            }, self);
            return;
          }
          if (threadMode) return;
          const { id, type, payload } = ev.data ?? {};
          if (type === "init") initPayload = payload;
          const handler = handlers[type];
          if (!handler) {
            self.postMessage({
              id,
              ok: false,
              error: { name: "TinycWorkerError", message: `unknown message type: ${type}` }
            });
            return;
          }
          try {
            const result = await handler(payload, initPayload);
            flushIO(workerIO);
            self.postMessage({ id, ok: true, result });
          } catch (err) {
            self.postMessage({
              id,
              ok: false,
              error: { name: err?.name ?? "Error", message: err?.message ?? String(err) }
            });
          }
        });
      }
      worker_default = TinycWorker;
    }
  });

  // index.mjs
  function createProcess2(options = {}) {
    return createProcess({
      fileSystemResolver: withFileResolution,
      fileLayerFactory: createWasiFileLayer,
      fileShimsFactory: createFileShims,
      ...options
    });
  }
  function isRunnableTarget(target) {
    return Boolean(TARGETS[target]?.runnable);
  }
  function targetModuleFiles(target) {
    return { envelopeFile: `tcc-${target}.tinyc.js` };
  }
  function assertKnownTarget(target) {
    if (!Object.hasOwn(TARGETS, target)) {
      throw new TinycError(
        `tinyc: unknown target "${target}". Supported targets: ${SUPPORTED_TARGETS.join(", ")}`
      );
    }
  }
  function isModuleFsNotPresent(err) {
    return !!err && err.name === "ErrnoError" && err.errno === 44;
  }
  function describeModuleFsError(err) {
    if (err && err.name === "ErrnoError") {
      return `ErrnoError ${err.errno}${err.code ? ` (${err.code})` : ""}`;
    }
    return err && err.message ? err.message : String(err);
  }
  function contentToBytesSync(content) {
    if (typeof content === "string") return textEncoder2.encode(content);
    if (content instanceof Uint8Array) return new Uint8Array(content);
    if (content instanceof ArrayBuffer) return new Uint8Array(content);
    if (typeof Blob !== "undefined" && content instanceof Blob) return null;
    throw new TinycError(
      "tinyc: addFile content must be a string, Uint8Array, ArrayBuffer, File or Blob"
    );
  }
  async function contentToBytes(content) {
    const syncBytes = contentToBytesSync(content);
    if (syncBytes) return syncBytes;
    return new Uint8Array(await content.arrayBuffer());
  }
  function writeModuleData(instance, data, options = {}) {
    const memory = instance.exports.memory;
    if (!memory) throw new TinycError("tinyc: writeModuleData: module exports no memory");
    const chunk = typeof data === "string" ? textEncoder2.encode(data) : data;
    const malloc = instance.exports.malloc ?? instance.exports._malloc;
    let ptr;
    let free = null;
    if (typeof malloc === "function" && options.offset === void 0) {
      ptr = malloc(chunk.length);
      if (!ptr && chunk.length > 0) throw new TinycError("tinyc: writeModuleData: malloc returned null");
      const freeFn = instance.exports.free ?? instance.exports._free;
      if (typeof freeFn === "function") free = () => freeFn(ptr);
    } else if (options.offset !== void 0) {
      ptr = typeof options.offset === "function" ? options.offset(chunk.length) : options.offset;
    } else {
      throw new TinycError(
        "tinyc: writeModuleData needs an exported malloc or options.offset"
      );
    }
    new Uint8Array(memory.buffer).set(chunk, ptr);
    return { ptr, length: chunk.length, free };
  }
  function readModuleData(instance, ptr, length) {
    const memory = instance.exports.memory;
    if (!memory) throw new TinycError("tinyc: readModuleData: module exports no memory");
    return new Uint8Array(memory.buffer).slice(ptr, ptr + length);
  }
  function readModuleCString(instance, ptr, maxLength = 1 << 16) {
    const memory = instance.exports.memory;
    if (!memory) throw new TinycError("tinyc: readModuleCString: module exports no memory");
    const m = new Uint8Array(memory.buffer);
    let end = ptr;
    while (end < m.length && end - ptr < maxLength && m[end] !== 0) end++;
    return textDecoder2.decode(m.subarray(ptr, end));
  }
  function splitOptionString(str) {
    const tokens = [];
    let cur = null;
    let quoted = false;
    for (let i = 0; i < str.length; i++) {
      const c = str[i];
      if (cur === null) {
        if (c <= " ") continue;
        cur = "";
      }
      if (c === "\\" && (str[i + 1] === '"' || str[i + 1] === "\\")) {
        cur += str[++i];
        continue;
      }
      if (c === '"') {
        quoted = !quoted;
        continue;
      }
      if (!quoted && c <= " ") {
        tokens.push(cur);
        cur = null;
        continue;
      }
      cur += c;
    }
    if (quoted) {
      throw new TinycError(
        `tinyc: setOptions: unterminated double quote in ${JSON.stringify(str)}`
      );
    }
    if (cur !== null) tokens.push(cur);
    return tokens;
  }
  function joinOptionTokens(tokens) {
    return tokens.map((tok) => {
      const esc = tok.replace(/\\/g, "\\\\").replace(/"/g, '\\"');
      return /[\s"]/.test(tok) ? `"${esc}"` : esc;
    }).join(" ");
  }
  function isHttpUrl(s) {
    return typeof s === "string" && (s.startsWith("http://") || s.startsWith("https://"));
  }
  function urlBasename(url) {
    const slash = url.lastIndexOf("/");
    return slash >= 0 ? url.slice(slash + 1) : url;
  }
  function urlParent(url) {
    const slash = url.lastIndexOf("/");
    return slash > 0 ? url.slice(0, slash) : url;
  }
  function urlJoin(dirUrl, name) {
    return dirUrl.endsWith("/") ? dirUrl + name : `${dirUrl}/${name}`;
  }
  function isZipBytes(bytes) {
    return bytes.length >= 4 && bytes[0] === 80 && bytes[1] === 75 && bytes[2] === 3 && bytes[3] === 4;
  }
  function isSourceName(name) {
    return name.endsWith(".c") || name.endsWith(".S") || name.endsWith(".s");
  }
  function isBinaryUnitName(name) {
    return name.endsWith(".o") || name.endsWith(".a") || name.endsWith(".so") || name.endsWith(".dll") || name.endsWith(".dylib") || name.endsWith(".def");
  }
  function libraryFileNames(name, target) {
    if (name.startsWith(":")) return [name.slice(1)];
    const t = String(target ?? "");
    if (t.includes("mingw")) {
      return [
        `${name}.def`,
        `lib${name}.def`,
        `${name}.dll`,
        `lib${name}.dll`,
        `lib${name}.a`
      ];
    }
    if (t.includes("darwin")) {
      return [`lib${name}.dylib`, `lib${name}.tbd`, `lib${name}.a`];
    }
    return [`lib${name}.so`, `lib${name}.a`];
  }
  function fileBytesAreExec(bytes) {
    if (bytes.length >= 64 && bytes[0] === 127 && bytes[1] === 69 && bytes[2] === 76 && bytes[3] === 70) {
      const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
      const is64 = bytes[4] === 2;
      if (bytes[5] !== 1) return false;
      const phoff = is64 ? Number(dv.getBigUint64(32, true)) : dv.getUint32(28, true);
      const phentsize = dv.getUint16(is64 ? 54 : 42, true);
      const phnum = dv.getUint16(is64 ? 56 : 44, true);
      let hasInterp = false;
      let dynOff = 0;
      for (let i = 0; i < phnum; i++) {
        const off = phoff + i * phentsize;
        if (off + 4 > bytes.length) break;
        const type = dv.getUint32(off, true);
        if (type === 3) hasInterp = true;
        if (type === 2) dynOff = is64 ? Number(dv.getBigUint64(off + 8, true)) : dv.getUint32(off + 4, true);
      }
      if (!hasInterp) return false;
      if (dynOff) {
        let p = dynOff;
        for (; ; ) {
          if (p + (is64 ? 16 : 8) > bytes.length) break;
          const tag = is64 ? Number(dv.getBigInt64(p, true)) : dv.getInt32(p, true);
          if (tag === 0) break;
          if (tag === 14) return false;
          p += is64 ? 16 : 8;
        }
      }
      return true;
    }
    if (bytes.length >= 64 && bytes[0] === 77 && bytes[1] === 90) {
      const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
      const peoff = dv.getUint32(60, true);
      if (peoff + 24 <= bytes.length && bytes[peoff] === 80 && bytes[peoff + 1] === 69 && bytes[peoff + 2] === 0 && bytes[peoff + 3] === 0) {
        const chars = dv.getUint16(peoff + 4 + 18, true);
        return (chars & 8192) === 0;
      }
    }
    return false;
  }
  function fileBytesAreProgram(bytes) {
    if (fileBytesAreExec(bytes)) return true;
    if (bytes.length >= 8 && bytes[0] === 0 && bytes[1] === 97 && bytes[2] === 115 && bytes[3] === 109 && typeof WebAssembly !== "undefined") {
      try {
        const mod = new WebAssembly.Module(bytes);
        const exports = new Set(
          WebAssembly.Module.exports(mod).map((e) => e.name)
        );
        const importsMemory = WebAssembly.Module.imports(mod).some((i) => i.kind === "memory");
        return !importsMemory && exports.has("memory") && (exports.has("main") || exports.has("_start"));
      } catch {
        return false;
      }
    }
    if (isDylinkUnit(bytes)) {
      try {
        return libraryFromBytes("/probe", bytes).meta.flavor === 1;
      } catch {
        return false;
      }
    }
    return false;
  }
  function makeBitReader(bytes) {
    return { bytes, pos: 0, bitbuf: 0, bitcnt: 0 };
  }
  function inflateBits(b, need) {
    let val = b.bitbuf;
    while (b.bitcnt < need) {
      if (b.pos >= b.bytes.length) throw new TinycError("tinyc: corrupt deflate stream");
      val |= b.bytes[b.pos++] << b.bitcnt;
      b.bitcnt += 8;
    }
    b.bitbuf = val >> need;
    b.bitcnt -= need;
    return val & (1 << need) - 1;
  }
  function buildHuffman(lengths) {
    const counts = new Array(16).fill(0);
    for (const l of lengths) {
      if (l > 15) throw new TinycError("tinyc: corrupt deflate stream");
      counts[l]++;
    }
    const symbols = [];
    if (counts[0] === lengths.length) return { counts, symbols };
    let left = 1;
    for (let len = 1; len < 16; len++) {
      left = (left << 1) - counts[len];
      if (left < 0) throw new TinycError("tinyc: corrupt deflate stream");
    }
    const offs = new Array(16).fill(0);
    for (let len = 1; len < 15; len++) offs[len + 1] = offs[len] + counts[len];
    lengths.forEach((l, i) => {
      if (l) symbols[offs[l]++] = i;
    });
    return { counts, symbols };
  }
  function huffmanDecode(b, h) {
    let code = 0, first = 0, index = 0;
    for (let len = 1; len < 16; len++) {
      code |= inflateBits(b, 1);
      const count = h.counts[len];
      if (code - count < first) return h.symbols[index + (code - first)];
      index += count;
      first = first + count << 1;
      code <<= 1;
    }
    throw new TinycError("tinyc: corrupt deflate stream");
  }
  function inflateRaw(data, expectedSize) {
    const b = makeBitReader(data);
    const out = new Uint8Array(expectedSize);
    let outLen = 0;
    for (; ; ) {
      const last = inflateBits(b, 1);
      const type = inflateBits(b, 2);
      if (type === 0) {
        b.bitbuf = 0;
        b.bitcnt = 0;
        if (b.pos + 4 > data.length) throw new TinycError("tinyc: corrupt deflate stream");
        const len = data[b.pos] | data[b.pos + 1] << 8;
        const nlen = data[b.pos + 2] | data[b.pos + 3] << 8;
        if (len !== (nlen ^ 65535)) throw new TinycError("tinyc: corrupt deflate stream");
        b.pos += 4;
        if (b.pos + len > data.length || outLen + len > expectedSize) {
          throw new TinycError("tinyc: corrupt deflate stream");
        }
        out.set(data.subarray(b.pos, b.pos + len), outLen);
        outLen += len;
        b.pos += len;
      } else if (type === 1 || type === 2) {
        let lit, dist;
        if (type === 1) {
          const lengths = new Array(288);
          for (let i = 0; i < 144; i++) lengths[i] = 8;
          for (let i = 144; i < 256; i++) lengths[i] = 9;
          for (let i = 256; i < 280; i++) lengths[i] = 7;
          for (let i = 280; i < 288; i++) lengths[i] = 8;
          lit = buildHuffman(lengths);
          dist = buildHuffman(new Array(32).fill(5));
        } else {
          const ORDER = [16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15];
          const hlit = inflateBits(b, 5) + 257;
          const hdist = inflateBits(b, 5) + 1;
          const hclen = inflateBits(b, 4) + 4;
          if (hlit > 288 || hdist > 32) throw new TinycError("tinyc: corrupt deflate stream");
          const lengths = new Array(288 + 32).fill(0);
          for (let i2 = 0; i2 < hclen; i2++) lengths[ORDER[i2]] = inflateBits(b, 3);
          const code = buildHuffman(lengths.slice(0, 19));
          const n = hlit + hdist;
          let i = 0;
          while (i < n) {
            const sym = huffmanDecode(b, code);
            if (sym < 16) {
              lengths[i++] = sym;
            } else if (sym === 16) {
              if (i === 0) throw new TinycError("tinyc: corrupt deflate stream");
              let rep = 3 + inflateBits(b, 2);
              if (i + rep > n) throw new TinycError("tinyc: corrupt deflate stream");
              while (rep-- > 0) {
                lengths[i] = lengths[i - 1];
                i++;
              }
            } else if (sym === 17) {
              let rep = 3 + inflateBits(b, 3);
              if (i + rep > n) throw new TinycError("tinyc: corrupt deflate stream");
              while (rep-- > 0) lengths[i++] = 0;
            } else {
              let rep = 11 + inflateBits(b, 7);
              if (i + rep > n) throw new TinycError("tinyc: corrupt deflate stream");
              while (rep-- > 0) lengths[i++] = 0;
            }
          }
          lit = buildHuffman(lengths.slice(0, hlit));
          dist = buildHuffman(lengths.slice(hlit, hlit + hdist));
        }
        for (; ; ) {
          const sym = huffmanDecode(b, lit);
          if (sym < 256) {
            if (outLen >= expectedSize) throw new TinycError("tinyc: corrupt deflate stream");
            out[outLen++] = sym;
          } else if (sym === 256) {
            break;
          } else {
            const li = sym - 257;
            if (li >= 29) throw new TinycError("tinyc: corrupt deflate stream");
            let len = INFLATE_LEN_BASE[li];
            if (INFLATE_LEN_EXTRA[li]) len += inflateBits(b, INFLATE_LEN_EXTRA[li]);
            const dsym = huffmanDecode(b, dist);
            if (dsym >= 30) throw new TinycError("tinyc: corrupt deflate stream");
            let d = INFLATE_DIST_BASE[dsym];
            if (INFLATE_DIST_EXTRA[dsym]) d += inflateBits(b, INFLATE_DIST_EXTRA[dsym]);
            if (d > outLen || outLen + len > expectedSize) {
              throw new TinycError("tinyc: corrupt deflate stream");
            }
            while (len-- > 0) {
              out[outLen] = out[outLen - d];
              outLen++;
            }
          }
        }
      } else {
        throw new TinycError("tinyc: corrupt deflate stream");
      }
      if (last) break;
    }
    if (outLen !== expectedSize) throw new TinycError("tinyc: corrupt zip package");
    return out;
  }
  function zipEntryNameSafe(name) {
    if (name.startsWith("/") || name.startsWith("\\")) return false;
    return !name.split("/").some((seg) => seg === "..");
  }
  function unzipEntries(bytes) {
    const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    let eocd = -1;
    const minPos = Math.max(0, bytes.length - 65557);
    for (let i = bytes.length - 22; i >= minPos; i--) {
      if (bytes[i] === 80 && bytes[i + 1] === 75 && bytes[i + 2] === 5 && bytes[i + 3] === 6) {
        eocd = i;
        break;
      }
    }
    if (eocd < 0) throw new TinycError("tinyc: not a zip package");
    const count = dv.getUint16(eocd + 10, true);
    let pos = dv.getUint32(eocd + 16, true);
    const entries = [];
    for (let i = 0; i < count; i++) {
      if (pos + 46 > bytes.length || dv.getUint32(pos, true) !== 33639248) {
        throw new TinycError("tinyc: corrupt zip package");
      }
      const method = dv.getUint16(pos + 10, true);
      const csize = dv.getUint32(pos + 20, true);
      const usize = dv.getUint32(pos + 24, true);
      const nlen = dv.getUint16(pos + 28, true);
      const elen = dv.getUint16(pos + 30, true);
      const clen = dv.getUint16(pos + 32, true);
      const lhoff = dv.getUint32(pos + 42, true);
      const name = textDecoder2.decode(bytes.subarray(pos + 46, pos + 46 + nlen));
      pos += 46 + nlen + elen + clen;
      if (name.endsWith("/")) continue;
      if (!zipEntryNameSafe(name)) {
        throw new TinycError(`tinyc: zip entry '${name}' is not a safe relative path`);
      }
      if (lhoff + 30 > bytes.length || dv.getUint32(lhoff, true) !== 67324752) {
        throw new TinycError("tinyc: corrupt zip package");
      }
      const dataOff = lhoff + 30 + dv.getUint16(lhoff + 26, true) + dv.getUint16(lhoff + 28, true);
      const data = bytes.subarray(dataOff, dataOff + csize);
      let content;
      if (method === 0) {
        if (csize !== usize) throw new TinycError("tinyc: corrupt zip package");
        content = new Uint8Array(data);
      } else if (method === 8) {
        content = inflateRaw(data, usize);
      } else {
        throw new TinycError(
          `tinyc: zip entry '${name}' uses an unsupported compression method`
        );
      }
      entries.push({ name, bytes: content });
    }
    return entries;
  }
  function scanIncludeLines(text) {
    const out = [];
    for (const line of text.split("\n")) {
      const m = /^\s*#\s*include(?:_next)?\s*(?:"([^"]+)"|<([^>]+)>)/.exec(line);
      if (m) out.push({ name: m[1] ?? m[2], quoted: m[1] !== void 0 });
    }
    return out;
  }
  function standaloneRunFileSystem(instance, base) {
    return withProductSysrootView(
      base ?? instanceFileSystem(instance),
      () => NO_LOADED_UNITS
    );
  }
  function executeProductBytes(instance, bytes, opts) {
    const io = opts.io;
    if (isDylinkUnit(bytes)) {
      const proc = instance.createProcess({
        io,
        args: [opts.path, ...opts.args],
        env: opts.env,
        stdin: opts.stdin,
        shims: opts.shims,
        imports: opts.imports,
        threads: true,
        baseUrl: opts.baseUrl
      });
      return Promise.resolve(proc.runMainModule(bytes, {
        path: opts.path,
        entry: opts.entry,
        callArgs: opts.callArgs
      })).then((result2) => {
        flushIO(io);
        if (result2 && typeof result2 === "object" && "exitCode" in result2) {
          return result2.exitCode;
        }
        return result2;
      });
    }
    let entry = opts.entry;
    let callArgs = opts.callArgs;
    let module = bytes;
    if (entry === void 0) {
      module = new WebAssembly.Module(bytes);
      const names = new Set(WebAssembly.Module.exports(module).map((e) => e.name));
      if (!names.has("_start") && names.has("main")) {
        entry = "main";
        callArgs = [0, 0];
      }
    }
    const runOptions = {
      args: [opts.path, ...opts.args],
      entry,
      callArgs,
      env: opts.env,
      imports: opts.imports,
      shims: opts.shims,
      stdin: opts.stdin,
      heapBase: opts.heapBase,
      fileSystem: standaloneRunFileSystem(
        instance,
        withFileResolution(
          instanceFileSystem(instance),
          { baseHref: opts.baseUrl }
        )
      ),
      fileLayerFactory: createWasiFileLayer,
      fileShimsFactory: createFileShims,
      _instanceShims: instance._shims,
      _libtcc1: instance._libtcc1Exports,
      io: textIOToByteIO(io)
    };
    const wasmModule = module instanceof WebAssembly.Module ? module : new WebAssembly.Module(module);
    const usesAsyncShims = WebAssembly.Module.imports(wasmModule).some((imp) => imp.module === "env" && XPORT_ASYNC_SHIMS.has(imp.name) || isFileOpenImport(imp.module, imp.name));
    if (usesAsyncShims && jspiAvailable()) {
      return Promise.resolve(runWasmModule(wasmModule, runOptions)).then((result2) => {
        flushIO(io);
        if (result2 && typeof result2 === "object" && "exitCode" in result2) {
          return result2.exitCode;
        }
        return result2;
      });
    }
    const result = runWasmModuleSync(wasmModule, runOptions);
    flushIO(io);
    if (result && typeof result === "object" && "exitCode" in result) {
      return result.exitCode;
    }
    return result;
  }
  function isJoinedUrlArg(s) {
    return /^-[IL]https?:\/\//.test(s) || s.startsWith("-isystemhttp://") || s.startsWith("-isystemhttps://");
  }
  function compilerUrlArg(list) {
    let i = 0;
    for (; i < list.length; i++) {
      if (list[i] === "-run") {
        i++;
        break;
      }
      if (isHttpUrl(list[i]) || isJoinedUrlArg(list[i])) return list[i];
    }
    if (i < list.length && (isHttpUrl(list[i]) || isJoinedUrlArg(list[i]))) return list[i];
    return null;
  }
  function spanHasInputFile(span) {
    for (let i = 0; i < span.length; i++) {
      const a = span[i];
      if (a === "-B" || a === "-mfloat-abi") {
        i++;
        continue;
      }
      if (a === "-" || !a.startsWith("-")) return true;
    }
    return false;
  }
  function runnableProductUnits(bytes, readSysrootUnit, libtcc1Exports) {
    const bundled = /* @__PURE__ */ new Map();
    const needed = [];
    const bodies = [];
    const queue = [];
    const bundleUnit = (file, unitBytes) => {
      if (bundled.has(file)) return;
      bundled.set(file, unitBytes);
      const lib = libraryFromBytes("/probe", unitBytes);
      bodies.push(lib.bodyBytes);
      for (const dep of lib.manifest.needed ?? []) {
        queue.push({ name: dep });
      }
      const variant = SIMD_VARIANT_FILES.get(file);
      if (variant !== void 0 && !bundled.has(variant)) {
        const variantBytes = readSysrootUnit(variant);
        if (variantBytes !== null && isDylinkUnit(variantBytes)) {
          bundleUnit(variant, variantBytes);
        }
      }
    };
    if (isDylinkUnit(bytes)) {
      const lib = libraryFromBytes("/probe", bytes);
      for (const dep of lib.manifest.needed ?? []) {
        queue.push({ name: dep });
      }
      bodies.push(lib.bodyBytes);
    } else {
      bodies.push(bytes);
    }
    const seen = /* @__PURE__ */ new Set();
    while (queue.length) {
      const { name } = queue.shift();
      if (seen.has(name)) continue;
      seen.add(name);
      let hit = null;
      for (const form of libraryNameForms(name)) {
        const unitBytes = readSysrootUnit(form);
        if (unitBytes !== null && isDylinkUnit(unitBytes)) {
          hit = { file: form, unitBytes };
          break;
        }
      }
      if (hit !== null) {
        bundleUnit(hit.file, hit.unitBytes);
      } else if (!needed.includes(name)) {
        needed.push(name);
      }
    }
    let usesLibtcc1 = false;
    for (const body of bodies) {
      let imports;
      try {
        imports = WebAssembly.Module.imports(new WebAssembly.Module(body));
      } catch (err) {
        throw new TinycError(
          `tinyc: exportRunnableJs: the product is neither a dylink unit nor a valid wasm module: ${err.message}`
        );
      }
      if (!usesLibtcc1 && libtcc1Exports.size && imports.some((i) => libtcc1Exports.has(i.name))) {
        usesLibtcc1 = true;
      }
    }
    if (!bundled.has("libtcc1.tinyc.js") && usesLibtcc1) {
      const unitBytes = readSysrootUnit("libtcc1.tinyc.js");
      if (unitBytes !== null && isDylinkUnit(unitBytes)) {
        bundleUnit("libtcc1.tinyc.js", unitBytes);
      } else {
        throw new TinycError(
          `tinyc: exportRunnableJs: the product uses libtcc1 helpers, but the sysroot provides no libtcc1 unit to embed in the product file`
        );
      }
    }
    let usesFileLayer = needed.length > 0;
    let usesThreads = false;
    for (const body of bodies) {
      const imports = WebAssembly.Module.imports(new WebAssembly.Module(body));
      for (const imp of imports) {
        if (imp.module === "env" && (FILE_LAYER_ENV_NAMES.has(imp.name) || DYNAMIC_LOADING_ENV_NAMES.has(imp.name))) {
          usesFileLayer = true;
        } else if (imp.module === "wasi_snapshot_preview1" && FILE_LAYER_WASI_NAMES.has(imp.name)) {
          usesFileLayer = true;
        }
        if (imp.module === "env" && imp.name.startsWith("pthread_")) {
          usesThreads = true;
        }
      }
    }
    return {
      bundled: [...bundled].map(([file, unitBytes]) => ({ file, bytes: unitBytes })),
      needed,
      usesFileLayer,
      usesThreads
    };
  }
  function bytesToBase64(bytes) {
    let bin = "";
    const CHUNK = 32768;
    for (let i = 0; i < bytes.length; i += CHUNK) {
      bin += String.fromCharCode(...bytes.subarray(i, i + CHUNK));
    }
    return btoa(bin);
  }
  function assetRegistry() {
    return globalThis[ASSET_REGISTRY] ??= /* @__PURE__ */ Object.create(null);
  }
  function parseAssetEnvelopeText(text, url) {
    const start = text.indexOf("{");
    const end = text.lastIndexOf("}");
    if (start < 0 || end <= start) {
      throw new TinycError(
        `tinyc: asset envelope at ${url} is not in the envelope form`
      );
    }
    try {
      return JSON.parse(text.slice(start, end + 1));
    } catch (err) {
      throw new TinycError(
        `tinyc: asset envelope at ${url} does not parse: ${err.message}`
      );
    }
  }
  async function retrieveAsset(transport, url, key, fetchImpl) {
    const registry = assetRegistry();
    if (registry[key] !== void 0) return registry[key];
    if (transport.kind === "fetch") {
      let text;
      try {
        const response = await (fetchImpl ?? globalThis.fetch)(url);
        if (!response.ok) {
          throw new TinycError(
            `tinyc: cannot load asset "${key}" from ${url}: HTTP ${response.status}`
          );
        }
        text = await response.text();
      } catch (err) {
        if (err instanceof TinycError) throw err;
        throw new TinycError(
          `tinyc: cannot load asset "${key}" from ${url}: ${err.message}`
        );
      }
      const payload = parseAssetEnvelopeText(text, url);
      registry[key] = payload;
      return payload;
    }
    const doc = globalThis.document;
    if (!doc?.createElement || typeof doc.createElement !== "function") {
      throw new TinycError(
        `tinyc: the script transport needs a page main thread; cannot retrieve ${url}`
      );
    }
    await new Promise((resolve, reject) => {
      const el = doc.createElement("script");
      el.src = url;
      el.onload = () => {
        el.remove();
        resolve();
      };
      el.onerror = () => {
        el.remove();
        reject(new TinycError(
          `tinyc: cannot load asset "${key}" from ${url} (script transport)`
        ));
      };
      doc.head.appendChild(el);
    });
    return registry[key] ?? null;
  }
  function getLoadedTargets() {
    return [...targetModuleCache.keys()];
  }
  function clearTargetModuleCache() {
    targetModuleCache.clear();
  }
  async function createModuleFromAssetEnvelope(transport, envelopeUrl, target, io, key = `tcc-${target}`) {
    const asset = await retrieveAsset(transport, envelopeUrl, key);
    return buildModuleFromAsset(asset, envelopeUrl, target, io);
  }
  async function buildModuleFromAsset(asset, envelopeUrl, target, io) {
    if (!asset || typeof asset.glue !== "string" || typeof asset.wasm !== "string") {
      throw new TinycError(
        `tinyc: asset envelope at ${envelopeUrl} carries no compiler module for target "${target}"`
      );
    }
    let factory;
    const blobUrl = URL.createObjectURL(
      new Blob([asset.glue], { type: "text/javascript" })
    );
    try {
      factory = (await import(
        /* @vite-ignore */
        blobUrl
      )).default;
    } catch (err) {
      if (asset.flavor === "opfs") {
        throw new TinycError(
          `tinyc: cannot build the compiler factory from ${envelopeUrl}: ${err.message}`
        );
      }
      try {
        const dataUrl = "data:text/javascript;base64," + bytesToBase64(textEncoder2.encode(asset.glue));
        factory = (await import(
          /* @vite-ignore */
          dataUrl
        )).default;
      } catch (err2) {
        throw new TinycError(
          `tinyc: cannot build the compiler factory from ${envelopeUrl}: ${err2.message}`
        );
      }
    } finally {
      if (asset.flavor !== "opfs") URL.revokeObjectURL(blobUrl);
    }
    if (typeof factory !== "function") {
      throw new TinycError(
        `tinyc: compiler glue in ${envelopeUrl} does not default-export a module factory`
      );
    }
    const wasmBytes = base64ToBytes(asset.wasm);
    const native = await factory({
      print: (text) => io.out(text + "\n"),
      printErr: (text) => io.err(text + "\n"),
      /* The glue's own instantiation override: it hands us the
       * import object and takes the instance back, so the module
       * bytes come from the envelope and the glue never fetches.
       * The callback takes the module as well as the instance:
       * pthread builds post the compiled module to their workers,
       * and without it they cannot start. */
      instantiateWasm: (imports, success) => {
        WebAssembly.instantiate(wasmBytes, imports).then(
          ({ instance, module }) => success(instance, module)
        );
        return {};
      },
      locateFile: (path, prefix) => prefix + path
    });
    installFdWriteFile(native);
    return native;
  }
  function installFdWriteFile(native) {
    const FS = native && native.FS;
    if (!FS || typeof FS.writeFile !== "function" || typeof FS.open !== "function" || typeof FS.write !== "function" || typeof FS.close !== "function") {
      return;
    }
    FS.writeFile = (path, data) => {
      let bytes;
      if (typeof data === "string") {
        bytes = textEncoder2.encode(data);
      } else if (data instanceof Uint8Array) {
        bytes = data;
      } else if (data instanceof ArrayBuffer || ArrayBuffer.isView(data)) {
        bytes = new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
      } else {
        bytes = Uint8Array.from(data);
      }
      const stream = FS.open(path, "w");
      try {
        let offset = 0;
        while (offset < bytes.length) {
          const written = FS.write(
            stream,
            bytes,
            offset,
            bytes.length - offset,
            offset
          );
          if (!(written > 0)) {
            throw new TinycError(
              `tinyc: writing ${path} in the module filesystem failed`
            );
          }
          offset += written;
        }
      } finally {
        FS.close(stream);
      }
    };
  }
  async function buildModuleFromHookContent(content, envelopeUrl, target, io) {
    let text;
    if (typeof content === "string") {
      text = content;
    } else if (content instanceof ArrayBuffer || ArrayBuffer.isView(content)) {
      text = textDecoder2.decode(content);
    } else {
      throw new TinycError(
        `tinyc: the loadModule hook for target "${target}" returned ${content === null ? "null" : typeof content}; it must return the asset envelope's content \u2014 the envelope file's text or its bytes \u2014 and the package builds the module from it`
      );
    }
    const asset = parseAssetEnvelopeText(text, envelopeUrl);
    return buildModuleFromAsset(asset, envelopeUrl, target, io);
  }
  async function loadTargetModule(target, options, io) {
    const cached = targetModuleCache.get(target);
    if (cached) return cached;
    const files = targetModuleFiles(target);
    const promise = (async () => {
      if (typeof options.loadModule === "function") {
        const envelopeUrl2 = assetUrl(files.envelopeFile, options.baseUrl);
        const content = await options.loadModule(target, {
          ...files,
          envelopeUrl: envelopeUrl2
        });
        return buildModuleFromHookContent(content, envelopeUrl2, target, io);
      }
      const transport = createTransport(options.transport);
      if (opfsFlavorCapableContext()) {
        try {
          const flavorUrl = assetUrl(
            `tcc-${target}-opfs.tinyc.js`,
            options.baseUrl
          );
          return await createModuleFromAssetEnvelope(
            transport,
            flavorUrl,
            target,
            io,
            `tcc-${target}-opfs`
          );
        } catch {
        }
      }
      const envelopeUrl = assetUrl(files.envelopeFile, options.baseUrl);
      return createModuleFromAssetEnvelope(transport, envelopeUrl, target, io);
    })();
    targetModuleCache.set(target, promise);
    promise.catch(() => {
      if (targetModuleCache.get(target) === promise) targetModuleCache.delete(target);
    });
    return promise;
  }
  async function loadSysrootManifest(target = DEFAULT_TARGET) {
    assertKnownTarget(target);
    return sysrootManifestForTarget(target);
  }
  function assetContentHash(payload) {
    return payload && typeof payload.contentHash === "string" && payload.contentHash ? payload.contentHash : null;
  }
  async function loadSysroot(instance, sysrootOpt, transportOption) {
    if (!sysrootOpt) return;
    let manifest;
    let baseUrl = "./sysroot/";
    let fetchImpl;
    let includeBinaries = false;
    if (sysrootOpt === true) {
      manifest = await loadSysrootManifest(instance.target);
    } else if (Array.isArray(sysrootOpt.includeFiles)) {
      manifest = sysrootOpt;
    } else {
      manifest = sysrootOpt.manifest ?? await loadSysrootManifest(instance.target);
      baseUrl = sysrootOpt.baseUrl ?? baseUrl;
      fetchImpl = sysrootOpt.fetchImpl;
      includeBinaries = Boolean(sysrootOpt.includeBinaries);
    }
    const baseHref = /^[a-z][a-z0-9+.-]*:/i.test(baseUrl) ? baseUrl : assetUrl(baseUrl);
    const entries = [...manifest.includeFiles ?? [], ...manifest.libFiles ?? []];
    const transport = createTransport(
      sysrootOpt?.transport ?? transportOption ?? (fetchImpl ? "fetch" : void 0)
    );
    let expectedStamp = null;
    try {
      const stampUrl = new URL(
        `sysroot-${instance.target}.stamp.tinyc.js`,
        baseHref
      ).href;
      expectedStamp = assetContentHash(await retrieveAsset(
        transport,
        stampUrl,
        `sysroot-${instance.target}-stamp`,
        fetchImpl
      ));
    } catch {
      expectedStamp = null;
    }
    let recordedStamp = null;
    if (instance.fs.hasFile(SYSROOT_STAMP_PATH)) {
      try {
        recordedStamp = textDecoder2.decode(
          await instance.fs.readFileAsync(SYSROOT_STAMP_PATH)
        ).trim() || null;
      } catch {
        recordedStamp = null;
      }
    }
    const sysrootStale = expectedStamp !== null && recordedStamp !== expectedStamp;
    if (sysrootStale) {
      for (const p of instance.fs.listFiles("/sysroot")) {
        if (p.startsWith("/sysroot/")) instance.fs.removeFile(p);
      }
      await instance.fs.whenIdle();
    }
    let envelope = null;
    let envelopeUrl = null;
    for (const entry of entries) {
      if (entry.binary && !includeBinaries) continue;
      if (instance.fs.hasFile(entry.path)) continue;
      if (!envelope) {
        envelopeUrl = new URL(
          `sysroot-${instance.target}.tinyc.js`,
          baseHref
        ).href;
        envelope = await retrieveAsset(
          transport,
          envelopeUrl,
          `sysroot-${instance.target}`,
          fetchImpl
        );
        if (!envelope || typeof envelope.files !== "object" || !envelope.files) {
          throw new TinycError(
            `tinyc: asset envelope at ${envelopeUrl} carries no sysroot for target "${instance.target}"`
          );
        }
      }
      const b64 = envelope.files[entry.source];
      if (typeof b64 !== "string") {
        throw new TinycError(
          `tinyc: sysroot file "${entry.source}" is missing from the asset envelope at ${envelopeUrl}`
        );
      }
      try {
        await instance.fs.addFile(entry.path, base64ToBytes(b64));
      } catch {
      }
    }
    const stagedStamp = expectedStamp ?? assetContentHash(envelope);
    if (stagedStamp !== null && (sysrootStale || recordedStamp === null)) {
      try {
        await instance.fs.addFile(SYSROOT_STAMP_PATH, stagedStamp);
      } catch {
      }
    }
    if (manifest.includeDir) instance.fs.registerIncludeDir(manifest.includeDir);
    for (const dir of manifest.extraIncludeDirs ?? []) {
      instance.fs.registerIncludeDir(dir);
    }
  }
  function opfsFlavorCapableContext() {
    return typeof WorkerGlobalScope !== "undefined" && typeof self !== "undefined" && self instanceof WorkerGlobalScope && globalThis.crossOriginIsolated === true;
  }
  function probeOpfsBackend(FS) {
    if (!FS || typeof FS.writeFile !== "function" || typeof FS.readFile !== "function") {
      return false;
    }
    try {
      if (typeof FS.mkdirTree === "function") FS.mkdirTree(OPFS_PROBE_DIR);
      FS.writeFile(OPFS_PROBE_FILE, OPFS_PROBE_BYTES);
      const back = FS.readFile(OPFS_PROBE_FILE);
      if (!back || back.length !== OPFS_PROBE_BYTES.length) return false;
      for (let i = 0; i < OPFS_PROBE_BYTES.length; i++) {
        if (back[i] !== OPFS_PROBE_BYTES[i]) return false;
      }
      return true;
    } catch {
      return false;
    } finally {
      try {
        FS.unlink(OPFS_PROBE_FILE);
      } catch {
      }
      if (typeof FS.rmdir === "function") {
        try {
          FS.rmdir(OPFS_PROBE_DIR);
        } catch {
        }
      }
    }
  }
  async function tryMountOpfsBackend(native, bridge) {
    const canMemo = native !== null && (typeof native === "object" || typeof native === "function");
    if (canMemo) {
      const memo = opfsBackendByModule.get(native);
      if (memo) return memo;
    }
    let result = "memory";
    try {
      const inWorker = typeof WorkerGlobalScope !== "undefined" && typeof self !== "undefined" && self instanceof WorkerGlobalScope;
      if (bridge.mode === "emscripten" && inWorker && typeof native._tinyc_opfs_mount === "function" && typeof native._tinyc_opfs_mount_status === "function" && typeof native._tinyc_opfs_mount_result === "function") {
        native._tinyc_opfs_mount();
        const deadline = Date.now() + OPFS_MOUNT_TIMEOUT_MS;
        let finished = false;
        while (!finished) {
          if (native._tinyc_opfs_mount_status() === 2) {
            finished = true;
          } else if (Date.now() >= deadline) {
            break;
          } else {
            await new Promise((resolve) => {
              setTimeout(resolve, OPFS_MOUNT_POLL_MS);
            });
          }
        }
        if (finished && native._tinyc_opfs_mount_result() === 0 && probeOpfsBackend(native.FS)) {
          result = "opfs";
        }
      } else if (bridge.mode === "emscripten" && typeof native.ccall === "function" && typeof native._wasmfs_create_opfs_backend === "function" && typeof native._wasmfs_create_directory === "function" && inWorker) {
        const backend = await native.ccall(
          "wasmfs_create_opfs_backend",
          "number",
          [],
          [],
          { async: true }
        );
        if (backend) {
          const rc = await native.ccall(
            "wasmfs_create_directory",
            "number",
            ["string", "number", "number"],
            [OPFS_MOUNT_POINT, 511, backend],
            { async: true }
          );
          if (rc === 0 && probeOpfsBackend(native.FS)) result = "opfs";
        }
      }
    } catch {
      result = "memory";
    }
    if (canMemo) opfsBackendByModule.set(native, result);
    return result;
  }
  async function loadTinycWithNative(native, options = {}) {
    const target = options.target ?? DEFAULT_TARGET;
    assertKnownTarget(target);
    const io = normalizeIO(options.io);
    const store = await openFsStore(target, options);
    const fs = new VirtualFS(store);
    const bridge = new NativeBridge(native, io);
    const instance = new Tinyc(bridge, { fs, io, target, baseUrl: options.baseUrl });
    instance._fsBackend = await tryMountOpfsBackend(native, bridge);
    bridge.moduleFsPrefix = instance._fsBackend === "opfs" ? OPFS_MOUNT_POINT : "";
    if (native && native.FS) await fs.mountTo(native.FS, bridge.moduleFsPrefix);
    await loadSysroot(instance, options.sysroot, options.transport);
    await instance._initLibtcc1();
    return instance;
  }
  async function loadTinyc(options = {}) {
    const target = options.target ?? DEFAULT_TARGET;
    assertKnownTarget(target);
    const io = normalizeIO(options.io);
    const native = await loadTargetModule(target, options, io);
    return loadTinycWithNative(native, options);
  }
  var VIRTUAL_BIN_PATH, TinycMissingExportError, DEFAULT_TARGET, TARGETS, SUPPORTED_TARGETS, TinycRunNotSupportedError, VFS_CACHE_MAX_ENTRIES, VFS_CACHE_MAX_BYTES, VirtualFS, NativeBridge, DEFAULT_RUN_OUTPUT, TCC_OUTPUT, FORWARDED_VALUE_OPTIONS, INFLATE_LEN_BASE, INFLATE_LEN_EXTRA, INFLATE_DIST_BASE, INFLATE_DIST_EXTRA, NO_LOADED_UNITS, TinycState, PATH_VALUE_OPTIONS, PATH_JOINED_OPTIONS, FILE_LAYER_ENV_NAMES, FILE_LAYER_WASI_NAMES, DYNAMIC_LOADING_ENV_NAMES, Tinyc, ASSET_REGISTRY, targetModuleCache, SYSROOT_STAMP_PATH, OPFS_MOUNT_POINT, opfsBackendByModule, OPFS_MOUNT_TIMEOUT_MS, OPFS_MOUNT_POLL_MS, OPFS_PROBE_DIR, OPFS_PROBE_FILE, OPFS_PROBE_BYTES, index_default;
  var init_index = __esm({
    "index.mjs"() {
      init_sysroot_manifests();
      init_runtime_shims();
      init_runtime_shims_files();
      init_wasi_fd_layer();
      init_vfs_store();
      init_runtime_core();
      init_runtime_shims_files();
      init_vfs_store();
      init_runtime_core();
      init_runtime_core();
      init_runtime_core();
      init_runtime_shims_files();
      init_runtime_core();
      init_runtime_core();
      VIRTUAL_BIN_PATH = sysrootManifest.binPath;
      TinycMissingExportError = class extends TinycError {
        constructor(exportName) {
          super(
            `tinyc: native module does not export "${exportName}". The WASM build must list it in EXPORTED_FUNCTIONS (see build.sh).`
          );
          this.name = "TinycMissingExportError";
          this.exportName = exportName;
        }
      };
      DEFAULT_TARGET = "wasm32-wasi";
      TARGETS = Object.freeze({
        "wasm32-wasi": { runnable: true, description: "WebAssembly (WASI); output runs in the browser" },
        "x86_64-linux-gnu": { runnable: false, description: "Linux x86-64 ELF" },
        "aarch64-linux-gnu": { runnable: false, description: "Linux AArch64 ELF" },
        "riscv64-linux-gnu": { runnable: false, description: "Linux RISC-V 64 ELF" },
        "x86_64-windows": { runnable: false, description: "Windows x86-64 PE" },
        "aarch64-linux-android": { runnable: false, description: "Android AArch64 ELF (bionic)" },
        "x86_64-linux-android": { runnable: false, description: "Android x86-64 ELF (bionic)" },
        "arm64-apple-darwin": { runnable: false, description: "macOS arm64 Mach-O" },
        "x86_64-apple-darwin": { runnable: false, description: "macOS x86-64 Mach-O" },
        "x86_64-none": { runnable: false, description: "x86-64 flat binary image (freestanding, no OS)" },
        "aarch64-none": { runnable: false, description: "AArch64 flat binary image (freestanding, no OS)" },
        "riscv64-none": { runnable: false, description: "RISC-V 64 flat binary image (freestanding, no OS)" }
      });
      SUPPORTED_TARGETS = Object.freeze(Object.keys(TARGETS));
      TinycRunNotSupportedError = class extends TinycError {
        constructor(target) {
          super(
            `tinyc: target "${target}" cannot be run in the browser: in the browser it can only be compiled to a file. Running compiled output is only possible for the "${DEFAULT_TARGET}" target, whose output is WebAssembly and is instantiated and executed by the browser itself.`
          );
          this.name = "TinycRunNotSupportedError";
          this.target = target;
        }
      };
      VFS_CACHE_MAX_ENTRIES = 32;
      VFS_CACHE_MAX_BYTES = 16 * 1024 * 1024;
      VirtualFS = class {
        /** `store` is an opened FsStore (see vfs-store.mjs); its persisted
         *  index becomes this filesystem's initial file set. With no store
         *  argument, a volatile in-memory store is used. loadTinyc opens
         *  the per-target store (IndexedDB by default) before building
         *  the instance's VirtualFS. */
        constructor(store = null) {
          this._store = store ?? new MemoryFsStore();
          this.index = new Map(this._store.index ?? []);
          this.includeDirs = [];
          this._emscriptenFS = null;
          this._moduleFsPrefix = "";
          this._cache = /* @__PURE__ */ new Map();
          this._cacheBytes = 0;
          this._pending = /* @__PURE__ */ new Set();
          this._idleError = null;
        }
        /** The kind of the backing store: 'indexeddb' or 'memory'. */
        get storeKind() {
          return this._store.kind;
        }
        _cacheGet(path) {
          const bytes = this._cache.get(path);
          if (bytes) {
            this._cache.delete(path);
            this._cache.set(path, bytes);
          }
          return bytes;
        }
        _cachePut(path, bytes) {
          const prev = this._cache.get(path);
          if (prev) {
            this._cache.delete(path);
            this._cacheBytes -= prev.byteLength;
          }
          this._cache.set(path, bytes);
          this._cacheBytes += bytes.byteLength;
          while (this._cache.size > 1 && (this._cache.size > VFS_CACHE_MAX_ENTRIES || this._cacheBytes > VFS_CACHE_MAX_BYTES)) {
            const oldest = this._cache.keys().next().value;
            this._cacheBytes -= this._cache.get(oldest).byteLength;
            this._cache.delete(oldest);
          }
        }
        _cacheDelete(path) {
          const prev = this._cache.get(path);
          if (prev) {
            this._cache.delete(path);
            this._cacheBytes -= prev.byteLength;
          }
        }
        /** Queue a store operation kicked off by a synchronous method
         *  (addFileSync / removeFile / clear). Tracked so whenIdle() can
         *  await the queue; the first failure is remembered and rethrown
         *  by whenIdle() instead of surfacing as an unhandled rejection. */
        _queueStoreOp(op) {
          let base;
          try {
            base = Promise.resolve(op());
          } catch (err) {
            base = Promise.reject(err);
          }
          const tracked = base.then(
            () => {
              this._pending.delete(tracked);
            },
            (err) => {
              this._pending.delete(tracked);
              if (this._idleError == null) this._idleError = err;
            }
          );
          this._pending.add(tracked);
        }
        /** Resolve once every queued store write/delete has landed.
         *  Rethrows the first queued operation's failure, if any. */
        async whenIdle() {
          while (this._pending.size > 0) {
            await Promise.all([...this._pending]);
          }
          if (this._idleError != null) {
            const err = this._idleError;
            this._idleError = null;
            throw err;
          }
        }
        /** Synchronous half of a write: index, content cache and the
         *  Emscripten FS mirror. Returns the normalized path and the
         *  record to persist. */
        _stage(path, bytes) {
          const p = normalizeVfsPath(path);
          const buf = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
          const meta = { size: buf.byteLength, mtime: Date.now() };
          this.index.set(p, meta);
          this._cachePut(p, buf);
          this.syncFile(p);
          return { p, record: { bytes: buf, size: meta.size, mtime: meta.mtime } };
        }
        /** Add or replace a file. `content` may be a string, Uint8Array,
         *  ArrayBuffer, File or Blob. For the content kinds whose bytes
         *  are at hand (string, Uint8Array, ArrayBuffer) the file is
         *  staged — index, content cache and the Emscripten FS mirror —
         *  synchronously, before this call returns its promise, so a
         *  compile or read issued immediately afterwards, without
         *  awaiting, already sees the file; Blob and File content stages
         *  once its bytes have been read. The returned promise resolves
         *  once the content is persisted in the store. */
        async addFile(path, content) {
          const bytes = contentToBytesSync(content) ?? await contentToBytes(content);
          const { p, record } = this._stage(path, bytes);
          await this._store.put(p, record);
        }
        /** Synchronous write: index, cache and the Emscripten mirror are
         *  updated immediately (so the file can be compiled and read back
         *  synchronously); the store write is queued behind any other
         *  queued operations — await whenIdle() for it to land. */
        addFileSync(path, content) {
          const bytes = typeof content === "string" ? textEncoder2.encode(content) : content;
          const { p, record } = this._stage(path, bytes);
          this._queueStoreOp(() => this._store.put(p, record));
          return p;
        }
        /** Fetch a file from a URL into the virtual filesystem.
         *  `fetchImpl` is injectable for tests and non-window contexts. */
        async addFileFromUrl(path, url, { fetchImpl = globalThis.fetch } = {}) {
          if (typeof fetchImpl !== "function") {
            throw new TinycError("tinyc: addFileFromUrl needs a fetch implementation");
          }
          const res = await fetchImpl(url);
          if (res && res.ok === false) {
            throw new TinycError(`tinyc: fetching ${url} failed with status ${res.status}`);
          }
          const buf = await res.arrayBuffer();
          const bytes = new Uint8Array(buf);
          const { p, record } = this._stage(path, bytes);
          await this._store.put(p, record);
          return p;
        }
        /** Register a directory as a header search directory. Every state
         *  created afterwards gets it via tcc_add_include_path, in
         *  registration order, ahead of the sysroot, and every callMain
         *  invocation gets it as a leading -I argument (see
         *  Tinyc._callMainDefaults). */
        registerIncludeDir(path) {
          const p = normalizeVfsPath(path);
          if (!this.includeDirs.includes(p)) this.includeDirs.push(p);
          return p;
        }
        getIncludeDirs() {
          return [...this.includeDirs];
        }
        hasFile(path) {
          return this.index.has(normalizeVfsPath(path));
        }
        /** Synchronous read, served from the content cache: files written
         *  or read during this session are cached, so this covers the
         *  compile/read-back paths. A persisted file that is not cached
         *  throws, naming the async alternative — use readFileAsync. */
        readFile(path) {
          const p = normalizeVfsPath(path);
          if (!this.index.has(p)) {
            throw new TinycError(`tinyc: no such file in virtual FS: ${path}`);
          }
          const bytes = this._cacheGet(p);
          if (!bytes) {
            throw new TinycError(
              `tinyc: ${p} is persisted in the virtual FS store but is not in the in-memory cache; read it with readFileAsync() instead`
            );
          }
          return bytes;
        }
        readTextFile(path) {
          return textDecoder2.decode(this.readFile(path));
        }
        /** Read a file's content from the store, warming the content
         *  cache, so later synchronous reads of the same file succeed. */
        async readFileAsync(path) {
          const p = normalizeVfsPath(path);
          if (!this.index.has(p)) {
            throw new TinycError(`tinyc: no such file in virtual FS: ${path}`);
          }
          const hit = this._cacheGet(p);
          if (hit) return hit;
          const rec = await this._store.get(p);
          if (!rec) {
            throw new TinycError(`tinyc: no such file in virtual FS: ${path}`);
          }
          this._cachePut(p, rec.bytes);
          return rec.bytes;
        }
        async readTextFileAsync(path) {
          return textDecoder2.decode(await this.readFileAsync(path));
        }
        /** Delete one file. Every copy goes: the index entry and cached
         *  content, the persisted record (queued — see whenIdle), and,
         *  when an Emscripten FS is mounted, the mirrored file inside the
         *  native module (an unlink is attempted even for a path missing
         *  from the index, e.g. a file the compiler created natively).
         *  Returns true when the index or the native copy existed. */
        removeFile(path) {
          const p = normalizeVfsPath(path);
          const had = this.index.delete(p);
          this._cacheDelete(p);
          this._queueStoreOp(() => this._store.delete(p));
          let unlinked = false;
          const FS = this._emscriptenFS;
          if (FS && typeof FS.unlink === "function") {
            try {
              FS.unlink(this._nativePath(p));
              unlinked = true;
            } catch {
            }
          }
          return had || unlinked;
        }
        /** Delete every file tracked by this virtual FS except the
         *  mounted sysroot (paths under /sysroot/), which stays so the
         *  instance can keep compiling. Store records are deleted (queued)
         *  and mirrors in the native module FS are unlinked as well.
         *  Returns the number of files removed. */
        clear() {
          let removed = 0;
          for (const p of [...this.index.keys()]) {
            if (p.startsWith("/sysroot/")) continue;
            if (this.removeFile(p)) removed += 1;
          }
          return removed;
        }
        listFiles(prefix = "/") {
          const p = normalizeVfsPath(prefix);
          return [...this.index.keys()].filter((f) => f.startsWith(p)).sort();
        }
        // === Emscripten FS adaptation point (see header note) ===
        /** Mirror the whole virtual FS into the native module's FS. The
         *  mounted FS is registered synchronously; copying the persisted
         *  files is asynchronous (their bytes may have to come out of the
         *  store), so this returns a promise loadTinyc awaits before the
         *  instance is handed out. Callers that mount an empty or
         *  cache-resident FS can ignore the promise.
         *  `moduleFsPrefix` is the directory inside the module FS the
         *  mirror lands under — the bridge's moduleFsPrefix ("/opfs" when
         *  the WasmFS OPFS backend is mounted there, "" for the memory
         *  root). It is remembered here so syncFile() and removeFile()
         *  hit the same locations; the virtual FS's own paths, index and
         *  store are unaffected by it. */
        async mountTo(emscriptenFS, moduleFsPrefix = "") {
          this._emscriptenFS = emscriptenFS ?? null;
          this._moduleFsPrefix = moduleFsPrefix ?? "";
          if (!this._emscriptenFS) return;
          for (const path of [...this.index.keys()]) {
            let bytes = this._cacheGet(path);
            if (!bytes) {
              const rec = await this._store.get(path);
              if (rec) {
                bytes = rec.bytes;
                this._cachePut(path, bytes);
              }
            }
            if (bytes) this._writeNative(path, bytes);
          }
        }
        /** Mirror one file into the native FS from the content cache.
         *  Files written through this FS are synced as they are written;
         *  a file whose content is neither cached nor already mirrored
         *  cannot be synced synchronously and is left to mountTo. */
        syncFile(path) {
          const FS = this._emscriptenFS;
          if (!FS) return;
          const bytes = this._cacheGet(path);
          if (!bytes) return;
          this._writeNative(path, bytes);
        }
        /** The location of a (normalized) virtual path inside the
         *  native module's filesystem: under the mount prefix when one
         *  was given to mountTo, at the module FS root otherwise. */
        _nativePath(path) {
          return this._moduleFsPrefix ? this._moduleFsPrefix + path : path;
        }
        _writeNative(path, bytes) {
          const FS = this._emscriptenFS;
          const nativePath = this._nativePath(path);
          const dir = nativePath.slice(0, nativePath.lastIndexOf("/")) || "/";
          if (typeof FS.mkdirTree === "function") FS.mkdirTree(dir);
          if (typeof FS.unlink === "function") {
            try {
              FS.unlink(nativePath);
            } catch {
            }
          }
          FS.writeFile(nativePath, bytes);
        }
      };
      NativeBridge = class {
        constructor(native, io) {
          this.native = native;
          this.io = io;
          this.moduleFsPrefix = "";
          if (native && typeof native.ccall === "function") this.mode = "emscripten";
          else if (native && native.memory instanceof WebAssembly.Memory) this.mode = "raw";
          else if (native && typeof native === "object") this.mode = "mock";
          else {
            throw new TinycError(
              "tinyc: unsupported native module shape; pass an Emscripten module, WebAssembly exports, or a mock object implementing the tcc_* functions"
            );
          }
        }
        /** Translate a virtual FS path to the path the native module
         *  knows it by: the normalized path under moduleFsPrefix. With no
         *  prefix (memory backend) the argument passes through exactly as
         *  given, so native calls are unchanged in that mode. */
        modulePath(path) {
          if (!this.moduleFsPrefix) return path;
          return this.moduleFsPrefix + normalizeVfsPath(path);
        }
        has(name) {
          const n = this.native;
          switch (this.mode) {
            case "emscripten":
              return typeof n["_" + name] === "function" || typeof n[name] === "function";
            case "raw":
              return typeof n[name] === "function" || typeof n["_" + name] === "function";
            default:
              return typeof n[name] === "function";
          }
        }
        requireExport(name) {
          if (!this.has(name)) throw new TinycMissingExportError(name);
        }
        _rawFn(name) {
          return this.native[name] ?? this.native["_" + name];
        }
        /** Call a tcc_* style export. argTypes entries: 'number' | 'string'.
         *  In mock mode arguments pass through as JS values untouched. */
        call(name, returnType, argTypes, args) {
          this.requireExport(name);
          if (this.mode === "mock") return this.native[name](...args);
          if (this.mode === "emscripten") {
            return this._callEmscripten(name, returnType, argTypes, args);
          }
          return this._callRaw(name, argTypes, args);
        }
        /** ccall copies 'string' arguments onto the module stack. A
         *  string whose size the caller controls — a whole translation
         *  unit handed to tcc_compile_string is the standing case — must
         *  not ride on the stack: past a small threshold its bytes go
         *  through the module heap and the argument crosses as a plain
         *  pointer, which ccall passes through unchanged. Small strings
         *  (paths, symbol names, options) keep the ccall stack path. */
        _callEmscripten(name, returnType, argTypes, args) {
          const heapPtrs = [];
          const types = argTypes.slice();
          const values = args.slice();
          try {
            for (let i = 0; i < values.length; i++) {
              if (types[i] !== "string" || typeof values[i] !== "string") continue;
              const bytes = textEncoder2.encode(values[i] + "\0");
              if (bytes.length <= 1024) continue;
              const ptr = this._alloc(bytes.length);
              heapPtrs.push(ptr);
              this.native.HEAPU8.set(bytes, ptr);
              types[i] = "number";
              values[i] = ptr;
            }
            return this.native.ccall(name, returnType, types, values);
          } finally {
            for (const p of heapPtrs) this._free(p);
          }
        }
        _mem() {
          return new Uint8Array(this.native.memory.buffer);
        }
        _alloc(bytes) {
          const malloc = this._rawFn("malloc");
          if (typeof malloc !== "function") {
            throw new TinycMissingExportError("malloc (needed to pass strings to the raw WASM module)");
          }
          const ptr = malloc(bytes);
          if (!ptr) throw new TinycError("tinyc: WASM malloc returned null");
          return ptr;
        }
        _free(ptr) {
          const free = this._rawFn("free");
          if (typeof free === "function" && ptr) free(ptr);
        }
        _allocCString(str) {
          const bytes = textEncoder2.encode(str + "\0");
          const ptr = this._alloc(bytes.length);
          this._mem().set(bytes, ptr);
          return ptr;
        }
        _callRaw(name, argTypes, args) {
          const fn = this._rawFn(name);
          const ptrs = [];
          try {
            const conv = args.map((arg, i) => {
              if (argTypes[i] === "string") {
                const p = this._allocCString(arg);
                ptrs.push(p);
                return p;
              }
              return arg;
            });
            return fn(...conv);
          } finally {
            for (const p of ptrs) this._free(p);
          }
        }
        /** Call the exported main / tinyc_main with a fully assembled argv.
         *  argvStrings[0] is the program name slot, already filled by the
         *  caller. tinyc_main is preferred when both are exported. */
        callMain(argvStrings) {
          const entry = this.has("tinyc_main") ? "tinyc_main" : "main";
          this.requireExport(entry);
          const argc = argvStrings.length;
          if (this.mode === "mock") return this.native[entry](argc, [...argvStrings]);
          if (this.mode === "emscripten") return this._callMainEmscripten(entry, argvStrings);
          return this._callMainRaw(entry, argvStrings);
        }
        _callMainRaw(entry, argvStrings) {
          const fn = this._rawFn(entry);
          const strPtrs = argvStrings.map((s) => this._allocCString(s));
          const argvPtr = this._alloc((argvStrings.length + 1) * 4);
          try {
            const view = new DataView(this.native.memory.buffer);
            strPtrs.forEach((p, i) => view.setUint32(argvPtr + i * 4, p, true));
            view.setUint32(argvPtr + argvStrings.length * 4, 0, true);
            return fn(argvStrings.length, argvPtr);
          } finally {
            for (const p of strPtrs) this._free(p);
            this._free(argvPtr);
          }
        }
        _callMainEmscripten(entry, argvStrings) {
          const n = this.native;
          if (typeof n._malloc !== "function" || !n.HEAPU8) {
            throw new TinycError(
              "tinyc: Emscripten module must export _malloc and HEAPU8 to assemble argv"
            );
          }
          const strPtrs = argvStrings.map((s) => {
            const bytes = textEncoder2.encode(s + "\0");
            const p = n._malloc(bytes.length);
            n.HEAPU8.set(bytes, p);
            return p;
          });
          const argvPtr = n._malloc((argvStrings.length + 1) * 4);
          try {
            const view = new DataView(n.HEAPU8.buffer);
            strPtrs.forEach((p, i) => view.setUint32(argvPtr + i * 4, p, true));
            view.setUint32(argvPtr + argvStrings.length * 4, 0, true);
            const fn = n["_" + entry];
            return fn(argvStrings.length, argvPtr);
          } finally {
            for (const p of strPtrs) n._free(p);
            n._free(argvPtr);
          }
        }
      };
      DEFAULT_RUN_OUTPUT = "/a.out";
      TCC_OUTPUT = {
        MEMORY: 1,
        EXE: 2,
        OBJ: 3,
        DLL: 4,
        PREPROCESS: 5
      };
      FORWARDED_VALUE_OPTIONS = /* @__PURE__ */ new Set([
        "-soname",
        "-rstdin",
        "-include",
        "-MF",
        "-x",
        "-march",
        "-mfloat-abi",
        "-arch",
        "--param",
        "-compatibility_version",
        "-current_version",
        "-install_name",
        "-undefined"
      ]);
      INFLATE_LEN_BASE = [
        3,
        4,
        5,
        6,
        7,
        8,
        9,
        10,
        11,
        13,
        15,
        17,
        19,
        23,
        27,
        31,
        35,
        43,
        51,
        59,
        67,
        83,
        99,
        115,
        131,
        163,
        195,
        227,
        258
      ];
      INFLATE_LEN_EXTRA = [
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        1,
        1,
        1,
        1,
        2,
        2,
        2,
        2,
        3,
        3,
        3,
        3,
        4,
        4,
        4,
        4,
        5,
        5,
        5,
        5,
        0
      ];
      INFLATE_DIST_BASE = [
        1,
        2,
        3,
        4,
        5,
        7,
        9,
        13,
        17,
        25,
        33,
        49,
        65,
        97,
        129,
        193,
        257,
        385,
        513,
        769,
        1025,
        1537,
        2049,
        3073,
        4097,
        6145,
        8193,
        12289,
        16385,
        24577
      ];
      INFLATE_DIST_EXTRA = [
        0,
        0,
        0,
        0,
        1,
        1,
        2,
        2,
        3,
        3,
        4,
        4,
        5,
        5,
        6,
        6,
        7,
        7,
        8,
        8,
        9,
        9,
        10,
        10,
        11,
        11,
        12,
        12,
        13,
        13
      ];
      NO_LOADED_UNITS = /* @__PURE__ */ new Set();
      TinycState = class {
        constructor(instance, handle) {
          this._instance = instance;
          this._bridge = instance._bridge;
          this.handle = handle;
          this._io = null;
          this._deleted = false;
          this._outputTypeSet = false;
          this._ops = [];
          this._recording = false;
          this._includePaths = [];
          this._sysincludePaths = [];
          this._libraryPaths = [];
          this._urlIncludeDirs = [];
          this._urlLibraryDirs = [];
          this._urlOrigins = /* @__PURE__ */ new Map();
          this._urlAttempted = /* @__PURE__ */ new Set();
          this._urlStagedExec = null;
          this._pendingLibraries = [];
        }
        /** Record a compilation operation for run()'s replay. run()
         *  re-compiles on a fresh state with the dylink flavor set
         *  before compiling, because the flavor is a
         *  code-generation-time property the original state (compiled
         *  standalone) cannot gain afterwards. Only successful
         *  operations are recorded; createState's own setup (-nostdlib,
         *  include directories) is not, because createState redoes it
         *  on the replay state. */
        _record(op) {
          if (this._recording) this._ops.push(op);
        }
        /** Replay one recorded operation on this state. A recorded
         *  options value never carries an output-form option (-c /
         *  -shared): setOptions applies those to the state it is
         *  called on and leaves them out of the recording, because
         *  the product form is run()'s to control through the output
         *  type, and a form recorded for a different product must not
         *  override it. */
        _replayOp(op) {
          switch (op.kind) {
            case "options":
              this.setOptions(op.value);
              break;
            case "includePath":
              this.addIncludePath(op.value);
              break;
            case "sysincludePath":
              this.addSysincludePath(op.value);
              break;
            case "libraryPath":
              this.addLibraryPath(op.value);
              break;
            case "library":
              this.addLibrary(op.value);
              break;
            case "libPath":
              this.setLibPath(op.value);
              break;
            case "define":
              this.defineSymbol(op.sym, op.value);
              break;
            case "undefine":
              this.undefineSymbol(op.sym);
              break;
            case "addFile":
              this.addFile(op.value);
              break;
            case "compileString":
              this.compileString(op.value);
              break;
            case "compileFile":
              this.compileFile(op.value);
              break;
            default:
              throw new TinycError(`tinyc: unknown recorded operation ${op.kind}`);
          }
        }
        _call(name, returnType, argTypes, args) {
          if (this._deleted) throw new TinycError("tinyc: state already deleted");
          return this._bridge.call(
            name,
            returnType,
            ["number", ...argTypes],
            [this.handle, ...args]
          );
        }
        _checkRc(name, rc) {
          if (typeof rc === "number" && rc < 0) {
            throw new TinycError(`tinyc: ${name} failed with code ${rc}`, rc);
          }
          return rc;
        }
        /** Per-state IO. The error channel takes effect immediately through
         *  tcc_set_error_func; out/in are kept for JS-side helpers because
         *  native stdout routing is per-module (see Tinyc.setIO). */
        setIO(partial) {
          this._io = normalizeIO(partial, this._io ?? this._instance.io);
          this._installErrorFunc();
          return this;
        }
        get io() {
          return this._io ?? this._instance.io;
        }
        _installErrorFunc() {
          if (!this._bridge.has("tcc_set_error_func")) return;
          const io = this.io;
          const errorFunc = (opaque, msg) => {
            io.err(String(msg) + "\n");
          };
          this._errorFunc = errorFunc;
          if (this._bridge.mode === "mock") {
            this._bridge.native.tcc_set_error_func(this.handle, null, errorFunc);
          } else if (this._bridge.mode === "emscripten") {
            const n = this._bridge.native;
            if (typeof n.addFunction === "function") {
              const ptr = n.addFunction((opaque, msgPtr) => {
                errorFunc(opaque, n.UTF8ToString(msgPtr));
              }, "vii");
              this._errorFuncPtr = ptr;
              n.ccall(
                "tcc_set_error_func",
                null,
                ["number", "number", "number"],
                [this.handle, 0, ptr]
              );
            }
          }
        }
        setLibPath(path) {
          this._call("tcc_set_lib_path", null, ["string"], [this._bridge.modulePath(path)]);
          this._record({ kind: "libPath", value: path });
          return this;
        }
        /** Set compiler options from one string, with the command-line
         *  spellings a C programmer expects: setOptions('-I/inc -L/lib
         *  -lfoo -DNAME=1'). Every option that has a dedicated state
         *  method is routed through it — -I -> addIncludePath, -isystem
         *  -> addSysincludePath, -L -> addLibraryPath, -B -> setLibPath,
         *  -D -> defineSymbol, -U -> undefineSymbol — in the joined
         *  ("-I/inc") and separate ("-I", "/inc") forms alike, so paths
         *  are relocated into the module filesystem like the methods'
         *  own arguments. The output-form options -c and -shared select
         *  the state's output type (TCC_OUTPUT.OBJ / .DLL) on this state;
         *  they are not part of the recorded operation, because run()
         *  forms its product with its own output type on the replay
         *  state. An -l name is queued and added when the state next
         *  forms a product (outputFile / relocate, and run() through
         *  its replay's outputFile): a library is pulled for the symbols
         *  undefined at the moment it is added, and an options string is
         *  normally given before any compilation, when nothing is
         *  undefined yet. Every remaining option is forwarded to
         *  tcc_set_options as written. Options that cannot take effect
         *  through a state — an input file or @listfile, the '--'
         *  separator, -o (a state names its product in outputFile /
         *  run's outputPath), -E and -r (output forms a state does not
         *  have) — throw a TinycError naming the surface that does the
         *  job, instead of being silently dropped. */
        setOptions(str) {
          const tokens = splitOptionString(String(str));
          const kept = [];
          const routed = [];
          const forms = [];
          const libs = [];
          const forward = [];
          const argOf = (i2, name) => {
            const tok = tokens[i2];
            if (tok === name) {
              if (i2 + 1 >= tokens.length) {
                throw new TinycError(
                  `tinyc: setOptions: option ${name} needs an argument`
                );
              }
              kept.push(tok, tokens[i2 + 1]);
              return [tokens[i2 + 1], i2 + 2];
            }
            if (tok.startsWith(name) && tok.length > name.length) {
              kept.push(tok);
              return [tok.slice(name.length), i2 + 1];
            }
            return null;
          };
          let i = 0;
          while (i < tokens.length) {
            const tok = tokens[i];
            let m;
            if (m = argOf(i, "-I")) {
              const [v, n] = m;
              routed.push(() => this.addIncludePath(v));
              i = n;
            } else if (m = argOf(i, "-isystem")) {
              const [v, n] = m;
              routed.push(() => this.addSysincludePath(v));
              i = n;
            } else if (m = argOf(i, "-L")) {
              const [v, n] = m;
              routed.push(() => this.addLibraryPath(v));
              i = n;
            } else if (m = argOf(i, "-B")) {
              const [v, n] = m;
              routed.push(() => this.setLibPath(v));
              i = n;
            } else if (m = argOf(i, "-D")) {
              const [v, n] = m;
              const eq = v.indexOf("=");
              if (eq < 0) routed.push(() => this.defineSymbol(v));
              else routed.push(() => this.defineSymbol(v.slice(0, eq), v.slice(eq + 1)));
              i = n;
            } else if (m = argOf(i, "-U")) {
              const [v, n] = m;
              routed.push(() => this.undefineSymbol(v));
              i = n;
            } else if (m = argOf(i, "-l")) {
              const [v, n] = m;
              libs.push(v);
              i = n;
            } else if (tok === "-c") {
              forms.push(() => this.setOutputType(TCC_OUTPUT.OBJ));
              i++;
            } else if (tok === "-shared") {
              forms.push(() => this.setOutputType(TCC_OUTPUT.DLL));
              i++;
            } else if (tok.startsWith("-o")) {
              throw new TinycError(
                "tinyc: setOptions: -o cannot take effect on a state; name the product in outputFile(path) or run(..., { outputPath })"
              );
            } else if (tok === "-E" || tok === "-r") {
              throw new TinycError(
                `tinyc: setOptions: ${tok} selects an output form a state does not have; use callMain for the command-line output modes`
              );
            } else if (tok === "--" || tok === "-" || !tok.startsWith("-")) {
              throw new TinycError(
                `tinyc: setOptions: ${JSON.stringify(tok)} is not an option; input files go through addFile / compileFile / compileString`
              );
            } else if (FORWARDED_VALUE_OPTIONS.has(tok)) {
              if (i + 1 >= tokens.length) {
                throw new TinycError(
                  `tinyc: setOptions: option ${tok} needs an argument`
                );
              }
              forward.push(tok, tokens[i + 1]);
              kept.push(tok, tokens[i + 1]);
              i += 2;
            } else {
              forward.push(tok);
              kept.push(tok);
              i++;
            }
          }
          let rc = 0;
          const wasRecording = this._recording;
          this._recording = false;
          try {
            for (const apply of routed) apply();
            if (forward.length) {
              rc = this._checkRc(
                "tcc_set_options",
                this._call(
                  "tcc_set_options",
                  "number",
                  ["string"],
                  [joinOptionTokens(forward)]
                )
              );
            }
            for (const apply of forms) apply();
          } finally {
            this._recording = wasRecording;
          }
          if (libs.length) this._pendingLibraries.push(...libs);
          if (kept.length) {
            this._record({ kind: "options", value: joinOptionTokens(kept) });
          }
          return rc;
        }
        /** Add the libraries queued by setOptions' -l options. Called
         *  when the state forms a product (outputFile / relocate): only
         *  then are the program's undefined symbols known, and a library
         *  is pulled for exactly those. A name whose library is not
         *  found throws here, from addLibrary, and stays queued. */
        _flushPendingLibraries() {
          if (!this._pendingLibraries.length) return;
          const wasRecording = this._recording;
          this._recording = false;
          try {
            while (this._pendingLibraries.length) {
              this.addLibrary(this._pendingLibraries[0]);
              this._pendingLibraries.shift();
            }
          } finally {
            this._recording = wasRecording;
          }
        }
        addIncludePath(path) {
          if (isHttpUrl(path)) {
            throw new TinycError(
              `tinyc: addIncludePath: ${path} is a URL; use addIncludePathFromUrl() instead`
            );
          }
          const rc = this._checkRc(
            "tcc_add_include_path",
            this._call("tcc_add_include_path", "number", ["string"], [this._bridge.modulePath(path)])
          );
          this._includePaths.push(normalizeVfsPath(path));
          this._record({ kind: "includePath", value: path });
          return rc;
        }
        addSysincludePath(path) {
          if (isHttpUrl(path)) {
            throw new TinycError(
              `tinyc: addSysincludePath: ${path} is a URL; use addSysincludePathFromUrl() instead`
            );
          }
          const rc = this._checkRc(
            "tcc_add_sysinclude_path",
            this._call("tcc_add_sysinclude_path", "number", ["string"], [this._bridge.modulePath(path)])
          );
          this._sysincludePaths.push(normalizeVfsPath(path));
          this._record({ kind: "sysincludePath", value: path });
          return rc;
        }
        addLibraryPath(path) {
          if (isHttpUrl(path)) {
            throw new TinycError(
              `tinyc: addLibraryPath: ${path} is a URL; use addLibraryPathFromUrl() instead`
            );
          }
          const rc = this._checkRc(
            "tcc_add_library_path",
            this._call("tcc_add_library_path", "number", ["string"], [this._bridge.modulePath(path)])
          );
          this._libraryPaths.push(normalizeVfsPath(path));
          this._record({ kind: "libraryPath", value: path });
          return rc;
        }
        addLibrary(name) {
          const rc = this._checkRc(
            "tcc_add_library",
            this._call("tcc_add_library", "number", ["string"], [name])
          );
          this._record({ kind: "library", value: name });
          return rc;
        }
        defineSymbol(sym, value = "1") {
          this._call("tcc_define_symbol", null, ["string", "string"], [sym, value]);
          this._record({ kind: "define", sym, value });
          return this;
        }
        undefineSymbol(sym) {
          this._call("tcc_undefine_symbol", null, ["string"], [sym]);
          this._record({ kind: "undefine", sym });
          return this;
        }
        setOutputType(type) {
          const rc = this._checkRc(
            "tcc_set_output_type",
            this._call("tcc_set_output_type", "number", ["number"], [type])
          );
          this._outputTypeSet = true;
          this._outputType = type;
          return rc;
        }
        /* tcc_set_output_type is not a plain setter in libtcc: it also
         * creates the state's ELF sections (tccelf_new), and upstream's
         * contract is that it MUST be called before any compilation —
         * compiling without it runs tccelf_end_file over sections that
         * do not exist and traps inside put_elf_sym. Establish the
         * MEMORY default lazily, exactly once, at the first compiling
         * entry point; an explicit setOutputType beforehand suppresses
         * the default, and tccelf_new is never run twice on one state. */
        _ensureOutputType() {
          if (!this._outputTypeSet) this.setOutputType(TCC_OUTPUT.MEMORY);
        }
        /** Add a file (source, object or archive) by virtual path. The file
         *  must exist in the instance's virtual FS; it is synced to the
         *  native filesystem first when an adapter is mounted. The path
         *  handed to tcc_add_file is the file's location inside the
         *  module FS (bridge.modulePath), which differs from the virtual
         *  path when the OPFS backend is mounted. */
        addFile(path) {
          if (isHttpUrl(path)) {
            throw new TinycError(
              `tinyc: addFile: ${path} is a URL; use addFileFromUrl() instead`
            );
          }
          const p = normalizeVfsPath(path);
          if (this._bridge.mode !== "mock" && !this._instance.fs.hasFile(p)) {
            throw new TinycError(`tinyc: addFile: ${p} is not in the virtual FS`);
          }
          if (this._bridge.mode !== "mock") {
            let bytes = null;
            try {
              bytes = this._instance.fs.readFile(p);
            } catch {
              bytes = null;
            }
            if (bytes && isZipBytes(bytes)) {
              return this._addPackageFromBytes(
                bytes,
                `/url/${sha256Hex(bytes)}/pkg`
              );
            }
          }
          this._instance.fs.syncFile(p);
          this._ensureOutputType();
          const rc = this._checkRc(
            "tcc_add_file",
            this._call("tcc_add_file", "number", ["string"], [this._bridge.modulePath(p)])
          );
          this._record({ kind: "addFile", value: p });
          return rc;
        }
        compileString(source) {
          this._ensureOutputType();
          const rc = this._checkRc(
            "tcc_compile_string",
            this._call("tcc_compile_string", "number", ["string"], [source])
          );
          this._record({ kind: "compileString", value: source });
          return rc;
        }
        /** Compile a file from the virtual FS: its content is fed through
         *  tcc_compile_string with a #line marker carrying the path, so no
         *  native filesystem access is needed for plain sources. The
         *  marker carries the virtual path exactly as given — it is what
         *  diagnostics show the user — never the file's location inside
         *  the module FS. */
        compileFile(path) {
          if (isHttpUrl(path)) {
            throw new TinycError(
              `tinyc: compileFile: ${path} is a URL; use addFileFromUrl() to add it, or compileFileAsync() for a file already in the virtual FS`
            );
          }
          const p = normalizeVfsPath(path);
          const src = this._instance.fs.readTextFile(p);
          const marked = `#line 1 "${p}"
${src}`;
          this._ensureOutputType();
          const rc = this._checkRc(
            "tcc_compile_string",
            this._call("tcc_compile_string", "number", ["string"], [marked])
          );
          this._record({ kind: "compileFile", value: p });
          return rc;
        }
        // --- URL add surfaces (asynchronous) --------------------------
        /** Fetch one URL's bytes. A 404 is a soft miss (null) only with
         *  soft404; every other failure throws, as does a 404 without
         *  it. `fetchImpl` is injectable per call, as in
         *  VirtualFS.addFileFromUrl. */
        async _urlFetch(url, { fetchImpl = globalThis.fetch } = {}, { soft404 = false } = {}) {
          if (typeof fetchImpl !== "function") {
            throw new TinycError("tinyc: URL support needs a fetch implementation");
          }
          const res = await fetchImpl(url);
          if (res && res.ok === false) {
            if (soft404 && res.status === 404) return null;
            throw new TinycError(`tinyc: fetching ${url} failed with status ${res.status}`);
          }
          return new Uint8Array(await res.arrayBuffer());
        }
        /** Fetch one name into a network-backed directory, at most once
         *  per (destination directory, URL) pair on this state. The
         *  attempted key names the destination directory as well as the
         *  URL, so an entry only ever suppresses the exact fetch it
         *  records: the same URL fetched into another directory (the
         *  directory of a file added by URL, an include mirror) is a
         *  different fetch and is not suppressed. */
        async _urlTryFetch(baseUrl, destDir, name, opts) {
          const full = urlJoin(baseUrl, name);
          const key = `${destDir}
${full}`;
          if (this._urlAttempted.has(key)) return false;
          this._urlAttempted.add(key);
          const bytes = await this._urlFetch(full, opts, { soft404: true });
          if (!bytes) return false;
          await this._writeBackFile(`${destDir}/${name}`, bytes);
          return true;
        }
        // --- The one file resolution rule ------------------------------
        //
        // Every file a compilation consumes resolves through the same
        // legs, in the same order: the local virtual FS first; then
        // the instance's session memory cache (files an earlier
        // retrieval could not write back); then the network, with the
        // base directory standing in for the virtual FS root — the
        // path below the root appended to the base URL (the call's
        // baseUrl, else the instance's, else the package's
        // environment base, through assetUrl). A retrieved file is
        // written back into the virtual FS as the cache for every
        // later read; a failed write-back never fails the retrieval —
        // the bytes stay in the memory cache instead, and a memory
        // hit retries the write-back. The network leg speaks http(s)
        // fetch: under a file: base a plain file has no retrievable
        // form (the script transport carries only files that register
        // a payload — envelopes, units, products — which their own
        // surfaces retrieve), so the leg yields a miss there. Two
        // subtrees are provisioned by their own surfaces and have no
        // page-base leg: /sysroot/ (the sysroot envelope) and /url/
        // (the URL mirrors, whose origin leg _urlTryFetch serves).
        /** The base URL the network leg maps virtual paths against. */
        _fileBaseUrl(opts) {
          return opts.baseUrl ?? this._instance._baseUrl ?? void 0;
        }
        /** Write retrieved bytes into the virtual FS at `path`. A
         *  store failure leaves the bytes in the instance's session
         *  memory cache instead of failing; a landed write evicts
         *  any memory entry for the path. */
        async _writeBackFile(path, bytes) {
          try {
            await this._instance.fs.addFile(path, bytes);
            this._instance._fileMemCache.delete(path);
          } catch {
            this._instance._fileMemCache.set(path, bytes);
          }
        }
        /** Retrieve `url` into the virtual FS at `destPath` through
         *  the network leg: any failure to retrieve (a 404, an
         *  unreachable URL) is a miss, not an error — this leg is a
         *  search leg, and the caller's remaining legs or candidates
         *  still get their turn. Attempts are recorded per (path,
         *  URL) on this state, like _urlTryFetch's, so a miss is
         *  probed once per state. Returns the bytes, or null. */
        async _fetchToVfs(url, destPath, opts) {
          const key = `${destPath}
${url}`;
          if (this._urlAttempted.has(key)) return null;
          this._urlAttempted.add(key);
          let bytes = null;
          try {
            bytes = await this._urlFetch(url, opts, { soft404: true });
          } catch {
            bytes = null;
          }
          if (!bytes) return null;
          await this._writeBackFile(destPath, bytes);
          return bytes;
        }
        /** Resolve one virtual path to its bytes through the one
         *  resolution rule (see the section head above). Returns the
         *  bytes, or null when no leg yields the file. */
        async _ensureFile(path, opts = {}) {
          const p = normalizeVfsPath(path);
          const fs = this._instance.fs;
          if (fs.hasFile(p)) {
            try {
              return await fs.readFileAsync(p);
            } catch {
            }
          }
          const mem = this._instance._fileMemCache.get(p);
          if (mem !== void 0) {
            await this._writeBackFile(p, mem);
            return mem;
          }
          if (p.startsWith("/sysroot/") || p.startsWith("/url/")) return null;
          const url = assetUrl(p.slice(1), this._fileBaseUrl(opts));
          if (!/^https?:\/\//i.test(url)) return null;
          return this._fetchToVfs(url, p, opts);
        }
        /** The URL a virtual directory mirrors, or null. */
        _urlDirUrl(dir) {
          for (const d of [...this._urlIncludeDirs, ...this._urlLibraryDirs]) {
            if (d.mirror === dir) return d.url;
          }
          return this._urlOrigins.get(dir) ?? null;
        }
        _registerUrlDir(list, url, kind) {
          if (!isHttpUrl(url)) {
            throw new TinycError(`tinyc: not an http(s) URL: ${url}`);
          }
          const mirror = `/url/${sha256Hex(textEncoder2.encode(url))}`;
          if (!list.some((d) => d.url === url)) {
            list.push({ url, mirror });
            this._urlOrigins.set(mirror, url);
          }
          if (kind === "include") this.addIncludePath(mirror);
          else if (kind === "sysinclude") this.addSysincludePath(mirror);
          else this.addLibraryPath(mirror);
          return mirror;
        }
        /** Register a URL as an include directory: header names resolve
         *  underneath it. Nothing is fetched yet - the include closure
         *  is fetched by the compiling entry points (compileStringAsync,
         *  compileFileAsync, addFileFromUrl), into the directory's
         *  mirror in the virtual FS. Returns the mirror path. */
        async addIncludePathFromUrl(url, _opts = {}) {
          return this._registerUrlDir(this._urlIncludeDirs, url, "include");
        }
        /** Register a URL as a system include directory; see
         *  addIncludePathFromUrl. */
        async addSysincludePathFromUrl(url, _opts = {}) {
          return this._registerUrlDir(this._urlIncludeDirs, url, "sysinclude");
        }
        /** Register a URL as a library directory: -l names resolve
         *  underneath it through addLibraryAsync. Returns the mirror
         *  path. */
        async addLibraryPathFromUrl(url, _opts = {}) {
          return this._registerUrlDir(this._urlLibraryDirs, url, "library");
        }
        /** Resolve one #include name the way the preprocessor will, in
         *  the preprocessor's own order. Each candidate path goes
         *  through the one resolution rule: local first, then — for a
         *  directory backed by a URL — that directory's origin, then
         *  the rule's network leg (the candidate's own path mapped
         *  against the base directory). A resolved or newly fetched
         *  path joins the scan queue. */
        async _urlResolveInclude(name, quoted, curDir, queue, opts) {
          const fs = this._instance.fs;
          if (name.startsWith("/")) {
            const p = normalizeVfsPath(name);
            if (fs.hasFile(p)) {
              queue.push(p);
              return;
            }
            if (await this._ensureFile(p, opts)) queue.push(p);
            return;
          }
          if (quoted && curDir) {
            const p = normalizeVfsPath(`${curDir}/${name}`);
            if (fs.hasFile(p)) {
              queue.push(p);
              return;
            }
            const origin = this._urlOrigins.get(curDir);
            if (origin && await this._urlTryFetch(origin, curDir, name, opts)) {
              queue.push(p);
              return;
            }
            if (await this._ensureFile(p, opts)) {
              queue.push(p);
              return;
            }
          }
          for (const dir of [...this._includePaths, ...this._sysincludePaths]) {
            const p = normalizeVfsPath(`${dir}/${name}`);
            if (fs.hasFile(p)) {
              queue.push(p);
              return;
            }
            const base = this._urlDirUrl(dir);
            if (base && await this._urlTryFetch(base, dir, name, opts)) {
              queue.push(p);
              return;
            }
            if (await this._ensureFile(p, opts)) {
              queue.push(p);
              return;
            }
          }
        }
        /** Resolve everything the given roots include, transitively,
         *  before compilation starts: the roots themselves and every
         *  header they pull in go through the one resolution rule
         *  (local, memory, network), so by the time the synchronous
         *  compilation runs, every file it can open is already in the
         *  virtual FS. Runs on every asynchronous entry point, URL
         *  registrations or not — with everything local it fetches
         *  nothing. */
        async _urlPrefetch(rootPaths, rootText, opts = {}) {
          const fs = this._instance.fs;
          const queue = [];
          const scanned = /* @__PURE__ */ new Set();
          const scan = async (text, curDir) => {
            for (const inc of scanIncludeLines(text)) {
              await this._urlResolveInclude(inc.name, inc.quoted, curDir, queue, opts);
            }
          };
          if (rootText != null) await scan(rootText, null);
          for (const p of rootPaths) {
            const rp = normalizeVfsPath(p);
            if (!fs.hasFile(rp)) await this._ensureFile(rp, opts);
            queue.push(rp);
          }
          while (queue.length > 0 && scanned.size < 4096) {
            const path = queue.shift();
            if (scanned.has(path)) continue;
            scanned.add(path);
            let bytes;
            try {
              bytes = await fs.readFileAsync(path);
            } catch {
              bytes = this._instance._fileMemCache.get(path) ?? null;
              if (!bytes) continue;
            }
            const head = bytes.subarray(0, 8192);
            if (head.includes(0)) continue;
            await scan(textDecoder2.decode(bytes), vfsDirname(path));
          }
        }
        /** Add a zip package's contents to the state by form, from its
         *  bytes. The package directory joins the include and library
         *  paths, so headers and libraries inside the package resolve
         *  by name. A package with sources compiles them in package
         *  order; a package without sources but with a program stages
         *  that program for run(); otherwise the package's archives
         *  and shared objects join as library units. A package whose
         *  entry list is already recorded in the virtual FS is reused
         *  without unpacking again. */
        _addPackageFromBytes(bytes, root) {
          const fs = this._instance.fs;
          const entriesFile = `${root}/.tinyc-pkg-entries`;
          let names;
          let staged = null;
          if (fs.hasFile(entriesFile)) {
            names = JSON.parse(fs.readTextFile(entriesFile));
          } else {
            staged = unzipEntries(bytes);
            names = staged.map((e) => e.name);
            for (const e of staged) fs.addFileSync(`${root}/${e.name}`, e.bytes);
            fs.addFileSync(entriesFile, JSON.stringify(names));
          }
          this.addIncludePath(root);
          this.addLibraryPath(root);
          const entryBytes = (name) => {
            const e = staged?.find((x) => x.name === name);
            return e ? e.bytes : fs.readFile(`${root}/${name}`);
          };
          const hasSrc = names.some(isSourceName);
          let rc = 0;
          if (hasSrc) {
            for (const name of names) {
              if (isSourceName(name) || isBinaryUnitName(name)) {
                rc = this.addFile(`${root}/${name}`);
              }
            }
            return rc;
          }
          const execName = names.find((name) => fileBytesAreProgram(entryBytes(name)));
          if (execName) {
            this._urlStagedExec = { path: `${root}/${execName}`, dir: root };
            return 0;
          }
          for (const name of names) {
            if (isBinaryUnitName(name)) rc = this.addFile(`${root}/${name}`);
          }
          return rc;
        }
        /** Fetch a file by URL and add it: a source file compiles (its
         *  include closure is fetched first, including quoted includes
         *  resolved against the directory the file was fetched from),
         *  an archive or object links, and a zip package - by content
         *  signature - is unpacked and added by form. A URL already
         *  materialized in the virtual FS is not fetched again. */
        async addFileFromUrl(url, opts = {}) {
          if (!isHttpUrl(url)) {
            throw new TinycError(`tinyc: addFileFromUrl: not an http(s) URL: ${url}`);
          }
          const fs = this._instance.fs;
          const hash = sha256Hex(textEncoder2.encode(url));
          const filePath = `/url/${hash}/${urlBasename(url)}`;
          let bytes = fs.hasFile(filePath) ? await fs.readFileAsync(filePath) : null;
          if (!bytes) bytes = await this._urlFetch(url, opts);
          if (isZipBytes(bytes)) {
            return this._addPackageFromBytes(bytes, `/url/${hash}/pkg`);
          }
          if (!fs.hasFile(filePath)) await fs.addFile(filePath, bytes);
          const dir = vfsDirname(filePath);
          if (!this._urlOrigins.has(dir)) {
            this._urlOrigins.set(dir, urlParent(url));
          }
          if (isSourceName(filePath) || filePath.endsWith(".h")) {
            await this._urlPrefetch([filePath], null, opts);
          }
          return this.addFile(filePath);
        }
        /** Compile a source string, resolving its include closure
         *  through the one resolution rule first (see _ensureFile). */
        async compileStringAsync(source, opts = {}) {
          await this._urlPrefetch([], source, opts);
          return this.compileString(source);
        }
        /** Compile a file, resolving the file itself and its include
         *  closure through the one resolution rule first (see
         *  _ensureFile): a file missing from the virtual FS is
         *  retrieved before the synchronous compile reads it. */
        async compileFileAsync(path, opts = {}) {
          const p = normalizeVfsPath(path);
          await this._urlPrefetch([p], null, opts);
          return this.compileFile(p);
        }
        /** Add a library by -l name, resolving it through the one
         *  resolution rule first (per directory, the same file forms
         *  and order the native lookup tries): a name present locally
         *  is left to the native lookup untouched; a missing name is
         *  retrieved into the directory that names it — from the
         *  directory's origin when the directory is URL-backed, and
         *  through the rule's network leg (the candidate's own path
         *  against the base directory) for a plain directory. */
        async addLibraryAsync(name, opts = {}) {
          const fs = this._instance.fs;
          const formats = libraryFileNames(name, this._instance.target);
          let satisfied = false;
          for (const dir of this._libraryPaths) {
            if (satisfied) break;
            for (const f of formats) {
              if (fs.hasFile(`${dir}/${f}`)) {
                satisfied = true;
                break;
              }
            }
            if (satisfied) break;
            const urlDir = this._urlLibraryDirs.find((d) => d.mirror === dir);
            const retrieve = async (form) => urlDir ? this._urlTryFetch(urlDir.url, dir, form, opts) : !!await this._ensureFile(`${dir}/${form}`, opts);
            for (const f of formats) {
              if (await retrieve(f)) {
                satisfied = true;
                if (f.endsWith(".a") && String(this._instance.target ?? "").includes("wasm32") && !name.startsWith(":")) {
                  for (const form of libraryNameForms(`lib${name}`).slice(1)) {
                    await retrieve(form);
                  }
                }
                break;
              }
            }
          }
          return this.addLibrary(name);
        }
        /** Write the compiled product to a virtual path. TCC writes it
         *  inside the module FS (at bridge.modulePath(path)); the
         *  product stays inside the instance from there — the run
         *  paths execute it in place, and Tinyc.exportRunnableJs
         *  composes it into the finished product file that leaves
         *  the package: the runnable JS bundle for a main product,
         *  the complete side module file for a library. */
        outputFile(path) {
          this._flushPendingLibraries();
          return this._checkRc(
            "tcc_output_file",
            this._call(
              "tcc_output_file",
              "number",
              ["string"],
              [this._bridge.modulePath(normalizeVfsPath(path))]
            )
          );
        }
        relocate() {
          this._flushPendingLibraries();
          return this._checkRc(
            "tcc_relocate",
            this._call("tcc_relocate", "number", [], [])
          );
        }
        getSymbol(name) {
          return this._call("tcc_get_symbol", "number", ["string"], [name]);
        }
        /** Run the compiled program. Only on the wasm32 target, and not
         *  through the native module: a WASM module cannot instantiate
         *  another module from inside itself, and native TCC provides no
         *  tcc_run for the wasm target. Instead the glue layer writes the
         *  product to a file in the virtual FS (options.outputPath,
         *  default DEFAULT_RUN_OUTPUT), reads its bytes back, and
         *  instantiates it in the host with runWasmModuleSync — the WASI
         *  argv is [outputPath, ...args]. Returns the program's exit code
         *  for a _start module, or the named entry's return value when
         *  options.entry is given. A standalone product that exports
         *  main but no _start runs main(0, 0) — it has no argv area —
         *  and main's return value is the exit code. On every other target the glue layer
         *  throws TinycRunNotSupportedError before anything is passed to
         *  the native module — those targets compile to files only.
         *  A standalone product shares the instance's virtual FS as its
         *  stdio file space, as the threaded process does for a dylink
         *  product: guest fopen reads files the host staged and guest
         *  writes come back through exportFile.
         *  options: { outputPath, entry, callArgs, env, imports, shims,
         *  stdin, heapBase, io } — entry/callArgs/env/imports/shims/stdin/
         *  heapBase forward to runWasmModuleSync (and entry/callArgs to
         *  the dylink process's runMainModule), and the instance's
         *  registered shims apply automatically; io is a text IO partial
         *  (default: this state's IO) whose out/err receive the program's
         *  fd_write output, decoded. A dylink product runs through a
         *  threaded process, so for it run returns a promise of the
         *  exit code or entry return value (threads design §2.3); a
         *  standalone product returns the value synchronously, unless
         *  it imports the async transport shims, in which case it runs
         *  through the JSPI standalone path and likewise returns a
         *  promise.
         *
         *  options.mode selects the execution mode, with the same two
         *  values as the native run interfaces: 'in-process' (the
         *  default) is the execution described above, in this JS
         *  context. 'subprocess' executes the same product bytes in a
         *  dedicated Worker (a fresh TinycWorker running this package's
         *  worker entry, terminated when the run ends) and returns a
         *  promise of a status object { kind: 'exited', exitCode }.
         *  The worker loads its own instance for this state's target
         *  with the default sysroot resolution, and the run's io is
         *  forwarded over the worker's io channel. A guest failure that
         *  kills the worker-side run (a WASM trap, an instantiation
         *  error) rejects the promise with that error: the browser has
         *  no signal to report, so there is no 'signaled' status here.
         *  Neither mode is a security sandbox. */
        run(args = [], options = {}) {
          const mode = options.mode ?? "in-process";
          if (mode !== "in-process" && mode !== "subprocess") {
            throw new TinycError(
              `tinyc: unknown run mode: ${mode} (use 'in-process' or 'subprocess')`
            );
          }
          if (!isRunnableTarget(this._instance.target)) {
            throw new TinycRunNotSupportedError(this._instance.target);
          }
          if (this._urlStagedExec && !this._ops.some((op) => op.kind === "addFile" || op.kind === "compileString" || op.kind === "compileFile")) {
            const staged = this._urlStagedExec;
            const bytes2 = this._instance._exportFileRaw(staged.path);
            if (isDylinkUnit(bytes2)) {
              const io2 = normalizeIO(options.io, this.io);
              const proc = this._instance.createProcess({
                io: io2,
                args: [staged.path, ...args.map(String)],
                env: options.env,
                stdin: options.stdin,
                shims: options.shims,
                imports: options.imports,
                threads: true
              });
              return Promise.resolve(proc.runMainModule(bytes2, {
                path: staged.path,
                entry: options.entry,
                callArgs: options.callArgs
              })).then((result) => {
                flushIO(io2);
                if (result && typeof result === "object" && "exitCode" in result) {
                  return result.exitCode;
                }
                return result;
              });
            }
            let entry = options.entry;
            let callArgs = options.callArgs;
            if (entry === void 0) {
              const mod = new WebAssembly.Module(bytes2);
              const names = new Set(
                WebAssembly.Module.exports(mod).map((e) => e.name)
              );
              if (!names.has("_start") && names.has("main")) {
                entry = "main";
                callArgs = [0, 0];
              }
            }
            return this._instance.runWasmFile(staged.path, {
              ...options,
              entry,
              callArgs,
              args: [staged.path, ...args.map(String)]
            });
          }
          const outputPath = options.outputPath ?? DEFAULT_RUN_OUTPUT;
          const replay = this._instance.createState();
          try {
            replay.setOutputType(TCC_OUTPUT.EXE);
            for (const op of this._ops) replay._replayOp(op);
            replay.outputFile(outputPath);
          } finally {
            replay.delete();
          }
          const bytes = this._instance._exportFileRaw(outputPath);
          const io = normalizeIO(options.io, this.io);
          if (mode === "subprocess") {
            return this._runInWorker(bytes, outputPath, args, io, options);
          }
          return executeProductBytes(this._instance, bytes, {
            path: outputPath,
            args: args.map(String),
            io,
            env: options.env,
            stdin: options.stdin,
            shims: options.shims,
            imports: options.imports,
            entry: options.entry,
            callArgs: options.callArgs,
            heapBase: options.heapBase,
            baseUrl: options.baseUrl
          });
        }
        /** Execute this state's product in a dedicated Worker (the
         *  'subprocess' run mode): a fresh TinycWorker runs the product
         *  bytes on its own instance and is terminated when the run
         *  settles. Resolves to { kind: 'exited', exitCode }. */
        async _runInWorker(bytes, outputPath, args, io, options) {
          const { TinycWorker: TinycWorker2 } = await Promise.resolve().then(() => (init_worker(), worker_exports));
          const worker = new TinycWorker2({
            target: this._instance.target,
            io,
            workerUrl: options.workerUrl
          });
          try {
            return await worker.runProduct(bytes, {
              args: args.map(String),
              path: outputPath
            });
          } finally {
            worker.terminate();
          }
        }
        delete() {
          if (this._deleted) return;
          this._deleted = true;
          if (this._bridge.has("tcc_delete")) {
            this._bridge.call("tcc_delete", null, [], [this.handle]);
          }
          if (this._errorFuncPtr && typeof this._bridge.native.removeFunction === "function") {
            this._bridge.native.removeFunction(this._errorFuncPtr);
            this._errorFuncPtr = null;
          }
          this._instance._forgetState(this);
        }
        [Symbol.dispose]() {
          this.delete();
        }
      };
      PATH_VALUE_OPTIONS = /* @__PURE__ */ new Set([
        "-o",
        "-I",
        "-L",
        "-B",
        "-MF",
        "-include",
        "-isystem",
        "-idirafter",
        "-iquote",
        "-iprefix",
        "-iwithprefix",
        "-iwithprefixbefore"
      ]);
      PATH_JOINED_OPTIONS = [
        "-iwithprefixbefore",
        "-iwithprefix",
        "-idirafter",
        "-isystem",
        "-iprefix",
        "-iquote",
        "-include",
        "-I",
        "-L",
        "-B",
        "-MF",
        "-o"
      ];
      FILE_LAYER_ENV_NAMES = /* @__PURE__ */ new Set([
        "fopen",
        "fclose",
        "fflush",
        "fseek",
        "ftell",
        "rewind",
        "fgetpos",
        "fsetpos",
        "feof",
        "ferror",
        "clearerr",
        "freopen",
        "remove",
        "rename",
        "stat",
        "lstat",
        "opendir",
        "readdir",
        "closedir",
        "fdopen",
        "tmpfile",
        "tmpnam"
      ]);
      FILE_LAYER_WASI_NAMES = /* @__PURE__ */ new Set([
        "path_open",
        "path_create_directory",
        "path_filestat_get",
        "path_filestat_set_times",
        "path_link",
        "path_readlink",
        "path_remove_directory",
        "path_rename",
        "path_symlink",
        "path_unlink_file",
        "fd_allocate",
        "fd_filestat_get",
        "fd_filestat_set_size",
        "fd_pread",
        "fd_pwrite",
        "fd_readdir"
      ]);
      DYNAMIC_LOADING_ENV_NAMES = /* @__PURE__ */ new Set([
        "dlopen",
        "dlsym",
        "dlclose",
        "dlerror"
      ]);
      Tinyc = class {
        constructor(bridge, { fs, io, target = DEFAULT_TARGET, baseUrl = null }) {
          this._bridge = bridge;
          this.fs = fs;
          this._baseUrl = baseUrl;
          this._libraryMemCache = /* @__PURE__ */ new Map();
          this._fileMemCache = /* @__PURE__ */ new Map();
          this._io = io;
          this.target = target;
          this._states = /* @__PURE__ */ new Set();
          this._mainRunning = false;
          this._shims = /* @__PURE__ */ new Map();
          this._fsBackend = "memory";
          this._libtcc1Exports = null;
        }
        get io() {
          return this._io;
        }
        /** True only for the wasm32 target: its compiled output is
         *  WebAssembly, which the browser itself instantiates and runs.
         *  All other targets compile to files only. */
        get canRun() {
          return isRunnableTarget(this.target);
        }
        get nativeMode() {
          return this._bridge.mode;
        }
        /** The backend mounted at "/opfs" in the native module's
         *  filesystem: 'opfs' when loadTinyc mounted the WasmFS OPFS
         *  backend there, 'memory' when it did not — the browser main
         *  thread, a browser without OPFS, and every non-Emscripten
         *  module land on 'memory'. Decided once per module by loadTinyc
         *  (see tryMountOpfsBackend). The module filesystem's root is the
         *  WasmFS memory backend in both cases; with 'opfs', the mirrored
         *  compile working set and every path handed to the native module
         *  are rooted at "/opfs" (bridge.moduleFsPrefix), so the working
         *  set lives on disk. */
        get fsBackend() {
          return this._fsBackend;
        }
        /** Replace the instance IO. out/err are module-level on the native
         *  side (Emscripten print/printErr were bound at load time to the
         *  functions this object delegates to), so swapping the delegates
         *  here reroutes native output for everything created afterwards
         *  and for callMain. */
        setIO(partial) {
          this._io = normalizeIO(partial, this._io);
          return this;
        }
        /** Register a custom shim on this instance: a JS function served
         *  as a wasm import for every later run made through this
         *  instance (state.run, callMain "-run"). `name` is a bare
         *  function name (module "env") or "module.name" for any other
         *  import module — including wasi_snapshot_preview1 entries. The
         *  function is called as fn(ctx, ...cArgs); see the runWasmModule
         *  section for the ctx convention and the layer priority.
         *  Registering the same name again replaces the previous shim. */
        registerShim(name, fn) {
          setShimEntry(this._shims, name, fn);
          return this;
        }
        /** Bulk form of registerShim: { name: fn, ... }. */
        registerShims(shims) {
          for (const [name, fn] of shimEntriesOf(shims)) {
            setShimEntry(this._shims, name, fn);
          }
          return this;
        }
        /** Remove an instance shim previously added with registerShim. */
        unregisterShim(name) {
          this._shims.delete(canonicalShimKey(name));
          return this;
        }
        // -- virtual FS shortcuts (full API on instance.fs) --
        addFile(path, content) {
          return this.fs.addFile(path, content);
        }
        addFileSync(path, content) {
          return this.fs.addFileSync(path, content);
        }
        addFileFromUrl(path, url, opts) {
          return this.fs.addFileFromUrl(path, url, opts);
        }
        registerIncludeDir(path) {
          return this.fs.registerIncludeDir(path);
        }
        hasFile(path) {
          return this.fs.hasFile(path);
        }
        readFile(path) {
          return this.fs.readFile(path);
        }
        readTextFile(path) {
          return this.fs.readTextFile(path);
        }
        readFileAsync(path) {
          return this.fs.readFileAsync(path);
        }
        readTextFileAsync(path) {
          return this.fs.readTextFileAsync(path);
        }
        removeFile(path) {
          return this.fs.removeFile(path);
        }
        clearFiles() {
          return this.fs.clear();
        }
        listFiles(prefix) {
          return this.fs.listFiles(prefix);
        }
        /** Resolve once the virtual FS's queued store writes and deletes
         *  (from addFileSync / removeFile / clearFiles) have landed in the
         *  persistent store. */
        whenIdle() {
          return this.fs.whenIdle();
        }
        /** Read a file out of the native module FS, where TCC writes
         *  its products: the bytes, or null when the module FS does not
         *  hold the path (or there is no module FS), in which case the
         *  caller falls back to the virtual FS copy. Presence is probed
         *  with FS.stat, never inferred from a failed read: stat reports
         *  a missing path as an ErrnoError on every WasmFS generation
         *  this package is built with, while readFile on the older
         *  generation abort()s on any failure — so a failed read means
         *  the read itself failed (a different errno, an abort, a
         *  broken FS object) and is thrown here naming the path and the
         *  cause, never mistaken for "not there" and never answered
         *  with a stale virtual FS mirror. */
        _readModuleFile(p, op) {
          const FS = this._bridge.native?.FS;
          if (!FS || typeof FS.readFile !== "function") return null;
          const nativePath = this._bridge.modulePath(p);
          if (typeof FS.stat === "function") {
            try {
              FS.stat(nativePath);
            } catch (err) {
              if (isModuleFsNotPresent(err)) return null;
              throw new TinycError(
                `tinyc: ${op}: cannot stat ${p} in the native module FS: ` + describeModuleFsError(err)
              );
            }
          }
          try {
            return FS.readFile(nativePath);
          } catch (err) {
            if (isModuleFsNotPresent(err)) return null;
            throw new TinycError(
              `tinyc: ${op}: reading ${p} from the native module FS failed: ` + describeModuleFsError(err)
            );
          }
        }
        /** The raw read behind exportFile, without the product-form
         *  gate: the package's own run and export paths read the
         *  products they are about to execute or compose through
         *  here. Not part of the public surface. */
        _exportFileRaw(path) {
          const p = normalizeVfsPath(path);
          const bytes = this._readModuleFile(p, "exportFile");
          if (bytes !== null) {
            this.fs.addFileSync(p, bytes);
            return this.fs.readFile(p);
          }
          if (this.fs.hasFile(p)) {
            try {
              return this.fs.readFile(p);
            } catch {
              throw new TinycError(
                `tinyc: ${p} is persisted in the virtual FS store but is not in the in-memory cache; read it with exportFileAsync() instead`
              );
            }
          }
          throw new TinycError(`tinyc: no such file in virtual FS: ${p}`);
        }
        /** _exportFileRaw, reading the content from the persistent
         *  store when it is not in the content cache. */
        async _exportFileRawAsync(path) {
          const p = normalizeVfsPath(path);
          const bytes = this._readModuleFile(p, "exportFileAsync");
          if (bytes !== null) {
            this.fs.addFileSync(p, bytes);
            return bytes;
          }
          if (this.fs.hasFile(p)) return this.fs.readFileAsync(p);
          throw new TinycError(`tinyc: no such file in virtual FS: ${p}`);
        }
        /** Refuse to hand an intermediate form out of a wasm32
         *  instance as raw bytes. A dylink unit — a main product's
         *  or a library's — is a registration fragment with no
         *  runtime of its own, consumable only by this package's
         *  loader; a raw wasm module, an ELF object and an archive
         *  are intermediate forms the same way. A compiled product
         *  leaves a wasm32 instance in one of the two finished
         *  forms exportRunnableJs composes — the runnable JS bundle
         *  for a main product, the complete side module file for a
         *  library — and a finished form that sits in the virtual
         *  FS as a file reads out like any other file. Instances
         *  for the native targets are not gated: their products are
         *  finished platform binaries. */
        _assertExportable(p, bytes) {
          if (!this.canRun) return;
          let form = null;
          const head = textDecoder2.decode(bytes.subarray(0, 96));
          if (head.trimStart().startsWith(`globalThis.${DYLINK_REGISTRY}`)) {
            form = "a dylink unit";
          } else if (bytes.length >= 4 && bytes[0] === 0 && bytes[1] === 97 && bytes[2] === 115 && bytes[3] === 109) {
            form = "a wasm module";
          } else if (bytes.length >= 4 && bytes[0] === 127 && bytes[1] === 69 && bytes[2] === 76 && bytes[3] === 70) {
            form = "an ELF object";
          } else if (bytes.length >= 8 && textDecoder2.decode(bytes.subarray(0, 8)) === "!<arch>\n") {
            form = "an archive";
          }
          if (form !== null) {
            throw new TinycError(
              `tinyc: exportFile: ${p} holds ${form} \u2014 an intermediate form only this package's loader can consume; a compiled product leaves the package in a finished form composed by exportRunnableJs: the runnable JS bundle for a main product, the complete side module file for a library`
            );
          }
        }
        /** Read a file out of the virtual FS as bytes. With an
         *  Emscripten module, a file that only exists in the module FS
         *  is read from there and mirrored into the virtual FS. A file
         *  restored from the persistent store that is not in the
         *  content cache falls back to the module FS copy; when there
         *  is none either, the read fails naming exportFileAsync as
         *  the alternative. A read of the module FS copy that fails
         *  for a reason other than the file not being there fails
         *  naming that reason instead of falling back.
         *
         *  On a wasm32 instance the read refuses intermediate forms —
         *  a dylink unit, a raw wasm module, an ELF object, an
         *  archive: a compiled product leaves the package in a
         *  finished form composed by exportRunnableJs (see there),
         *  and a finished form that sits in the FS as a file reads
         *  as the product it is. Ordinary files — sources, objects'
         *  text output, anything the guest wrote — read as before,
         *  and on the native targets every product reads as before:
         *  a native product is a finished platform binary (including
         *  a Windows PE for the x86_64-windows target). */
        exportFile(path) {
          const p = normalizeVfsPath(path);
          const bytes = this._exportFileRaw(p);
          this._assertExportable(p, bytes);
          return bytes;
        }
        /** exportFile, reading the content from the persistent store
         *  when it is not in the content cache. The module-form gate
         *  applies exactly as in exportFile. */
        async exportFileAsync(path) {
          const p = normalizeVfsPath(path);
          const bytes = await this._exportFileRawAsync(p);
          this._assertExportable(p, bytes);
          return bytes;
        }
        /** exportFile as a Blob, e.g. for a download link or a File
         *  handed to another tool. */
        exportBlob(path, type = "application/octet-stream") {
          return new Blob([this.exportFile(path)], { type });
        }
        /** The libtcc1 unit's export names, read from the unit file in
         *  this instance's sysroot; an empty set when the sysroot
         *  carries no readable unit. Cached per instance. */
        _libtcc1ExportNames() {
          if (this._libtcc1ExportNamesCache) return this._libtcc1ExportNamesCache;
          let names = /* @__PURE__ */ new Set();
          try {
            const { manifest } = libraryFromBytes(
              "/sysroot/lib/libtcc1.tinyc.js",
              this.fs.readFile("/sysroot/lib/libtcc1.tinyc.js")
            );
            names = new Set((manifest.exports ?? []).map((e) => e.name));
          } catch {
          }
          this._libtcc1ExportNamesCache = names;
          return names;
        }
        /** The runnable product runtimes: options.runtime when given
         *  (a caller-supplied runtime text; it is the process runtime
         *  and carries neither of the other texts), otherwise the
         *  product-runtime asset envelope retrieved through the
         *  package transport (options.transport, options.baseUrl)
         *  from beside the package's files. The envelope carries the
         *  process runtime text, the standalone runtime text and the
         *  thread worker's script text side by side ({ runtime,
         *  runtimeLight, threadWorker }); an envelope predating a
         *  text yields null for it — a missing thread worker runs
         *  the product's threads on the simulated tier, and a
         *  missing standalone runtime composes every product with
         *  the process runtime. */
        async _runnableRuntime(options) {
          if (typeof options.runtime === "string") {
            return {
              runtime: options.runtime,
              runtimeNoFile: options.runtime,
              threadWorker: null,
              threadWorkerNoFile: null
            };
          }
          const transport = createTransport(options.transport);
          const url = assetUrl("product-runtime.tinyc.js", options.baseUrl);
          const asset = await retrieveAsset(transport, url, "product-runtime");
          if (!asset || typeof asset.runtime !== "string") {
            throw new TinycError(
              `tinyc: exportRunnableJs: the asset envelope at ${url} carries no product runtime`
            );
          }
          return {
            runtime: asset.runtime,
            runtimeNoFile: typeof asset.runtimeNoFile === "string" ? asset.runtimeNoFile : asset.runtime,
            threadWorker: typeof asset.threadWorker === "string" ? asset.threadWorker : null,
            threadWorkerNoFile: typeof asset.threadWorkerNoFile === "string" ? asset.threadWorkerNoFile : null
          };
        }
        /** Export a compiled wasm32 product as a JS file and return
         *  its text. A compiled product leaves the package in one of
         *  two finished forms, both composed here:
         *
         *  - A main product leaves as a runnable JS bundle: a product
         *  runtime, the toolchain library units of the product's
         *  needed closure embedded after the runtime (their unit
         *  files, registering themselves with the loader), the
         *  product's bytes embedded as base64, and a trailer
         *  registering the product — its program name, its file
         *  name, its needed list and the bundled unit files. The
         *  file defines the global `TinycProduct`; entering main is
         *  the embedding page's call, `TinycProduct.run()`, which
         *  resolves with the exit code. The needed list names the
         *  user's own side modules: DLL-level products that are not
         *  part of this file — they are placed beside it, and the
         *  runtime loads them from the product's directory,
         *  following each module's own needed list in turn (the
         *  same channel serves a library the program opens with
         *  dlopen while it runs, which no needed list records).
         *
         *  - A side module (a -shared product) leaves as a complete
         *  side module file — the same finished form with the
         *  library identity: a product runtime, the toolchain units of its own
         *  closure embedded after the runtime (the module's own
         *  runtime, which no host supplies on its behalf), the
         *  module's own unit file, and a trailer registering the
         *  product with its identity. The file is loaded by name — a
         *  main product's needed list names it, or the program
         *  opens it with dlopen. Its needed list names the user's
         *  other side modules: peer files that stay independent
         *  files, placed beside it and loaded by name in turn; no
         *  product file embeds another product file.
         *
         *  Either form's trailer also records the product's
         *  identity, decided at link time as two independent
         *  attributes: exe (the product may be entered as a
         *  program) and dll (it may be loaded as a library). A main
         *  product carries exe, a side module dll, and either
         *  linked with -rdynamic carries both — one file usable in
         *  both roles, the way a native -rdynamic executable is
         *  both a program and a loadable library. The runtime
         *  judges each use by the attribute it needs: run()
         *  refuses a product without the exe attribute by name and
         *  refuses any product whose module exports no main;
         *  loading as a library (a needed entry, a guest's dlopen,
         *  the host's TinycProduct.dlopen) refuses a product
         *  without the dll attribute by name and never enters a
         *  loaded module's main — a load runs initializers only.
         *
         *  The runtime a product carries is one form — the process
         *  runtime, the same machinery that runs products in this
         *  package — composed by the product's own reachable
         *  surface (see runnableProductUnits): the guest file
         *  machinery is wired into it only when the surface reaches
         *  files, and the thread worker's script text is registered
         *  only when the surface reaches the pthread surface. What
         *  a product carries is what its own function explains;
         *  there is no second, reduced runtime form.
         *
         *  Only the wasm32 target has these forms — its products are
         *  the ones a JS host runs. options: { baseUrl, transport,
         *  runtime } — runtime supplies the runtime text directly
         *  and skips the asset retrieval. A file that is neither a
         *  dylink unit nor a valid wasm module fails naming the
         *  reason instead of producing a file that cannot run. */
        async exportRunnableJs(path, options = {}) {
          const p = normalizeVfsPath(path);
          if (!isRunnableTarget(this.target)) {
            throw new TinycError(
              `tinyc: exportRunnableJs: the runnable JS product form exists only for the wasm32 target; this instance compiles for "${this.target}"`
            );
          }
          if (options.sideModules !== void 0) {
            throw new TinycError(
              `tinyc: exportRunnableJs: options.sideModules is not an export option: a side module is a finished product file in its own right \u2014 compose it with exportRunnableJs on the library's output and place the file beside the bundle; the bundle declares it by name and the runtime loads it from the product's directory`
            );
          }
          const bytes = await this._exportFileRawAsync(p);
          if (!isDylinkUnit(bytes)) {
            throw new TinycError(
              `tinyc: exportRunnableJs: "${p}" is not a dylink unit: a compiled product leaves the linker as a dylink main module or side module, and only those compose into the runnable JS product form`
            );
          }
          const fileName = p.slice(p.lastIndexOf("/") + 1);
          const readSysrootUnit = (file) => {
            const unitPath = `/sysroot/lib/${file}`;
            try {
              if (this.fs.hasFile(unitPath)) return this.fs.readFile(unitPath);
            } catch {
            }
            return null;
          };
          const sideModule = isDylinkUnit(bytes) && libraryFromBytes(p, bytes).meta.flavor === 2;
          const units = runnableProductUnits(
            bytes,
            readSysrootUnit,
            this._libtcc1ExportNames()
          );
          const { runtime, runtimeNoFile, threadWorker, threadWorkerNoFile } = await this._runnableRuntime(options);
          const name = fileName.replace(/\.tinyc\.js$/, "").replace(/\.wasm$/, "");
          const meta = libraryFromBytes(p, bytes).meta;
          const descriptor = {
            name,
            fileName,
            needed: units.needed,
            bundled: units.bundled.map((u) => u.file),
            wasmBase64: bytesToBase64(bytes),
            exe: !!meta.exe,
            dll: !!meta.dll
          };
          const runtimeText = units.usesFileLayer ? runtime : runtimeNoFile;
          let out = runtimeText.endsWith("\n") ? runtimeText : `${runtimeText}
`;
          if (units.usesThreads) {
            const workerText = units.usesFileLayer ? threadWorker ?? threadWorkerNoFile : threadWorkerNoFile ?? threadWorker;
            if (workerText !== null && workerText !== void 0) {
              out += `;TinycProduct.registerThreadWorker(${JSON.stringify(workerText)});
`;
            }
          }
          for (const unit of units.bundled) {
            const text = textDecoder2.decode(unit.bytes);
            out += text.endsWith("\n") ? text : `${text}
`;
          }
          if (sideModule) {
            const own = textDecoder2.decode(bytes);
            out += own.endsWith("\n") ? own : `${own}
`;
          }
          out += `;TinycProduct.register(${JSON.stringify(descriptor)});
`;
          return out;
        }
        /** Execute a wasm32 product already sitting in the virtual FS —
         *  a file produced by an earlier compile-to-file callMain, or one
         *  placed there with addFile — without recompiling. The product
         *  runs through the one execution path the other run entry
         *  points use (executeProductBytes): a dylink unit runs as
         *  a process's main module — the call returns a promise of
         *  the exit code, like TinycState.run — and an exe module
         *  (a raw wasm module depending on no dll) runs on that
         *  path's exe branch: synchronously, except one importing
         *  the async transport shims, which runs through the JSPI
         *  path and returns a promise for the same result. The shim
         *  stack is exactly the one "-run" uses: default libc
         *  shims, package-global shims, this instance's registered
         *  shims, then options.shims and options.imports. options:
         *  { args, entry, callArgs, env, imports, shims, stdin,
         *  heapBase, io } — args defaults to [path], and the path
         *  itself is the program name the product sees; io is a text
         *  IO partial (default: this instance's IO). Entry resolution
         *  follows the same convention as the other run paths
         *  (executeProductBytes, _callMainRun): an explicit entry
         *  wins; a module exporting _start runs there; an exe
         *  product exporting main but no _start runs at main(0, 0) —
         *  it has no argv area. Returns the exit code for a _start
         *  module, main's return value for such an exe product, or
         *  the named entry's return value. */
        runWasmFile(path, options = {}) {
          const p = normalizeVfsPath(path);
          const bytes = this._exportFileRaw(p);
          const io = normalizeIO(options.io, this._io);
          const argv = options.args ?? [p];
          const result = executeProductBytes(this, bytes, {
            path: p,
            args: argv.slice(1).map(String),
            io,
            env: options.env,
            stdin: options.stdin,
            shims: options.shims,
            imports: options.imports,
            entry: options.entry,
            callArgs: options.callArgs,
            heapBase: options.heapBase,
            baseUrl: options.baseUrl
          });
          if (isDylinkUnit(bytes)) return result;
          const settle = (r) => typeof r === "number" ? r : 0;
          return result instanceof Promise ? result.then(settle) : settle(result);
        }
        /** Instantiate the sysroot's libtcc1 unit on its own memory
         *  and table, for the standalone run paths: a standalone
         *  module runs without a process, so the runtime helpers its
         *  code imports — __divdi3 and family, the same names
         *  TinycProcess loads the unit for — are satisfied from this
         *  private instance's exports instead (buildWasmImports'
         *  lowest layer).  The unit's functions are pure computations
         *  over their arguments and keep their state in the
         *  instance's own memory.  Runs once during load, after the
         *  sysroot is staged; a sysroot without the unit leaves the
         *  names as missing imports, as before. */
        async _initLibtcc1() {
          const canonical = "/sysroot/lib/libtcc1.tinyc.js";
          if (!this.fs.hasFile(canonical)) return;
          let lib;
          try {
            lib = libraryFromBytes(canonical, this.fs.readFile(canonical));
          } catch {
            return;
          }
          if (lib.meta.kind !== "wasm") return;
          const memory = new WebAssembly.Memory({
            initial: Math.max(1, Math.ceil(lib.meta.memSize / 65536))
          });
          const table = new WebAssembly.Table({
            element: "anyfunc",
            initial: lib.meta.tableSize
          });
          let instance;
          try {
            ({ instance } = await WebAssembly.instantiate(lib.bodyBytes, {
              env: {
                memory,
                __indirect_function_table: table,
                __memory_base: new WebAssembly.Global({ value: "i32" }, 0),
                __table_base: new WebAssembly.Global({ value: "i32" }, 0)
              }
            }));
          } catch {
            return;
          }
          let rc;
          try {
            rc = instance.exports.__tinyc_dylink_init(0);
          } catch {
            return;
          }
          if (rc !== 0) return;
          const exports = {};
          for (const e of lib.meta.exports) {
            if (e.kind === 0 && typeof instance.exports[e.name] === "function") {
              exports[e.name] = instance.exports[e.name];
            }
          }
          this._libtcc1Exports = exports;
        }
        /** Command-line mode: assemble argv like a shell would
         *  (argv[0] filled with the virtual binary path), with the
         *  instance defaults leading it (see _callMainDefaults), and
         *  call the exported main / tinyc_main. When the OPFS backend is
         *  mounted, path arguments are relocated under "/opfs" first
         *  (see _moduleArgv). Returns the exit code. main is not
         *  reentrant; a nested call (e.g. from an IO callback) throws.
         *  A "-run" argument on a non-wasm32 target is rejected by the
         *  glue layer with TinycRunNotSupportedError before the native
         *  module is called: that target can only compile to a file here.
         *  On the wasm32 target, "-run" is handled by the glue layer
         *  itself (see _callMainRun): the exported main never sees it.
         *  For "-run", the optional second argument forwards run options
         *  ({ shims, imports, stdin, heapBase }) to that execution. */
        callMain(args = [], options = {}) {
          if (!Array.isArray(args)) throw new TinycError("tinyc: callMain expects an array of arguments");
          const list = this._callMainDefaults(args.map(String));
          const urlArg = compilerUrlArg(list);
          if (urlArg) {
            throw new TinycError(
              `tinyc: callMain does not fetch URLs (${urlArg}); use callMainAsync() so the resource is fetched before compiling`
            );
          }
          if (list.some((a) => a === "-run")) {
            if (!this.canRun) throw new TinycRunNotSupportedError(this.target);
            return this._callMainRun(list, options);
          }
          if (this._mainRunning) {
            throw new TinycError("tinyc: exported main is not reentrant (callMain already running)");
          }
          const argv = this._moduleArgv(list);
          this._mainRunning = true;
          try {
            const rc = this._bridge.callMain(argv);
            flushIO(this._io);
            return rc;
          } finally {
            this._mainRunning = false;
          }
        }
        /** The instance defaults that lead a callMain argument list
         *  compiling something — the same defaults createState applies
         *  to a fresh state, in the same order, so the command-line
         *  surface and the state surface compile and link the same way.
         *  A span naming no input file compiles nothing, and the
         *  defaults stay off it: tcc_parse_args reports a special
         *  action for such an invocation (the version print for
         *  "-v"/"--version", the help text for no arguments,
         *  OPT_PRINT_DIRS) only when nothing but its no-op options
         *  preceded it, so an injected "-nostdlib" or "-I" would turn
         *  `tcc --version` (exit 0) into a "no input files" error
         *  (exit 1):
         *
         *  - on a runnable target (wasm32-wasi), "-nostdlib": the
         *    target is freestanding — its sysroot carries no crt1.o /
         *    crti.o, and the run model enters a product through
         *    libtcc1 and the shim layer, never through a C runtime
         *    startup — so a hosted link through the exported main
         *    needs the flag createState sets on every state (see
         *    createState). Without it the link dies in
         *    tccelf_add_crtbegin ('crt1.o not found').
         *  - one "-I<dir>" per registered include directory (the
         *    sysroot's include directory among them, registered from
         *    the sysroot manifest at load): the exported main's
         *    baked-in system include paths name the build machine's
         *    install tree, which does not exist in the module FS, so
         *    without these a program that includes a standard header
         *    fails with 'include file ... not found' even though the
         *    headers are in the virtual FS.
         *
         *  A default the caller already named in the compiler span
         *  (the arguments before "-run", in either the joined or the
         *  separate form) is not repeated; the caller's arguments
         *  otherwise pass through untouched and keep their usual
         *  precedence. */
        _callMainDefaults(list) {
          const runIdx = list.indexOf("-run");
          const span = runIdx === -1 ? list : list.slice(0, runIdx);
          if (!spanHasInputFile(span)) return list;
          const head = [];
          if (isRunnableTarget(this.target) && !span.includes("-nostdlib")) {
            head.push("-nostdlib");
          }
          const named = /* @__PURE__ */ new Set();
          for (let i = 0; i < span.length; i++) {
            const a = span[i];
            if (a === "-I" || a === "-isystem") {
              if (i + 1 < span.length) named.add(span[i + 1]);
            } else if (a.startsWith("-isystem") && a.length > "-isystem".length) {
              named.add(a.slice("-isystem".length));
            } else if (a.startsWith("-I") && a.length > "-I".length) {
              named.add(a.slice("-I".length));
            }
          }
          for (const dir of this.fs.getIncludeDirs()) {
            if (!named.has(dir)) head.push("-I" + dir);
          }
          return head.length ? [...head, ...list] : list;
        }
        /** Assemble the argv handed to the exported main. argv[0] is the
         *  virtual binary path. When the module FS has no prefix (memory
         *  backend) the arguments pass through exactly as given. When the
         *  OPFS backend is mounted (bridge.moduleFsPrefix set), every
         *  argument that names a file inside the module FS — argv[0], the
         *  values of path options in separate and joined form, --sysroot=
         *  values, and bare input-file arguments — is relocated under the
         *  prefix (bridge.modulePath), where the mirrored files actually
         *  live; all other arguments pass through untouched. */
        _moduleArgv(args) {
          const bridge = this._bridge;
          if (!bridge.moduleFsPrefix) return [VIRTUAL_BIN_PATH, ...args];
          const out = [bridge.modulePath(VIRTUAL_BIN_PATH)];
          let pathValueNext = false;
          for (const arg of args) {
            if (pathValueNext) {
              pathValueNext = false;
              out.push(arg.startsWith("-") ? arg : bridge.modulePath(arg));
              continue;
            }
            if (PATH_VALUE_OPTIONS.has(arg)) {
              pathValueNext = true;
              out.push(arg);
              continue;
            }
            if (arg.startsWith("--sysroot=")) {
              out.push("--sysroot=" + bridge.modulePath(arg.slice("--sysroot=".length)));
              continue;
            }
            const joined = PATH_JOINED_OPTIONS.find(
              (opt) => arg.length > opt.length && arg.startsWith(opt)
            );
            if (joined) {
              out.push(joined + bridge.modulePath(arg.slice(joined.length)));
              continue;
            }
            if (!arg.startsWith("-") && arg.length > 0) {
              out.push(bridge.modulePath(arg));
              continue;
            }
            out.push(arg);
          }
          return out;
        }
        /** wasm32 "-run": the arguments before "-run" are compiler
         *  options, the one after it is the source file, and the rest are
         *  the program's arguments. The source is compiled to
         *  DEFAULT_RUN_OUTPUT through the exported main (without "-run"),
         *  then the product bytes are instantiated and executed in the
         *  host by runWasmModuleSync: a dylink product runs as a process
         *  main module, a standalone product is entered at _start when
         *  it exports one (the program arguments fed through the WASI
         *  args shim) and otherwise at main(0, 0) when it exports main.
         *  The instance's registered
         *  shims apply; options.shims / options.imports / options.stdin /
         *  options.heapBase forward per-run. Returns the compiler's exit
         *  code when compilation fails, otherwise the program's. */
        _callMainRun(args, options = {}) {
          const runIdx = args.indexOf("-run");
          const compileArgs = args.slice(0, runIdx);
          const [src, ...progArgs] = args.slice(runIdx + 1);
          if (!src) {
            throw new TinycError('tinyc: callMain: "-run" must be followed by a source file');
          }
          const rc = this.callMain([
            ...compileArgs,
            "-o",
            DEFAULT_RUN_OUTPUT,
            src
          ]);
          if (rc !== 0) return rc;
          const bytes = this._exportFileRaw(DEFAULT_RUN_OUTPUT);
          if (isDylinkUnit(bytes)) {
            const proc = this.createProcess({
              io: this._io,
              args: [src, ...progArgs],
              shims: options.shims,
              imports: options.imports,
              stdin: options.stdin,
              threads: true,
              baseUrl: options.baseUrl
            });
            return Promise.resolve(
              proc.runMainModule(bytes, { path: DEFAULT_RUN_OUTPUT })
            ).then((result2) => {
              flushIO(this._io);
              if (typeof result2 === "number") return result2;
              return result2?.exitCode ?? 0;
            });
          }
          let entry;
          let callArgs;
          const names = new Set(
            WebAssembly.Module.exports(new WebAssembly.Module(bytes)).map((e) => e.name)
          );
          if (!names.has("_start") && names.has("main")) {
            entry = "main";
            callArgs = [0, 0];
          }
          const result = runWasmModuleSync(bytes, {
            args: [src, ...progArgs],
            entry,
            callArgs,
            shims: options.shims,
            imports: options.imports,
            stdin: options.stdin,
            heapBase: options.heapBase,
            fileSystem: standaloneRunFileSystem(
              this,
              withFileResolution(
                instanceFileSystem(this),
                { baseHref: options.baseUrl }
              )
            ),
            fileLayerFactory: createWasiFileLayer,
            fileShimsFactory: createFileShims,
            _instanceShims: this._shims,
            _libtcc1: this._libtcc1Exports,
            io: textIOToByteIO(this._io)
          });
          flushIO(this._io);
          if (typeof result === "number") return result;
          return result?.exitCode ?? 0;
        }
        /** Asynchronous callMain: like callMain, except that http(s)
         *  URL arguments in compiler positions are fetched first, the
         *  way the native compiler's add surfaces fetch them, and the
         *  synchronous compiler main then runs over local files alone.
         *  A URL given to -I / -isystem registers as an include
         *  directory, to -L as a library directory (separate or joined
         *  form); a bare URL names one file - a source, header, archive
         *  or object, or a zip package, which joins by form in package
         *  order, as with addFileFromUrl; -l names are fetched from the
         *  registered URL library directories. The include closure of
         *  the input files is fetched before compiling, so the compile
         *  itself never waits on the network. options.fetchImpl injects
         *  the fetch implementation, as on the TinycState URL methods.
         *  Arguments after a "-run" source are the program's own and
         *  pass through untouched. A fetched binary package cannot run
         *  through callMain (its program is staged, not compiled);
         *  addFileFromUrl on a state, then state.run(), is the route
         *  for those. */
        async callMainAsync(args = [], options = {}) {
          if (!Array.isArray(args)) {
            throw new TinycError("tinyc: callMainAsync expects an array of arguments");
          }
          const list = args.map(String);
          const fetchOpts = {
            ...options.fetchImpl ? { fetchImpl: options.fetchImpl } : {},
            ...options.baseUrl ? { baseUrl: options.baseUrl } : {}
          };
          const state = this.createState();
          try {
            const libNames = [];
            const roots = [];
            const fileArgs = async (url) => {
              await state.addFileFromUrl(url, fetchOpts);
              if (state._urlStagedExec) {
                throw new TinycError(
                  `tinyc: callMainAsync: ${url} is a binary package; use addFileFromUrl() on a state and run() for those`
                );
              }
              const hash = sha256Hex(textEncoder2.encode(url));
              const pkgRoot = `/url/${hash}/pkg`;
              if (this.fs.hasFile(`${pkgRoot}/.tinyc-pkg-entries`)) {
                const names = JSON.parse(
                  this.fs.readTextFile(`${pkgRoot}/.tinyc-pkg-entries`)
                );
                const out2 = [`-I${pkgRoot}`, `-L${pkgRoot}`];
                for (const name of names) {
                  if (isSourceName(name) || isBinaryUnitName(name)) {
                    out2.push(`${pkgRoot}/${name}`);
                    if (isSourceName(name)) roots.push(`${pkgRoot}/${name}`);
                  }
                }
                return out2;
              }
              const p = `/url/${hash}/${urlBasename(url)}`;
              roots.push(p);
              return [p];
            };
            const rewriteSpan = async (span) => {
              const out2 = [];
              for (let i = 0; i < span.length; i++) {
                const a = span[i];
                const next = span[i + 1];
                if ((a === "-I" || a === "-L" || a === "-isystem") && next !== void 0 && isHttpUrl(next)) {
                  const mirror = a === "-I" ? await state.addIncludePathFromUrl(next, fetchOpts) : a === "-L" ? await state.addLibraryPathFromUrl(next, fetchOpts) : await state.addSysincludePathFromUrl(next, fetchOpts);
                  out2.push(a, mirror);
                  i++;
                  continue;
                }
                if (PATH_VALUE_OPTIONS.has(a) && next !== void 0 && isHttpUrl(next)) {
                  throw new TinycError(
                    `tinyc: callMainAsync: the value of ${a} cannot be a URL (${next})`
                  );
                }
                if (isJoinedUrlArg(a)) {
                  const opt = a.startsWith("-isystem") ? "-isystem" : a.slice(0, 2);
                  const url = a.slice(opt.length);
                  const mirror = opt === "-I" ? await state.addIncludePathFromUrl(url, fetchOpts) : opt === "-L" ? await state.addLibraryPathFromUrl(url, fetchOpts) : await state.addSysincludePathFromUrl(url, fetchOpts);
                  out2.push(opt + mirror);
                  continue;
                }
                if (a === "-l" && next !== void 0) {
                  libNames.push(next);
                  out2.push(a, next);
                  i++;
                  continue;
                }
                if (a.startsWith("-l") && a.length > 2) {
                  libNames.push(a.slice(2));
                  out2.push(a);
                  continue;
                }
                if (isHttpUrl(a)) {
                  out2.push(...await fileArgs(a));
                  continue;
                }
                if (!a.startsWith("-")) roots.push(a);
                out2.push(a);
              }
              return out2;
            };
            const runIdx = list.indexOf("-run");
            let out;
            if (runIdx === -1) {
              out = await rewriteSpan(list);
            } else {
              const head = await rewriteSpan(list.slice(0, runIdx));
              const src = list[runIdx + 1];
              const tail = ["-run"];
              if (src !== void 0) {
                if (isHttpUrl(src)) {
                  tail.push(...await fileArgs(src));
                } else {
                  roots.push(src);
                  tail.push(src);
                }
                tail.push(...list.slice(runIdx + 2));
              }
              out = [...head, ...tail];
            }
            for (const name of libNames) {
              await state.addLibraryAsync(name, fetchOpts);
            }
            await state._urlPrefetch(roots, null, fetchOpts);
            return this.callMain(out, options);
          } finally {
            state.delete();
          }
        }
        /** Create a dylink process attached to this instance: libraries
         *  resolve in this instance's virtual FS and the instance's
         *  registered shims apply to its modules. */
        createProcess(options = {}) {
          return new TinycProcess({
            fileSystemResolver: withFileResolution,
            fileLayerFactory: createWasiFileLayer,
            fileShimsFactory: createFileShims,
            ...options,
            tinyc: this
          });
        }
        /** Fine-grained mode: create a TCCState, pre-loaded with the
         *  virtual FS include directories (registration order, ahead of
         *  the sysroot) and the instance error routing. */
        createState() {
          this._bridge.requireExport("tcc_new");
          const handle = this._bridge.call("tcc_new", "number", [], []);
          if (!handle && this._bridge.mode !== "mock") {
            throw new TinycError("tinyc: tcc_new returned null");
          }
          const state = new TinycState(this, handle ?? {});
          this._states.add(state);
          state._installErrorFunc();
          if (isRunnableTarget(this.target)) {
            state.setOptions("-nostdlib");
          }
          if (this._bridge.has("tcc_add_include_path")) {
            for (const dir of this.fs.getIncludeDirs()) state.addIncludePath(dir);
          }
          state._recording = true;
          return state;
        }
        _forgetState(state) {
          this._states.delete(state);
        }
        /** Convenience: compile one source string in a throwaway state. */
        compileString(source, { outputType = TCC_OUTPUT.MEMORY } = {}) {
          const state = this.createState();
          try {
            state.setOutputType(outputType);
            return state.compileString(source);
          } finally {
            state.delete();
          }
        }
      };
      ASSET_REGISTRY = "__TINYC_ASSET_REGISTRY__";
      targetModuleCache = /* @__PURE__ */ new Map();
      SYSROOT_STAMP_PATH = "/sysroot/.tinyc-sysroot-stamp";
      OPFS_MOUNT_POINT = "/opfs";
      opfsBackendByModule = /* @__PURE__ */ new WeakMap();
      OPFS_MOUNT_TIMEOUT_MS = 3e4;
      OPFS_MOUNT_POLL_MS = 20;
      OPFS_PROBE_DIR = OPFS_MOUNT_POINT + "/.tinyc-probe";
      OPFS_PROBE_FILE = OPFS_PROBE_DIR + "/probe";
      OPFS_PROBE_BYTES = new Uint8Array([116, 105, 110, 121, 99]);
      index_default = loadTinyc;
    }
  });

  // web-entry.mjs
  var web_entry_exports = {};
  __export(web_entry_exports, {
    DEFAULT_RUN_OUTPUT: () => DEFAULT_RUN_OUTPUT,
    DEFAULT_TARGET: () => DEFAULT_TARGET,
    DYNAMIC_LOADING_ENV_NAMES: () => DYNAMIC_LOADING_ENV_NAMES,
    FILE_LAYER_ENV_NAMES: () => FILE_LAYER_ENV_NAMES,
    FILE_LAYER_WASI_NAMES: () => FILE_LAYER_WASI_NAMES,
    IndexedDbFsStore: () => IndexedDbFsStore,
    MemoryFsStore: () => MemoryFsStore,
    RTLD_GLOBAL: () => RTLD_GLOBAL,
    RTLD_LAZY: () => RTLD_LAZY,
    RTLD_LOCAL: () => RTLD_LOCAL,
    RTLD_NOW: () => RTLD_NOW,
    SUPPORTED_TARGETS: () => SUPPORTED_TARGETS,
    TARGETS: () => TARGETS,
    TCC_OUTPUT: () => TCC_OUTPUT,
    Tinyc: () => Tinyc,
    TinycDylinkError: () => TinycDylinkError,
    TinycError: () => TinycError,
    TinycMissingExportError: () => TinycMissingExportError,
    TinycMissingImportError: () => TinycMissingImportError,
    TinycProcess: () => TinycProcess,
    TinycRunNotSupportedError: () => TinycRunNotSupportedError,
    TinycState: () => TinycState,
    VFS_CACHE_MAX_BYTES: () => VFS_CACHE_MAX_BYTES,
    VFS_CACHE_MAX_ENTRIES: () => VFS_CACHE_MAX_ENTRIES,
    VIRTUAL_BIN_PATH: () => VIRTUAL_BIN_PATH,
    VirtualFS: () => VirtualFS,
    WasiExit: () => WasiExit,
    base64ToBytes: () => base64ToBytes,
    canonicalModulePath: () => canonicalModulePath,
    clearTargetModuleCache: () => clearTargetModuleCache,
    createDefaultIO: () => createDefaultIO,
    createFsStore: () => createFsStore,
    createProcess: () => createProcess2,
    createShimContext: () => createShimContext,
    createWasiShim: () => createWasiShim,
    default: () => index_default,
    evaluateJsModule: () => evaluateJsModule,
    executeProductBytes: () => executeProductBytes,
    flushIO: () => flushIO,
    getLoadedTargets: () => getLoadedTargets,
    isFileOpenImport: () => isFileOpenImport,
    isRunnableTarget: () => isRunnableTarget,
    libraryFromBytes: () => libraryFromBytes,
    libraryNameForms: () => libraryNameForms,
    libtcc1ExportsFromUnit: () => libtcc1ExportsFromUnit,
    loadSysrootManifest: () => loadSysrootManifest,
    loadTinyc: () => loadTinyc,
    loadTinycWithNative: () => loadTinycWithNative,
    makeWrapperFunction: () => makeWrapperFunction,
    manifestEnvelopeText: () => manifestEnvelopeText,
    manifestToLibrary: () => manifestToLibrary,
    normalizeIO: () => normalizeIO,
    normalizeVfsPath: () => normalizeVfsPath,
    parseImportTypes: () => parseImportTypes,
    parseManifestEnvelopes: () => parseManifestEnvelopes,
    readModuleCString: () => readModuleCString,
    readModuleData: () => readModuleData,
    registerGlobalShim: () => registerGlobalShim,
    registerGlobalShims: () => registerGlobalShims,
    runStandaloneProduct: () => runStandaloneProduct,
    runWasmModule: () => runWasmModule,
    runWasmModuleSync: () => runWasmModuleSync,
    simdVariantFile: () => simdVariantFile,
    sysrootManifest: () => sysrootManifest,
    targetModuleFiles: () => targetModuleFiles,
    unregisterGlobalShim: () => unregisterGlobalShim,
    withFileResolution: () => withFileResolution,
    writeModuleData: () => writeModuleData
  });
  init_index();
  init_index();
  return __toCommonJS(web_entry_exports);
})();
