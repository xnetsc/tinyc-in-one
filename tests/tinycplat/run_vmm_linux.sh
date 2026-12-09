#!/bin/bash
# Round 153 acceptance run: the minimal VMM (tests/tinycplat/
# vmm.c, written against the public tinycvirt surface) boots
# a real arm64 Linux kernel to userspace under qemu TCG.
#
# The guest assets (kernel Image, initramfs, device tree) are
# built by vmm-linux/build_guest.sh into the persistent asset
# directory (default ~/workspace/envs/linux-vmm) and placed
# in guest memory by qemu's generic loader, alongside the
# VMM payload itself:
#
#   0x40080000  the VMM boot stub (-kernel)
#   0x40100000  the VMM flat payload
#   0x41F00000  vmm.dtb
#   0x42000000  kernel Image
#   0x50000000  initramfs.cpio (not 0x48000000: that is
#               where qemu parks the DTB it generates for a
#               -kernel boot, and the two would overlap)
#
# The serial wire is a unix socket: harness.py connects,
# watches the boot chain, speaks the init line protocol
# (UNAME / ECHO) and finally asks for power-off (OFF), which
# the guest turns into PSCI SYSTEM_OFF; the VMM ends the run
# and the stub reports its exit code through semihosting.
#
# Exit status: 0 only when qemu reports the payload's 0 and
# the harness observed every stage.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/vmm-linux
STAGE=$WORK/stage
ASSETS=${VMM_LINUX_ASSETS:-$HOME/workspace/envs/linux-vmm}
SOCK=$WORK/serial.sock
LOG=$WORK/serial.log

fail() { echo "FAIL: $*"; exit 1; }

command -v qemu-system-aarch64 >/dev/null \
    || fail "qemu-system-aarch64 missing - the run is UNVERIFIED here"
command -v aarch64-linux-gnu-as >/dev/null \
    || fail "aarch64-linux-gnu binutils missing - the run is UNVERIFIED here"

for f in Image initramfs.cpio vmm.dtb; do
    [ -f "$ASSETS/$f" ] || bash "$TD/vmm-linux/build_guest.sh" \
        || fail "guest asset build"
    [ -f "$ASSETS/$f" ] || fail "guest asset $f missing after build"
done

# ---- stage the aarch64 test sysroot (run_tests.sh layout) ----
SROOT=$STAGE/aarch64
CC=$STAGE/tcc-aarch64-none
mkdir -p "$SROOT/lib" "$SROOT/include" "$SROOT/include-libc" "$WORK/obj"
# the test compiler's sources include two generated files
# (git-ignored, so a fresh checkout does not have them):
# config.h from configure, tccdefs_.h from the Makefile
if [ ! -f vendor-tinycc/config.h ]; then
    (cd vendor-tinycc && ./configure >/dev/null) \
        || fail "vendor-tinycc configure"
fi
if [ ! -f vendor-tinycc/tccdefs_.h ]; then
    make -C vendor-tinycc tccdefs_.h >/dev/null \
        || fail "vendor-tinycc tccdefs_.h"
fi
if [ ! -x "$CC" ]; then
    gcc -O2 -w -o "$CC" vendor-tinycc/tcc.c -Ivendor-tinycc \
        -DTCC_TARGET_ARM64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$SROOT\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread || fail "test compiler build"
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$SROOT/include/"
cp freestanding-include/*.h "$SROOT/include-libc/"
(cd vendor-tinycc && make cross-arm64-none >/dev/null 2>&1) \
    || fail "libtcc1 build"
cp vendor-tinycc/arm64-none-libtcc1.a "$SROOT/lib/libtcc1.a" \
    || fail "libtcc1 stage"
"$CC" -c vendor-tinycc/lib/flatstart.c -o "$SROOT/lib/flatstart.o" \
    || fail "flatstart build"
OBJS=""
for f in tinycplat tinycplat-aarch64 tinycvirt tinycvirt-aarch64; do
    "$CC" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj/$f.o" \
        -Ivendor-tinycc/lib || fail "$f.c build"
    OBJS="$OBJS $WORK/obj/$f.o"
done
for f in tinycvirt-aarch64-ops tinycvirt-aarch64-vectors \
         tinycplat-aarch64-vectors tinycplat-aarch64-ops; do
    "$CC" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj/$f.o" \
        || fail "$f.s build"
    OBJS="$OBJS $WORK/obj/$f.o"
done
ar rcs "$SROOT/lib/libtinycplat.a" $OBJS || fail "libtinycplat archive"

# ---- the VMM payload and its stub ----
"$CC" "$TD/vmm.c" -Wl,-Ttext=0x40100000 -o "$WORK/aarch64-vmm.bin" \
    2>"$WORK/vmm.linklog" || { cat "$WORK/vmm.linklog"; fail "vmm link"; }
aarch64-linux-gnu-as -o "$WORK/vmm-stub.o" "$TD/stubs/aarch64-vmm-stub.S" \
    && aarch64-linux-gnu-ld -Ttext 0x40080000 \
         -o "$WORK/vmm-stub.elf" "$WORK/vmm-stub.o" \
    && aarch64-linux-gnu-objcopy -O binary \
         "$WORK/vmm-stub.elf" "$WORK/vmm-stub.bin" \
    || fail "vmm stub build"

# ---- run ----
rm -f "$SOCK" "$LOG"
timeout 360 qemu-system-aarch64 \
    -machine virt,gic-version=2,virtualization=on \
    -cpu cortex-a57 -m 512 \
    -kernel "$WORK/vmm-stub.bin" \
    -device loader,file="$WORK/aarch64-vmm.bin",addr=0x40100000 \
    -device loader,file="$ASSETS/vmm.dtb",addr=0x41F00000 \
    -device loader,file="$ASSETS/Image",addr=0x42000000 \
    -device loader,file="$ASSETS/initramfs.cpio",addr=0x50000000 \
    -chardev socket,id=ser0,path="$SOCK",server=on,wait=on \
    -serial chardev:ser0 \
    -display none -semihosting -no-reboot &
QPID=$!
python3 "$TD/vmm-linux/harness.py" "$SOCK" "$LOG"
HRC=$?
wait $QPID
QRC=$?
if [ $HRC -ne 0 ]; then
    echo "FAIL: harness rc=$HRC qemu rc=$QRC; serial log tail:"
    tail -30 "$LOG" 2>/dev/null
    exit 1
fi
if [ $QRC -ne 0 ]; then
    echo "FAIL: qemu rc=$QRC (want the payload's 0); serial log tail:"
    tail -30 "$LOG" 2>/dev/null
    exit 1
fi
echo "ok: vmm-linux: guest booted to init, command leg answered, PSCI power-off; serial log at $LOG"
