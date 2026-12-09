#!/bin/bash
# Acceptance suite for the framework's service component
# (tinycvirt-svc.h): a minimal service Linux in its own VM,
# built and supervised by the framework, serving the flat
# program's files and sockets over the service channel.
#
# Two aarch64 payloads run under qemu (EL2, SMMUv3 stage-2,
# the service's devices assigned whole):
#
#   stdio - the round-151 acceptance payload, byte for byte
#     unmodified, with the service client bound at its testfs
#     seam (svc_shim.c): the printf / scanf / input battery
#     plus the file legs against the real FAT32 partition on
#     the assigned NVMe disk, verified afterwards by decoding
#     the disk image host-side;
#   svc - the service surface itself: the user-callback
#     positive control, the enable / disable switch and the
#     state query, the per-state lifecycle gate, the ext4 and
#     NTFS legs, DNS / TCP / UDP against the host peer, and
#     the daemon-kill restart leg.
#
# The suite also verifies the compiler's image placement:
# linking a payload that references the service surface
# copies the service image beside the output; a payload that
# does not reference it gets no image; and with the image
# absent from the library path the service payload's link
# fails, naming the missing image.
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
SVC_IMG_SRC=${SVC_IMG:-$HOME/workspace/envs/linux-svc/out/service-aarch64-none.img}
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

for t in qemu-system-aarch64 aarch64-linux-gnu-as \
         mkfs.vfat mcopy mdir mtype mkfs.ext4 debugfs \
         mkntfs ntfscat python3; do
    command -v "$t" >/dev/null \
        || say_named "$t missing - suite not run here; install qemu-system-arm, gcc-aarch64-linux-gnu, dosfstools, mtools, e2fsprogs, ntfs-3g and run this script"
done
[ $FAIL -eq 0 ] || { echo "svc: FAILURES (see above)"; exit 1; }

if [ ! -f "$SVC_IMG_SRC" ]; then
    bash "$ROOT/service-image/build-image.sh" aarch64 \
        || say_fail "service image build"
fi
[ -f "$SVC_IMG_SRC" ] || say_fail "service image $SVC_IMG_SRC missing"
[ $FAIL -eq 0 ] || { echo "svc: FAILURES (see above)"; exit 1; }

# ----------------------------------------------------------------
# staging: the aarch64 test sysroot, with the service TUs in
# the platform archive and the service image in the library
# path (its package-environment place)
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
         tinycvirt-svc tinycvirt-svc-aarch64; do
    "$CC" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj/$f.o" \
        -Ivendor-tinycc/lib \
        || say_fail "aarch64: $f.c build"
    objs="$objs $WORK/obj/$f.o"
done
for f in tinycplat-aarch64-ops tinycplat-aarch64-vectors \
         tinycvirt-aarch64-ops tinycvirt-aarch64-vectors; do
    "$CC" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj/$f.o" \
        || say_fail "aarch64: $f.s build"
    objs="$objs $WORK/obj/$f.o"
done
ar rcs "$SROOT/lib/libtinycplat.a" $objs \
    || say_fail "aarch64: libtinycplat archive"
cp "$SVC_IMG_SRC" "$SROOT/lib/service-aarch64-none.img" \
    || say_fail "aarch64: service image stage"
[ $FAIL -eq 0 ] && say_ok "aarch64: stage built (libtinycplat.a with service TUs, service image in the library path)"

# ----------------------------------------------------------------
# payloads
# ----------------------------------------------------------------

"$CC" "$ROOT/tests/stdio/stdio.c" "$TD/svc_shim.c" \
    -I"$ROOT/tests/stdio" -I"$TD" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x40100000 -o "$WORK/aarch64-stdio.bin" \
    2>"$WORK/stdio.linklog" \
    || say_fail "stdio payload link: $(cat "$WORK/stdio.linklog")"
"$CC" "$TD/svc.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x40100000 -o "$WORK/aarch64-svc.bin" \
    2>"$WORK/svc.linklog" \
    || say_fail "svc payload link: $(cat "$WORK/svc.linklog")"
[ $FAIL -eq 0 ] && say_ok "payloads linked"

# ----------------------------------------------------------------
# compiler image placement
# ----------------------------------------------------------------

if [ -f "$WORK/service-aarch64-none.img" ] \
    && cmp -s "$WORK/service-aarch64-none.img" \
              "$SROOT/lib/service-aarch64-none.img"; then
    say_ok "placement: service payload's output has the service image beside it"
else
    say_fail "placement: no service image beside the service payload's output"
fi

mkdir -p "$WORK/plain"
printf 'int main(void) { return 42; }\n' > "$WORK/plain.c"
"$CC" "$WORK/plain.c" -Wl,-Ttext=0x40100000 \
    -o "$WORK/plain/plain.bin" 2>"$WORK/plain.linklog" \
    || say_fail "plain payload link: $(cat "$WORK/plain.linklog")"
if [ -e "$WORK/plain/service-aarch64-none.img" ]; then
    say_fail "placement: a payload that never references the service surface got an image"
else
    say_ok "placement: plain payload has no service image beside it"
fi

mv "$SROOT/lib/service-aarch64-none.img" "$WORK/image.held"
if "$CC" "$TD/svc.c" "$SROOT/lib/libtinycplat.a" \
        -Wl,-Ttext=0x40100000 -o "$WORK/plain/svc-nolink.bin" \
        2>"$WORK/nolink.linklog"; then
    say_fail "placement: service payload linked with the image absent"
elif grep -q "service-aarch64-none.img" "$WORK/nolink.linklog"; then
    say_ok "placement: link fails naming the missing service image"
else
    say_fail "placement: link failed without naming the image: $(cat "$WORK/nolink.linklog")"
fi
mv "$WORK/image.held" "$SROOT/lib/service-aarch64-none.img"

# ----------------------------------------------------------------
# stub and fixtures
# ----------------------------------------------------------------

aarch64-linux-gnu-as -o "$WORK/svc-stub.o" \
        "$TD/stubs/aarch64-svc-stub.S" \
    && aarch64-linux-gnu-ld -Ttext 0x40080000 \
         -o "$WORK/svc-stub.elf" "$WORK/svc-stub.o" \
    && aarch64-linux-gnu-objcopy -O binary \
         "$WORK/svc-stub.elf" "$WORK/svc-stub.bin" \
    || say_fail "svc stub build"

python3 "$TD/gen_fixtures.py" "$WORK/fx" \
    || say_fail "fixture build"
[ $FAIL -eq 0 ] && say_ok "stub and fixtures built"

# ----------------------------------------------------------------
# runs
# ----------------------------------------------------------------

if [ $FAIL -eq 0 ]; then
    python3 "$TD/drive.py" stdio "$WORK" \
        "$SROOT/lib/service-aarch64-none.img" || FAIL=1
    python3 "$TD/drive.py" svc "$WORK" \
        "$SROOT/lib/service-aarch64-none.img" || FAIL=1
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "svc: ALL PASS"
else
    echo "svc: FAILURES (see above)"
fi
exit $FAIL
