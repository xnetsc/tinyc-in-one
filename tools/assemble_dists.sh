#!/bin/bash
# assemble_dists.sh <content-dir> <bodies-dir> <out-dir>
#
# Assemble runnable dists on a platform test job from
# prefabricated parts: for every target, the target content
# (include/, lib/, manifest.json) comes from the single-source
# content directory, and the compiler body (bin/) from the
# centrally built body dist of the same target. The platform
# builds nothing; it runs the assembled compilers and the
# programs they produce.
set -e
CONTENT=${1:?usage: assemble_dists.sh <content-dir> <bodies-dir> <out-dir>}
BODIES=${2:?usage: assemble_dists.sh <content-dir> <bodies-dir> <out-dir>}
OUT=${3:?usage: assemble_dists.sh <content-dir> <bodies-dir> <out-dir>}

for CDIST in "$CONTENT"/*/; do
    T=$(basename "$CDIST")
    [ -f "$CDIST/manifest.json" ] || continue
    if [ ! -d "$BODIES/$T/bin" ]; then
        echo "error: no prefabricated body for $T in $BODIES" >&2
        exit 1
    fi
    mkdir -p "$OUT/$T"
    cp -r "$CDIST/include" "$CDIST/lib" "$OUT/$T/"
    cp "$CDIST/manifest.json" "$OUT/$T/manifest.json"
    cp -r "$BODIES/$T/bin" "$OUT/$T/bin"
    # Restore the executable bit on the assembled compiler bodies.
    # actions/download-artifact@v4 does not preserve Unix file
    # modes: every downloaded file arrives 644, so a body copied
    # verbatim would fail the [ -x ] gate in the test scripts
    # (linux-arm64 run 46246274596: host-smoke and the default-libs
    # battery both SKIPped every leg and still reported ALL PASS).
    # cp -r faithfully reproduces the source mode, so the loss is
    # the download step, not this copy — but the repair belongs
    # here, at assembly time, the first in-repo consumer of the
    # downloaded bodies, not in the test scripts.
    for b in "$OUT/$T/bin/tinyc" "$OUT/$T/bin/tcc" "$OUT/$T/bin/tinyc.exe"; do
        [ -f "$b" ] && chmod 0755 "$b"
    done
    body_ok=0
    for b in "$OUT/$T/bin/tinyc" "$OUT/$T/bin/tcc" "$OUT/$T/bin/tinyc.exe"; do
        [ -x "$b" ] && body_ok=1
    done
    if [ "$body_ok" -eq 0 ]; then
        echo "error: assembled body for $T is not executable" >&2
        exit 1
    fi
    echo "assembled dist $T: single-source content + prefabricated body"
done
