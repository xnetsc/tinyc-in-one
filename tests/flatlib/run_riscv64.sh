#!/bin/bash
# The riscv64 leg of the flatlib suite, in two modes:
#   run_riscv64.sh <root> <work> prep
#       tool checks, M-mode entry-stub build, image stage
#   run_riscv64.sh <root> <work> <target> <self 0|1>
#       one guest boot for that target (the drive loads
#       the staged payload.bin at the plan address)
# Called by run_tests.sh; the byte comparison lives in
# verify.sh and runs once after all twelve boots.
set -u
ROOT=$1
WORK=$2
MODE=$3
TD=$ROOT/tests/flatlib
PEERD=$ROOT/tests/peer
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

SVC_IMG_SRC=${SVC_IMG:-$HOME/workspace/envs/linux-svc/out/service-riscv64-peer-none.img}
PLAN_SRC=${PEER_PLAN:-$HOME/workspace/envs/linux-svc/out/peerplan-riscv64.bin}

if [ "$MODE" = prep ]; then
    QEMU=${TINYC_QEMU_RISCV64:-$(command -v qemu-system-riscv64 || true)}
    if [ -z "$QEMU" ] && [ -x "$HOME/workspace/envs/qemu-shim-bin/qemu-system-riscv64" ]; then
        QEMU="$HOME/workspace/envs/qemu-shim-bin/qemu-system-riscv64"
    fi
    [ -n "$QEMU" ] \
        || say_named "qemu-system-riscv64 missing - suite not run here"
    command -v riscv64-linux-gnu-gcc >/dev/null \
        || say_named "riscv64-linux-gnu-gcc missing - stub not built here"
    if [ ! -f "$SVC_IMG_SRC" ] || [ ! -f "$PLAN_SRC" ]; then
        PATH="$HOME/workspace/envs/host-tools/usr/bin:$PATH" \
            bash "$ROOT/service-image/build-peer-image-riscv64.sh" \
            || say_fail "peer service image build"
    fi
    [ -f "$SVC_IMG_SRC" ] || say_named "peer service image $SVC_IMG_SRC missing"
    [ -f "$PLAN_SRC" ] || say_named "partition plan $PLAN_SRC missing"
    [ $FAIL -eq 0 ] || { echo "flatlib-riscv64 prep: FAILURES (see above)"; exit 1; }

    # the M-mode partitioning stub, built with the system
    # cross compiler exactly as in the peer suite (raw CSR
    # encodings the TCC assembler does not take; not PIE)
    riscv64-linux-gnu-gcc -march=rv64imac_zicsr_zifencei -mabi=lp64 \
        -mcmodel=medany -fno-pic -fno-pie -nostdlib -nostartfiles \
        -ffreestanding -fno-builtin -fno-stack-protector \
        -I"$ROOT/vendor-tinycc/lib" -I"$ROOT/vendor-tinycc/include" \
        -I"$ROOT/freestanding-include" \
        -T "$PEERD/stubs/riscv64-peer-stub.ld" \
        "$PEERD/stubs/riscv64-peer-stub.S" \
        "$PEERD/stubs/riscv64-peer-stub.c" \
        -o "$WORK/stub-riscv64.elf" \
        || say_fail "riscv64 peer stub build"
    riscv64-linux-gnu-objcopy -O binary "$WORK/stub-riscv64.elf" \
        "$WORK/stub-riscv64.bin" \
        || say_fail "riscv64 peer stub objcopy"
    cp "$SVC_IMG_SRC" "$WORK/service-riscv64-peer.img" \
        || say_fail "service image stage"
    cp "$PLAN_SRC" "$WORK/peerplan-riscv64.bin" \
        || say_fail "partition plan stage"
    [ $FAIL -eq 0 ] || { echo "flatlib-riscv64 prep: FAILURES (see above)"; exit 1; }
    say_ok "riscv64: stub built"
    exit 0
fi

TARGET=$3
SELF=$4
python3 "$TD/drive_riscv64.py" "$WORK" 600 \
    "$TARGET" "$SELF" || FAIL=1
exit $FAIL
