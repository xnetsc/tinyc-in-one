#!/bin/bash
# run_fwenv_single.sh - the firmware-environment construction
# acceptance in the SINGLE-machine shape (round 184).
#
# One QEMU instance.  The constructor stub owns EL3 on CPU0
# and releases the service Linux onto CPU1 of the same
# machine through the pen, dropped to EL2 the way the pen
# drops it; the service kernel reads TF-A / RMM / payload
# from its own storage and serves the bytes over the
# channel window (a reserved DRAM range its DTB leaves
# outside the memory it manages); the constructor fetches
# them, constructs the firmware environment with one call,
# and enters TF-A on the same machine.  The realm is
# created, run and torn down, and its measurement must be
# byte-identical to the round-178 reference chain.
#
# Why round 178's bench could not do this, and what fixed
# it (both causes are on this side, in the stub / the bench
# assets; the service kernel and the library are untouched):
#
#   1. GIC grouping is secure-world state.  With GICv3
#      security extensions on (GICD_CTLR.DS clear), a
#      non-secure write to IGROUPR is dropped and the
#      non-secure ISENABLER writes are masked by the group
#      register, so a kernel dropped onto a reset GIC
#      cannot enable any interrupt: its timer line is
#      programmed, pends, and is never delivered.  A plain
#      -kernel boot never sees this because QEMU leaves
#      SCR_EL3.NS clear there and the kernel unknowingly
#      runs in the secure world.  Real EL3 firmware (TF-A's
#      GICv3 driver) assigns the interrupts to non-secure
#      Group 1 from EL3 before dropping; the constructor
#      stub now does the same (gic_setup_ns_groups).
#
#   2. The service DTB must describe the machine as it is
#      actually started.  A DTB dumped from a non-firmware
#      configuration describes a PL061 GPIO at 0x9030000
#      that a -bios boot never creates (the firmware
#      configuration builds an ACPI GED instead), and the
#      kernel's AMBA probe of it dies in a synchronous
#      external abort.  This script dumps the DTB from the
#      same -bios configuration it boots.
#
# The service DTB also splits the memory node so the
# kernel never manages the ranges the construction owns:
# the realm carve / handoff / pen / constructor home below
# 0x44000000, the payload area at 0x60000000..0x70000000,
# and the channel window at 0x7E000000.  The kernel image,
# its DTB and its initramfs all sit in the first managed
# bank.  A /psci node names the stub as the conduit: the
# stub fields the service kernel's PSCI calls (including
# the SYSTEM_OFF that parks the service CPU in EL3 before
# TF-A is entered).
#
# Boots:
#   S  - single-machine fetch construction (mode 2) and
#        the full evidence chain, RIM compared against the
#        round-178 reference literals.
#   SD - the same with an oversized RMM: the construction
#        must be refused in contract terms before TF-A is
#        entered.
#
# Assets (all under ~/workspace/envs, overridable): as in
# run_fwenv.sh.  A missing asset is a named UNVERIFIED,
# never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/fwenv-single-tests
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
# (run_fwenv.sh's staging, unchanged).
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
    f.write("/* generated by run_fwenv_single.sh from guest.bin */\n")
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
# TF-A with RME (the round-165 build): its raw bl31.bin is
# the TF-A component the construction receives as a
# parameter.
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
say_ok "TF-A: built"

# ----------------------------------------------------------------
# Service-Linux assets: server /init and the initramfs it
# serves the three components from.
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

# ----------------------------------------------------------------
# The service DTB: dumped from the same -bios configuration
# the boots use (see the header note), then edited - memory
# split around the construction's ranges, chosen with the
# boot arguments and this initramfs's end, and a /psci node
# naming the stub as the conduit.
# ----------------------------------------------------------------

timeout --signal=KILL 15 "$QEMU_RME" \
    -machine virt,secure=on,gic-version=3,virtualization=on,dumpdtb="$WORK/svc-raw.dtb" \
    -cpu max,x-rme=on -m 2048 -display none -no-reboot -smp 2 -S \
    -bios "$WORK/fwenvctor.bin" \
    -serial file:"$WORK/dumpdtb-serial.txt" \
    >"$WORK/dumpdtb.out" 2>&1
[ -f "$WORK/svc-raw.dtb" ] \
    || { say_fail "dumpdtb produced no DTB"; exit 1; }

make_svc_dtb() {
    # $1 = initramfs the DTB must describe, $2 = output dtb
    "$DTC" -I dtb -O dts -o "$WORK/svc-edit.dts" "$WORK/svc-raw.dtb" 2>/dev/null \
        || return 1
    python3 - "$WORK/svc-edit.dts" "$1" <<'EOF' || return 1
import re, sys

path, initrd = sys.argv[1], sys.argv[2]
src = open(path).read()
ird_end = 0x50000000 + len(open(initrd, "rb").read())

# Memory: two managed banks.  Reserved from the kernel:
# [0x40000000,0x44000000) realm carve + handoff + pen +
# constructor home/stack, [0x5F000000,0x70000000) payload
# area, [0x7E000000,...) the channel window.
pat = re.compile(r"reg = <0x0+ 0x40000000 0x0+ 0x80000000>;")
src, n = pat.subn(
    "reg = <0x00 0x44000000 0x00 0x1b000000"
    " 0x00 0x70000000 0x00 0x0e000000>;", src)
if n != 1:
    print("FAIL: memory node not found in dumped DTB")
    sys.exit(1)

# chosen: boot arguments + initrd extent for THIS cpio.
bootargs = ("bootargs = \"console=ttyAMA0 rdinit=/init "
            "nokaslr loglevel=7\";")
initrd_props = ("\t\tlinux,initrd-start = <0x00 0x50000000>;\n"
                "\t\tlinux,initrd-end = <0x00 0x%x>;" % ird_end)
m = re.search(r"\tchosen \{\n(.*?)\n\t\};", src, re.S)
if not m:
    print("FAIL: chosen node not found in dumped DTB")
    sys.exit(1)
inner = "\t\t" + bootargs + "\n" + initrd_props
src = src[:m.start(1)] + inner + src[m.end(1):]

# /psci: the stub is the conduit for the service kernel's
# PSCI calls.
if "arm,psci-1.0" not in src:
    node = ("\n\tpsci {\n"
            "\t\tcompatible = \"arm,psci-1.0\";\n"
            "\t\tmethod = \"smc\";\n"
            "\t};\n")
    idx = src.rstrip().rfind("};")
    src = src[:idx] + node + src[idx:]
open(path, "w").write(src)
EOF
    "$DTC" -I dts -O dtb -o "$2" "$WORK/svc-edit.dts" 2>/dev/null
}

make_svc_dtb "$WORK/initramfs.cpio" "$WORK/svc.dtb" \
    || { say_fail "service DTB build"; exit 1; }
say_ok "service DTB: dumped from the boot configuration and edited"

# Config blob the loader places for the constructor:
# { mode, sz[3] } - mode 2 = single-machine fetch.
python3 - "$WORK/cfg-single.bin" <<'EOF'
import struct, sys
open(sys.argv[1], "wb").write(struct.pack("<4Q", 2, 0, 0, 0))
EOF

QEMU_COMMON="-machine virt,secure=on,gic-version=3,virtualization=on
    -cpu max,x-rme=on -m 2048 -display none -semihosting -no-reboot"

run_single_boot() {
    # $1 = initramfs, $2 = dtb for it, $3 = ctor+service log,
    # $4 = timeout
    timeout --signal=KILL "$4" "$QEMU_RME" $QEMU_COMMON -smp 2 \
        -bios "$WORK/fwenvctor.bin" \
        -device loader,file="$SVC_IMAGE",addr=0x48000000 \
        -device loader,file="$1",addr=0x50000000 \
        -device loader,file="$2",addr=0x47000000 \
        -device loader,file="$WORK/cfg-single.bin",addr=0x41A0F000 \
        -serial file:"$3" \
        >"$3.qemu.out" 2>&1
    return 0
}

# ----------------------------------------------------------------
# Boot S: single-machine fetch construction, full sequence.
# One serial stream carries both CPUs: the constructor's
# prints and the service kernel's console are the same UART.
# ----------------------------------------------------------------

run_single_boot "$WORK/initramfs.cpio" "$WORK/svc.dtb" \
    "$WORK/logS.txt" 300
for m in "FWENV-BOOT mode=2" "FWENV-SVC-RELEASED" \
         "FWENV-CHAN-READY" "FWENVSVC-UP" "FWENVSVC-READY" \
         "FWENVSVC-BAR addr=2113929216" "FWENVSVC-DONE" \
         "FWENV-SVC-DONE" "BL31:" "Booting RMM" \
         "FWENVPAY-RMM-VERSION-LOWER 0x20000" \
         "FWENVPAY-REALM-RUN-OK" "FWENVPAY-TEARDOWN-OK" \
         "FWENVPAY-OK"; do
    grep -q "$m" "$WORK/logS.txt" \
        && say_ok "boot S: marker $m" \
        || say_fail "boot S: missing marker $m"
done

# ----------------------------------------------------------------
# Boot SD: an oversized RMM must be refused in contract
# terms, before TF-A is entered - same machine, same shape.
# ----------------------------------------------------------------

python3 -c "
import sys
data = open('$RMM_IMG','rb').read()
pad = 0x800000 + 0x1000 - len(data)
open('$WORK/rmm-big.img','wb').write(data + b'\0' * pad)"
make_initramfs "$WORK/initramfs-big.cpio" "$WORK/rmm-big.img" \
    || { say_fail "boot SD initramfs build"; exit 1; }
make_svc_dtb "$WORK/initramfs-big.cpio" "$WORK/svc-big.dtb" \
    || { say_fail "boot SD service DTB build"; exit 1; }
run_single_boot "$WORK/initramfs-big.cpio" "$WORK/svc-big.dtb" \
    "$WORK/logSD.txt" 300
grep -q "FWENV-FAIL" "$WORK/logSD.txt" \
    && say_ok "boot SD: oversized RMM refused" \
    || say_fail "boot SD: oversized RMM not refused"
grep -q "FWENV-DETAIL" "$WORK/logSD.txt" \
    && say_ok "boot SD: refusal carries the contract detail" \
    || say_fail "boot SD: no refusal detail"
grep -q "FWENVPAY-BOOT" "$WORK/logSD.txt" \
    && say_fail "boot SD: TF-A was entered despite the refusal" \
    || say_ok "boot SD: TF-A not entered"

# ----------------------------------------------------------------
# Equivalence: the fetched bytes hash to the host files
# (FNV-1a, machine-compared), and the realm measurement is
# the round-178 reference chain, byte for byte.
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
got = fetched(work + "/logS.txt")
for comp in range(3):
    want = (len(open(files[comp], "rb").read()), host_fnv[comp])
    if got.get(comp) != want:
        print("FAIL: boot S fetched comp=%d %r, host file is %r"
              % (comp, got.get(comp), want))
        ok = False
if ok:
    print("ok: boot S fetched bytes match the host files (FNV-1a)")

# The round-178 reference chain (boots A/B/C there agree on
# these literals; the single-machine shape must reproduce
# them exactly).
ref = [0x2fc0c848f5948f06, 0x5bfe9a9135d38f66,
       0xe8a5fb92f485eed0, 0xb28ee4ec7ff60c49, 0, 0, 0, 0]
r = rim(work + "/logS.txt")
if any(v is None for v in r):
    print("FAIL: boot S printed no complete measurement")
    ok = False
elif r == ref:
    print("ok: boot S realm measurement is the round-178 reference chain")
    print("    RIM[0..3] = " + " ".join("0x%016x" % v for v in r[:4]))
else:
    print("FAIL: boot S measurement differs from the reference: %r" % (r,))
    ok = False
sys.exit(0 if ok else 1)
EOF
[ $? -eq 0 ] || FAIL=1

[ $FAIL -eq 0 ] && echo "RUN-FWENV-SINGLE-PASS" || echo "RUN-FWENV-SINGLE-FAIL"
exit $FAIL
