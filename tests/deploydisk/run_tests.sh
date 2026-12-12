#!/bin/bash
# The deploy-disk peer proof (round 233): the peer seat's
# service channel, run whole on a deployment disk.
#
#   run_tests.sh <tinyc-tools-VERSION.tar.gz> <dists-dir>
#
# <dists-dir> is a directory holding the per-target dist
# trees (build/dist's layout), the same input
# tests/tools-package/run_consumers.sh takes; the image
# builder below is compiled with its x86_64-linux-gnu
# compiler, the payload with a test compiler built here
# from the in-tree TCC sources.
#
# The run, in order:
#
#   1. the tools package is verified (every member against
#      its manifest hash, every peer pair against its
#      image - packaging/tools_package.py's verify);
#   2. the payload (diskpeer.c) is linked against the
#      platform archive in its peer-seat form, with the
#      package's peer service image staged in the library
#      path under the name the link hook looks for;
#   3. a caller program in the deployment interface's
#      user shape (tests/cloudimg/image_case.c with
#      tests/deploy's stdio glue) is compiled against the
#      package's headers and the package's prebuilt
#      libtinycdeploy.a, and builds the disk: GPT, an ESP
#      carrying the package's stub, the payload, the
#      package's peer image and its plan, and a data
#      partition seeded with HELLO.TXT / DATA.BIN / SUB;
#   4. the image's layout is verified host-side from its
#      bytes alone (tests/cloudimg/verify_image.py);
#   5. a copy of the image boots under qemu-system-x86_64
#      (drive.py): the stub partitions the machine from
#      the plan, the service Linux comes up beside the
#      payload, the payload reads the seed and writes its
#      patterned file through the service channel to the
#      image's own data partition, and the driver checks
#      both transcripts and the written bytes on the disk;
#   6. the round-236 unit case: virtsvc.c, a payload whose
#      framework reference is the virtualization surface,
#      is compiled with the shipped x86_64-none dist
#      compiler; the compiler must place the peer pair
#      beside the output (the deployment unit), the disk
#      is built from exactly those placed files, and the
#      same boot runs: stub starts the service from the
#      plan, the payload's channel legs pass.
#
# The peer legs that need harness fixtures or a host peer
# (network, CPU migration, memory lending, the lifecycle
# legs) are tests/peer's; this suite is the file leg on
# the deploy-disk shape, the one shape no suite covered.
#
# A missing tool is a named failure, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/deploydisk
WORK=$ROOT/build/deploydisk-tests
STAGE=$WORK/stage
SROOT=$STAGE/x86_64
CC=$STAGE/tcc-x86_64-none
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

PKG_TAR=${1:-}
DISTS=${2:-}
if [ -z "$PKG_TAR" ] || [ -z "$DISTS" ]; then
    echo "usage: run_tests.sh <tinyc-tools-VERSION.tar.gz> <dists-dir>" >&2
    exit 2
fi
[ -f "$PKG_TAR" ] || { echo "FAIL: tools package $PKG_TAR missing"; exit 1; }
[ -d "$DISTS/x86_64-linux-gnu" ] \
    || { echo "FAIL: dists dir $DISTS holds no x86_64-linux-gnu tree"; exit 1; }
PKG_TAR=$(cd "$(dirname "$PKG_TAR")" && pwd)/$(basename "$PKG_TAR")
DISTS=$(cd "$DISTS" && pwd)

for t in python3 gcc ar dd; do
    command -v "$t" >/dev/null \
        || say_named "$t missing - suite not run here"
done
[ $FAIL -eq 0 ] || { echo "deploydisk: FAILURES (see above)"; exit 1; }

# ----------------------------------------------------------------
# 1. the package, verified, then unpacked
# ----------------------------------------------------------------

python3 "$ROOT/packaging/tools_package.py" verify "$PKG_TAR" \
    || say_fail "tools package verify"
[ $FAIL -eq 0 ] || { echo "deploydisk: FAILURES (see above)"; exit 1; }
rm -rf "$WORK"
mkdir -p "$WORK/pkg" "$STAGE" "$WORK/obj"
tar -xzf "$PKG_TAR" -C "$WORK/pkg"
PKG=$WORK/pkg
PEER_IMG=$PKG/assets/service-x86_64-peer-none.img
PEER_PLAN=$PKG/assets/peerplan-x86_64.bin
STUB=$PKG/assets/BOOTX64.EFI
for f in "$PEER_IMG" "$PEER_PLAN" "$STUB" \
         "$PKG/lib/x86_64-linux-gnu/libtinycdeploy.a"; do
    [ -f "$f" ] || say_fail "package member $f missing"
done
[ $FAIL -eq 0 ] && say_ok "package verified and unpacked"

# ----------------------------------------------------------------
# 2. staging: the x86_64 test sysroot, the platform archive
#    in its peer-seat form (tests/peer's staging, with the
#    package's peer image in the library path)
# ----------------------------------------------------------------

mkdir -p "$SROOT/lib" "$SROOT/include" "$SROOT/include-libc"
if [ ! -x "$CC" ]; then
    gcc -O2 -w -o "$CC" vendor-tinycc/tcc.c -Ivendor-tinycc \
        -DTCC_TARGET_X86_64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$SROOT\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread \
        || say_fail "x86_64: test compiler build"
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$SROOT/include/"
cp freestanding-include/*.h "$SROOT/include-libc/"
cp -r freestanding-include/sys "$SROOT/include-libc/"
(cd vendor-tinycc && make cross-x86_64-none >/dev/null 2>&1) \
    || say_fail "x86_64: libtcc1 build"
cp vendor-tinycc/x86_64-none-libtcc1.a "$SROOT/lib/libtcc1.a" \
    || say_fail "x86_64: libtcc1 stage"
"$CC" -c vendor-tinycc/lib/flatstart.c -o "$SROOT/lib/flatstart.o" \
    || say_fail "x86_64: flatstart build"
objs=""
for f in tinycplat tinycplat-x86_64 tinycplat-pci \
         tinycplat-display tinycplat-display-font \
         tinycplat-stdio tinycplat-stdio-fmt \
         tinycvirt tinycvirt-x86_64 tinycvirt-pt-x86_64 \
         tinycplat-heap tinycplat-wq \
         tinycvirt-svc tinycvirt-svc-peer-x86_64 \
         tinycsvc-peer-x86_64; do
    "$CC" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj/$f.o" \
        -Ivendor-tinycc/lib \
        || say_fail "x86_64: $f.c build"
    objs="$objs $WORK/obj/$f.o"
done
for f in tinycplat-x86_64-ops tinycplat-x86_64-vectors \
         tinycvirt-x86_64-ops tinycsvc-peer-x86_64-ops; do
    "$CC" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj/$f.o" \
        || say_fail "x86_64: $f.s build"
    objs="$objs $WORK/obj/$f.o"
done
ar rcs "$SROOT/lib/libtinycplat.a" $objs \
    || say_fail "x86_64: libtinycplat archive"
cp "$PEER_IMG" "$SROOT/lib/service-x86_64-peer-none.img" \
    || say_fail "x86_64: peer image stage"
cp "$PEER_PLAN" "$SROOT/lib/peerplan-x86_64.bin" \
    || say_fail "x86_64: peerplan stage"
[ $FAIL -eq 0 ] && say_ok "stage built (peer platform archive, packaged peer pair in the library path)"

"$CC" "$TD/diskpeer.c" \
    "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x100000 -o "$WORK/payload.bin" \
    2>"$WORK/payload.linklog" \
    || say_fail "payload link: $(cat "$WORK/payload.linklog")"
[ $FAIL -eq 0 ] && say_ok "payload linked"

# ----------------------------------------------------------------
# 3. the image, built through the packaged deployment
#    library by the caller program
# ----------------------------------------------------------------

TC_X64=$DISTS/x86_64-linux-gnu/bin/tinyc
"$TC_X64" -B"$DISTS/x86_64-linux-gnu/lib/tcc" \
    -I"$PKG/include" -I"$ROOT/tests/deploy" \
    "$ROOT/tests/cloudimg/image_case.c" \
    "$ROOT/tests/deploy/glue_stdio.c" \
    "$PKG/lib/x86_64-linux-gnu/libtinycdeploy.a" \
    -o "$WORK/build_image" \
    2>"$WORK/builder.buildlog" \
    || say_fail "image builder build: $(cat "$WORK/builder.buildlog")"

python3 - "$WORK" <<'EOF'
import os, sys
w = sys.argv[1]
hello = os.path.join(w, "HELLO.TXT")
with open(hello, "wb") as f:
    f.write(b"Hello, flat world!\nSecond line 12345\n")
os.utime(hello, (1700000000, 1700000000))
with open(os.path.join(w, "DATA.BIN"), "wb") as f:
    f.write(bytes((i * 7 + 3) & 0xFF for i in range(4096)))
EOF

rm -f "$WORK/disk.img"
"$WORK/build_image" "$WORK/disk.img" x86_64 "$STUB" \
    "$WORK/payload.bin" "$PEER_IMG" "$PEER_PLAN" \
    "HELLO.TXT=$WORK/HELLO.TXT" "DATA.BIN=$WORK/DATA.BIN" \
    "SUB=DIR" \
    >"$WORK/image.build.log" 2>&1 \
    || say_fail "image build: $(cat "$WORK/image.build.log")"
[ $FAIL -eq 0 ] && say_ok "image built: $(cat "$WORK/image.build.log")"

# ----------------------------------------------------------------
# 4. layout, from the image bytes alone
# ----------------------------------------------------------------

# verify_image.py (and drive.py's disk check) call mtools
# by name; put them on PATH from the places this sandbox
# keeps them when the system has none installed.
if ! command -v mtype >/dev/null; then
    for d in ${MTOOLS_DIR:-} \
             "$HOME/workspace/envs/host-tools/usr/bin" \
             "$HOME/workspace/envs/fixtools/bin"; do
        if [ -n "$d" ] && [ -x "$d/mtype" ]; then
            PATH="$d:$PATH"
            break
        fi
    done
fi
command -v mtype >/dev/null \
    || say_named "mtype missing - layout and disk checks not run here"

python3 "$ROOT/tests/cloudimg/verify_image.py" "$WORK/disk.img" \
    "$STUB" "$WORK/payload.bin" "$PEER_IMG" "$PEER_PLAN" \
    "BOOTX64.EFI" \
    || say_fail "image layout verification"
[ $FAIL -eq 0 ] && say_ok "image layout verified"

# ----------------------------------------------------------------
# 5. the boot: stub partition, service up, payload file leg
# ----------------------------------------------------------------

if [ $FAIL -eq 0 ]; then
    cp "$WORK/disk.img" "$WORK/disk-boot.img"
    python3 "$TD/drive.py" "$WORK" "$WORK/disk-boot.img" \
        diskpeer || FAIL=1
fi

# ----------------------------------------------------------------
# 6. the round-236 unit case: a virtualization-surface
#    payload compiled by the shipped dist compiler forms
#    its deployment unit (program + peer pair) by the
#    compiler's own placement, and boots whole
# ----------------------------------------------------------------

if [ $FAIL -eq 0 ]; then
    TC_NONE=$DISTS/x86_64-none/bin/tinyc
    DISTLIB=$DISTS/x86_64-none/lib/tcc
    UNIT=$WORK/unit
    mkdir -p "$UNIT"
    [ -x "$TC_NONE" ] \
        || say_fail "virtsvc: dist compiler $TC_NONE missing"
    for f in service-x86_64-peer-none.img peerplan-x86_64.bin; do
        [ -f "$DISTLIB/$f" ] \
            || say_fail "virtsvc: dist library path holds no $f - the dist was staged without the peer pair (service-image/stage-images.sh)"
    done
    if [ $FAIL -eq 0 ]; then
        (cd "$UNIT" && "$TC_NONE" -B"$DISTLIB" \
            "$TD/virtsvc.c" -Wl,-Ttext=0x100000 \
            -o "$UNIT/payload.bin") \
            >"$WORK/virtsvc.build.log" 2>&1 \
            || say_fail "virtsvc: dist compile: $(cat "$WORK/virtsvc.build.log")"
    fi
    if [ $FAIL -eq 0 ]; then
        for f in service-x86_64-peer-none.img peerplan-x86_64.bin; do
            [ -f "$UNIT/$f" ] \
                || say_fail "virtsvc: compiler placed no $f beside the output - the deployment unit is not formed"
            cmp -s "$UNIT/$f" "$DISTLIB/$f" \
                || say_fail "virtsvc: placed $f differs from the dist library copy"
        done
        [ $FAIL -eq 0 ] && say_ok "virtsvc: deployment unit formed beside the output (peer pair, byte-identical to the dist copies)"
    fi
    if [ $FAIL -eq 0 ]; then
        rm -f "$WORK/disk2.img"
        "$WORK/build_image" "$WORK/disk2.img" x86_64 "$STUB" \
            "$UNIT/payload.bin" \
            "$UNIT/service-x86_64-peer-none.img" \
            "$UNIT/peerplan-x86_64.bin" \
            "HELLO.TXT=$WORK/HELLO.TXT" "DATA.BIN=$WORK/DATA.BIN" \
            "SUB=DIR" \
            >"$WORK/image2.build.log" 2>&1 \
            || say_fail "virtsvc: image build: $(cat "$WORK/image2.build.log")"
    fi
    if [ $FAIL -eq 0 ]; then
        python3 "$ROOT/tests/cloudimg/verify_image.py" \
            "$WORK/disk2.img" "$STUB" "$UNIT/payload.bin" \
            "$UNIT/service-x86_64-peer-none.img" \
            "$UNIT/peerplan-x86_64.bin" "BOOTX64.EFI" \
            || say_fail "virtsvc: image layout verification"
        [ $FAIL -eq 0 ] && say_ok "virtsvc: image layout verified"
    fi
    if [ $FAIL -eq 0 ]; then
        cp "$WORK/disk2.img" "$WORK/disk2-boot.img"
        python3 "$TD/drive.py" "$WORK" "$WORK/disk2-boot.img" \
            virtsvc || FAIL=1
    fi
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "deploydisk: ALL PASS"
else
    echo "deploydisk: FAILURES (see above)"
fi
exit $FAIL
