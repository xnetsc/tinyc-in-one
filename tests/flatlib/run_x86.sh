#!/bin/bash
# The x86_64 leg of the flatlib suite, in two modes:
#   run_x86.sh <root> <work> prep
#       tool/firmware checks, entry-stub build, NVRAM stage
#   run_x86.sh <root> <work> <target> <self 0|1>
#       ESP build from the staged payload.bin and one
#       guest boot for that target
# Called by run_tests.sh; the byte comparison lives in
# verify.sh and runs once after all twelve boots.
set -u
ROOT=$1
WORK=$2
MODE=$3
TD=$ROOT/tests/flatlib
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

SVC_IMG_SRC=${SVC_IMG:-$HOME/workspace/envs/linux-svc/out/service-x86_64-peer-none.img}
# the suite's own plan (gen_suite.py: the shipped plan with
# the descriptor page moved out of the payload's span)
PLAN_SRC=${PEER_PLAN:-$WORK/peerplan-flatlib.bin}

if [ "$MODE" = prep ]; then
    UEFI_CLANG=$(command -v clang || true)
    UEFI_LLD=$(command -v lld-link || true)
    if [ -z "$UEFI_LLD" ] && [ -x "$HOME/workspace/envs/wasi-sdk-25/bin/lld-link" ]; then
        UEFI_LLD="$HOME/workspace/envs/wasi-sdk-25/bin/lld-link"
    fi
    if [ -z "$UEFI_CLANG" ] && [ -x "$HOME/workspace/envs/tool-shims/clang" ]; then
        UEFI_CLANG="$HOME/workspace/envs/tool-shims/clang"
    fi
    if [ -z "$UEFI_LLD" ] && [ -x "$HOME/workspace/envs/tool-shims/lld-link" ]; then
        UEFI_LLD="$HOME/workspace/envs/tool-shims/lld-link"
    fi
    if [ -z "$UEFI_CLANG" ] || [ -z "$UEFI_LLD" ]; then
        say_named "clang or lld-link missing - UEFI stub not built here"
    fi
    if [ ! -f /usr/share/OVMF/OVMF_CODE_4M.fd ] \
        || [ ! -f /usr/share/OVMF/OVMF_VARS_4M.fd ]; then
        say_named "OVMF firmware missing - suite not run here"
    fi
    if [ ! -f "$SVC_IMG_SRC" ] || [ ! -f "$PLAN_SRC" ]; then
        PATH="$HOME/workspace/envs/host-tools/usr/bin:$PATH" \
            bash "$ROOT/service-image/build-peer-image-x86_64.sh" \
            || say_fail "peer service image build"
    fi
    [ -f "$SVC_IMG_SRC" ] || say_named "peer service image $SVC_IMG_SRC missing"
    [ -f "$PLAN_SRC" ] || say_named "partition plan $PLAN_SRC missing"
    [ $FAIL -eq 0 ] || { echo "flatlib-x86_64 prep: FAILURES (see above)"; exit 1; }

    "$UEFI_CLANG" --target=x86_64-windows-msvc -ffreestanding \
        -fno-stack-protector -fno-builtin -nostdlib -O2 \
        -c "$ROOT/tests/tinycplat/stubs/uefi-stub.c" \
        -o "$WORK/uefi-stub.o" \
        || say_fail "uefi stub build (clang)"
    "$UEFI_CLANG" --target=x86_64-windows-msvc -ffreestanding \
        -nostdlib \
        -c "$ROOT/tests/tinycplat/stubs/uefi-trampoline-x86_64.S" \
        -o "$WORK/uefi-tramp.o" \
        || say_fail "uefi trampoline build (clang)"
    "$UEFI_LLD" /subsystem:efi_application /entry:efi_main \
        /out:"$WORK/BOOTX64.EFI" "$WORK/uefi-stub.o" \
        "$WORK/uefi-tramp.o" \
        || say_fail "uefi stub link (lld)"
    cp /usr/share/OVMF/OVMF_VARS_4M.fd "$WORK/ovmf-vars.fd" \
        || say_fail "OVMF vars copy"
    [ $FAIL -eq 0 ] || { echo "flatlib-x86_64 prep: FAILURES (see above)"; exit 1; }
    say_ok "x86_64: stub built"
    exit 0
fi

TARGET=$3
SELF=$4
python3 "$ROOT/tests/peer/make_esp.py" "$WORK/esp.img" \
    "EFI/BOOT/BOOTX64.EFI=$WORK/BOOTX64.EFI" \
    "EFI/BOOT/payload.bin=$WORK/payload.bin" \
    "EFI/BOOT/svcimg.bin=$SVC_IMG_SRC" \
    "EFI/BOOT/peerplan.bin=$PLAN_SRC" \
    || say_fail "ESP image build"
[ $FAIL -eq 0 ] || exit 1

python3 "$TD/drive_x86.py" "$WORK" "$WORK/esp.img" 600 \
    "$TARGET" "$SELF" || FAIL=1
exit $FAIL
