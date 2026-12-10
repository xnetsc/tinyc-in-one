#!/bin/bash
# Round 130 verification, run on a real Mac in CI: darwin
# products made by the non-Mac compilers of this same build
# must carry a signature macOS accepts (codesign --verify)
# and must run / load exactly as produced - no manual
# codesign anywhere in this script.
#
# Usage: run_macos_sign_verify.sh <browser-pkg-dir> \
#          <probes-linux-dir> <probes-browser-dir> <work-dir>
#
#   <browser-pkg-dir>   extracted tinyc-web npm tarball, with
#                       the sysroot envelopes placed in its
#                       sysroot/ directory (round 212 shape:
#                       they are separate release files)
#   <probes-linux-dir>  probes-linux-x86_64 artifact (linux
#                       host row of the matrix probes)
#   <probes-browser-dir> probes-browser artifact (wasm host
#                       row of the matrix probes)
#   <work-dir>          scratch dir for the fresh samples
#
# The fresh samples are compiled here, on the Mac, by the
# packaged wasm compiler (the demo's producer), via
# build_sign_samples.mjs. One sign-verify PASS/FAIL line per
# check; the exit status is nonzero if any check fails.
set -u
PKG=${1:?usage: run_macos_sign_verify.sh <pkg> <probes-linux> <probes-browser> <work>}
PLINUX=${2:?}
PBROWSER=${3:?}
WORK=${4:?}
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$WORK"
fail=0

verify() {
    f=$1
    if [ ! -f "$f" ]; then
        echo "sign-verify FAIL: missing file $f"
        fail=1
        return
    fi
    out=$(codesign --verify --verbose=2 "$f" 2>&1)
    if [ $? -eq 0 ]; then
        echo "sign-verify PASS: codesign --verify $f ($out)"
    else
        echo "sign-verify FAIL: codesign --verify $f: $out"
        fail=1
    fi
}

# Darwin exes produced by this build's Linux-native and
# browser/wasm compilers (the linux-x64 job's probe rows).
verify "$PLINUX/probe-linux-x86_64-arm64-apple-darwin"
verify "$PLINUX/probe-linux-x86_64-x86_64-apple-darwin"
verify "$PBROWSER/probe-browser-arm64-apple-darwin"
verify "$PBROWSER/probe-browser-x86_64-apple-darwin"

# Fresh exe + dylib samples for both darwin targets,
# compiled by the packaged wasm compiler.
if ! node "$HERE/build_sign_samples.mjs" "$PKG" "$WORK"; then
    echo "sign-verify FAIL: sample build failed"
    fail=1
fi
for t in arm64-apple-darwin x86_64-apple-darwin; do
    verify "$WORK/sign-sample-$t"
    verify "$WORK/libsignside-$t.dylib"
done

case $(uname -m) in
    arm64)  NATIVE=arm64-apple-darwin ;;
    x86_64) NATIVE=x86_64-apple-darwin ;;
    *) echo "sign-verify FAIL: unexpected arch $(uname -m)"; exit 1 ;;
esac

# Run this runner's native-arch sample exe as produced.
chmod 0755 "$WORK/sign-sample-$NATIVE" 2>/dev/null
out=$("$WORK/sign-sample-$NATIVE" 2>&1)
rc=$?
if [ $rc -eq 42 ] && [ "$out" = "tinyc-sign-sample 42" ]; then
    echo "sign-verify PASS: browser-produced $NATIVE exe ran as produced (rc=42)"
else
    echo "sign-verify FAIL: browser-produced $NATIVE exe: rc=$rc out='$out'"
    fail=1
fi

# Load the native-arch dylib through the operating system's
# own loader and call its export - this is the real-loading
# confirmation for the writer's dylib signature layout
# (CodeDirectory execSeg fields included).
if python3 - "$WORK/libsignside-$NATIVE.dylib" <<'EOF'
import ctypes, sys
lib = ctypes.CDLL(sys.argv[1])
lib.side_add.restype = ctypes.c_int
lib.side_add.argtypes = [ctypes.c_int, ctypes.c_int]
got = lib.side_add(19, 23)
if got != 42:
    print("sign-verify FAIL: dylib side_add(19,23) = %d, want 42" % got)
    sys.exit(1)
print("sign-verify PASS: OS loader loaded the browser-produced dylib, side_add(19,23) = 42")
EOF
then
    :
else
    echo "sign-verify FAIL: OS loader could not load/call $WORK/libsignside-$NATIVE.dylib"
    fail=1
fi

exit $fail
