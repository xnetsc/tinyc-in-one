#!/bin/bash
# Stage the android host row's matrix probes out of the
# connected Android device/emulator.
#
# The row is produced on the device by the AAR consumer tests
# (TinycProbeExecTest), which publish each product into the
# public Downloads collection under its matrix file name. This
# script pulls the products into probes-android/ (uploaded as
# the probes-android artifact, which the probe-exec jobs and
# the android-arm64-qemu job download with the other hosts'
# probes-* artifacts) and copies the row's product for the
# device's own android target into probes/, so the adb
# execution leg that follows in the same emulator step runs it
# with every other host's product for that column.
#
# Usage: stage_android_probes.sh   (from the emulator step,
# after the consumer tests; adb must see the device)
#
# Exit status is nonzero if any expected product is missing
# on the device or cannot be pulled.
set -u
cd "$(dirname "$0")/../.."
abi=$(adb shell getprop ro.product.cpu.abi | tr -d '\r')
case $abi in
    x86_64)    label=android-x86_64;  native=x86_64-linux-android ;;
    arm64-v8a) label=android-aarch64; native=aarch64-linux-android ;;
    *)
        echo "probe FAIL: unexpected device abi '$abi'" >&2
        exit 1
        ;;
esac
names="probe-$label-x86_64-linux-android
probe-$label-aarch64-linux-android
probe-$label-x86_64-w64-mingw32.exe
probe-$label-arm64-apple-darwin
probe-$label-x86_64-apple-darwin
probe-$label-wasm32-wasi.wasm
probe-$label-x86_64-none.bin
probe-$label-aarch64-none.bin
probe-$label-riscv64-none.bin"
mkdir -p probes-android probes
fail=0
for n in $names; do
    if ! adb shell ls "/sdcard/Download/$n" >/dev/null 2>&1; then
        echo "probe FAIL: android host product missing on device: $n" >&2
        fail=1
        continue
    fi
    if ! adb pull "/sdcard/Download/$n" "probes-android/$n" >/dev/null 2>&1; then
        echo "probe FAIL: adb pull failed for android host product: $n" >&2
        fail=1
    fi
done
[ $fail -eq 0 ] || exit 1
cp "probes-android/probe-$label-$native" "probes/probe-$label-$native"
echo "probe staged: android host row ($label), 9 products"
