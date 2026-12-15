#!/bin/bash
# Acceptance suite for the framework's service component
# (tinycvirt-svc.h): a minimal service Linux running beside
# the flat program on its own CPUs and memory, started by
# the entry stub from the deployment's partition plan,
# serving the flat program's files and sockets over the
# service channel.
#
# Two aarch64 payloads boot through the UEFI stub under
# AAVMF on a 4-vCPU virt machine (the stub partitions the
# machine by the peerplan and starts the service beside
# the payload):
#
#   stdio - the round-151 acceptance payload, byte for byte
#     unmodified, with the service client bound at its testfs
#     seam (svc_shim.c): the printf / scanf / input battery
#     plus the file legs against the real FAT32 partition on
#     the service's NVMe disk, verified afterwards by
#     decoding the disk image host-side;
#   svc - the service surface itself: the enable / disable
#     switch and the state query, the per-state lifecycle
#     gate, the ext4 and NTFS legs, DNS / TCP / UDP against
#     the host peer, and the daemon-kill restart leg.
#
# The suite also verifies the compiler's pair placement:
# linking a payload that references the service surface
# copies the peer service image and its partition plan
# beside the output; a payload that does not reference it
# gets neither file; and with either file absent from the
# library path the service payload's link fails, naming
# the missing file.
#
# A missing tool is a named failure, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/svc
WORK=$ROOT/build/svc-tests
STAGE=$WORK/stage
SROOT=$STAGE/aarch64
CC=$STAGE/tcc-aarch64-none
SVC_IMG_SRC=${SVC_IMG:-$HOME/workspace/envs/linux-svc/out/service-aarch64-peer-none.img}
PLAN_SRC=${PEER_PLAN:-$HOME/workspace/envs/linux-svc/out/peerplan.bin}
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

for t in qemu-system-aarch64 \
         mkfs.vfat mcopy mdir mtype mkfs.ext4 debugfs \
         mkntfs ntfscat python3; do
    command -v "$t" >/dev/null \
        || say_named "$t missing - suite not run here; install qemu-system-arm, dosfstools, mtools, e2fsprogs, ntfs-3g and run this script"
done
UEFI_CLANG=$(command -v clang || true)
UEFI_LLD=$(command -v lld-link || true)
if [ -z "$UEFI_LLD" ] && [ -x "$HOME/workspace/envs/wasi-sdk-25/bin/lld-link" ]; then
    UEFI_LLD="$HOME/workspace/envs/wasi-sdk-25/bin/lld-link"
fi
if [ -z "$UEFI_CLANG" ] || [ -z "$UEFI_LLD" ]; then
    say_named "clang or lld-link missing - UEFI stub not built here; install clang + lld and run this script"
fi
if [ ! -f /usr/share/AAVMF/AAVMF_CODE.fd ] \
    || [ ! -f /usr/share/AAVMF/AAVMF_VARS.fd ]; then
    say_named "AAVMF firmware missing - suite not run here; install qemu-efi-aarch64 and run this script"
fi
[ $FAIL -eq 0 ] || { echo "svc: FAILURES (see above)"; exit 1; }

if [ ! -f "$SVC_IMG_SRC" ] || [ ! -f "$PLAN_SRC" ]; then
    bash "$ROOT/service-image/build-peer-image.sh" \
        || say_fail "peer service image build"
fi
[ -f "$SVC_IMG_SRC" ] || say_fail "peer service image $SVC_IMG_SRC missing"
[ -f "$PLAN_SRC" ] || say_fail "partition plan $PLAN_SRC missing"
[ $FAIL -eq 0 ] || { echo "svc: FAILURES (see above)"; exit 1; }

# ----------------------------------------------------------------
# staging: the aarch64 test sysroot, with the peer service
# machine in the platform archive and the deployment pair
# in the library path (its package-environment place)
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
cp -r freestanding-include/sys "$SROOT/include-libc/"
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
[ $FAIL -eq 0 ] && say_ok "aarch64: stage built (libtinycplat.a with the peer service machine, deployment pair in the library path)"

# ----------------------------------------------------------------
# payloads (linked at the plan's flat payload base)
# ----------------------------------------------------------------

"$CC" "$ROOT/tests/stdio/stdio.c" "$TD/svc_shim.c" \
    -I"$ROOT/tests/stdio" -I"$TD" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x60100000 -o "$WORK/aarch64-stdio.bin" \
    2>"$WORK/stdio.linklog" \
    || say_fail "stdio payload link: $(cat "$WORK/stdio.linklog")"
"$CC" "$TD/svc.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x60100000 -o "$WORK/aarch64-svc.bin" \
    2>"$WORK/svc.linklog" \
    || say_fail "svc payload link: $(cat "$WORK/svc.linklog")"
"$CC" "$TD/snap.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x60100000 -o "$WORK/aarch64-snap.bin" \
    2>"$WORK/snap.linklog" \
    || say_fail "snap payload link: $(cat "$WORK/snap.linklog")"
"$CC" "$TD/snapdef.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x60100000 -o "$WORK/aarch64-snapdef.bin" \
    2>"$WORK/snapdef.linklog" \
    || say_fail "snapdef payload link: $(cat "$WORK/snapdef.linklog")"
[ $FAIL -eq 0 ] && say_ok "payloads linked"

# ----------------------------------------------------------------
# compiler pair placement
# ----------------------------------------------------------------

if [ -f "$WORK/service-aarch64-peer-none.img" ] \
    && cmp -s "$WORK/service-aarch64-peer-none.img" \
              "$SROOT/lib/service-aarch64-peer-none.img" \
    && [ -f "$WORK/peerplan-aarch64.bin" ] \
    && cmp -s "$WORK/peerplan-aarch64.bin" \
              "$SROOT/lib/peerplan-aarch64.bin"; then
    say_ok "placement: service payload's output has the peer image and the peerplan beside it"
else
    say_fail "placement: deployment pair not beside the service payload's output"
fi

# a fresh directory for the plain link: the missing-file
# attempts below deliberately link into the same directory
# and a failed attempt still places the image beside its
# (partial) output, so a directory left over from an
# earlier run would fail the negative check below on a
# placement that never happened in this run (round 248)
rm -rf "$WORK/plain"
mkdir -p "$WORK/plain"
printf 'int main(void) { return 42; }\n' > "$WORK/plain.c"
"$CC" "$WORK/plain.c" -Wl,-Ttext=0x60100000 \
    -o "$WORK/plain/plain.bin" 2>"$WORK/plain.linklog" \
    || say_fail "plain payload link: $(cat "$WORK/plain.linklog")"
if [ -e "$WORK/plain/service-aarch64-peer-none.img" ] \
    || [ -e "$WORK/plain/peerplan-aarch64.bin" ]; then
    say_fail "placement: a payload that never references the service surface got a deployment file"
else
    say_ok "placement: plain payload has no deployment pair beside it"
fi

mv "$SROOT/lib/service-aarch64-peer-none.img" "$WORK/image.held"
if "$CC" "$TD/svc.c" "$SROOT/lib/libtinycplat.a" \
        -Wl,-Ttext=0x60100000 -o "$WORK/plain/svc-nolink.bin" \
        2>"$WORK/nolink.linklog"; then
    say_fail "placement: service payload linked with the image absent"
elif grep -q "service-aarch64-peer-none.img" "$WORK/nolink.linklog"; then
    say_ok "placement: link fails naming the missing peer image"
else
    say_fail "placement: link failed without naming the image: $(cat "$WORK/nolink.linklog")"
fi
mv "$WORK/image.held" "$SROOT/lib/service-aarch64-peer-none.img"

mv "$SROOT/lib/peerplan-aarch64.bin" "$WORK/plan.held"
if "$CC" "$TD/svc.c" "$SROOT/lib/libtinycplat.a" \
        -Wl,-Ttext=0x60100000 -o "$WORK/plain/svc-nolink.bin" \
        2>"$WORK/nolink2.linklog"; then
    say_fail "placement: service payload linked with the peerplan absent"
elif grep -q "peerplan-aarch64.bin" "$WORK/nolink2.linklog"; then
    say_ok "placement: link fails naming the missing peerplan"
else
    say_fail "placement: link failed without naming the peerplan: $(cat "$WORK/nolink2.linklog")"
fi
mv "$WORK/plan.held" "$SROOT/lib/peerplan-aarch64.bin"

# ----------------------------------------------------------------
# the entry stub, the firmware, the fixtures, the ESPs
# ----------------------------------------------------------------

"$UEFI_CLANG" --target=aarch64-windows-msvc -ffreestanding \
    -fno-stack-protector -fno-builtin -nostdlib -O2 \
    -c "$ROOT/tests/tinycplat/stubs/uefi-stub.c" \
    -o "$WORK/uefi-stub.o" \
    || say_fail "uefi stub build (clang)"
"$UEFI_CLANG" --target=aarch64-windows-msvc -ffreestanding \
    -nostdlib \
    -c "$ROOT/tests/tinycplat/stubs/uefi-trampoline-aarch64.S" \
    -o "$WORK/uefi-tramp.o" \
    || say_fail "uefi trampoline build (clang)"
"$UEFI_LLD" /subsystem:efi_application /entry:efi_main \
    /out:"$WORK/BOOTAA64.EFI" "$WORK/uefi-stub.o" \
    "$WORK/uefi-tramp.o" \
    || say_fail "uefi stub link (lld)"
cp /usr/share/AAVMF/AAVMF_CODE.fd "$WORK/aavmf-code.fd" \
    && cp /usr/share/AAVMF/AAVMF_VARS.fd "$WORK/aavmf-vars.fd" \
    && truncate -s 64M "$WORK/aavmf-code.fd" "$WORK/aavmf-vars.fd" \
    || say_fail "AAVMF flash copy"

python3 "$TD/gen_fixtures.py" "$WORK/fx" \
    || say_fail "fixture build"

for mode in stdio svc; do
    python3 "$ROOT/tests/peer/make_esp.py" "$WORK/esp-$mode.img" \
        "EFI/BOOT/BOOTAA64.EFI=$WORK/BOOTAA64.EFI" \
        "EFI/BOOT/payload.bin=$WORK/aarch64-$mode.bin" \
        "EFI/BOOT/svcimg.bin=$SVC_IMG_SRC" \
        "EFI/BOOT/peerplan.bin=$PLAN_SRC" \
        || say_fail "$mode: ESP image build"
done

# the snapshot suite's cross-image leg needs a second
# service image whose identity differs from the shipped
# one: the same build with a different peer marker (the
# marker is part of the full stage's core, so the identity
# the build stamps differs), into its own output directory
mkdir -p "$WORK/variant-out"
PEER_MARKER_TEXT="tinyc service image, peer seat (snapshot suite variant)" \
SVC_OUT="$WORK/variant-out" \
    bash "$ROOT/service-image/build-peer-image.sh" \
    > "$WORK/variant-build.log" 2>&1 \
    || { say_fail "variant peer image build (see variant-build.log)";
         echo "--- variant-build.log ---";
         cat "$WORK/variant-build.log"; }
python3 "$ROOT/tests/peer/make_esp.py" "$WORK/esp-snap.img" \
    "EFI/BOOT/BOOTAA64.EFI=$WORK/BOOTAA64.EFI" \
    "EFI/BOOT/payload.bin=$WORK/aarch64-snap.bin" \
    "EFI/BOOT/svcimg.bin=$SVC_IMG_SRC" \
    "EFI/BOOT/peerplan.bin=$PLAN_SRC" \
    || say_fail "snap: ESP image build"
python3 "$ROOT/tests/peer/make_esp.py" "$WORK/esp-snapx.img" \
    "EFI/BOOT/BOOTAA64.EFI=$WORK/BOOTAA64.EFI" \
    "EFI/BOOT/payload.bin=$WORK/aarch64-snap.bin" \
    "EFI/BOOT/svcimg.bin=$WORK/variant-out/service-aarch64-peer-none.img" \
    "EFI/BOOT/peerplan.bin=$WORK/variant-out/peerplan.bin" \
    || say_fail "snapx: ESP image build"
python3 "$ROOT/tests/peer/make_esp.py" "$WORK/esp-snapdef.img" \
    "EFI/BOOT/BOOTAA64.EFI=$WORK/BOOTAA64.EFI" \
    "EFI/BOOT/payload.bin=$WORK/aarch64-snapdef.bin" \
    "EFI/BOOT/svcimg.bin=$SVC_IMG_SRC" \
    "EFI/BOOT/peerplan.bin=$PLAN_SRC" \
    || say_fail "snapdef: ESP image build"
[ $FAIL -eq 0 ] && say_ok "stub, firmware, fixtures and ESPs built"

# ----------------------------------------------------------------
# runs
# ----------------------------------------------------------------

if [ $FAIL -eq 0 ]; then
    python3 "$TD/drive.py" stdio "$WORK" "$WORK/esp-stdio.img" \
        || FAIL=1
    python3 "$TD/drive.py" svc "$WORK" "$WORK/esp-svc.img" \
        || FAIL=1
    # the snap boots attach one more NVMe disk, which moves
    # the ESP to another PCI slot; the firmware variables
    # the stdio and svc boots leave behind carry boot
    # entries for the old slot only, and with no entry for
    # the ESP's new slot the firmware falls into its shell
    # instead of booting the stub (round 248: boot A sat in
    # the shell for the whole run).  Start the snap section
    # from the pristine template, as the suite start does,
    # so the firmware enumerates the snap topology itself.
    cp /usr/share/AAVMF/AAVMF_VARS.fd "$WORK/aavmf-vars.fd" \
        && truncate -s 64M "$WORK/aavmf-vars.fd" \
        || FAIL=1
    python3 "$TD/drive.py" snap "$WORK" - \
        || FAIL=1
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "svc: ALL PASS"
else
    echo "svc: FAILURES (see above)"
fi
exit $FAIL
