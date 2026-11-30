#!/usr/bin/env node
/*
 * Generate the wasm32 sysroot's libcurl unit:
 * sysroot-lib/wasm32-wasi/libcurl.tinyc.js.
 *
 * The unit is the vendored libcurl library compiled by the
 * wasm32 compiler as a shared (dylink side) module — the C
 * form of the HTTP/WebSocket surface the js-kind unit from
 * libsrc/libcurl.js used to supply (that source stays in the
 * tree as the differential oracle). The library sources are
 * copied to a scratch tree, every libs-config/patches/
 * curl-*.patch is applied there (the same staging the bundled
 * native builds use), and the vendored tree is never written.
 *
 * The module set is the one the bundled native build uses
 * (tools/build_default_libs.sh, build_curl): the file lists
 * parsed out of lib/Makefile.inc (LIB_CFILES and the vauth /
 * vtls / vquic / vssh lists — the feature-guarded members of
 * the TLS, QUIC and SSH lists compile away under this
 * configuration), plus the build's compatibility unit
 * (libs-config/wasm32/curl/curl_wasm_compat.c: the time and
 * case-compare functions the shim layer's libc does not
 * carry).
 *
 * Configuration is libs-config/wasm32/curl/curl_config.h,
 * staged into the scratch lib directory: HTTP, HTTPS, WS and
 * WSS only, NTLM and proxies disabled, no TLS backend — TLS
 * is the platform's. The transport patch
 * (curl-wasm-xport.patch, guarded by TINYC_WASM_XPORT, which
 * only this build defines) registers the https/wss handlers
 * without PROTOPT_SSL and hands each connection's scheme and
 * FOLLOWLOCATION setting to the transport shim through
 * tinyc_xport_hint at the connect point.
 *
 * The transport itself is the host shim layer: every socket
 * and resolver call in the library is renamed at compile time
 * to the tinyc_xport_* entry points the loader supplies
 * (packages/browser/runtime-shims.mjs) — socket, connect,
 * send, recv, close, poll, select, getaddrinfo, freeaddrinfo,
 * gethostbyname, gai_strerror, getsockopt, setsockopt, ioctl,
 * getsockname, getpeername and socketpair. Under the shim,
 * HTTP(S) runs over fetch and WS(S) over the platform
 * WebSocket.
 *
 * The output is a committed file; this script is run by hand
 * after a library or backend change, not by the sysroot
 * envelope build. The compiler is taken from
 * $TINYC_WASM32_TCC when set, else the backend's build tree.
 *
 * Usage: node build-wasm-curl.mjs [--check]
 *   --check: verify the committed unit matches a fresh build
 *   without writing (exit 1 on drift).
 */
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '../..');
const outDir = path.join(here, 'sysroot-lib', 'wasm32-wasi');
const checkOnly = process.argv.includes('--check');

const tcc = process.env.TINYC_WASM32_TCC ??
  path.join(repo, 'wasm-backend', 'build-src', 'wasm32-tcc');
if (!fs.existsSync(tcc)) {
  console.error(`build-wasm-curl: wasm32-tcc not found at ${tcc}; ` +
    'run wasm-backend/build.sh first');
  process.exit(2);
}

// The build_curl file lists from tools/build_default_libs.sh,
// parsed from lib/Makefile.inc the same way that script does.
function curlSources(libDir) {
  const want = ['LIB_CFILES', 'LIB_VAUTH_CFILES', 'LIB_VTLS_CFILES',
    'LIB_VQUIC_CFILES', 'LIB_VSSH_CFILES'];
  const lines = fs.readFileSync(path.join(libDir, 'Makefile.inc'), 'utf8')
    .split('\n');
  const out = [];
  const seen = new Set();
  let i = 0;
  while (i < lines.length) {
    const line = lines[i];
    if (want.some((v) => line.startsWith(`${v} =`) || line.startsWith(`${v}=`))) {
      let block = line;
      while (block.trimEnd().endsWith('\\') && i + 1 < lines.length) {
        i++;
        block += '\n' + lines[i];
      }
      for (const tok of block.replace(/\\/g, ' ').split(/\s+/)) {
        if (tok.endsWith('.c') && !seen.has(tok)) {
          seen.add(tok);
          out.push(tok);
        }
      }
    }
    i++;
  }
  return out;
}

// The function surface the js-kind unit exported; the C unit
// must carry every one of these names.
const REQUIRED_EXPORTS = [
  'curl_global_init', 'curl_global_cleanup', 'curl_version',
  'curl_easy_strerror', 'curl_easy_init', 'curl_easy_cleanup',
  'curl_easy_reset', 'curl_easy_setopt', 'curl_easy_perform',
  'curl_easy_getinfo', 'curl_slist_append', 'curl_slist_free_all',
  'curl_ws_send', 'curl_ws_recv', 'curl_ws_meta',
];

// Compile-time renames of the library's socket and resolver
// calls to the host transport shim's entry points.
const XPORT_RENAMES = [
  'socket', 'connect', 'send', 'recv', 'close', 'poll', 'select',
  'getaddrinfo', 'freeaddrinfo', 'gethostbyname', 'gai_strerror',
  'getsockopt', 'setsockopt', 'ioctl', 'getsockname', 'getpeername',
  'socketpair',
];

// Declarations for the compatibility unit's functions, forced
// into every translation unit ahead of its own includes: the
// wasm32 time header declares none of them (they are not part
// of the guest surface), and libcurl calls them through the
// prototypes a hosted <time.h> would give it.
const DECLS_HEADER = `/* generated by build-wasm-curl.mjs: prototypes for
 * curl_wasm_compat.c's functions and for the tinyc_xport_*
 * transport entry points (the wasm32 socket headers are
 * types-only, so the library would otherwise meet both sets
 * undeclared), plus the connection errno values the wasm32
 * <errno.h> does not carry. See the builder header. */
#include <stddef.h>
#include <time.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netdb.h>
#include <poll.h>
struct tm *gmtime_r(const time_t *timep, struct tm *result);
struct tm *gmtime(const time_t *timep);
struct tm *localtime_r(const time_t *timep, struct tm *result);
struct tm *localtime(const time_t *timep);
int gettimeofday(struct timeval *tv, void *tz);
int clock_gettime(int clock_id, struct timespec *tp);
int gethostname(char *name, size_t namelen);
int strcasecmp(const char *a, const char *b);
int strncasecmp(const char *a, const char *b, size_t n);
int tinyc_xport_socket(int family, int type, int protocol);
int tinyc_xport_connect(int fd, const struct sockaddr *addr,
                        socklen_t len);
ssize_t tinyc_xport_send(int fd, const void *buf, size_t len, int flags);
ssize_t tinyc_xport_recv(int fd, void *buf, size_t len, int flags);
int tinyc_xport_close(int fd);
int tinyc_xport_select(int nfds, fd_set *r, fd_set *w, fd_set *e,
                       struct timeval *tv);
int tinyc_xport_getsockopt(int fd, int level, int optname,
                           void *val, socklen_t *len);
int tinyc_xport_setsockopt(int fd, int level, int optname,
                           const void *val, socklen_t len);
int tinyc_xport_getsockname(int fd, struct sockaddr *addr,
                            socklen_t *len);
int tinyc_xport_getpeername(int fd, struct sockaddr *addr,
                            socklen_t *len);
int tinyc_xport_socketpair(int domain, int type, int protocol, int sv[2]);
#ifndef CLOCK_REALTIME
#define CLOCK_REALTIME 0
#endif
#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC 1
#endif
#ifndef CLOCK_MONOTONIC_RAW
#define CLOCK_MONOTONIC_RAW 3
#endif
#ifndef EADDRINUSE
#define EADDRINUSE 98
#endif
#ifndef EADDRNOTAVAIL
#define EADDRNOTAVAIL 99
#endif
#ifndef ENETUNREACH
#define ENETUNREACH 101
#endif
#ifndef ECONNABORTED
#define ECONNABORTED 103
#endif
#ifndef ECONNRESET
#define ECONNRESET 104
#endif
#ifndef EISCONN
#define EISCONN 106
#endif
#ifndef ENOTCONN
#define ENOTCONN 107
#endif
#ifndef ETIMEDOUT
#define ETIMEDOUT 110
#endif
#ifndef ECONNREFUSED
#define ECONNREFUSED 111
#endif
#ifndef EHOSTUNREACH
#define EHOSTUNREACH 113
#endif
#ifndef EALREADY
#define EALREADY 114
#endif
#ifndef EINPROGRESS
#define EINPROGRESS 115
#endif
#ifndef EPIPE
#define EPIPE 32
#endif
#ifndef EMSGSIZE
#define EMSGSIZE 90
#endif
#ifndef ENOPROTOOPT
#define ENOPROTOOPT 92
#endif
#ifndef EPROTONOSUPPORT
#define EPROTONOSUPPORT 93
#endif
#ifndef EOPNOTSUPP
#define EOPNOTSUPP 95
#endif
#ifndef EAFNOSUPPORT
#define EAFNOSUPPORT 97
#endif
`;

function stageScratch(tmp) {
  const scratch = path.join(tmp, 'curl-src');
  fs.mkdirSync(scratch, { recursive: true });
  fs.cpSync(path.join(repo, 'vendor-curl', 'lib'),
            path.join(scratch, 'lib'), { recursive: true });
  fs.cpSync(path.join(repo, 'vendor-curl', 'include'),
            path.join(scratch, 'include'), { recursive: true });
  const patchDir = path.join(repo, 'libs-config', 'patches');
  for (const name of fs.readdirSync(patchDir).sort()) {
    if (!/^curl-.*\.patch$/.test(name)) continue;
    execFileSync('python3',
      [path.join(repo, 'tools', 'apply_patch.py'),
       path.join(patchDir, name), scratch],
      { stdio: 'inherit' });
  }
  fs.copyFileSync(
    path.join(repo, 'libs-config', 'wasm32', 'curl', 'curl_config.h'),
    path.join(scratch, 'lib', 'curl_config.h'));
  fs.copyFileSync(
    path.join(repo, 'libs-config', 'wasm32', 'curl', 'curl_wasm_compat.c'),
    path.join(scratch, 'lib', 'curl_wasm_compat.c'));
  const decls = path.join(scratch, 'curl_wasm_decls.h');
  fs.writeFileSync(decls, DECLS_HEADER);
  return { scratch, decls };
}

function buildUnit(tmp, scratch, decls) {
  const buildDir = path.join(tmp, 'build');
  fs.mkdirSync(buildDir, { recursive: true });
  const fileName = 'libcurl.tinyc.js';
  const libDir = path.join(scratch, 'lib');
  const sources = curlSources(libDir).map((f) => path.join(libDir, f));
  sources.push(path.join(libDir, 'curl_wasm_compat.c'));
  const args = [
    '-nostdlib', '-shared',
    '-I', path.join(repo, 'wasm-backend', 'include'),
    '-I', libDir,
    '-I', path.join(scratch, 'include'),
    '-I', path.join(repo, 'vendor-tinycc', 'include'),
    '-I', path.join(repo, 'vendor-tinycc', 'win32', 'include'),
    '-DBUILDING_LIBCURL', '-DCURL_STATICLIB', '-DHAVE_CONFIG_H',
    '-DTINYC_WASM_XPORT',
    '-include', decls,
    ...XPORT_RENAMES.map((n) => `-D${n}=tinyc_xport_${n}`),
    ...sources, '-o', fileName,
  ];
  // The envelope registers itself under the -o spelling, so
  // compile from inside the build dir with a bare file name:
  // the unit's registry key is its file name.
  execFileSync(tcc, args, { stdio: 'inherit', cwd: buildDir });
  const text = fs.readFileSync(path.join(buildDir, fileName), 'utf8');
  const meta = JSON.parse(text.slice(text.indexOf(' = ') + 3,
                                     text.lastIndexOf(';')));
  if (typeof meta.body !== 'string' || meta.js !== undefined) {
    console.error(`build-wasm-curl: ${fileName} is not a wasm-kind unit`);
    process.exit(1);
  }
  const exported = new Set(meta.exports.filter((e) => e.kind === 0).map((e) => e.name));
  const missing = REQUIRED_EXPORTS.filter((n) => !exported.has(n));
  if (missing.length) {
    console.error(`build-wasm-curl: ${fileName} is missing exports: ${missing.join(' ')}`);
    process.exit(1);
  }
  return text;
}

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'tinyc-wasm-curl-'));
try {
  const { scratch, decls } = stageScratch(tmp);
  const text = buildUnit(tmp, scratch, decls);
  const out = path.join(outDir, 'libcurl.tinyc.js');
  if (checkOnly) {
    const committed = fs.existsSync(out) ? fs.readFileSync(out, 'utf8') : null;
    if (committed !== text) {
      console.error('build-wasm-curl: committed libcurl.tinyc.js has drifted; ' +
        'regenerate with: node build-wasm-curl.mjs');
      process.exit(1);
    }
    console.log('build-wasm-curl: committed libcurl.tinyc.js is current');
  } else {
    fs.writeFileSync(out, text);
    console.log(`build-wasm-curl: wrote ${out} (${text.length} bytes)`);
  }
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
