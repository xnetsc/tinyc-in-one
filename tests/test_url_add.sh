#!/bin/bash
# Native URL add-surface tests: -I/-L/-l, file arguments and the
# libtcc add family accepting http/https URLs, with closure
# prefetch, the on-disk cache and both zip package forms.
#
# A static fixture is served from 127.0.0.1 on OS-assigned ports
# by a local python3 server that records every request's status;
# the legs run the packaged compiler from build/dist for this
# machine's own architecture. Value anchors (shared with the
# original acceptance): A=23 foo=19, HELLO=42, PKG=7, BAR=5.
#
# Nothing here skips to green: a compiler body that is missing,
# a fixture server that cannot start, or a test CA that cannot
# be installed fails the run by name. Full output:
# tests/url-add-output.txt.
set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
LOG=$ROOT/tests/url-add-output.txt
TMP=$(mktemp -d)
FAIL=0

case "$(uname -m)" in
    x86_64)  TRIPLE=x86_64-linux-gnu ;;
    aarch64) TRIPLE=aarch64-linux-gnu ;;
    *) echo "FAIL: url: unsupported host architecture $(uname -m)" | tee "$LOG"; exit 1 ;;
esac
TC=$ROOT/build/dist/$TRIPLE/bin/tinyc

note() { echo "$1" | tee -a "$LOG"; }
fail() { note "FAIL: $1"; FAIL=1; }

echo "tinyc native URL add-surface tests (compiler: build/dist/$TRIPLE/bin/tinyc)" > "$LOG"

# ---- fixture sources -------------------------------------------------
FIX=$TMP/fixture
mkdir -p "$FIX/inc/sub" "$FIX/lib" "$FIX/files" "$FIX/pkgsrc" "$FIX/pkgbin"

cat > "$FIX/inc/b.h" <<'EOF'
#ifndef B_H
#define B_H
#define B_VALUE 20
#endif
EOF
cat > "$FIX/inc/sub/c.h" <<'EOF'
#ifndef C_H
#define C_H
#define C_VALUE 3
#endif
EOF
cat > "$FIX/inc/a.h" <<'EOF'
#ifndef A_H
#define A_H
#include "b.h"
#include "sub/c.h"
#define A_VALUE (B_VALUE + C_VALUE)
#endif
EOF
cat > "$TMP/usemain.c" <<'EOF'
#include <stdio.h>
#include "a.h"
int foo(void);
int main(void) { printf("A=%d foo=%d\n", A_VALUE, foo()); return 0; }
EOF
cat > "$TMP/foo.c" <<'EOF'
int foo(void) { return 19; }
EOF
cat > "$FIX/files/hello.h" <<'EOF'
#ifndef HELLO_H
#define HELLO_H
#define HELLO_VALUE 42
#endif
EOF
cat > "$FIX/files/hmain.c" <<'EOF'
#include <stdio.h>
#include "hello.h"
int main(void) { printf("HELLO=%d\n", HELLO_VALUE); return 0; }
EOF
cat > "$FIX/pkgsrc/util.c" <<'EOF'
int pkg_util(void) { return 7; }
EOF
cat > "$FIX/pkgsrc/main.c" <<'EOF'
#include <stdio.h>
int pkg_util(void);
int main(void) { printf("PKG=%d\n", pkg_util()); return 0; }
EOF
cat > "$FIX/pkgbin/bar.c" <<'EOF'
int bar(void) { return 5; }
EOF
cat > "$FIX/pkgbin/prog.c" <<'EOF'
#include <stdio.h>
int bar(void);
int main(void) { printf("BAR=%d\n", bar()); return 0; }
EOF

# Fixture binaries are plain host products of the system tools;
# only the legs under test run the packaged compiler.
if ! gcc -O2 -c "$TMP/foo.c" -o "$TMP/foo.o" >>"$LOG" 2>&1 || \
   ! ar rcs "$FIX/lib/libfoo.a" "$TMP/foo.o" 2>>"$LOG"; then
    fail "url: fixture libfoo.a build failed"
fi
if ! gcc -O2 -shared -fPIC "$FIX/pkgbin/bar.c" -o "$FIX/pkgbin/libbar.so" >>"$LOG" 2>&1 || \
   ! gcc -O2 "$FIX/pkgbin/prog.c" -o "$FIX/pkgbin/prog" -L"$FIX/pkgbin" -lbar >>"$LOG" 2>&1; then
    fail "url: fixture binary package build failed"
fi
# util.c precedes main.c in the source package (package order).
if ! (cd "$FIX/pkgsrc" && zip -q -X "$FIX/pkg-src.zip" util.c main.c) >>"$LOG" 2>&1 || \
   ! (cd "$FIX/pkgbin" && zip -q -X "$FIX/pkg-bin.zip" prog libbar.so) >>"$LOG" 2>&1; then
    fail "url: fixture zip build failed"
fi

# ---- test CA + HTTPS readiness ---------------------------------------
# The fetch layer verifies against the platform CA bundle (the
# first of its compiled-in standard paths that exists). The HTTPS
# legs therefore install a throwaway local CA into that bundle
# for the duration of the run and restore it on exit.
CABUNDLE=/etc/ssl/certs/ca-certificates.crt
[ -f /etc/pki/tls/certs/ca-bundle.crt ] && [ ! -f "$CABUNDLE" ] && CABUNDLE=/etc/pki/tls/certs/ca-bundle.crt
CA_OK=0
SUDO=""
if [ -w "$CABUNDLE" ]; then
    CA_OK=1
elif sudo -n true 2>/dev/null; then
    SUDO="sudo -n"
    CA_OK=1
fi
SERVER_PID=""
cleanup() {
    [ -n "$SERVER_PID" ] && kill "$SERVER_PID" 2>/dev/null
    if [ -f "$TMP/cabundle.bak" ]; then
        $SUDO cp "$TMP/cabundle.bak" "$CABUNDLE" 2>/dev/null
    fi
    rm -rf "$TMP"
}
trap cleanup EXIT

if [ "$CA_OK" -eq 1 ]; then
    if openssl req -x509 -newkey rsa:2048 -keyout "$TMP/ca.key" -out "$TMP/ca.crt" \
           -days 2 -nodes -subj "/CN=tinyc-url-test-ca" >>"$LOG" 2>&1 && \
       openssl req -newkey rsa:2048 -keyout "$TMP/srv.key" -out "$TMP/srv.csr" \
           -nodes -subj "/CN=localhost" >>"$LOG" 2>&1 && \
       printf 'subjectAltName=IP:127.0.0.1,DNS:localhost\n' > "$TMP/srv.ext" && \
       openssl x509 -req -in "$TMP/srv.csr" -CA "$TMP/ca.crt" -CAkey "$TMP/ca.key" \
           -CAcreateserial -out "$TMP/srv.crt" -days 2 -extfile "$TMP/srv.ext" >>"$LOG" 2>&1; then
        cp "$CABUNDLE" "$TMP/cabundle.bak"
        if cat "$TMP/ca.crt" | $SUDO tee -a "$CABUNDLE" >/dev/null 2>&1; then
            note "url: test CA installed into $CABUNDLE (restored on exit)"
        else
            CA_OK=0
        fi
    else
        CA_OK=0
    fi
fi

# ---- fixture server ----------------------------------------------------
cat > "$TMP/fixture_server.py" <<'EOF'
import http.server, socketserver, ssl, sys, threading

root, countfile, portfile = sys.argv[1], sys.argv[2], sys.argv[3]
cert, key = (sys.argv[4], sys.argv[5]) if len(sys.argv) > 5 else (None, None)

class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **kw):
        super().__init__(*a, directory=root, **kw)
    def send_response(self, code, message=None):
        with open(countfile, "a") as f:
            f.write("%d %s\n" % (code, self.path))
        super().send_response(code, message)
    def log_message(self, *args):
        pass

class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True

http_srv = Server(("127.0.0.1", 0), Handler)
ports = [str(http_srv.server_address[1]), "0"]
if cert:
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(cert, key)
    https_srv = Server(("127.0.0.1", 0), Handler)
    https_srv.socket = ctx.wrap_socket(https_srv.socket, server_side=True)
    ports[1] = str(https_srv.server_address[1])
    threading.Thread(target=https_srv.serve_forever, daemon=True).start()
with open(portfile, "w") as f:
    f.write(" ".join(ports))
http_srv.serve_forever()
EOF

COUNT=$TMP/requests.log
: > "$COUNT"
if [ "$CA_OK" -eq 1 ]; then
    python3 "$TMP/fixture_server.py" "$FIX" "$COUNT" "$TMP/ports" \
        "$TMP/srv.crt" "$TMP/srv.key" >>"$LOG" 2>&1 &
else
    python3 "$TMP/fixture_server.py" "$FIX" "$COUNT" "$TMP/ports" >>"$LOG" 2>&1 &
fi
SERVER_PID=$!
for i in $(seq 1 50); do
    [ -s "$TMP/ports" ] && break
    kill -0 "$SERVER_PID" 2>/dev/null || break
    sleep 0.2
done
if [ ! -s "$TMP/ports" ]; then
    fail "url: fixture server did not start (see log)"
    note "URL ADD SURFACE: FAILURES PRESENT"
    exit 1
fi
read -r PORT HPORT < "$TMP/ports"
BASE=http://127.0.0.1:$PORT
SBASE=https://127.0.0.1:$HPORT
# The fixture must answer before any leg runs.
if ! python3 -c "import urllib.request,sys; sys.exit(0 if urllib.request.urlopen('$BASE/inc/a.h', timeout=5).status == 200 else 1)" 2>>"$LOG"; then
    fail "url: fixture server not answering on $BASE"
    note "URL ADD SURFACE: FAILURES PRESENT"
    exit 1
fi
note "url: fixture server on $BASE (https port $HPORT)"

# ---- run helpers -------------------------------------------------------
CACHE=$TMP/url-cache
# Loopback fixture: keep any ambient proxy out of the fetches.
tc() {
    env -u http_proxy -u https_proxy -u HTTP_PROXY -u HTTPS_PROXY \
        no_proxy=127.0.0.1 TINYC_URL_CACHE="$CACHE" "$TC" "$@"
}
req_total() { wc -l < "$COUNT" | tr -d ' '; }
req_ok() { grep -c '^200 ' "$COUNT" || true; }

expect_out() { # <name> <expected-stdout> <cmd...>
    local name=$1 want=$2; shift 2
    local out rc
    out=$("$@" 2>>"$LOG"); rc=$?
    if [ $rc -eq 0 ] && [ "$out" = "$want" ]; then
        note "PASS: $name"
    else
        fail "$name (rc=$rc, got [$out], want [$want])"
    fi
}

if [ ! -x "$TC" ]; then
    fail "url: compiler body missing or not executable: $TC"
    note "URL ADD SURFACE: FAILURES PRESENT"
    exit 1
fi

# ---- HTTP legs ---------------------------------------------------------
expect_out "url-1 URL include dir + closure, URL lib dir + -lfoo" \
    "A=23 foo=19" \
    tc -I "$BASE/inc" -L "$BASE/lib" "$TMP/usemain.c" -lfoo -run

expect_out "url-2 source file argument as URL (quoted include via origin)" \
    "HELLO=42" \
    tc "$BASE/files/hmain.c" -run

# A lone header is a translation unit without a main: compile
# only (-c), which still exercises the fetch and the closure.
(cd "$TMP" && tc -c "$BASE/inc/a.h" -o "$TMP/a-url3.o" >>"$LOG" 2>&1)
rc=$?
if [ $rc -eq 0 ]; then
    note "PASS: url-3 header URL as file argument"
else
    fail "url-3 header URL as file argument (rc=$rc)"
fi

expect_out "url-4 zip source package via URL" \
    "PKG=7" \
    tc "$BASE/pkg-src.zip" -run

expect_out "url-5 zip binary package via URL (in-package DT_NEEDED)" \
    "BAR=5" \
    tc "$BASE/pkg-bin.zip" -run

# ---- libtcc API legs ---------------------------------------------------
cat > "$TMP/url_api_host.c" <<'EOF'
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct TCCState TCCState;
typedef TCCState *(*new_fn)(void);
typedef void (*del_fn)(TCCState *);
typedef int (*path_fn)(TCCState *, const char *);
typedef int (*compile_fn)(TCCState *, const char *);
typedef void (*outtype_fn)(TCCState *, int);
typedef int (*run_fn)(TCCState *, int, char **);

static void *must_sym(void *h, const char *name) {
    void *p = dlsym(h, name);
    if (!p) { fprintf(stderr, "missing export %s\n", name); exit(1); }
    return p;
}

static char *read_all(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc(n + 1);
    if (fread(buf, 1, n, f) != (size_t)n) { perror("read"); exit(1); }
    buf[n] = 0;
    fclose(f);
    return buf;
}

int main(int argc, char **argv) {
    /* usage: url_api_host <dual-file> <a|b> <base-url> <usemain.c> */
    if (argc < 5) { fprintf(stderr, "usage\n"); return 2; }
    void *h = dlopen(argv[1], RTLD_NOW);
    if (!h) { fprintf(stderr, "dlopen failed: %s\n", dlerror()); return 1; }
    new_fn tcc_new_ = (new_fn)must_sym(h, "tcc_new");
    del_fn tcc_delete_ = (del_fn)must_sym(h, "tcc_delete");
    path_fn add_inc = (path_fn)must_sym(h, "tcc_add_include_path");
    path_fn add_libp = (path_fn)must_sym(h, "tcc_add_library_path");
    path_fn add_lib = (path_fn)must_sym(h, "tcc_add_library");
    path_fn add_file = (path_fn)must_sym(h, "tcc_add_file");
    compile_fn compile_str = (compile_fn)must_sym(h, "tcc_compile_string");
    outtype_fn set_out = (outtype_fn)must_sym(h, "tcc_set_output_type");
    run_fn tcc_run_ = (run_fn)must_sym(h, "tcc_run");
    const char *base = argv[3];
    char url[1024];
    char *args[] = { (char *)"guest", NULL };
    TCCState *s = tcc_new_();
    if (!s) { fprintf(stderr, "tcc_new failed\n"); return 1; }
    set_out(s, 1 /* TCC_OUTPUT_MEMORY */);
    int rc;
    if (argv[2][0] == 'a') {
        snprintf(url, sizeof url, "%s/inc", base);
        if (add_inc(s, url) != 0) { fprintf(stderr, "add_include_path\n"); return 1; }
        snprintf(url, sizeof url, "%s/lib", base);
        if (add_libp(s, url) != 0) { fprintf(stderr, "add_library_path\n"); return 1; }
        char *src = read_all(argv[4]);
        if (compile_str(s, src) != 0) { fprintf(stderr, "compile_string\n"); return 1; }
        if (add_lib(s, "foo") != 0) { fprintf(stderr, "add_library\n"); return 1; }
        rc = tcc_run_(s, 1, args);
        printf("API-A-RC=%d\n", rc);
    } else {
        snprintf(url, sizeof url, "%s/files/hmain.c", base);
        if (add_file(s, url) != 0) { fprintf(stderr, "add_file\n"); return 1; }
        rc = tcc_run_(s, 1, args);
        printf("API-B-RC=%d\n", rc);
    }
    tcc_delete_(s);
    return rc;
}
EOF

if gcc -O2 -o "$TMP/url_api_host" "$TMP/url_api_host.c" -ldl 2>>"$LOG"; then
    out=$(env -u http_proxy -u https_proxy -u HTTP_PROXY -u HTTPS_PROXY \
        no_proxy=127.0.0.1 TINYC_URL_CACHE="$CACHE" \
        "$TMP/url_api_host" "$TC" a "$BASE" "$TMP/usemain.c" 2>>"$LOG")
    case "$out" in
        *"A=23 foo=19"*"API-A-RC=0"*)
            note "PASS: url-6 libtcc API: compile_string + URL paths + add_library" ;;
        *) fail "url-6 libtcc API group A (got [$out])" ;;
    esac
    out=$(env -u http_proxy -u https_proxy -u HTTP_PROXY -u HTTPS_PROXY \
        no_proxy=127.0.0.1 TINYC_URL_CACHE="$CACHE" \
        "$TMP/url_api_host" "$TC" b "$BASE" "$TMP/usemain.c" 2>>"$LOG")
    case "$out" in
        *"HELLO=42"*"API-B-RC=0"*)
            note "PASS: url-7 libtcc API: add_file(URL source)" ;;
        *) fail "url-7 libtcc API group B (got [$out])" ;;
    esac
else
    fail "url-6/7 libtcc API host build failed"
fi

# ---- cache leg -----------------------------------------------------------
# A second process with the same cache root must not re-request
# anything leg url-1 already materialised: neither the resources
# (200 count) nor the misses (total count; the attempted log is
# persistent) may grow.
snap_total=$(req_total); snap_ok=$(req_ok)
expect_out "url-8 cache: second process reruns url-1 from cache" \
    "A=23 foo=19" \
    tc -I "$BASE/inc" -L "$BASE/lib" "$TMP/usemain.c" -lfoo -run
now_total=$(req_total); now_ok=$(req_ok)
if [ "$now_total" = "$snap_total" ] && [ "$now_ok" = "$snap_ok" ]; then
    note "PASS: url-8 cache: zero new requests in second process (total $snap_total, 200s $snap_ok)"
else
    fail "url-8 cache: request log grew in second process (total $snap_total->$now_total, 200s $snap_ok->$now_ok)"
fi

# ---- HTTPS legs ----------------------------------------------------------
if [ "$CA_OK" -eq 1 ] && [ "$HPORT" != "0" ]; then
    CACHE=$TMP/url-cache-https
    expect_out "url-9 HTTPS include dir + lib dir + -lfoo (verified TLS)" \
        "A=23 foo=19" \
        tc -I "$SBASE/inc" -L "$SBASE/lib" "$TMP/usemain.c" -lfoo -run
    expect_out "url-10 HTTPS zip binary package" \
        "BAR=5" \
        tc "$SBASE/pkg-bin.zip" -run
    CACHE=$TMP/url-cache
else
    fail "url-9/10 HTTPS legs: test CA could not be installed into $CABUNDLE (needs write access or passwordless sudo)"
fi

echo >> "$LOG"
if [ $FAIL -eq 0 ]; then note "URL ADD SURFACE: ALL PASS"; else note "URL ADD SURFACE: FAILURES PRESENT"; fi
exit $FAIL
