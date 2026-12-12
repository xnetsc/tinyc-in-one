#!/bin/sh
# Build and run the CCA assistant acceptance payload
# (tests/ccasvc): a flat program under the real TF-A /
# TF-RMM chain (QEMU 11.1.4, -cpu max,x-rme=on) that
# enables the service channel against a rig double of the
# service machine and drives the CCA assistant face through
# create/load/init/run/destroy, then builds the same image
# by hand through the lower face and compares the two
# measurements byte for byte.
#
# Evidence level, named: the realm manager is the real
# TF-RMM (round-165 chain, unmodified); the protocol, the
# channel client and the service-side custody core are the
# shipped ones; the service machine itself (window
# placement, pump, image custody binding) is the rig's
# double - the same level round 161's sevsvc rig carried.
#
# Prints CCASVC-OK on success.  A missing asset or a failed
# check fails the run by name; nothing is skipped silently.
set -u

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
ENVS="$HOME/workspace/envs"
QEMU_BIN="$ENVS/qemu-src-11.1.4/build-rme/qemu-system-aarch64"
TFA_DIR="$ENVS/trusted-firmware-a"
RMM_IMG="$ENVS/tf-rmm/build-qemu/Release/rmm.img"
ARMGNU="$ENVS/arm-gnu-toolchain/bin"
STAGE=/tmp/ccasvc-stage
TCC="$STAGE/tcc-aarch64-none"
FAIL=0

say_named() { echo "UNVERIFIED: $1"; FAIL=1; }

for asset in "$QEMU_BIN" "$TFA_DIR/Makefile" "$RMM_IMG" \
             "$ARMGNU/aarch64-none-elf-gcc"; do
    [ -e "$asset" ] || say_named "missing asset: $asset"
done
[ "$FAIL" = 0 ] || exit 1

# ------------------------------------------------------------------
# Stage: the aarch64-none compiler and stage library, built
# the way run_cc_easy.sh builds its stage (the compiler is
# compiled from tcc.c with the stage paths baked in; the
# runtime archive comes from the tree's cross target).
# ------------------------------------------------------------------
cd "$ROOT/vendor-tinycc"
[ -f config.h ] || ./configure >/dev/null 2>&1
[ -f tccdefs_.h ] || make -s tccdefs_.h >/dev/null 2>&1

rm -rf "$STAGE"
mkdir -p "$STAGE/include" "$STAGE/include-libc" "$STAGE/lib"
gcc -O2 -w -o "$TCC" "$ROOT/vendor-tinycc/tcc.c" \
    -I"$ROOT/vendor-tinycc" \
    -DTCC_TARGET_ARM64 -DTARGETOS_NONE=1 \
    -DCONFIG_SYSROOT="\"$STAGE\"" \
    -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
    -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
    -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
    -ldl -lm -lpthread || exit 1
cp "$ROOT/vendor-tinycc/include/"*.h "$ROOT/vendor-tinycc/tcclib.h" \
    "$STAGE/include/"
cp "$ROOT/freestanding-include/"*.h "$STAGE/include-libc/"
cp -r "$ROOT/freestanding-include/sys" "$STAGE/include-libc/"
make -s cross-arm64-none >/dev/null 2>&1 || exit 1
cp arm64-none-libtcc1.a "$STAGE/lib/libtcc1.a" || exit 1
"$TCC" -c "$ROOT/vendor-tinycc/lib/flatstart.c" \
    -o "$STAGE/lib/flatstart.o" || exit 1

OBJS=""
for tu in tinycplat tinycplat-aarch64 tinycplat-pci \
          tinycplat-heap tinycplat-wq tinycplat-display \
          tinycplat-display-font tinycplat-stdio \
          tinycplat-stdio-fmt tinycvirt tinycvirt-aarch64 \
          tinycsec-aarch64 tinycsecfw-aarch64 \
          tinycvirt-svc tinycvirt-ccasvc; do
    "$TCC" -c "$ROOT/vendor-tinycc/lib/$tu.c" \
        -o "$STAGE/lib/$tu.o" -I"$ROOT/vendor-tinycc/lib" \
        || exit 1
    OBJS="$OBJS $STAGE/lib/$tu.o"
done
for tu in tinycplat-aarch64-ops tinycplat-aarch64-vectors \
          tinycvirt-aarch64-ops tinycvirt-aarch64-vectors \
          tinycsec-aarch64-ops; do
    "$TCC" -c "$ROOT/vendor-tinycc/lib/$tu.s" \
        -o "$STAGE/lib/$tu.o" || exit 1
    OBJS="$OBJS $STAGE/lib/$tu.o"
done
"$ARMGNU/aarch64-none-elf-ar" rcs "$STAGE/lib/libtinycplat.a" $OBJS

# The deployment-unit gate: the payload references the
# service surface, so its link requires the target's service
# pair in a library path and places it beside the output
# (the unit is the program plus the pair).  This suite's
# channel rig runs a stand-in service in-guest; the placed
# pair is the tree's real one, built from source here.
SVC_OUT="$STAGE/svcimg" \
    bash "$ROOT/service-image/build-peer-image.sh" >/dev/null 2>&1 \
    || { echo "UNVERIFIED: peer pair build failed"; exit 1; }
cp "$STAGE/svcimg/service-aarch64-peer-none.img" "$STAGE/lib/" || exit 1
cp "$STAGE/svcimg/peerplan.bin" "$STAGE/lib/peerplan-aarch64.bin" || exit 1

# ------------------------------------------------------------------
# The realm image: the round-165 guest payload, a bare flat
# binary padded to whole granules (the rule the channel
# protocol states), plus its generated header.
# ------------------------------------------------------------------
"$TCC" -c "$ROOT/tests/tinycplat/realmpay-entry.s" \
    -o "$STAGE/realmpay-entry.o" || exit 1
"$TCC" -c "$ROOT/tests/tinycplat/cceasypay.c" \
    -o "$STAGE/cceasypay.o" || exit 1
"$TCC" -nostdlib "$STAGE/realmpay-entry.o" \
    "$STAGE/cceasypay.o" -ltcc1 -o "$STAGE/realmpay.bin" \
    -Wl,-Ttext=0x0 || exit 1
python3 - "$STAGE/realmpay.bin" "$STAGE/ccasvc-image.h" <<'EOF'
import sys
data = open(sys.argv[1], 'rb').read()
if len(data) > 16384:
    sys.exit('realm image exceeds four granules')
data = data + bytes(16384 - len(data))
with open(sys.argv[2], 'w') as f:
    f.write('/* generated by tests/ccasvc/run_tests.sh - '
            'do not edit */\n')
    f.write('static const unsigned char realm_image[] = {\n')
    for i in range(0, len(data), 12):
        f.write('    ' + ','.join(str(b) for b in data[i:i+12])
                + ',\n')
    f.write('};\n')
    f.write('static const unsigned long realm_image_size = %d;\n'
            % len(data))
EOF

# ------------------------------------------------------------------
# The acceptance payload: ccasvc.c + rig.c + the shipped
# custody core, linked as BL33 at 0x60000000.
# ------------------------------------------------------------------
"$TCC" -c "$ROOT/tests/ccasvc/ccasvc-entry.s" \
    -o "$STAGE/host-entry.o" || exit 1
"$TCC" -I"$ROOT/tests/ccasvc" -I"$ROOT/service-image/src" \
    -I"$ROOT/vendor-tinycc/lib" -I"$STAGE" \
    -c "$ROOT/tests/ccasvc/ccasvc.c" -o "$STAGE/ccasvc.o" \
    || exit 1
"$TCC" -I"$ROOT/tests/ccasvc" -I"$ROOT/service-image/src" \
    -I"$ROOT/vendor-tinycc/lib" \
    -c "$ROOT/tests/ccasvc/rig.c" -o "$STAGE/rig.o" || exit 1
"$TCC" -I"$ROOT/tests/ccasvc" -I"$ROOT/service-image/src" \
    -c "$ROOT/service-image/src/ccacd-core.c" \
    -o "$STAGE/ccacd-core.o" || exit 1
"$TCC" -nostdlib "$STAGE/host-entry.o" \
    "$STAGE/ccasvc.o" "$STAGE/rig.o" "$STAGE/ccacd-core.o" \
    -L"$STAGE/lib" -ltinycplat -ltcc1 \
    -o "$STAGE/ccasvc.bin" -Wl,-Ttext=0x60000000 || exit 1

# ------------------------------------------------------------------
# TF-A with RME, BL33 = the payload; the round-165 chain.
# ------------------------------------------------------------------
export PATH="$ARMGNU:$PATH"
make -C "$TFA_DIR" PLAT=qemu ENABLE_RME=1 \
    QEMU_USE_GIC_DRIVER=QEMU_GICV3 \
    BL33="$STAGE/ccasvc.bin" RMM="$RMM_IMG" \
    CROSS_COMPILE=aarch64-none-elf- \
    DEBUG=0 LOG_LEVEL=0 all fip >/dev/null 2>&1 || {
    echo "UNVERIFIED: TF-A build failed"
    exit 1
}
cp "$TFA_DIR/build/qemu/release/bl1.bin" "$STAGE/bl1.bin"
cp "$TFA_DIR/build/qemu/release/fip.bin" "$STAGE/fip.bin"
python3 - "$STAGE" <<'EOF'
import sys
stage = sys.argv[1]
flash = bytearray(64 * 1024 * 1024)
bl1 = open(stage + '/bl1.bin', 'rb').read()
fip = open(stage + '/fip.bin', 'rb').read()
flash[0:len(bl1)] = bl1
flash[0x40000:0x40000 + len(fip)] = fip
open(stage + '/flash.bin', 'wb').write(flash)
EOF

timeout 600 "$QEMU_BIN" \
    -machine virt,secure=on,gic-version=3,virtualization=on \
    -cpu max,x-rme=on -m 2048 -smp 1 \
    -bios "$STAGE/flash.bin" \
    -serial file:"$STAGE/serial.log" -display none -semihosting \
    -no-reboot >/dev/null 2>&1
cat "$STAGE/serial.log"

tr -d '\r' < "$STAGE/serial.log" > "$STAGE/serial.txt"
for marker in CCASVC-BOOT CCASVC-CREATE-OK CCASVC-LOAD-OK \
              CCASVC-INIT-OK CCASVC-RUN-OK CCASVC-INTERCEPT-OK \
              CCASVC-DESTROY-OK CCASVC-NEG-OK \
              CCASVC-MEASURE-MATCH CCASVC-DIRECT-OK CCASVC-OK; do
    grep -q "^$marker\$" "$STAGE/serial.txt" || {
        echo "UNVERIFIED: missing marker $marker"
        FAIL=1
    }
done
grep -q "CCASVC-FAIL" "$STAGE/serial.txt" && FAIL=1
[ "$FAIL" = 0 ] && echo "CCASVC SUITE: PASS" || echo "CCASVC SUITE: FAIL"
exit "$FAIL"
