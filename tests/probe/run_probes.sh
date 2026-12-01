#!/bin/bash
# Execute every host's matrix probe for ONE target on this
# target platform and assert the output.
#
# Usage: run_probes.sh <probes-dir> <target-triple> <mode>
#
# Modes:
#   native        run the file directly
#   qemu-aarch64  qemu-aarch64-static (QEMU_SYSROOT as -L root)
#   qemu-riscv64  qemu-riscv64-static (QEMU_SYSROOT as -L root)
#   qemu-x86_64   qemu-x86_64-static (QEMU_SYSROOT as -L root)
#   rosetta       run directly, retrying under Rosetta 2
#                 (arch -x86_64) - for x86_64 products on an
#                 arm64 macOS host
#   adb           push to /data/local/tmp on the connected
#                 Android device/emulator and run there
#   qemu-android  qemu-aarch64 with -L $ANDROID_ROOTFS, an
#                 Android rootfs carrying the genuine Bionic
#                 runtime (tests/android_rootfs.py) - for the
#                 aarch64-linux-android column, which no
#                 emulator job can execute
#
# One PASS/FAIL line per (host, target) cell; the exit status
# is nonzero if any cell fails or no probe is found.
set -u
DIR=${1:?usage: run_probes.sh <probes-dir> <target-triple> <mode>}
TARGET=${2:?target triple}
MODE=${3:?mode}
EXPECT="tinyc-probe 55"
QEMU_SYSROOT=${QEMU_SYSROOT:-}
if [ "$MODE" = qemu-android ] && [ -z "${ANDROID_ROOTFS:-}" ]; then
    echo "probe FAIL: qemu-android mode needs ANDROID_ROOTFS" >&2
    exit 2
fi
fail=0
found=0
for f in "$DIR"/probe-*-"$TARGET" "$DIR"/probe-*-"$TARGET".exe; do
    [ -f "$f" ] || continue
    found=1
    # Probes downloaded from a job artifact arrive without the
    # executable bit (actions/download-artifact does not preserve
    # file permissions), so restore it before executing; probes
    # built locally are already executable and this is a no-op.
    # 0755 (not +x) so the result does not depend on the umask,
    # same mechanism as the prefab-body restore in
    # tools/assemble_dists.sh (fix-round15-rp4).
    chmod 0755 "$f"
    base=$(basename "$f")
    host=${base#probe-}
    host=${host%.exe}
    host=${host%.wasm}
    host=${host%-"$TARGET"}
    out=""
    case $MODE in
        native)
            out=$("$f" 2>&1) ;;
        qemu-android)
            qemu=${QEMU_BIN:-qemu-aarch64-static}
            out=$("$qemu" -L "$ANDROID_ROOTFS" "$f" 2>&1) ;;
        qemu-*)
            qemu="qemu-${MODE#qemu-}-static"
            if [ -n "$QEMU_SYSROOT" ]; then
                out=$("$qemu" -L "$QEMU_SYSROOT" "$f" 2>&1)
            else
                out=$("$qemu" "$f" 2>&1)
            fi ;;
        rosetta)
            out=$("$f" 2>&1) || out=$(arch -x86_64 "$f" 2>&1) ;;
        adb)
            adb push "$f" /data/local/tmp/tinyc-probe >/dev/null 2>&1
            adb shell chmod 755 /data/local/tmp/tinyc-probe >/dev/null 2>&1
            out=$(adb shell /data/local/tmp/tinyc-probe 2>&1 | tr -d '\r') ;;
        *)
            echo "unknown mode: $MODE" >&2
            exit 2 ;;
    esac
    if [ "$out" = "$EXPECT" ]; then
        echo "probe PASS: $host -> $TARGET ($MODE)"
    else
        echo "probe FAIL: $host -> $TARGET ($MODE): got '$out'" >&2
        fail=1
    fi
done
if [ $found -eq 0 ]; then
    echo "probe FAIL: no probes for target $TARGET in $DIR" >&2
    exit 1
fi
exit $fail
