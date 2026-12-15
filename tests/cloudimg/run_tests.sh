#!/bin/bash
# Acceptance suite for the deployment disk image and the
# service image's deployed-machine capability set (round
# 189): the image a cloud platform would import.
#
# The image is built through the deployment interface by
# a user-style program (image_case.c, caller glue in
# tests/deploy/glue_stdio.c): GPT + an ESP holding the
# stub at the firmware fallback path + a data partition
# carrying seed files.  Its layout is verified host-side
# from the bytes (verify_image.py).  The service image
# inside it is the peer seat's, rebuilt with the default
# capability set that covers deployed machines: virtio
# over PCI (the cloud presentation) and virtio over mmio
# plus the virt machine's platform devices (the QEMU
# presentation).
#
# Three boots of the same image file, each on a fresh
# copy, all under AAVMF on the peer seat's machine:
#
#   stdio-pci   cloud shape (virtio-pci disk + NIC): the
#     unmodified round-151 stdio payload runs its whole
#     battery against the image's own data partition;
#   stdio-mmio  QEMU-native shape (virtio-mmio): the same
#     image, the same payload, the same battery;
#   probe       cloud shape with the probe payload
#     (cloud.c): service capabilities and the seeded file
#     from the flat side, a TCP round trip through the
#     service kernel's virtio-net device, a pcap capture
#     as frame-level evidence, and the virtualization
#     surface's own report for this seat.
#
# Cross legs: an x86_64-target image is built on this
# host (cross-target), then the same image is built
# again by the same caller program compiled for aarch64
# Linux and run under qemu user-mode emulation (cross-
# host); the two image files must be byte-identical.
#
# The run closes with the closure audit (audit_images.py)
# over every service image variant.
#
# A missing tool is a named failure, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/cloudimg
WORK=$ROOT/build/cloudimg-tests
STAGE=$WORK/stage
SROOT=$STAGE/aarch64
CC=$STAGE/tcc-aarch64-none
SVC_IMG_SRC=${SVC_IMG:-$HOME/workspace/envs/linux-svc/out/service-aarch64-peer-none.img}
PLAN_SRC=${PEER_PLAN:-$HOME/workspace/envs/linux-svc/out/peerplan.bin}
ARM64_SYSROOT=${ARM64_SYSROOT:-$HOME/workspace/arm64-sysroot}
QEMU_USER=${QEMU_USER:-$HOME/workspace/envs/qemu/bin/qemu-aarch64}
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

for t in qemu-system-aarch64 python3 mtype mdir sha256sum cmp dd; do
    command -v "$t" >/dev/null \
        || say_named "$t missing - suite not run here"
done
UEFI_CLANG=$(command -v clang || true)
UEFI_LLD=$(command -v lld-link || true)
if [ -z "$UEFI_LLD" ] && [ -x "$HOME/workspace/envs/wasi-sdk-25/bin/lld-link" ]; then
    UEFI_LLD="$HOME/workspace/envs/wasi-sdk-25/bin/lld-link"
fi
if [ -z "$UEFI_CLANG" ] || [ -z "$UEFI_LLD" ]; then
    say_named "clang or lld-link missing - stubs not built here"
fi
if [ ! -f /usr/share/AAVMF/AAVMF_CODE.fd ] \
    || [ ! -f /usr/share/AAVMF/AAVMF_VARS.fd ]; then
    say_named "AAVMF firmware missing - boots not run here; install qemu-efi-aarch64 and run this script"
fi
[ -x "$QEMU_USER" ] || say_named "qemu-aarch64 user emulator missing - cross-host leg not run here"
[ -f "$ARM64_SYSROOT/lib/ld-linux-aarch64.so.1" ] \
    || say_named "arm64 sysroot missing - cross-host leg not run here"
[ $FAIL -eq 0 ] || { echo "cloudimg: FAILURES (see above)"; exit 1; }

# the peer service image, rebuilt by its own script when
# absent (the script verifies its config sentinels)
if [ ! -f "$SVC_IMG_SRC" ] || [ ! -f "$PLAN_SRC" ]; then
    bash "$ROOT/service-image/build-peer-image.sh" \
        || say_fail "peer service image build"
fi
[ -f "$SVC_IMG_SRC" ] || say_fail "peer service image missing"
[ -f "$PLAN_SRC" ] || say_fail "partition plan missing"
[ $FAIL -eq 0 ] || { echo "cloudimg: FAILURES (see above)"; exit 1; }

# ----------------------------------------------------------------
# staging: the aarch64 test sysroot with the peer service
# machine (the same staging as tests/peer)
# ----------------------------------------------------------------
mkdir -p "$SROOT/lib" "$SROOT/include" "$SROOT/include-libc" \
         "$WORK/obj"
if [ ! -x "$CC" ]; then
    gcc -O2 -w -o "$CC" vendor-tinycc/tcc.c -Ivendor-tinycc \
        -DTCC_TARGET_ARM64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$SROOT\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread \
        || say_fail "aarch64: test compiler build"
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$SROOT/include/"
cp freestanding-include/*.h "$SROOT/include-libc/"
cp -r freestanding-include/sys "$SROOT/include-libc/" 2>/dev/null || true
(cd vendor-tinycc && make cross-arm64-none >/dev/null 2>&1) \
    || say_fail "aarch64: libtcc1 build"
cp vendor-tinycc/arm64-none-libtcc1.a "$SROOT/lib/libtcc1.a" \
    || say_fail "aarch64: libtcc1 stage"
"$CC" -c vendor-tinycc/lib/flatstart.c -o "$SROOT/lib/flatstart.o" \
    || say_fail "aarch64: flatstart build"
objs=""
for f in tinycplat tinycplat-aarch64 tinycplat-pci \
         tinycplat-display tinycplat-display-font \
         tinycplat-stdio tinycplat-stdio-fmt \
         tinycvirt tinycvirt-aarch64 tinycvirt-pt-aarch64 \
         tinycplat-heap tinycplat-wq \
         tinycvirt-svc tinycvirt-svc-peer-aarch64 \
         tinycsvc-peer-aarch64; do
    "$CC" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj/$f.o" \
        -Ivendor-tinycc/lib \
        || say_fail "aarch64: $f.c build"
    objs="$objs $WORK/obj/$f.o"
done
for f in tinycplat-aarch64-ops tinycplat-aarch64-vectors \
         tinycvirt-aarch64-ops tinycvirt-aarch64-vectors \
         tinycsvc-peer-aarch64-ops; do
    "$CC" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj/$f.o" \
        || say_fail "aarch64: $f.s build"
    objs="$objs $WORK/obj/$f.o"
done
ar rcs "$SROOT/lib/libtinycplat.a" $objs \
    || say_fail "aarch64: libtinycplat archive"
cp "$SVC_IMG_SRC" "$SROOT/lib/service-aarch64-peer-none.img" \
    || say_fail "aarch64: service image stage"
cp "$PLAN_SRC" "$SROOT/lib/peerplan-aarch64.bin" \
    || say_fail "aarch64: peerplan stage"
[ $FAIL -eq 0 ] && say_ok "aarch64: stage built"

# the host compiler: the caller programs run through it
gcc -O2 -w -o "$WORK/host-tcc" vendor-tinycc/tcc.c \
    -Ivendor-tinycc -ldl -lm -lpthread \
    || say_fail "host compiler build"
mkdir -p "$WORK/tcc-lib"
"$WORK/host-tcc" -c vendor-tinycc/lib/runmain.c \
    -o "$WORK/tcc-lib/runmain.o" || say_fail "runmain build"
"$WORK/host-tcc" -c vendor-tinycc/lib/libtcc1.c \
    -o "$WORK/tcc-lib/libtcc1.o" || say_fail "libtcc1 build"
ar rcs "$WORK/tcc-lib/libtcc1.a" "$WORK/tcc-lib/libtcc1.o" \
    || say_fail "libtcc1 archive"

build_image() { # <out> <arch> <stub> <payload> [seeds...]
    local out=$1 arch=$2 stub=$3 payload=$4; shift 4
    rm -f "$out"
    "$WORK/host-tcc" -B"$WORK/tcc-lib" \
        -I"$ROOT/vendor-tinycc/include" -I"$ROOT/tools" \
        -I"$ROOT/tests/deploy" \
        "$ROOT/tools/deploy.c" "$ROOT/tests/deploy/glue_stdio.c" \
        -run "$TD/image_case.c" \
        "$out" "$arch" "$stub" "$payload" "$SVC_IMG_SRC" \
        "$PLAN_SRC" "$@"
}

# ----------------------------------------------------------------
# payloads and stubs
# ----------------------------------------------------------------
"$CC" "$ROOT/tests/stdio/stdio.c" "$ROOT/tests/svc/svc_shim.c" \
    -I"$ROOT/tests/stdio" -I"$ROOT/tests/svc" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x60100000 -o "$WORK/aarch64-stdio.bin" \
    2>"$WORK/stdio.linklog" \
    || say_fail "stdio payload link: $(cat "$WORK/stdio.linklog")"
"$CC" "$TD/cloud.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x60100000 -o "$WORK/aarch64-cloud.bin" \
    2>"$WORK/cloud.linklog" \
    || say_fail "cloud payload link: $(cat "$WORK/cloud.linklog")"

"$UEFI_CLANG" --target=aarch64-windows-msvc -ffreestanding \
    -fno-stack-protector -fno-builtin -nostdlib -O2 \
    -c "$ROOT/tests/tinycplat/stubs/uefi-stub.c" \
    -o "$WORK/uefi-stub.o" \
    && "$UEFI_CLANG" --target=aarch64-windows-msvc \
        -ffreestanding -nostdlib \
        -c "$ROOT/tests/tinycplat/stubs/uefi-trampoline-aarch64.S" \
        -o "$WORK/uefi-tramp.o" \
    && "$UEFI_LLD" /subsystem:efi_application /entry:efi_main \
        /out:"$WORK/BOOTAA64.EFI" "$WORK/uefi-stub.o" \
        "$WORK/uefi-tramp.o" \
    || say_fail "aarch64 UEFI stub build"
"$UEFI_CLANG" --target=x86_64-windows-msvc -ffreestanding \
    -fno-stack-protector -fno-builtin -nostdlib -O2 \
    -c "$ROOT/tests/tinycplat/stubs/uefi-stub.c" \
    -o "$WORK/uefi-stub-x86.o" \
    && "$UEFI_CLANG" --target=x86_64-windows-msvc \
        -ffreestanding -nostdlib \
        -c "$ROOT/tests/tinycplat/stubs/uefi-trampoline-x86_64.S" \
        -o "$WORK/uefi-tramp-x86.o" \
    && "$UEFI_LLD" /subsystem:efi_application /entry:efi_main \
        /out:"$WORK/BOOTX64.EFI" "$WORK/uefi-stub-x86.o" \
        "$WORK/uefi-tramp-x86.o" \
    || say_fail "x86_64 UEFI stub build"
cp /usr/share/AAVMF/AAVMF_CODE.fd "$WORK/aavmf-code.fd" \
    && cp /usr/share/AAVMF/AAVMF_VARS.fd "$WORK/aavmf-vars.fd" \
    && truncate -s 64M "$WORK/aavmf-code.fd" "$WORK/aavmf-vars.fd" \
    || say_fail "AAVMF flash copy"
[ $FAIL -eq 0 ] && say_ok "payloads, stubs and firmware staged"

# ----------------------------------------------------------------
# seeds: the data partition's content facts (the same
# facts tests/svc/gen_fixtures.py puts on its fixture
# disk: HELLO.TXT's bytes and its 1700000000 time are
# what the stdio battery checks)
# ----------------------------------------------------------------
mkdir -p "$WORK/seeds"
python3 - "$WORK/seeds" <<'EOF'
import os, sys
d = sys.argv[1]
hello = b"Hello, flat world!\nSecond line 12345\n"
with open(os.path.join(d, "HELLO.TXT"), "wb") as f:
    f.write(hello)
os.utime(os.path.join(d, "HELLO.TXT"),
         (1700000000, 1700000000))
with open(os.path.join(d, "DATA.BIN"), "wb") as f:
    f.write(bytes((i * 7 + 3) & 0xFF for i in range(4096)))
EOF
SEEDS=("HELLO.TXT=$WORK/seeds/HELLO.TXT"
       "DATA.BIN=$WORK/seeds/DATA.BIN" "SUB=DIR")

# ----------------------------------------------------------------
# image builds through the interface + layout verification
# ----------------------------------------------------------------
build_image "$WORK/cloud.img" aarch64 "$WORK/BOOTAA64.EFI" \
    "$WORK/aarch64-stdio.bin" "${SEEDS[@]}" \
    >"$WORK/cloud.build.log" 2>&1 \
    || say_fail "cloud image build: $(cat "$WORK/cloud.build.log")"
grep -q "IMAGE-OK" "$WORK/cloud.build.log" \
    || say_fail "cloud image: no IMAGE-OK marker"
python3 "$TD/verify_image.py" "$WORK/cloud.img" \
    "$WORK/BOOTAA64.EFI" "$WORK/aarch64-stdio.bin" \
    "$SVC_IMG_SRC" "$PLAN_SRC" "BOOTAA64.EFI" \
    || say_fail "cloud image layout verification"
build_image "$WORK/cloud-probe.img" aarch64 \
    "$WORK/BOOTAA64.EFI" "$WORK/aarch64-cloud.bin" \
    "${SEEDS[@]}" >"$WORK/cloud-probe.build.log" 2>&1 \
    || say_fail "probe image build: $(cat "$WORK/cloud-probe.build.log")"
[ $FAIL -eq 0 ] && say_ok "images built through the interface and verified"

# ----------------------------------------------------------------
# boots
# ----------------------------------------------------------------
if [ $FAIL -eq 0 ]; then
    cp "$WORK/cloud.img" "$WORK/run-stdio-pci.img"
    python3 "$TD/drive.py" stdio-pci "$WORK" \
        "$WORK/run-stdio-pci.img" || FAIL=1
    cp "$WORK/cloud.img" "$WORK/run-stdio-mmio.img"
    python3 "$TD/drive.py" stdio-mmio "$WORK" \
        "$WORK/run-stdio-mmio.img" || FAIL=1
    cp "$WORK/cloud-probe.img" "$WORK/run-probe.img"
    python3 "$TD/drive.py" probe "$WORK" \
        "$WORK/run-probe.img" || FAIL=1
fi

# ----------------------------------------------------------------
# cross-target + cross-host legs
# ----------------------------------------------------------------
build_image "$WORK/cloud-x86.img" x86_64 "$WORK/BOOTX64.EFI" \
    "$WORK/aarch64-stdio.bin" "${SEEDS[@]}" \
    >"$WORK/cloud-x86.build.log" 2>&1 \
    || say_fail "x86_64 image build: $(cat "$WORK/cloud-x86.build.log")"
python3 "$TD/verify_image.py" "$WORK/cloud-x86.img" \
    "$WORK/BOOTX64.EFI" "$WORK/aarch64-stdio.bin" \
    "$SVC_IMG_SRC" "$PLAN_SRC" "BOOTX64.EFI" \
    || say_fail "x86_64 image layout verification"
[ $FAIL -eq 0 ] && say_ok "cross-target: x86_64 image built on the aarch64 deployment path"

if [ $FAIL -eq 0 ]; then
    # The caller build's sysroot is the cross toolchain's
    # own, asked from its compiler: ARM64_SYSROOT names the
    # qemu user-mode prefix (the directory whose lib/ holds
    # the aarch64 loader), which in a distribution layout is
    # the triplet directory inside the toolchain's sysroot,
    # not the sysroot itself; handed to --sysroot it makes
    # the linker prefix the libc script's absolute paths
    # with it a second time, and the script's entries are
    # then reported missing inside it. With no cross
    # compiler installed, a standalone sysroot tree is its
    # own sysroot and stays the fallback.
    if command -v aarch64-linux-gnu-gcc >/dev/null; then
        CROSS_SYSROOT=$(aarch64-linux-gnu-gcc -print-sysroot)
        [ -n "$CROSS_SYSROOT" ] || CROSS_SYSROOT=/
    else
        CROSS_SYSROOT=$ARM64_SYSROOT
    fi
    "$UEFI_CLANG" --target=aarch64-linux-gnu \
        --sysroot="$CROSS_SYSROOT" -O2 \
        -I"$ROOT/tools" -I"$ROOT/tests/deploy" \
        "$TD/image_case.c" "$ROOT/tools/deploy.c" \
        "$ROOT/tests/deploy/glue_stdio.c" \
        -o "$WORK/image_case-aarch64" \
        || say_fail "cross-host: aarch64 caller build"
    rm -f "$WORK/cloud-x86-b.img"
    (cd "$WORK" && "$QEMU_USER" -L "$ARM64_SYSROOT" \
        "$WORK/image_case-aarch64" \
        "$WORK/cloud-x86-b.img" x86_64 "$WORK/BOOTX64.EFI" \
        "$WORK/aarch64-stdio.bin" "$SVC_IMG_SRC" \
        "$PLAN_SRC" "${SEEDS[@]}" \
        >"$WORK/cloud-x86-b.build.log" 2>&1) \
        || say_fail "cross-host: aarch64-hosted build: $(cat "$WORK/cloud-x86-b.build.log")"
    if cmp -s "$WORK/cloud-x86.img" "$WORK/cloud-x86-b.img"; then
        say_ok "cross-host: the same caller program on an aarch64 host produces a byte-identical image"
    else
        say_fail "cross-host: images differ between hosts"
    fi
    echo "header sha256: $(sha256sum "$ROOT/tools/tinycdeploy.h" | cut -d' ' -f1)"
    echo "image sha256 (x86_64 target, x86_64 host): $(sha256sum "$WORK/cloud-x86.img" | cut -d' ' -f1)"
    echo "image sha256 (x86_64 target, aarch64 host): $(sha256sum "$WORK/cloud-x86-b.img" | cut -d' ' -f1)"
fi

# ----------------------------------------------------------------
# closure audit over all service image variants
# ----------------------------------------------------------------
python3 "$TD/audit_images.py" || FAIL=1

echo
if [ $FAIL -eq 0 ]; then
    echo "cloudimg: ALL PASS"
else
    echo "cloudimg: FAILURES (see above)"
fi
exit $FAIL
