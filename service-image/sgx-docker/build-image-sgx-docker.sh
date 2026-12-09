#!/usr/bin/env bash
# build-image-sgx-docker.sh [acceptance]
#
# Build the x86_64 service image with the SGX + Docker
# capability rows: the kernel (the base svc.fragment +
# svc-x86_64-sgx.fragment + svc-docker.fragment), the
# extended init (sgx-docker/init.c), the base image's svcd,
# the architecture's assistants (sevcd, tdxcd) and the
# channel module from this tree's service-image/src, and
# the userland overlay from assemble-rootfs.sh, packed in
# the base image format.
#
# Environment:
#   SVC154   tree holding service-image/src sources
#            (default: this tree)
#   KBUILD   kernel build dir with the merged config
#            default ~/workspace/envs/linux-svc/build-x86_64-r189
#   OUT      output dir, default ~/workspace/envs/linux-svc/out-r189
# With the argument "acceptance", the image additionally
# carries /acceptance, /bin/busybox and /fixture.tar (the
# Gramine test container) - acceptance images are test
# devices, never the shipping image.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
SVC154="${SVC154:-$ROOT}"
LINUX_SRC="${LINUX_SRC:-$HOME/workspace/envs/linux-svc/linux-6.6.58}"
KBUILD="${KBUILD:-$HOME/workspace/envs/linux-svc/build-x86_64-r189}"
OUT="${OUT:-$HOME/workspace/envs/linux-svc/out-r189}"
MODE="${1:-shipping}"
UCC=x86_64-linux-gnu-gcc

for s in X86_SGX OVERLAY_FS CGROUPS MEMCG USER_NS BRIDGE \
         VETH NF_NAT SECCOMP_FILTER BINFMT_SCRIPT FUTEX \
         FUTEX_PI KALLSYMS PROC_FS EPOLL SHMEM TMPFS UNIX FILE_LOCKING NF_TABLES NFT_CT NFT_NAT NFT_COMPAT; do
    grep -q "^CONFIG_$s=y" "$KBUILD/.config" || {
        echo "FAIL: CONFIG_$s not =y in $KBUILD/.config"; exit 1; }
done

mkdir -p "$OUT/rootfs" "$OUT/work"
R="$OUT/rootfs"
rm -rf "$R"; mkdir -p "$R"

# base image files: extended init, svcd, channel module
cp "$SVC154/service-image/src/svc-sys.h" "$OUT/work/"
cp "$HERE/init.c" "$OUT/work/"
# -mno-sse: the raw-syscall entry does not give main an
# ABI-aligned stack; without it the compiler's aligned SSE
# spills (movaps) fault in the supervisor loop.
"$UCC" -nostdlib -ffreestanding -static -O2 -mno-sse \
    -I"$ROOT/freestanding-include" \
    -o "$R/init" "$OUT/work/init.c"
"$UCC" -nostdlib -ffreestanding -static -O2 \
    -I"$SVC154/freestanding-include" \
    -o "$R/svcd" "$SVC154/service-image/src/svcd.c"
"$UCC" -nostdlib -ffreestanding -static -O2 \
    -I"$SVC154/freestanding-include" \
    -o "$R/sevcd" "$SVC154/service-image/src/sevcd.c" \
    "$SVC154/service-image/src/sevcd-core.c" \
    "$SVC154/vendor-tinycc/lib/tinycsnp-ld.c" \
    "$SVC154/vendor-tinycc/lib/tinycsha384.c"
"$UCC" -nostdlib -ffreestanding -static -O2 \
    -I"$SVC154/freestanding-include" \
    -o "$R/tdxcd" "$SVC154/service-image/src/tdxcd.c" \
    "$SVC154/service-image/src/tdxcd-core.c"
cp -rd "$SVC154/service-image/src" "$OUT/work/src"
rm -f "$OUT/work/src"/*.o "$OUT/work/src"/*.ko \
      "$OUT/work/src"/*.mod "$OUT/work/src"/*.mod.c \
      "$OUT/work/src"/Module.symvers "$OUT/work/src"/modules.order
# the module Makefile includes via $(src)/../../freestanding-include;
# from the copied location that resolves two levels above $OUT
ln -sfn "$SVC154/freestanding-include" \
        "$OUT/freestanding-include"
make -C "$LINUX_SRC" O="$KBUILD" ARCH=x86 \
     M="$OUT/work/src" modules >/dev/null
cp "$OUT/work/src/tinycsvc.ko" "$R/"

# the SGX + Docker overlay
bash "$HERE/assemble-rootfs.sh" "$R"

if [ "$MODE" = acceptance ]; then
    FIXROOT="${FIXROOT:-$HOME/workspace/envs/sgx-docker/fixture-rootfs}"
    [ -d "$FIXROOT" ] || bash "$ROOT/tests/sgx-docker/build-fixture.sh" "$FIXROOT"
    mkdir -p "$R/bin"
    BB="$(command -v busybox || true)"
    [ -n "$BB" ] || BB="$FIXROOT/bin/busybox"
    cp "$BB" "$R/bin/busybox"
    ln -sf busybox "$R/bin/sh"
    cp "$ROOT/tests/sgx-docker/acceptance.sh" "$R/acceptance"
    chmod +x "$R/acceptance"
    tar -cf "$R/fixture.tar" -C "$FIXROOT" .
fi

# initramfs
LIST="$OUT/list"
{
    echo "dir /dev 755 0 0"
    echo "nod /dev/console 600 0 0 c 5 1"
    echo "nod /dev/null 666 0 0 c 1 3"
    (cd "$R" && find . -mindepth 1 | while read -r p; do
        rel="${p#./}"
        if [ -L "$R/$rel" ]; then
            echo "slink /$rel $(readlink "$R/$rel") 777 0 0"
        elif [ -d "$R/$rel" ]; then
            echo "dir /$rel 755 0 0"
        elif [ -f "$R/$rel" ]; then
            mode=644; [ -x "$R/$rel" ] && mode=755
            echo "file /$rel $R/$rel $mode 0 0"
        fi
    done)
} > "$LIST"
"$KBUILD/usr/gen_init_cpio" "$LIST" > "$OUT/initrd-x86_64.cpio"
gzip -9 -c "$OUT/initrd-x86_64.cpio" > "$OUT/initrd-x86_64.cpio.gz"
cp "$KBUILD/arch/x86/boot/bzImage" "$OUT/bzImage-x86_64"

python3 - "$OUT/bzImage-x86_64" "$OUT/initrd-x86_64.cpio.gz" \
        "$OUT/service-x86_64-none.img" <<'PYEOF'
import struct, sys
kpath, ipath, out = sys.argv[1:4]
kernel = open(kpath, "rb").read()
initrd = open(ipath, "rb").read()
def align(n): return (n + 4095) & ~4095
hdr = 4096
koff = hdr
ioff = koff + align(len(kernel))
total = ioff + align(len(initrd))
img = bytearray(total)
struct.pack_into("<IIQQQQQQ", img, 0, 0x49565354, 1, koff,
                 len(kernel), ioff, len(initrd), 0, 0)
img[koff:koff+len(kernel)] = kernel
img[ioff:ioff+len(initrd)] = initrd
open(out, "wb").write(img)
print(f"service-x86_64-none.img: total {len(img)} bytes "
      f"(kernel {len(kernel)}, initrd {len(initrd)})")
PYEOF
