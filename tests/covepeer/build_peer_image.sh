#!/bin/bash
# Round 186: build the peer seat's service pieces and the
# TVM images the acceptance run consumes.
#
# Outputs (all under $WORK/svcimg) - separate files, placed
# by the run script's loaders; the peer seat has no
# combined service image, because no flat-side call ever
# carries one: the boot chain places the service.
#   svc.dtb        the service device tree (svc-peer.dts.in,
#                  initrd end patched to the real size)
#   initramfs.cpio the service root: /init (the component's
#                  supervisor), /coved (the component, peer
#                  binding), the TVM images
#   guest.tcov     the TVM image: the guest payload
#                  (coveguest.c, built by the caller) under
#                  the TCOV header, in the service root
#   bad.tcov       a TCOV-shaped file whose header magic is
#                  wrong, for the bad-image stage
#
# Inputs:
#   WORK          build directory (required)
#   GUEST_BIN     the linked TVM guest payload (required)
#   KERNEL_TREE   the peer service kernel tree (default
#                 ~/workspace/envs/linux-covepeer/linux-6.6.58):
#                 the 6.6.58 tree with the round-175 service
#                 config as its seed and the peer seat's
#                 changes on top - SMP (the service has two
#                 harts of its own), NR_CPUS=4, the SBI
#                 console (RISCV_SBI_V01 + HVC_RISCV_SBI:
#                 hvc0 is the service's console, the machine
#                 UART being the flat seat's), DEVMEM on and
#                 STRICT_DEVMEM off (the component reaches
#                 the channel window and the doorbell file
#                 through /dev/mem, and the window is RAM,
#                 which strict devmem would refuse).  The
#                 tree is built once and cached in the
#                 persistent envs directory; the round-175
#                 assets are never touched.
set -eu
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/covepeer
SRC=$ROOT/service-image/src

WORK=${WORK:?WORK is required}
GUEST_BIN=${GUEST_BIN:?GUEST_BIN is required}
ENVS=$HOME/workspace/envs
KERNEL_TREE=${KERNEL_TREE:-$ENVS/linux-covepeer/linux-6.6.58}
KERNEL_IMG=$KERNEL_TREE/arch/riscv/boot/Image
OUT=$WORK/svcimg
mkdir -p "$OUT"

fail() { echo "FAIL(build_peer_image): $*"; exit 1; }

# ---- the service kernel (cached) ----
# the kernel build needs bc for exactly one file
# (kernel/time/timeconst.bc); where the system has none, the
# environment's purpose-built stand-in serves
if ! command -v bc >/dev/null && [ -x "$ENVS/bc/bin/bc" ]; then
    PATH="$ENVS/bc/bin:$PATH"
    export PATH
fi
[ -d "$KERNEL_TREE" ] \
    || fail "peer service kernel tree missing at $KERNEL_TREE - build it per the round CHECK; the run is UNVERIFIED without it"
for sym in CONFIG_SMP=y CONFIG_NR_CPUS=4 CONFIG_RISCV_SBI_V01=y \
           CONFIG_HVC_RISCV_SBI=y CONFIG_DEVMEM=y; do
    grep -q "^$sym" "$KERNEL_TREE/.config" \
        || fail "peer service kernel config lacks $sym"
done
grep -q '^# CONFIG_STRICT_DEVMEM is not set' "$KERNEL_TREE/.config" \
    || fail "peer service kernel still has CONFIG_STRICT_DEVMEM"
if [ ! -f "$KERNEL_IMG" ]; then
    echo "building the peer service kernel (first use; cached in $KERNEL_TREE)"
    # kconfig's generated sources are taken from the
    # sibling service tree when this environment's
    # flex/bison cannot regenerate them
    if [ ! -f "$KERNEL_TREE/scripts/kconfig/lexer.lex.c" ] \
       && [ -f "$ENVS/linux-covesvc/linux-6.6.58/scripts/kconfig/lexer.lex.c" ]; then
        cp -a "$ENVS/linux-covesvc/linux-6.6.58/scripts/kconfig/." \
              "$KERNEL_TREE/scripts/kconfig/"
    fi
    (cd "$KERNEL_TREE" \
     && make ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- \
             -j2 Image >/dev/null) \
        || fail "peer service kernel build"
fi

# ---- the component and its supervisor (raw syscalls, static) ----
XGCC=${CROSS_COMPILE:-riscv64-linux-gnu-}gcc
command -v "$XGCC" >/dev/null || fail "$XGCC missing"
"$XGCC" -O2 -ffreestanding -nostdlib -static -fno-stack-protector \
    -I"$ROOT/freestanding-include" -I"$SRC" \
    "$SRC/coved.c" "$SRC/coved-core.c" -lgcc \
    -o "$OUT/coved" || fail "coved build"
"$XGCC" -O2 -ffreestanding -nostdlib -static -fno-stack-protector \
    "$SRC/coved-init.c" -lgcc \
    -o "$OUT/init" || fail "coved-init build"

# ---- the TVM images (TCOV containers) ----
python3 - "$GUEST_BIN" "$OUT/guest.tcov" "$OUT/bad.tcov" <<'PYEOF' \
    || fail "tcov pack"
import struct, sys

guest = open(sys.argv[1], "rb").read()
pages = (len(guest) + 4095) // 4096
file_len = pages * 4096
padded = guest + b"\0" * (file_len - len(guest))

def tcov(magic):
    hdr = struct.pack("<IIQQQQQQ",
                      magic, 1,          # magic, version
                      0x80200000,        # guest_base (coveguest link)
                      0x80200000,        # entry
                      0x169,             # entry_arg
                      file_len,          # file_len
                      file_len,          # footprint_len
                      64)                # region_pages
    return hdr + b"\0" * (4096 - len(hdr)) + padded

open(sys.argv[2], "wb").write(tcov(0x564F4354))   # "TCOV"
open(sys.argv[3], "wb").write(tcov(0x0BAD0BAD))   # bad magic
PYEOF

# ---- the initramfs ----
gcc -O2 -o "$WORK/gen_init_cpio" "$KERNEL_TREE/usr/gen_init_cpio.c" \
    || fail "gen_init_cpio build"
cat > "$WORK/initramfs.list" <<EOF
dir /dev 0755 0 0
nod /dev/console 0600 0 0 c 5 1
nod /dev/null 0666 0 0 c 1 3
nod /dev/mem 0640 0 0 c 1 1
file /init $OUT/init 0755 0 0
file /coved $OUT/coved 0755 0 0
file /guest.tcov $OUT/guest.tcov 0644 0 0
file /bad.tcov $OUT/bad.tcov 0644 0 0
EOF
"$WORK/gen_init_cpio" "$WORK/initramfs.list" > "$OUT/initramfs.cpio" \
    || fail "initramfs pack"

# ---- the device tree (initrd end patched to the real size) ----
INITRD_SIZE=$(stat -c %s "$OUT/initramfs.cpio")
INITRD_END=$(printf '0x%x' $((0xe8000000 + INITRD_SIZE)))
sed "s/0xe8001000/$INITRD_END/" "$TD/svc-peer.dts.in" > "$WORK/svc.dts"
DTC=dtc
command -v dtc >/dev/null || DTC="$KERNEL_TREE/scripts/dtc/dtc"
"$DTC" -I dts -O dtb -o "$OUT/svc.dtb" "$WORK/svc.dts" 2>/dev/null \
    || fail "dtc"

echo "peer service pieces: $OUT (kernel $KERNEL_IMG, initramfs $(stat -c %s "$OUT/initramfs.cpio") bytes)"
