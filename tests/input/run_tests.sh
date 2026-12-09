#!/bin/bash
# Acceptance suite for the input basics surface of the
# platform library (tinycplat-input.h): for every
# architecture a bare flat program boots under qemu-system,
# brings up the display and the input surface, and is then
# driven through the surface's phases by tests/input/
# driver.py:
#
#   poll phase - the harness types a character stream with
#     a typo and a backspace correction (monitor sendkey on
#     x86_64 where the PS/2 keyboard is the front-end, raw
#     bytes into the serial line on the serial-backend
#     architectures); the payload drains it by polling,
#     traces every decoded key event on the serial console,
#     echoes the characters on the display and reports the
#     assembled line.
#   irq phase - the surface re-opened with interrupt
#     delivery; the payload never polls, so the second line
#     can only have arrived through the registered
#     interrupt handler.
#   caps phase - x86_64 only: Caps Lock toggling and an E0
#     navigation key through sendkey.
#
# The driver asserts the event traces and the line reports
# character for character, then takes a screendump and
# compares the payload's evidence rows pixel for pixel
# against the same strings rendered with the library font.
# "The bytes were injected" is not accepted anywhere: every
# phase is proven by what the guest decoded from them.
#
# Staging is the same layout as tests/display (which see):
# per-architecture test compilers stage libtinycplat.a
# (with the pci, display, font and input translation
# units), flatstart.o and libtcc1.a under <stage>/lib,
# headers under <stage>/include[-libc].
#
# The payload spins after INPUT-DONE; the script quits
# qemu through the monitor once the driver is done.  A
# failing payload prints INPUT-FAIL with a code, which the
# driver surfaces as its own failure.
#
# A missing qemu-system or cross assembler for an
# architecture is a named failure, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/input
PLAT=$ROOT/tests/tinycplat
WORK=$ROOT/build/input-tests
STAGE=$WORK/stage
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

# ----------------------------------------------------------------
# staging (mirrors tests/display/run_tests.sh, plus input TU)
# ----------------------------------------------------------------

build_stage() {
    local name=$1 tdef=$2 ct=$3
    shift 3
    local sroot=$STAGE/$name
    local cc=$STAGE/tcc-$name-none
    mkdir -p "$sroot/lib" "$sroot/include" "$sroot/include-libc" \
             "$WORK/obj-$name"
    if [ ! -x "$cc" ]; then
        gcc -O2 -w -o "$cc" vendor-tinycc/tcc.c -Ivendor-tinycc \
            $tdef -DTARGETOS_NONE=1 \
            -DCONFIG_SYSROOT="\"$sroot\"" \
            -DCONFIG_TCC_CRTPREFIX='"{R}/lib"' \
            -DCONFIG_TCC_LIBPATHS='"{R}/lib"' \
            -DCONFIG_TCC_SYSINCLUDEPATHS='"{R}/include:{R}/include-libc"' \
            -ldl -lm -lpthread \
            || { say_fail "$name: test compiler build"; return 1; }
    fi
    cp vendor-tinycc/include/*.h vendor-tinycc/tcclib.h "$sroot/include/"
    cp freestanding-include/*.h "$sroot/include-libc/"
    (cd vendor-tinycc && make "cross-$ct-none" >/dev/null 2>&1) \
        || { say_fail "$name: libtcc1 build"; return 1; }
    cp "vendor-tinycc/$ct-none-libtcc1.a" "$sroot/lib/libtcc1.a" \
        || { say_fail "$name: libtcc1 stage"; return 1; }
    "$cc" -c vendor-tinycc/lib/flatstart.c -o "$sroot/lib/flatstart.o" \
        || { say_fail "$name: flatstart build"; return 1; }
    local objs="" f
    for f in tinycplat "tinycplat-$name" tinycplat-pci \
             tinycplat-display tinycplat-display-font tinycplat-input; do
        "$cc" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj-$name/$f.o" \
            -Ivendor-tinycc/lib \
            || { say_fail "$name: $f.c build"; return 1; }
        objs="$objs $WORK/obj-$name/$f.o"
    done
    for f in "$@"; do
        "$cc" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj-$name/$f.o" \
            || { say_fail "$name: $f.s build"; return 1; }
        objs="$objs $WORK/obj-$name/$f.o"
    done
    ar rcs "$sroot/lib/libtinycplat.a" $objs \
        || { say_fail "$name: libtinycplat archive"; return 1; }
    say_ok "$name: stage built (libtinycplat.a with input TU)"
    return 0
}

link_payload() {
    local name=$1 base=$2
    "$STAGE/tcc-$name-none" "$TD/input.c" -Wl,-Ttext=$base \
        -o "$WORK/$name-input.bin" 2>"$WORK/$name-input.linklog"
}

# ----------------------------------------------------------------
# monitor plumbing (screendump is the driver's; quit is ours)
# ----------------------------------------------------------------

mon_cmd() {  # $1 socket, $2 command
    python3 - "$1" "$2" <<'PYEOF'
import socket, sys, time
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect(sys.argv[1])
s.settimeout(5)
try:
    s.recv(4096)
except Exception:
    pass
s.sendall((sys.argv[2] + "\n").encode())
time.sleep(0.3)
try:
    s.recv(4096)
except Exception:
    pass
s.close()
PYEOF
}

finish_run() {  # $1 arch, $2 monitor socket, $3 qemu pid, $4 driver log
    local name=$1 mon=$2 pid=$3 dlog=$4
    if grep -q "INPUT-DRIVER-OK $name" "$dlog"; then
        say_ok "$name: INPUT-OK (backend + poll + irq phases + screendump text verified)"
    else
        say_fail "$name: input run; driver log:"; sed 's/^/    /' "$dlog" 2>/dev/null | head -60
    fi
    mon_cmd "$mon" "quit" >/dev/null 2>&1 || true
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
}

drive() {  # $1 arch, $2 serial socket, $3 monitor socket, $4 ppm, $5 dlog
    timeout 1500 python3 "$TD/driver.py" --arch "$1" \
        --serial "$2" --monitor "$3" --ppm "$4" \
        --font "$ROOT/vendor-tinycc/lib/tinycplat-display-font.c" \
        --log "$WORK/$1-serial.log" >"$5" 2>&1
}

# ----------------------------------------------------------------
# x86_64: BIOS boot on q35, VGA + PS/2 keyboard
# ----------------------------------------------------------------

STAGE2_SECTORS=16
build_x86_image() {
    local payload=$1 img=$2
    as --32 --defsym STAGE2_SECTORS=$STAGE2_SECTORS \
        -o "$WORK/stage1.o" "$PLAT/stubs/x86-stage1.S" || return 1
    ld -m elf_i386 -Ttext 0x7C00 -o "$WORK/stage1.elf" "$WORK/stage1.o" \
        && objcopy -O binary "$WORK/stage1.elf" "$WORK/stage1.bin" || return 1
    [ "$(stat -c %s "$WORK/stage1.bin")" = 512 ] || return 1
    as --32 -o "$WORK/stage2.o" "$PLAT/stubs/x86-stage2.S" || return 1
    ld -m elf_i386 -Ttext 0x7E00 -o "$WORK/stage2.elf" "$WORK/stage2.o" \
        && objcopy -O binary "$WORK/stage2.elf" "$WORK/stage2.bin" || return 1
    local s2sz psec psz
    s2sz=$(stat -c %s "$WORK/stage2.bin")
    [ "$s2sz" -le $((STAGE2_SECTORS * 512)) ] || return 1
    psz=$(stat -c %s "$payload")
    psec=$(( (psz + 511) / 512 ))
    cp "$WORK/stage1.bin" "$img"
    dd if="$WORK/stage2.bin" of="$img" bs=512 seek=1 conv=notrunc 2>/dev/null
    dd if=/dev/zero of="$img" bs=512 seek=$((1 + STAGE2_SECTORS)) count=0 2>/dev/null
    dd if="$payload" of="$img" bs=512 seek=$((1 + STAGE2_SECTORS)) conv=notrunc 2>/dev/null
    python3 - "$img" "$psec" "$((1 + STAGE2_SECTORS))" "$psz" <<'EOF'
import struct, sys
img, psec, plba, psz = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
with open(img, "r+b") as f:
    f.seek(512 + 4)
    f.write(struct.pack("<H", psec))
    f.write(struct.pack("<H", plba))
    f.write(struct.pack("<I", psz))
EOF
    truncate -s 16M "$img"
}

run_x86() {
    local img="$WORK/x86_64-input.img"
    local ser="$WORK/x86_64.ser" mon="$WORK/x86_64.mon"
    local ppm="$WORK/x86_64-input.ppm" dlog="$WORK/x86_64-driver.log"
    build_x86_image "$WORK/x86_64-input.bin" "$img" \
        || { say_fail "x86_64: disk image build"; return; }
    rm -f "$ser" "$mon" "$ppm"
    qemu-system-x86_64 -machine q35 -m 256 \
        -drive file="$img",format=raw,if=ide -boot order=c \
        -device VGA \
        -chardev socket,id=ser0,path="$ser",server=on,wait=on \
        -serial chardev:ser0 -display none \
        -monitor unix:"$mon",server,nowait \
        -device isa-debug-exit,iobase=0x501,iosize=0x04 \
        -no-reboot >/dev/null 2>&1 &
    local pid=$!
    drive x86_64 "$ser" "$mon" "$ppm" "$dlog"
    finish_run x86_64 "$mon" "$pid" "$dlog"
}

run_aarch64() {
    local ser="$WORK/aarch64.ser" mon="$WORK/aarch64.mon"
    local ppm="$WORK/aarch64-input.ppm" dlog="$WORK/aarch64-driver.log"
    rm -f "$ser" "$mon" "$ppm"
    qemu-system-aarch64 -machine virt,gic-version=2,highmem=off \
        -cpu cortex-a57 -m 256 \
        -kernel "$WORK/a64-stub.bin" \
        -device loader,file="$WORK/aarch64-input.bin",addr=0x40100000 \
        -device VGA \
        -chardev socket,id=ser0,path="$ser",server=on,wait=on \
        -serial chardev:ser0 -display none -semihosting \
        -monitor unix:"$mon",server,nowait \
        -no-reboot >/dev/null 2>&1 &
    local pid=$!
    drive aarch64 "$ser" "$mon" "$ppm" "$dlog"
    finish_run aarch64 "$mon" "$pid" "$dlog"
}

run_riscv64() {
    local ser="$WORK/riscv64.ser" mon="$WORK/riscv64.mon"
    local ppm="$WORK/riscv64-input.ppm" dlog="$WORK/riscv64-driver.log"
    rm -f "$ser" "$mon" "$ppm"
    qemu-system-riscv64 -machine virt -cpu rv64 -m 256 \
        -bios none -kernel "$WORK/rv-stub.bin" \
        -device loader,file="$WORK/riscv64-input.bin",addr=0x80200000 \
        -device VGA \
        -chardev socket,id=ser0,path="$ser",server=on,wait=on \
        -serial chardev:ser0 -display none \
        -monitor unix:"$mon",server,nowait \
        -no-reboot >/dev/null 2>&1 &
    local pid=$!
    drive riscv64 "$ser" "$mon" "$ppm" "$dlog"
    finish_run riscv64 "$mon" "$pid" "$dlog"
}

# ----------------------------------------------------------------

mkdir -p "$WORK" "$STAGE"

if [ ! -f vendor-tinycc/tccdefs_.h ] || [ ! -f vendor-tinycc/config.h ]; then
    (cd vendor-tinycc && ./configure >/dev/null 2>&1 && make >/dev/null 2>&1) \
        || say_fail "vendor-tinycc: configure/build for generated files"
fi

build_stage x86_64   -DTCC_TARGET_X86_64   x86_64 \
    tinycplat-x86_64-ops tinycplat-x86_64-vectors || true
build_stage aarch64  -DTCC_TARGET_ARM64    arm64 \
    tinycplat-aarch64-ops tinycplat-aarch64-vectors || true
build_stage riscv64  -DTCC_TARGET_RISCV64  riscv64 \
    tinycplat-riscv64-ops tinycplat-riscv64-trap tinycplat-pci-riscv64 || true

link_payload x86_64   0x100000   || say_fail "x86_64: flat link: $(cat "$WORK/x86_64-input.linklog")"
link_payload aarch64  0x40100000 || say_fail "aarch64: flat link: $(cat "$WORK/aarch64-input.linklog")"
link_payload riscv64  0x80200000 || say_fail "riscv64: flat link: $(cat "$WORK/riscv64-input.linklog")"
[ $FAIL -eq 0 ] && say_ok "all payloads linked against libtinycplat.a"

if command -v aarch64-linux-gnu-as >/dev/null && command -v qemu-system-aarch64 >/dev/null; then
    aarch64-linux-gnu-as -o "$WORK/a64-stub.o" "$PLAT/stubs/aarch64-stub.S" \
        && aarch64-linux-gnu-ld -Ttext 0x40080000 \
             -o "$WORK/a64-stub.elf" "$WORK/a64-stub.o" \
        && aarch64-linux-gnu-objcopy -O binary \
             "$WORK/a64-stub.elf" "$WORK/a64-stub.bin" \
        || say_fail "aarch64: stub build"
else
    say_named "aarch64: qemu-system-aarch64 or aarch64-linux-gnu binutils missing - architecture not run here; CI leg: install qemu-system-arm + gcc-aarch64-linux-gnu and run this script"
fi
if command -v riscv64-linux-gnu-as >/dev/null && command -v qemu-system-riscv64 >/dev/null; then
    riscv64-linux-gnu-as -o "$WORK/rv-stub.o" "$PLAT/stubs/riscv64-stub.S" \
        && riscv64-linux-gnu-ld -Ttext 0x80000000 \
             -o "$WORK/rv-stub.elf" "$WORK/rv-stub.o" \
        && riscv64-linux-gnu-objcopy -O binary \
             "$WORK/rv-stub.elf" "$WORK/rv-stub.bin" \
        || say_fail "riscv64: stub build"
else
    say_named "riscv64: qemu-system-riscv64 or riscv64-linux-gnu binutils missing - architecture not run here; CI leg: install qemu-system-misc + gcc-riscv64-linux-gnu and run this script"
fi
if ! command -v qemu-system-x86_64 >/dev/null; then
    say_named "x86_64: qemu-system-x86_64 missing - architecture not run here; CI leg: install qemu-system-x86 and run this script"
fi

if [ $FAIL -eq 0 ]; then
    run_x86
    run_aarch64
    run_riscv64
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "input: ALL PASS"
else
    echo "input: FAILURES (see above)"
fi
exit $FAIL
