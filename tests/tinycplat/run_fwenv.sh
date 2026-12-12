#!/bin/bash
# Round 178: the CCA firmware-environment construction face.
#
# Proves the library face in tinycplat-fwenv.h constructs a
# working CCA firmware environment from parameters alone,
# on an RME-capable QEMU:
#
#   boot A  the round-165 hand-assembled chain (TF-A FIP
#           with the RMM and the payload baked in), running
#           the client payload fwenvpay.c - the reference.
#   boot B  the construction path with the service-Linux
#           byte source: a constructor image in the chain's
#           first seat releases a service Linux onto the
#           second CPU; the Linux owns the firmware files
#           and serves their bytes over the shared window;
#           the constructor hands source + zeroed options

#           to tinycplat_fwenv_build() and TF-A is

#           entered.  The same payload then runs.
#   boot C  the same construction with memory-resident
#           components (loader-staged), no service Linux.
#   boot D  boot B with an oversized RMM component: the
#           construction must refuse it, in contract terms,
#           before any byte is read.
#
# The verdict is equivalence: the realm measurement the
# payload prints must be identical across A, B and C, and
# the bytes boot B fetched must hash (FNV-1a) to the host
# files' hashes.
#
# Assets (all under ~/workspace/envs, overridable): as in
# run_cca_realm.sh, plus the service-Linux build tree
# (linux-svc/build-aarch64, CONFIG_DEVMEM=y) whose kernel
# runs the file server.  A missing asset is a named
# UNVERIFIED, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/fwenv-tests
STAGE=$WORK/stage
FAIL=0

ENVS=${TINYC_ENVS:-$HOME/workspace/envs}
QEMU_RME=${QEMU_RME:-$ENVS/qemu-src-11.1.4/build-rme/qemu-system-aarch64}
TFA_DIR=${TFA_DIR:-$ENVS/trusted-firmware-a}
RMM_DIR=${RMM_DIR:-$ENVS/tf-rmm}
RMM_IMG=${RMM_IMG:-$RMM_DIR/build-qemu/Release/rmm.img}
ARM_GNU=${ARM_GNU:-$ENVS/arm-gnu-toolchain/bin}
DTC=${DTC:-$ENVS/dtc/usr/bin/dtc}
SVC_BUILD=${SVC_BUILD:-$ENVS/linux-svc/build-aarch64}
SVC_IMAGE=$SVC_BUILD/arch/arm64/boot/Image

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

for a in "$QEMU_RME" "$RMM_IMG" "$TFA_DIR/Makefile" \
         "$ARM_GNU/aarch64-none-elf-gcc" "$DTC" "$SVC_IMAGE"; do
    [ -e "$a" ] || say_named "missing asset: $a"
done
grep -q "^CONFIG_DEVMEM=y" "$SVC_BUILD/.config" 2>/dev/null \
    || say_named "service kernel lacks CONFIG_DEVMEM=y"
[ $FAIL -eq 0 ] || exit 1

mkdir -p "$WORK" "$STAGE"
rm -f "$WORK"/*.log

# ----------------------------------------------------------------
# Stage the aarch64 test compiler and the platform archive
# (run_cca_realm.sh's staging, with the fwenv face added).
# ----------------------------------------------------------------

build_stage_aarch64() {
    local sroot=$STAGE/aarch64
    local cc=$STAGE/tcc-aarch64-none
    mkdir -p "$sroot/lib" "$sroot/include" "$sroot/include-libc" \
             "$WORK/obj-aarch64"
    if [ ! -f vendor-tinycc/config.h ]; then
        (cd vendor-tinycc && ./configure >/dev/null 2>&1) \
            || return 1
    fi
    if [ ! -f vendor-tinycc/tccdefs_.h ]; then
        (cd vendor-tinycc && make tccdefs_.h >/dev/null 2>&1) \
            || return 1
    fi
    if [ ! -x "$cc" ]; then
        gcc -O2 -w -o "$cc" vendor-tinycc/tcc.c -Ivendor-tinycc \
            -DTCC_TARGET_ARM64 -DTARGETOS_NONE=1 \
            -DCONFIG_SYSROOT="\"$sroot\"" \
            -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
            -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
            -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
            -ldl -lm -lpthread || return 1
    fi
    cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h \
        "$sroot/include/"
    cp freestanding-include/*.h "$sroot/include-libc/"
    (cd vendor-tinycc && make cross-arm64-none >/dev/null 2>&1) \
        || return 1
    cp vendor-tinycc/arm64-none-libtcc1.a "$sroot/lib/libtcc1.a" \
        || return 1
    local objs="" f
    for f in tinycplat tinycplat-aarch64 tinycvirt tinycvirt-aarch64; do
        "$cc" -c "vendor-tinycc/lib/$f.c" \
            -o "$WORK/obj-aarch64/$f.o" -Ivendor-tinycc/lib \
            || return 1
        objs="$objs $WORK/obj-aarch64/$f.o"
    done
    for f in tinycplat-aarch64-ops tinycplat-aarch64-vectors \
             tinycvirt-aarch64-ops tinycvirt-aarch64-vectors \
             tinycsec-aarch64-ops tinycplat-fwenv-aarch64-ops; do
        "$cc" -c "vendor-tinycc/lib/$f.s" \
            -o "$WORK/obj-aarch64/$f.o" || return 1
        objs="$objs $WORK/obj-aarch64/$f.o"
    done
    for f in tinycsec-aarch64 tinycsecfw-aarch64 \
             tinycplat-fwenv-aarch64; do
        "$cc" -c "vendor-tinycc/lib/$f.c" \
            -o "$WORK/obj-aarch64/$f.o" -Ivendor-tinycc/lib \
            || return 1
        objs="$objs $WORK/obj-aarch64/$f.o"
    done
    ar rcs "$sroot/lib/libtinycplat.a" $objs || return 1
    # The deployment-unit gate: payloads that reference the
    # service surface link only with the target's service
    # pair in a library path (they are placed beside the
    # output).  Build the tree's real peer pair from source
    # and stage it with the archive.
    SVC_OUT="$WORK/svcimg" \
        bash service-image/build-peer-image.sh >/dev/null 2>&1 \
        || return 1
    cp "$WORK/svcimg/service-aarch64-peer-none.img" "$sroot/lib/" \
        || return 1
    cp "$WORK/svcimg/peerplan.bin" "$sroot/lib/peerplan-aarch64.bin" \
        || return 1
    return 0
}

build_stage_aarch64 \
    && say_ok "aarch64: stage built" \
    || { say_fail "aarch64: stage build"; exit 1; }

CC=$STAGE/tcc-aarch64-none
# A private TF-A output base: the envs build tree is shared
# with other rounds, and its incremental LTO state is not
# this script's to disturb (or be disturbed by).
TFA_OUT=$WORK/tfa-out/qemu/release

# ----------------------------------------------------------------
# The realm guest (the round-170 measurement guest), the
# client payload, and the constructor.
# ----------------------------------------------------------------

"$CC" -c "$TD/realmpay-entry.s" -o "$WORK/guest-entry.o" \
    || { say_fail "guest entry assemble"; exit 1; }
"$CC" -c "$TD/ccarealm-entry.s" -o "$WORK/ccarealm-entry.o" \
    || { say_fail "ccarealm entry assemble"; exit 1; }
"$CC" -nostdlib "$WORK/guest-entry.o" "$TD/cceasypay.c" \
    -ltcc1 -Wl,-Ttext=0 -o "$WORK/guest.bin" \
    2>"$WORK/guest.linklog" \
    || { say_fail "guest link: $(cat "$WORK/guest.linklog")"; exit 1; }
SZ=$(stat -c %s "$WORK/guest.bin")
[ "$SZ" -le 16384 ] \
    || { say_fail "guest image $SZ bytes exceeds four granules"; exit 1; }
truncate -s 16384 "$WORK/guest.bin"
say_ok "guest: image built ($SZ bytes, padded to 16384)"

python3 - "$WORK/guest.bin" "$WORK/cceasy-image.h" <<'EOF'
import sys
data = open(sys.argv[1], 'rb').read()
with open(sys.argv[2], 'w') as f:
    f.write("/* generated by run_fwenv.sh from guest.bin */\n")
    f.write("static const unsigned char realm_image[] = {\n")
    for i in range(0, len(data), 12):
        f.write("    " + ",".join(str(b) for b in data[i:i+12]) + ",\n")
    f.write("};\n")
    f.write("static const unsigned long realm_image_size = %d;\n"
            % len(data))
EOF

"$CC" -nostdlib "$WORK/ccarealm-entry.o" "$TD/fwenvpay.c" \
    -I"$WORK" \
    -ltinycplat -ltcc1 -Wl,-Ttext=0x60000000 \
    -o "$WORK/fwenvpay.bin" 2>"$WORK/fwenvpay.linklog" \
    || { say_fail "fwenvpay link: $(cat "$WORK/fwenvpay.linklog")"; exit 1; }
say_ok "fwenvpay: client payload linked"

"$CC" -c "$TD/fwenvctor-entry.s" -o "$WORK/fwenvctor-entry.o" \
    || { say_fail "fwenvctor entry assemble"; exit 1; }
"$CC" -nostdlib "$WORK/fwenvctor-entry.o" "$TD/fwenvctor.c" \
    -ltinycplat -ltcc1 -Wl,-Ttext=0x42000000 \
    -o "$WORK/fwenvctor.bin" 2>"$WORK/fwenvctor.linklog" \
    || { say_fail "fwenvctor link: $(cat "$WORK/fwenvctor.linklog")"; exit 1; }
SZ=$(stat -c %s "$WORK/fwenvctor.bin")
[ "$SZ" -le 1048576 ] \
    || { say_fail "fwenvctor image $SZ bytes exceeds the 1 MiB copy window"; exit 1; }
say_ok "fwenvctor: constructor linked ($SZ bytes)"

# ----------------------------------------------------------------
# TF-A with RME (the round-165 build): the FIP is boot A's
# chain, and its raw bl31.bin is the TF-A component the
# construction boots receive as a parameter.
# ----------------------------------------------------------------

export PATH=$ARM_GNU:$PATH
export TMPDIR=${TMPDIR:-$ENVS/qemu-tmp}
mkdir -p "$TMPDIR"
make -C "$TFA_DIR" PLAT=qemu ENABLE_RME=1 \
    BUILD_BASE="$WORK/tfa-out" \
    QEMU_USE_GIC_DRIVER=QEMU_GICV3 \
    RMM="$RMM_IMG" BL33="$WORK/fwenvpay.bin" \
    CROSS_COMPILE=aarch64-none-elf- all fip \
    >"$WORK/tfa-build.log" 2>&1 \
    || { say_fail "TF-A build (see $WORK/tfa-build.log)"; exit 1; }
[ -f "$TFA_OUT/bl31.bin" ] || { say_fail "no bl31.bin in TF-A output"; exit 1; }
dd if=/dev/zero of="$WORK/flash.bin" bs=1M count=4 2>/dev/null
dd if="$TFA_OUT/bl1.bin" of="$WORK/flash.bin" conv=notrunc 2>/dev/null
dd if="$TFA_OUT/fip.bin" of="$WORK/flash.bin" conv=notrunc bs=256K seek=1 2>/dev/null
say_ok "TF-A: reference flash assembled"

QEMU_COMMON="-machine virt,secure=on,gic-version=3,virtualization=on
    -cpu max,x-rme=on -m 2048 -display none -semihosting -no-reboot"

# ----------------------------------------------------------------
# Boot A: the hand-assembled reference chain.
# ----------------------------------------------------------------

timeout --signal=KILL 240 "$QEMU_RME" $QEMU_COMMON -smp 1 \
    -bios "$WORK/flash.bin" -serial file:"$WORK/logA.txt" \
    >"$WORK/qemuA.out" 2>&1
grep -q "FWENVPAY-OK" "$WORK/logA.txt" \
    && say_ok "boot A (reference FIP chain): payload completed" \
    || say_fail "boot A: payload did not complete"

# ----------------------------------------------------------------
# Service-Linux assets: server /init, initramfs, edited DTB.
# ----------------------------------------------------------------

"$ARM_GNU/aarch64-none-elf-gcc" -nostdlib -static -fno-builtin -O2 \
    -Wl,-e,_start -o "$WORK/init" "$TD/fwenvsvc.c" \
    2>"$WORK/svc-build.log" \
    || { say_fail "fwenvsvc build: $(cat "$WORK/svc-build.log")"; exit 1; }
say_ok "fwenvsvc: service /init built"

make_initramfs() {
    # $1 = output cpio, $2 = rmm file to serve
    python3 - "$1" "$WORK/init" "$TFA_OUT/bl31.bin" "$2" \
              "$WORK/fwenvpay.bin" <<'EOF'
import struct, sys

out, init, bl31, rmm, bl33 = sys.argv[1:6]

def entry(name, mode, data=b"", rmaj=0, rmin=0, ino=[1]):
    ino[0] += 1
    nb = name.encode() + b"\0"
    fields = [ino[0], mode, 0, 0, 1, 0, len(data), 0, 0,
              rmaj, rmin, len(nb), 0]
    hdr = "070701" + "".join("%08x" % f for f in fields)
    blob = hdr.encode() + nb
    blob += b"\0" * ((4 - len(blob) % 4) % 4)
    blob += data
    blob += b"\0" * ((4 - len(blob) % 4) % 4)
    return blob

blob = b""
blob += entry("dev", 0o40755)
blob += entry("sys", 0o40755)
blob += entry("fw", 0o40755)
blob += entry("init", 0o100755, open(init, "rb").read())
blob += entry("dev/console", 0o20666, b"", 5, 1)
blob += entry("dev/mem", 0o20666, b"", 1, 1)
blob += entry("dev/null", 0o20666, b"", 1, 3)
blob += entry("fw/bl31.bin", 0o100444, open(bl31, "rb").read())
blob += entry("fw/rmm.img", 0o100444, open(rmm, "rb").read())
blob += entry("fw/bl33.bin", 0o100444, open(bl33, "rb").read())
blob += entry("TRAILER!!!", 0)
blob += b"\0" * ((512 - len(blob) % 512) % 512)
open(out, "wb").write(blob)
EOF
}

make_initramfs "$WORK/initramfs.cpio" "$RMM_IMG" \
    || { say_fail "initramfs build"; exit 1; }
say_ok "initramfs: built"


# Config blobs the loader places for the constructor:
# { mode, sz[3] } - mode 0 = fetch, 1 = memory.
python3 - "$WORK/cfg-fetch.bin" "$WORK/cfg-mem.bin" \
          "$(stat -c %s "$TFA_OUT/bl31.bin")" \
          "$(stat -c %s "$RMM_IMG")" \
          "$(stat -c %s "$WORK/fwenvpay.bin")" <<'EOF'
import struct, sys
open(sys.argv[1], "wb").write(struct.pack("<4Q", 0, 0, 0, 0))
open(sys.argv[2], "wb").write(struct.pack(
    "<4Q", 1, int(sys.argv[3]), int(sys.argv[4]), int(sys.argv[5])))
EOF

# ----------------------------------------------------------------
# Boots B and D: construction with the service-Linux byte
# source.  The service Linux runs in its OWN QEMU instance
# (booted the ordinary -kernel way) and the constructor in
# another; the channel window is one ivshmem shared-memory
# device backed by a single file in both.  This two-machine
# shape is kept as the regression bench for the ivshmem
# window; the single-machine shape (the service kernel
# dropped to EL2 on a second CPU of the constructor's own
# machine) is the acceptance shape since round 184 and
# lives in run_fwenv_single.sh - its two blockers were on
# this side, not in QEMU or the kernel: interrupt grouping
# is secure-world state a dropped non-secure kernel cannot
# set for itself (the stub now assigns Group 1 from EL3,
# as TF-A does), and the service DTB has to be dumped from
# the -bios configuration actually booted.  The channel
# protocol is the same in both shapes.

# ----------------------------------------------------------------

run_fetch_boot() {
    # $1 = initramfs, $2 = shm file, $3 = ctor log,
    # $4 = service log, $5 = timeout for the ctor machine
    rm -f "$2"
    truncate -s 2097152 "$2"
    "$QEMU_RME" \
        -machine virt,secure=on,gic-version=3,virtualization=on \
        -cpu max,x-rme=on -m 2048 -display none -no-reboot -smp 1 \
        -kernel "$SVC_IMAGE" -initrd "$1" \
        -append "console=ttyAMA0 rdinit=/init nokaslr loglevel=7" \
        -object memory-backend-file,id=fwshm,mem-path="$2",size=2097152,share=on \
        -device ivshmem-plain,memdev=fwshm \
        -serial file:"$4" \
        >"$4.qemu.out" 2>&1 &
    local svc_pid=$!
    timeout --signal=KILL "$5" "$QEMU_RME" $QEMU_COMMON -smp 1 \
        -bios "$WORK/fwenvctor.bin" \
        -object memory-backend-file,id=fwshm,mem-path="$2",size=2097152,share=on \
        -device ivshmem-plain,memdev=fwshm \
        -device loader,file="$WORK/cfg-fetch.bin",addr=0x41A0F000 \
        -serial file:"$3" \
        >"$3.qemu.out" 2>&1
    kill "$svc_pid" 2>/dev/null
    wait "$svc_pid" 2>/dev/null
    return 0
}

run_fetch_boot "$WORK/initramfs.cpio" "$WORK/fwshm.bin" \
    "$WORK/logB.txt" "$WORK/logBsvc.txt" 300
for m in "FWENV-BOOT mode=0" "FWENV-CHAN-READY" \
         "FWENV-DISC-OK" "FWENV-SVC-DONE" "FWENVPAY-OK"; do
    grep -q "$m" "$WORK/logB.txt" \
        && say_ok "boot B: marker $m" \
        || say_fail "boot B: missing marker $m"
done
for m in "FWENVSVC-READY" "FWENVSVC-DONE"; do
    grep -q "$m" "$WORK/logBsvc.txt" \
        && say_ok "boot B: service marker $m" \
        || say_fail "boot B: missing service marker $m"
done



# ----------------------------------------------------------------
# Boot C: construction with memory-resident components.
# ----------------------------------------------------------------

timeout --signal=KILL 240 "$QEMU_RME" $QEMU_COMMON -smp 1 \
    -bios "$WORK/fwenvctor.bin" \
    -device loader,file="$TFA_OUT/bl31.bin",addr=0x70000000 \
    -device loader,file="$RMM_IMG",addr=0x71000000 \
    -device loader,file="$WORK/fwenvpay.bin",addr=0x72000000 \
    -device loader,file="$WORK/cfg-mem.bin",addr=0x41A0F000 \
    -serial file:"$WORK/logC.txt" \
    >"$WORK/qemuC.out" 2>&1

for m in "FWENV-BOOT mode=1" "FWENV-SOURCE memory" \
         "FWENV-DISC-OK" "FWENVPAY-OK"; do

    grep -q "$m" "$WORK/logC.txt" \
        && say_ok "boot C: marker $m" \
        || say_fail "boot C: missing marker $m"
done

# ----------------------------------------------------------------
# Boot D: an oversized RMM must be refused in contract
# terms, before TF-A is entered.
# ----------------------------------------------------------------

python3 -c "
import sys
data = open('$RMM_IMG','rb').read()
pad = 0x800000 + 0x1000 - len(data)
open('$WORK/rmm-big.img','wb').write(data + b'\0' * pad)"
make_initramfs "$WORK/initramfs-big.cpio" "$WORK/rmm-big.img" \
    || { say_fail "boot D initramfs build"; exit 1; }
run_fetch_boot "$WORK/initramfs-big.cpio" "$WORK/fwshm-big.bin" \
    "$WORK/logD.txt" "$WORK/logDsvc.txt" 300
grep -q "FWENV-FAIL" "$WORK/logD.txt" \
    && say_ok "boot D: oversized RMM refused" \
    || say_fail "boot D: oversized RMM not refused"
grep -q "FWENV-DETAIL" "$WORK/logD.txt" \
    && say_ok "boot D: refusal carries the contract detail" \
    || say_fail "boot D: no refusal detail"
grep -q "FWENVPAY-BOOT" "$WORK/logD.txt" \
    && say_fail "boot D: TF-A was entered despite the refusal" \
    || say_ok "boot D: TF-A not entered"

# ----------------------------------------------------------------
# Equivalence: fetched bytes hash to the host files, and
# the realm measurement is identical across A, B and C.
# ----------------------------------------------------------------

python3 - "$WORK" "$TFA_OUT/bl31.bin" "$RMM_IMG" \
          "$WORK/fwenvpay.bin" <<'EOF'
import re, sys

work = sys.argv[1]
files = sys.argv[2:5]

def fnv(data):
    h = 2166136261
    for b in data:
        h ^= b
        h = (h * 16777619) & 0xFFFFFFFF
    return h

host_fnv = [fnv(open(f, "rb").read()) for f in files]

def rim(path):
    txt = open(path, errors="replace").read()
    vals = {}
    for m in re.finditer(r"FWENV rim\[(\d)\]=0x([0-9a-fA-F]+)", txt):
        vals[int(m.group(1))] = int(m.group(2), 16)
    return [vals.get(i) for i in range(8)]

def fetched(path):
    txt = open(path, errors="replace").read()
    got = {}
    for m in re.finditer(
            r"FWENV-FETCHED comp=(\d+) bytes=(\d+) fnv=0x([0-9a-fA-F]+)",
            txt):
        got[int(m.group(1))] = (int(m.group(2)), int(m.group(3), 16))
    return got

ok = True
got = fetched(work + "/logB.txt")
for comp in range(3):
    want = (len(open(files[comp], "rb").read()), host_fnv[comp])
    if got.get(comp) != want:
        print("FAIL: boot B fetched comp=%d %r, host file is %r"
              % (comp, got.get(comp), want))
        ok = False
if ok:
    print("ok: boot B fetched bytes match the host files (FNV-1a)")

ra, rb, rc = (rim(work + "/logA.txt"), rim(work + "/logB.txt"),
              rim(work + "/logC.txt"))
for name, r in (("A", ra), ("B", rb), ("C", rc)):
    if any(v is None for v in r):
        print("FAIL: boot %s printed no complete measurement" % name)
        ok = False
if ra == rb == rc and ra[0]:
    print("ok: realm measurement identical across boots A, B, C")
    print("    RIM[0..3] = " + " ".join("0x%016x" % v for v in ra[:4]))
else:
    print("FAIL: measurements differ: A=%r B=%r C=%r" % (ra, rb, rc))
    ok = False
sys.exit(0 if ok else 1)
EOF
[ $? -eq 0 ] || FAIL=1

[ $FAIL -eq 0 ] && echo "RUN-FWENV-PASS" || echo "RUN-FWENV-FAIL"
exit $FAIL
