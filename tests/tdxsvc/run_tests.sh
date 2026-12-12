#!/usr/bin/env bash
# run_tests.sh - the tdxsvc acceptance rig (round 176).
#
# Builds an x86_64-none stage exactly the way
# tests/sevsvc/run_tests.sh builds its stage, merges the TDX
# face, the service-channel base and this face's objects into
# the stage archive, links the tdxsvc payload
# (tests/tdxsvc/tdxsvc.c) with its rig doubles (rig.c) and
# the shipped tdxcd core (service-image/src/tdxcd-core.c),
# and runs it as a flat payload under qemu-system-x86_64
# (TCG) behind the BIOS stubs of tests/tinycplat.
#
# The payload prints TDXSVC-OK and returns 0 when every
# assertion holds; a failed assertion prints TDXSVC-FAIL <n>
# and returns n.
#
# The doubles stand in for a TDX module and a service VM -
# neither exists in this environment - so what this rig
# proves is the protocol, the SEAMCALL sequence and the
# bookkeeping.  A real TD launch is named unverified in the
# round's CHECK, pending TDX hardware.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tdxsvc
PLATD=$ROOT/tests/tinycplat
WORK=${WORK:-$ROOT/build/tdxsvc-tests}
STAGE=$WORK/stage
FAIL=0

say_ok()   { echo "ok - $1"; }
say_fail() { echo "FAIL - $1"; FAIL=1; }

mkdir -p "$WORK" "$STAGE"

# ----------------------------------------------------------------
# stage build (the x86_64 leg of sevsvc's build_stage, with
# the TDX objects merged the way round 168 merges its)
# ----------------------------------------------------------------
NAME=x86_64
sroot=$STAGE/$NAME
cc=$STAGE/tcc-$NAME-none
mkdir -p "$sroot/lib" "$sroot/include" "$sroot/include-libc" \
         "$WORK/obj-$NAME"
if [ ! -x "$cc" ]; then
    gcc -O2 -w -o "$cc" vendor-tinycc/tcc.c -Ivendor-tinycc \
        -DTCC_TARGET_X86_64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$sroot\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread \
        || { say_fail "$NAME: test compiler build"; exit 1; }
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$sroot/include/"
cp freestanding-include/*.h "$sroot/include-libc/"
cp -r freestanding-include/sys "$sroot/include-libc/"
(cd vendor-tinycc && make "cross-$NAME-none" >/dev/null 2>&1) \
    || { say_fail "$NAME: libtcc1 build"; exit 1; }
cp "vendor-tinycc/$NAME-none-libtcc1.a" "$sroot/lib/libtcc1.a" \
    || { say_fail "$NAME: libtcc1 stage"; exit 1; }
"$cc" -c vendor-tinycc/lib/flatstart.c -o "$sroot/lib/flatstart.o" \
    || { say_fail "$NAME: flatstart build"; exit 1; }
objs=""
for f in tinycplat "tinycplat-$NAME" tinycplat-pci tinycvirt \
         "tinycvirt-$NAME" "tinycvirt-pt-$NAME" tinycplat-heap \
         tinycplat-wq tinycplat-display tinycplat-display-font \
         tinycplat-stdio tinycplat-stdio-fmt tinycvirt-svc \
         tinycvirt-plat-x86_64 tinycvirt-tdx-x86_64; do
    "$cc" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj-$NAME/$f.o" \
        -Ivendor-tinycc/lib \
        || { say_fail "$NAME: $f.c build"; exit 1; }
    objs="$objs $WORK/obj-$NAME/$f.o"
done
# the assistant face itself, with the rig's capacity
# constants: the boot stub identity-maps 8 MiB and runs the
# payload on a stack below 0x200000, and the image's BSS
# must stay clear of that stack - so this rig's sessions
# carry a 24-page pool and there are two of them (the
# shipped defaults size the pool to the TD face's tracking
# cap and allow four sessions; the mechanics are the
# constants', at either size)
"$cc" -c vendor-tinycc/lib/tinycvirt-tdxsvc.c \
    -o "$WORK/obj-$NAME/tinycvirt-tdxsvc.o" \
    -Ivendor-tinycc/lib -DTDXSVC_POOL_PAGES=24 \
    -DTDXSVC_MAX_SESSIONS=2 \
    || { say_fail "$NAME: tinycvirt-tdxsvc.c build"; exit 1; }
objs="$objs $WORK/obj-$NAME/tinycvirt-tdxsvc.o"
for f in tinycplat-x86_64-ops tinycplat-x86_64-vectors \
         tinycvirt-x86_64-ops tinycvirt-tdx-ops; do
    "$cc" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj-$NAME/$f.o" \
        || { say_fail "$NAME: $f.s build"; exit 1; }
    objs="$objs $WORK/obj-$NAME/$f.o"
done
ar rcs "$sroot/lib/libtinycplat.a" $objs \
    || { say_fail "$NAME: libtinycplat archive"; exit 1; }
say_ok "$NAME: stage built (libtinycplat.a with the TDX faces)"

# The payload references the service surface, so the compiler
# forms the deployment unit (program + peer service image +
# partition plan) at link time and requires the target's pair
# in a library path - the package environment's shape.  The
# rig's machine double does not read the pair; the files'
# presence is what the link checks.
SVCIMG=${SVCIMG:-$HOME/workspace/envs/linux-svc/out/service-x86_64-peer-none.img}
if [ -f "$SVCIMG" ]; then
    cp "$SVCIMG" "$sroot/lib/service-x86_64-peer-none.img" \
        || { say_fail "tdxsvc: service image stage"; exit 1; }
else
    say_fail "tdxsvc: service-x86_64-peer-none.img not found (build service-image/build-peer-image-x86_64.sh first)"
    exit 1
fi
SVCPLAN=${SVCPLAN:-$HOME/workspace/envs/linux-svc/out/peerplan-x86_64.bin}
if [ -f "$SVCPLAN" ]; then
    cp "$SVCPLAN" "$sroot/lib/peerplan-x86_64.bin" \
        || { say_fail "tdxsvc: peerplan stage"; exit 1; }
else
    say_fail "tdxsvc: peerplan-x86_64.bin not found (the peer image and its partition plan are one deployment pair; build them together with service-image/build-peer-image-x86_64.sh)"
    exit 1
fi

# ----------------------------------------------------------------
# payload link: the program, the rig doubles, the shipped core
# ----------------------------------------------------------------
"$cc" "$TD/tdxsvc.c" "$TD/rig.c" \
    "$ROOT/service-image/src/tdxcd-core.c" \
    -I"$TD" -I"$ROOT/service-image/src" -I"$ROOT/vendor-tinycc/lib" \
    -Wl,-Ttext=0x100000 -o "$WORK/x86_64-tdxsvc.bin" \
    2>"$WORK/x86_64-tdxsvc.linklog" \
    || { say_fail "tdxsvc: flat link: $(cat "$WORK/x86_64-tdxsvc.linklog")"; exit 1; }
say_ok "tdxsvc: payload linked"

# ----------------------------------------------------------------
# disk image (the tinycplat BIOS stubs, same construction)
# ----------------------------------------------------------------
STAGE2_SECTORS=16
build_x86_image() { # <payload> <image>
    local payload=$1 img=$2
    as --32 --defsym STAGE2_SECTORS=$STAGE2_SECTORS \
        -o "$WORK/stage1.o" "$PLATD/stubs/x86-stage1.S" || return 1
    ld -m elf_i386 -Ttext 0x7C00 -o "$WORK/stage1.elf" "$WORK/stage1.o" \
        && objcopy -O binary "$WORK/stage1.elf" "$WORK/stage1.bin" || return 1
    [ "$(stat -c %s "$WORK/stage1.bin")" = 512 ] || return 1
    as --32 -o "$WORK/stage2.o" "$PLATD/stubs/x86-stage2.S" || return 1
    ld -m elf_i386 -Ttext 0x7E00 -o "$WORK/stage2.elf" "$WORK/stage2.o" \
        && objcopy -O binary "$WORK/stage2.elf" "$WORK/stage2.bin" || return 1
    local s2sz psec psz
    s2sz=$(stat -c %s "$WORK/stage2.bin")
    [ "$s2sz" -le $((STAGE2_SECTORS * 512)) ] || return 1
    psz=$(stat -c %s "$payload")
    psec=$(( (psz + 511) / 512 ))
    cp "$WORK/stage1.bin" "$img"
    dd if="$WORK/stage2.bin" of="$img" bs=512 seek=1 conv=notrunc 2>/dev/null
    dd if=/dev/zero of="$img" bs=512 seek=$((1 + STAGE2_SECTORS)) count=0 2>/dev/null
    dd if="$payload" of="$img" bs=512 seek=$((1 + STAGE2_SECTORS)) conv=notrunc 2>/dev/null
    python3 - "$img" "$psec" "$((1 + STAGE2_SECTORS))" "$psz" <<'EOF'
import struct, sys
img, psec, plba, psz = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
with open(img, "r+b") as f:
    f.seek(512 + 4)
    f.write(struct.pack("<H", psec))
    f.write(struct.pack("<H", plba))
    f.write(struct.pack("<I", psz))
EOF
}

if ! command -v qemu-system-x86_64 >/dev/null; then
    say_fail "tdxsvc: qemu-system-x86_64 missing - not run here"
    exit 1
fi

img="$WORK/x86_64-tdxsvc.img" log="$WORK/x86_64-tdxsvc.serial"
build_x86_image "$WORK/x86_64-tdxsvc.bin" "$img" \
    || { say_fail "tdxsvc: disk image build"; exit 1; }
# the CPU model is pinned to an Intel vendor with no SVM: the
# face's vendor gate must pass, and with no TDX enumeration
# the registered mock transport is what stands in for the
# module (the gate's documented rule)
timeout 60 qemu-system-x86_64 -machine pc -m 32 -nic none \
    -cpu qemu64,vendor=GenuineIntel,-svm \
    -drive file="$img",format=raw,if=ide -boot order=c \
    -serial file:"$log" -display none \
    -device isa-debug-exit,iobase=0x501,iosize=0x04 \
    -no-reboot >/dev/null 2>&1
rc=$?
if [ $rc -ne 1 ]; then
    say_fail "tdxsvc: qemu exit $rc, want 1 (payload rc 0); serial:"
    sed 's/^/    /' "$log" 2>/dev/null | head -30
elif ! grep -q "TDXSVC-OK" "$log"; then
    say_fail "tdxsvc: marker TDXSVC-OK missing; serial:"
    sed 's/^/    /' "$log" 2>/dev/null | head -30
else
    say_ok "tdxsvc: marker TDXSVC-OK, payload rc 0"
fi

[ $FAIL -eq 0 ] && say_ok "tdxsvc: all" || echo "tdxsvc: FAILURES"
exit $FAIL
