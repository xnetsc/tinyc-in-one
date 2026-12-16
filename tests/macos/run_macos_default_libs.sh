#!/bin/bash
# Default libraries battery on macOS.
#
# Builds the battery programs (tests/default_libs.c,
# tests/default_libs_net.c, tests/default_libs_tlsserve.c,
# tests/default_libs_httpsget.c, tests/default_libs_psaprobe.c,
# tests/default_libs_coro.c) with the bundle dist compiler
# named by TINYC_MAC_DIST (mac-test-bundle/dist/<this runner's
# triple>) against the staged default libraries (libcurl,
# PCRE2, mbedTLS) and runs them natively: PCRE2 matching and
# mbedTLS known-answer vectors, the local HTTP/HTTPS/WebSocket
# round trips through libcurl, and two interop legs - the
# system curl against the guest mbedTLS server, and the guest
# libcurl against a python3/OpenSSL TLS server.
#
# Output is PASS:/FAIL: lines; exit status is the FAIL count.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
DIST=${TINYC_MAC_DIST:?TINYC_MAC_DIST must name the bundle dist}
TC=$DIST/bin/tinyc
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
FAIL=0
pass() { echo "PASS: $1"; }
fail() { echo "FAIL: $1"; FAIL=$((FAIL+1)); }

# run_bounded <seconds> <cmd...>: run a foreground command
# with a hard wall-clock bound. The battery programs bound
# their own known stall points (watchdogs, socket and curl
# timeouts), but a stall anywhere else would otherwise hold
# this step until the job-level timeout; the bound turns it
# into a FAIL with the output produced so far kept. Returns
# the command's exit status, or 124 when the bound fired.
# Polling (1 s) instead of a killer subshell: no helper
# processes are left behind either way.
run_bounded() {
    local limit=$1; shift
    "$@" &
    local pid=$!
    local waited=0
    while kill -0 "$pid" 2>/dev/null; do
        if [ "$waited" -ge "$limit" ]; then
            kill -KILL "$pid" 2>/dev/null
            wait "$pid" 2>/dev/null
            echo "run_bounded: killed after ${limit}s: $*"
            return 124
        fi
        sleep 1
        waited=$((waited+1))
    done
    wait "$pid" 2>/dev/null
    return $?
}

"$TC" "$ROOT/tests/default_libs.c" -lpcre2 -lmbedcrypto \
    -o "$TMP/battery1" || { fail "battery1 build"; exit 1; }
# Independent check with the system nm: whether the ws handler
# symbols are in the staged archive at all. This runs BEFORE
# the battery2 link on purpose: it only needs libcurl.a, so it
# still reports the archive side even when the link itself
# fails below (previously the whole diagnostics block sat after
# the builds and never ran once the link failed, so a link
# failure also erased the archive evidence). A handler present
# in the archive but missing from the binary points at the
# link; absent from the archive points at the library build.
# Diagnostic only (|| true): never fails the step itself.
if command -v nm >/dev/null 2>&1; then
    echo "--- ws symbols (nm) ---"
    # One archive per triple dist (lib/tcc/<family>/libcurl.a).
    CURLA_LIST=$(find "$DIST" -name libcurl.a -path '*lib/tcc/*' 2>/dev/null)
    if [ -z "$CURLA_LIST" ]; then
        echo "nm: no libcurl.a found under $DIST"
    fi
    for CURLA in $CURLA_LIST; do
        echo "libcurl.a: $CURLA"
        nm "$CURLA" 2>/dev/null | grep -E 'Curl_handler_ws|_protocols' \
            || echo "nm: no Curl_handler_ws/_protocols in libcurl.a"
    done
fi

# libcurl is linked whole-archive, and the link must resolve
# -lcurl to the staged libcurl.a: the linker's form-major
# search used to let the macOS SDK's libcurl.tbd shadow the
# staged archive, so earlier rounds silently linked the system
# libcurl (whose "ws not supported" was misread as the archive
# pull dropping ws.o -- the staged archive was never in the
# binary at all). The search is directory-major now, so the
# dist's lib directory wins over the SDK path; -vv below lists
# every archive member the link loads, which is the decisive
# check that the staged archive is the one being linked.
# Echo the link command: whether -Wl,-whole-archive actually
# reaches the link is itself evidence. The -no-whole-archive
# after -lcurl keeps mbedTLS on the normal pull.
echo "link battery2: $TC $ROOT/tests/default_libs_net.c -Wl,-whole-archive -lcurl -Wl,-no-whole-archive -lmbedtls -lmbedx509 -lmbedcrypto -o $TMP/battery2"
"$TC" -vv "$ROOT/tests/default_libs_net.c" \
    -Wl,-whole-archive -lcurl -Wl,-no-whole-archive \
    -lmbedtls -lmbedx509 -lmbedcrypto \
    -o "$TMP/battery2" || fail "battery2 build"
"$TC" "$ROOT/tests/default_libs_tlsserve.c" \
    -lmbedtls -lmbedx509 -lmbedcrypto \
    -o "$TMP/tlsserve" || fail "tlsserve build"
"$TC" "$ROOT/tests/default_libs_httpsget.c" \
    -lcurl -lmbedtls -lmbedx509 -lmbedcrypto \
    -o "$TMP/httpsget" || fail "httpsget build"
"$TC" "$ROOT/tests/default_libs_psaprobe.c" \
    -lmbedtls -lmbedx509 -lmbedcrypto \
    -o "$TMP/psaprobe" || fail "psaprobe build"
# The coroutine battery links with no library flag: the
# ucontext functions are libSystem's own on this target.
"$TC" "$ROOT/tests/default_libs_coro.c" \
    -o "$TMP/coro" || fail "coro build"
# A failed build above is recorded, not fatal: the remaining
# diagnostics and interop legs still run (they need tlsserve /
# httpsget, not battery2), and the final exit status is the
# FAIL count. Exiting at the first failed build used to erase
# all of the downstream evidence in the same round.
[ "$FAIL" -eq 0 ] && pass "battery programs build"

# The ws handler lives in a perfect-hash table emitted as
# chained fixups; dump it so a "ws not supported" failure
# shows whether the table itself lost the handler. Needs the
# linked binary; skip when the link failed.
if [ -x "$TMP/battery2" ] && command -v python3 >/dev/null 2>&1; then
    python3 "$ROOT/tests/macos/check_protocols_table.py" "$TMP/battery2" || true
fi

# Same for the linked binary's own symbols (the archive half of
# this check already ran above, before the link).
if [ -x "$TMP/battery2" ] && command -v nm >/dev/null 2>&1; then
    nm "$TMP/battery2" 2>/dev/null | grep -E 'Curl_handler_ws|_protocols' \
        || echo "nm: no Curl_handler_ws/_protocols in battery2"
fi

run_bounded 60 "$TMP/battery1" && pass "battery1 run" || fail "battery1 run"
if [ -x "$TMP/coro" ]; then
    run_bounded 60 "$TMP/coro" && pass "coro run" || fail "coro run"
else
    echo "coro run skipped: no binary (link failed)"
fi
# The PSA step probe runs before battery2: it bisects the
# SERVER_HELLO handshake stall to one PSA call (its stderr
# markers are in this log), and it is quick, so its result is
# on record even when battery2 then stalls at its own bounds.
if [ -x "$TMP/psaprobe" ]; then
    run_bounded 120 "$TMP/psaprobe" && pass "psaprobe run" || fail "psaprobe run"
else
    echo "psaprobe run skipped: no binary (link failed)"
fi
if [ -x "$TMP/battery2" ]; then
    # battery2's own bounds (75 s TLS watchdog, 60 s client
    # timeout) end it near 80 s in the known stall; 180 s is
    # headroom for a loaded runner, not an expected duration.
    run_bounded 180 "$TMP/battery2" && pass "battery2 run" || fail "battery2 run"
else
    echo "battery2 run skipped: no binary (link failed)"
fi

CERT=$TMP/cert
mkdir -p "$CERT"
if command -v openssl >/dev/null 2>&1; then
    openssl req -x509 -newkey rsa:2048 -keyout "$CERT/ca.key" \
        -out "$CERT/ca.crt" -days 3650 -nodes \
        -subj "/CN=tinyc-test-ca" >/dev/null 2>&1
    openssl req -newkey rsa:2048 -keyout "$CERT/srv.key" \
        -out "$CERT/srv.csr" -nodes -subj "/CN=localhost" >/dev/null 2>&1
    printf "subjectAltName=IP:127.0.0.1,DNS:localhost\n" > "$CERT/srv.ext"
    openssl x509 -req -in "$CERT/srv.csr" -CA "$CERT/ca.crt" \
        -CAkey "$CERT/ca.key" -CAcreateserial -out "$CERT/srv.crt" \
        -days 3650 -extfile "$CERT/srv.ext" >/dev/null 2>&1
fi
if [ -f "$CERT/ca.crt" ]; then
    ("$TMP/tlsserve" 18241 "$CERT/srv.crt" "$CERT/srv.key" \
        > "$TMP/tlsserve.log" 2>&1 &)
    sleep 1
    # --max-time 75 sits just past tlsserve's own 60 s
    # watchdog: a stalled handshake ends when the watchdog
    # kills the server and closes the connection, with the
    # STUCK line already in tlsserve.log; the bound also caps
    # any stall the watchdog cannot reach.
    if curl -s --connect-timeout 10 --max-time 75 \
            --cacert "$CERT/ca.crt" https://127.0.0.1:18241/ \
            | grep -q tinyc-tls-ok; then
        pass "interop system-curl -> guest mbedTLS"
    else
        fail "interop system-curl -> guest mbedTLS"
        echo "--- tlsserve.log ---"
        cat "$TMP/tlsserve.log" 2>/dev/null || echo "(no tlsserve.log)"
        echo "--- curl -v ---"
        curl -v --connect-timeout 5 --max-time 15 \
            --cacert "$CERT/ca.crt" https://127.0.0.1:18241/ 2>&1 | head -40 || true
    fi
    cat > "$TMP/pytls.py" <<'EOF'
import socket, ssl, sys
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(sys.argv[2], sys.argv[3])
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(('127.0.0.1', int(sys.argv[1]))); s.listen(1)
s.settimeout(30)
conn, _ = s.accept()
conn.settimeout(30)
tls = ctx.wrap_socket(conn, server_side=True)
tls.recv(4096)
body = b'tinyc-tls-ok\n'
tls.sendall(b'HTTP/1.1 200 OK\r\nContent-Length: ' +
            str(len(body)).encode() + b'\r\n\r\n' + body)
tls.close()
EOF
    if command -v python3 >/dev/null 2>&1; then
        (python3 "$TMP/pytls.py" 18242 "$CERT/srv.crt" "$CERT/srv.key" \
            > "$TMP/pytls.log" 2>&1 &)
        sleep 1
        # httpsget carries its own curl timeouts (10 s
        # connect / 30 s total); the 60 s bound here covers a
        # stall below curl as well. This leg previously had
        # no bound at any layer and held the step open-ended.
        if run_bounded 60 "$TMP/httpsget" https://127.0.0.1:18242/ \
                "$CERT/ca.crt" > "$TMP/httpsget.out" 2>&1 \
                && grep -q tinyc-tls-ok "$TMP/httpsget.out"; then
            pass "interop guest libcurl -> system OpenSSL"
        else
            fail "interop guest libcurl -> system OpenSSL"
            echo "--- httpsget.out ---"
            cat "$TMP/httpsget.out" 2>/dev/null || echo "(no httpsget.out)"
            echo "--- pytls.log ---"
            cat "$TMP/pytls.log" 2>/dev/null || echo "(no pytls.log)"
        fi
    fi
fi
exit $FAIL
