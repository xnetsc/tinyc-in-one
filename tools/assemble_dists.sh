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
    echo "assembled dist $T: single-source content + prefabricated body"
done
