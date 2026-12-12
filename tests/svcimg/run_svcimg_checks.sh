#!/bin/sh
# Round 213 CI check: the service image is a separate component
# (svcimg-<arch>-none), fetched only when a flat link actually
# references the service surface. Runs the npm and Python legs
# against the packages this job installed/bundled, each with a
# fresh component cache and the job's components-out as the
# component base, and asserts by cache contents and download
# records: a flat program without the service surface downloads
# no image at all; example 05's payload (which references it)
# downloads exactly the x86_64 svcimg archive and forms the
# deployment
# unit (program + peer image + partition plan); a second
# compile downloads nothing again.
#
# Environment (set by the workflow step):
#   TINYC_NPM_PKG        installed @xnetx/tinyc package root
#   TINYC_NPM_COMPONENTS the npm job's components-out directory
#   TINYC_PY             the consumer venv's python (wheel in)
#   TINYC_PY_COMPONENTS  the python job's components-out directory
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
PAYLOAD="$TINYC_NPM_PKG/examples/05-flat-virt/payload.c"
[ -f "$PAYLOAD" ] || { echo "payload not found: $PAYLOAD" >&2; exit 1; }

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

echo "== svcimg check: npm leg =="
TINYC_TARGET_TRIPLE=x86_64-none \
TINYC_COMPONENT_BASE_URL="file://$TINYC_NPM_COMPONENTS" \
TINYC_COMPONENT_CACHE="$WORK/cache-npm" \
    node "$HERE/npm_svcimg_check.js" \
        "$TINYC_NPM_PKG" "$WORK/npm" "$PAYLOAD"

echo "== svcimg check: python leg =="
TINYC_TARGET_TRIPLE=x86_64-none \
TINYC_COMPONENT_BASE_URL="file://$TINYC_PY_COMPONENTS" \
TINYC_COMPONENT_CACHE="$WORK/cache-py" \
    "$TINYC_PY" "$HERE/python_svcimg_check.py" \
        "$WORK/python" "$PAYLOAD"

echo "SVCIMG CHECKS PASS"
