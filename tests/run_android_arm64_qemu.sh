#!/bin/bash
# Execution coverage for the aarch64-linux-android column:
# every host's matrix probe and the default libraries battery
# for this target, run under qemu-aarch64 (user mode) through
# the genuine Bionic runtime extracted from Google's API 30
# arm64-v8a system image (tests/android_rootfs.py). This is
# the column the android-emulator job cannot cover: the SDK
# emulator's x86_64 binary refuses arm64 system images
# outright, and GitHub's arm64 Linux runners expose no
# /dev/kvm for an accelerated arm64 guest.
#
#   run_android_arm64_qemu.sh <dist-tarball> <probes-dir>
#
# <dist-tarball> is the linux-x64 release-assets tarball (the
# same artifact the android-emulator job fetches); the battery
# is built with its packaged aarch64-linux-android compiler.
# Exit status is nonzero if any probe cell or battery fails.
set -u
cd "$(dirname "$0")/.."
ROOT=$PWD
TARBALL=${1:?usage: run_android_arm64_qemu.sh <dist-tarball> <probes-dir>}
PROBES=${2:?usage: run_android_arm64_qemu.sh <dist-tarball> <probes-dir>}
TRIPLE=aarch64-linux-android
WORK=$ROOT/build/android-arm64-qemu
ROOTFS=$WORK/rootfs
FAIL=0

mkdir -p "$WORK"
python3 "$ROOT/tests/android_rootfs.py" "$ROOTFS" \
    "$ROOT/build/android-sysimg" || exit 1
QEMU=$(command -v qemu-aarch64-static || command -v qemu-aarch64)
[ -n "$QEMU" ] || { echo "FAIL: no qemu-aarch64 binary"; exit 1; }

# --- matrix probes for this column -----------------------------
ANDROID_ROOTFS="$ROOTFS" QEMU_BIN="$QEMU" \
    bash "$ROOT/tests/probe/run_probes.sh" "$PROBES" \
        "$TRIPLE" qemu-android || FAIL=1

# --- default libraries battery ---------------------------------
BD=$WORK/libs-test
rm -rf "$BD"
mkdir -p "$BD/dist"
tar -xzf "$TARBALL" -C "$BD/dist"
TC=$BD/dist/$TRIPLE/bin/tinyc
[ -x "$TC" ] || { echo "FAIL: no $TRIPLE compiler in $TARBALL"; exit 1; }
"$TC" "$ROOT/tests/default_libs.c" -lpcre2 -lmbedcrypto \
    -o "$BD/battery1" || { echo "FAIL: battery1 build"; exit 1; }
"$TC" "$ROOT/tests/default_libs_net.c" \
    -lcurl -lmbedtls -lmbedx509 -lmbedcrypto \
    -o "$BD/battery2" || { echo "FAIL: battery2 build"; exit 1; }
"$TC" "$ROOT/tests/default_libs_coro.c" \
    -o "$BD/coro" || { echo "FAIL: coro build"; exit 1; }

RUN=$BD/run
mkdir -p "$RUN"
OUT=$(cd "$RUN" && "$QEMU" -L "$ROOTFS" "$BD/battery1" 2>&1) || FAIL=1
echo "$OUT"
echo "$OUT" | grep -q "default libs battery 1 ok" || FAIL=1
OUT=$(cd "$RUN" && "$QEMU" -L "$ROOTFS" "$BD/battery2" 2>&1) || FAIL=1
echo "$OUT"
echo "$OUT" | grep -q "default libs battery 2 ok" || FAIL=1
OUT=$(cd "$RUN" && "$QEMU" -L "$ROOTFS" "$BD/coro" 2>&1) || FAIL=1
echo "$OUT"
echo "$OUT" | grep -q "done: 0 failures" || FAIL=1

[ $FAIL = 0 ] && echo "android arm64 qemu exec: all ok" \
              || echo "FAIL: android arm64 qemu exec"
exit $FAIL
