/* libcurl configuration for the wasm32 target.
   Hand-written for the wasm side-unit build
   (packages/browser/build-wasm-curl.mjs).

   Feature set: HTTP, HTTPS, WS and WSS only, as in the
   bundled native families; NTLM disabled; no proxy (the
   platform transport has none to offer, matching the retired
   JS unit's subset). There is no TLS backend in this build:
   the https/wss handlers are registered without PROTOPT_SSL
   by libs-config/patches/curl-wasm-xport.patch, the byte
   stream under them is the host transport shim
   (tinyc_xport_*), and TLS is the platform's, executed by
   fetch / WebSocket. Every socket and resolver call in the
   library is renamed to that shim at compile time.

   The HAVE_ set describes the wasm32 sysroot as the bundled
   compiler sees it: the shim layer's libc surface plus the
   transport headers staged in wasm-backend/include (netdb.h,
   arpa/inet.h, netinet/*.h, poll.h, sys/ioctl.h). Sizes are
   the wasm32 ILP32 sizes: long, size_t and time_t are 4
   bytes (the sysroot's time_t is long), curl_off_t is the
   8-byte type curl/system.h's __TINYC__ branch names. */

#define CURL_OS "wasm32-wasi"
#define PACKAGE "curl"
#define PACKAGE_NAME "curl"
#define PACKAGE_TARNAME "curl"
#define PACKAGE_STRING "curl 8.11.1"
#define PACKAGE_VERSION "8.11.1"
#define VERSION "8.11.1"
#define PACKAGE_URL "https://curl.se/"
#define PACKAGE_BUGREPORT "a suitable curl mailing list => https://curl.se/mail/"

#define STDC_HEADERS 1
#define OS "wasm32-wasi"

/* Protocols: HTTP family only, no proxy. */
#define CURL_DISABLE_DICT 1
#define CURL_DISABLE_FILE 1
#define CURL_DISABLE_FTP 1
#define CURL_DISABLE_GOPHER 1
#define CURL_DISABLE_IMAP 1
#define CURL_DISABLE_LDAP 1
#define CURL_DISABLE_LDAPS 1
#define CURL_DISABLE_MQTT 1
#define CURL_DISABLE_POP3 1
#define CURL_DISABLE_RTSP 1
#define CURL_DISABLE_SMB 1
#define CURL_DISABLE_SMTP 1
#define CURL_DISABLE_TELNET 1
#define CURL_DISABLE_TFTP 1
#define CURL_DISABLE_NTLM 1
#define CURL_DISABLE_PROXY 1

#define USE_IPV6 1
#define USE_UNIX_SOCKETS 1
#define CURL_SA_FAMILY_T sa_family_t

/* Type sizes: wasm32 is ILP32, curl_off_t is 64-bit. */
#define SIZEOF_INT 4
#define SIZEOF_LONG 4
#define SIZEOF_OFF_T 4
#define SIZEOF_SIZE_T 4
#define SIZEOF_TIME_T 4
#define SIZEOF_CURL_OFF_T 8
#define SIZEOF_CURL_SOCKET_T 4

/* Headers. */
#define HAVE_ARPA_INET_H 1
#define HAVE_ASSERT_H 1
#define HAVE_DLFCN_H 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_LIMITS_H 1
#define HAVE_LOCALE_H 1
#define HAVE_NETDB_H 1
#define HAVE_NETINET_IN_H 1
#define HAVE_NETINET_TCP_H 1
#define HAVE_POLL_H 1
#define HAVE_SETJMP_H 1
#define HAVE_STDBOOL_H 1
#define HAVE_BOOL_T 1
#define HAVE_STDINT_H 1
#define HAVE_STDIO_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_SYS_IOCTL_H 1
#define HAVE_SYS_POLL_H 1
#define HAVE_SYS_SELECT_H 1
#define HAVE_SYS_SOCKET_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_SYS_UN_H 1

/* Functions and declarations. The socket and resolver names
   are the library's own spellings; the build renames them to
   the tinyc_xport_* shim entry points. The time functions are
   served by the build's compatibility unit
   (curl_wasm_compat.c) over the shim layer's timespec_get. */
#define HAVE_CLOCK_GETTIME_MONOTONIC 1
#define HAVE_FREEADDRINFO 1
#define HAVE_GETADDRINFO 1
#define HAVE_GETADDRINFO_THREADSAFE 1
#define HAVE_GETHOSTBYNAME 1
#define HAVE_GETHOSTNAME 1
#define HAVE_GETPEERNAME 1
#define HAVE_GETSOCKNAME 1
#define HAVE_GETTIMEOFDAY 1
#define HAVE_GMTIME_R 1
#define HAVE_IOCTL 1
#define HAVE_IOCTL_FIONBIO 1
#define HAVE_LONGLONG 1
#define HAVE_LOCALTIME_R 1
#define HAVE_POLL 1
#define HAVE_RECV 1
#define HAVE_SELECT 1
#define HAVE_SEND 1
#define HAVE_SOCKET 1
#define HAVE_SOCKETPAIR 1
#define HAVE_STRCASECMP 1
#define HAVE_STRDUP 1
#define HAVE_STRNCASECMP 1
#define HAVE_STRTOLL 1
#define HAVE_STRUCT_SOCKADDR_STORAGE 1
#define HAVE_STRUCT_TIMEVAL 1
#define HAVE_SUSECONDS_T 1

#define GETHOSTNAME_TYPE_ARG2 size_t
#define LT_OBJDIR ".libs/"
