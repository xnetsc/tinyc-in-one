#!/bin/bash
# Round 166 acceptance run: the riscv64 VMM payload
# (tests/tinycplat/vmmrv.c, written against the public
# tinycvirt surface) boots a real riscv64 Linux kernel to
# userspace under qemu TCG, behind the H extension. This is
# the riscv counterpart of run_vmm_linux.sh (round 153): the
# guest runs in VS/VU under our HS payload, which implements
# SBI (TIME via vstimecmp, IPI, RFENCE, HSM, SRST, legacy) and
# models the PLIC and the 16550 UART the guest device tree
# describes.
#
# The guest assets (kernel Image, initramfs, device tree) are
# built by vmm-linux-rv/build_guest.sh into the persistent
# asset directory (default ~/workspace/envs/linux-vmm-rv) and
# placed in guest memory by qemu's generic loader:
#
#   0x80000000  the M stub (-kernel, stubs/riscv64-vmm-stub.S)
#   0x80200000  the VMM flat payload (HS)
#   0x81000000  kernel Image (guest RAM base)
#   0x82000000  vmm.dtb
#   0x88000000  initramfs.cpio
#
# The serial wire is a unix socket: harness.py connects,
# watches the boot chain, speaks the init line protocol
# (UNAME / ECHO) and finally asks for power-off (OFF), which
# the guest turns into an SBI shutdown; the VMM ends the run
# and the stub reports its exit code through the test
# finisher.
#
# Exit status: 0 only when qemu reports the payload's 0 and
# the harness observed every stage.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/tinycplat
WORK=$ROOT/build/vmm-linux-rv
STAGE=$WORK/stage
ASSETS=${VMM_LINUX_RV_ASSETS:-$HOME/workspace/envs/linux-vmm-rv}
SOCK=$WORK/serial.sock
LOG=$WORK/serial.log

fail() { echo "FAIL: $*"; exit 1; }

command -v qemu-system-riscv64 >/dev/null \
    || fail "qemu-system-riscv64 missing - the run is UNVERIFIED here"
command -v riscv64-linux-gnu-as >/dev/null \
    || fail "riscv64-linux-gnu binutils missing - the run is UNVERIFIED here"

for f in Image initramfs.cpio vmm.dtb; do
    [ -f "$ASSETS/$f" ] || bash "$TD/vmm-linux-rv/build_guest.sh" \
        || fail "guest asset build"
    [ -f "$ASSETS/$f" ] || fail "guest asset $f missing after build"
done

# ---- stage the riscv64 test sysroot (run_tests.sh layout) ----
SROOT=$STAGE/riscv64
CC=$STAGE/tcc-riscv64-none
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
        -DTCC_TARGET_RISCV64 -DTARGETOS_NONE=1 \
        -DCONFIG_SYSROOT="\"$SROOT\"" \
        -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
        -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
        -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
        -ldl -lm -lpthread || fail "test compiler build"
fi
cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$SROOT/include/"
cp freestanding-include/*.h "$SROOT/include-libc/"
(cd vendor-tinycc && make cross-riscv64-none >/dev/null 2>&1) \
    || fail "libtcc1 build"
cp vendor-tinycc/riscv64-none-libtcc1.a "$SROOT/lib/libtcc1.a" \
    || fail "libtcc1 stage"
"$CC" -c vendor-tinycc/lib/flatstart.c -o "$SROOT/lib/flatstart.o" \
    || fail "flatstart build"
OBJS=""
for f in tinycplat tinycplat-riscv64 tinycvirt tinycvirt-riscv64; do
    "$CC" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj/$f.o" \
        -Ivendor-tinycc/lib || fail "$f.c build"
    OBJS="$OBJS $WORK/obj/$f.o"
done
for f in tinycvirt-riscv64-ops tinycvirt-riscv64-trap \
         tinycplat-riscv64-ops tinycplat-riscv64-trap; do
    "$CC" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj/$f.o" \
        || fail "$f.s build"
    OBJS="$OBJS $WORK/obj/$f.o"
done
ar rcs "$SROOT/lib/libtinycplat.a" $OBJS || fail "libtinycplat archive"

# ---- the VMM payload and its stub ----
"$CC" "$TD/vmmrv.c" "$TD/vmmrv-hlv.s" -Wl,-Ttext=0x80200000 \
    -o "$WORK/riscv64-vmm.bin" 2>"$WORK/vmm.linklog" \
    || { cat "$WORK/vmm.linklog"; fail "vmm link"; }
riscv64-linux-gnu-as -o "$WORK/vmm-stub.o" \
        "$TD/stubs/riscv64-vmm-stub.S" \
    && riscv64-linux-gnu-ld -Ttext 0x80000000 \
         -o "$WORK/vmm-stub.elf" "$WORK/vmm-stub.o" \
    && riscv64-linux-gnu-objcopy -O binary \
         "$WORK/vmm-stub.elf" "$WORK/vmm-stub.bin" \
    || fail "vmm stub build"

# ---- run ----
rm -f "$SOCK" "$LOG"
timeout 360 qemu-system-riscv64 \
    -machine virt -cpu rv64,h=true,sstc=true -m 512 \
    -bios none \
    -kernel "$WORK/vmm-stub.bin" \
    -device loader,file="$WORK/riscv64-vmm.bin",addr=0x80200000 \
    -device loader,file="$ASSETS/vmm.dtb",addr=0x82000000 \
    -device loader,file="$ASSETS/Image",addr=0x81000000 \
    -device loader,file="$ASSETS/initramfs.cpio",addr=0x88000000 \
    -chardev socket,id=ser0,path="$SOCK",server=on,wait=on \
    -serial chardev:ser0 \
    -display none -no-reboot &
QPID=$!
python3 "$TD/vmm-linux-rv/harness.py" "$SOCK" "$LOG"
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
echo "ok: vmm-linux-rv: guest booted to init, command leg answered, SBI power-off; serial log at $LOG"
