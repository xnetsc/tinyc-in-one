#!/bin/bash
# Acceptance suite for the display basics surface of the
# platform library (tinycplat-display.h): for every
# architecture a bare flat program boots under qemu-system
# with qemu's standard VGA attached (1234:1111, on the PCIe
# root bus), lights it up through the library, draws the test
# pattern (corners + centre + pixel, a 16-row scroll, two
# text lines), reads the pattern back through the library and
# prints DISP-DRAWN.  The harness then takes a screendump
# through the qemu monitor and asserts the same pixels on the
# captured frame - readback proves the writes landed in the
# framebuffer, the screendump proves the device scans them
# out.  "The commands were issued" is not accepted anywhere.
#
# Staging is the same layout as tests/pci (which see):
# per-architecture test compilers stage libtinycplat.a (now
# including the display and font translation units),
# flatstart.o and libtcc1.a under <stage>/lib, headers under
# <stage>/include[-libc].
#
# The payload spins after DISP-DRAWN; the harness quits qemu
# through the monitor once the frame is captured.  A failing
# payload instead prints DISP-FAIL <code> and exits through
# the stub (isa-debug-exit / semihosting / virt finisher), so
# a missing DISP-DRAWN with a dead qemu is a named failure.
#
# A missing qemu-system or cross assembler for an architecture
# is a named failure, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/display
PLAT=$ROOT/tests/tinycplat
WORK=$ROOT/build/display-tests
STAGE=$WORK/stage
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

# ----------------------------------------------------------------
# staging (mirrors tests/pci/run_tests.sh, plus the display TUs)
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
             tinycplat-display tinycplat-display-font; do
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
    say_ok "$name: stage built (libtinycplat.a with display TUs)"
    return 0
}

link_payload() {
    local name=$1 base=$2
    "$STAGE/tcc-$name-none" "$TD/display.c" -Wl,-Ttext=$base \
        -o "$WORK/$name-display.bin" 2>"$WORK/$name-display.linklog"
}

# ----------------------------------------------------------------
# monitor + screendump plumbing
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

wait_drawn() {  # $1 serial log, $2 qemu pid
    local i
    for i in $(seq 1 240); do
        if grep -q "DISP-DRAWN" "$1" 2>/dev/null; then return 0; fi
        if grep -q "DISP-FAIL" "$1" 2>/dev/null; then return 1; fi
        if ! kill -0 "$2" 2>/dev/null; then return 1; fi
        sleep 0.5
    done
    return 1
}

grab_ppm() {  # $1 socket, $2 ppm path
    rm -f "$2"
    mon_cmd "$1" "screendump $2" || return 1
    local i last=-1 sz
    for i in $(seq 1 60); do
        if [ -f "$2" ]; then
            sz=$(stat -c %s "$2")
            if [ "$sz" = "$last" ] && [ "$sz" -gt 100 ]; then
                return 0
            fi
            last=$sz
        fi
        sleep 0.3
    done
    return 1
}

check_ppm() {  # $1 ppm path
    python3 - "$1" <<'PYEOF'
import sys
data = open(sys.argv[1], 'rb').read()
idx = 0
def tok():
    global idx
    while idx < len(data):
        c = data[idx:idx+1]
        if c == b'#':
            while idx < len(data) and data[idx:idx+1] != b'\n':
                idx += 1
        elif c.isspace():
            idx += 1
        else:
            break
    start = idx
    while idx < len(data) and not data[idx:idx+1].isspace():
        idx += 1
    return data[start:idx]
if tok() != b'P6':
    print("DISP-PPM-BAD not a P6 ppm"); sys.exit(1)
w, h = int(tok()), int(tok())
mx = int(tok())
idx += 1
px = data[idx:]
if (w, h) != (640, 480):
    print(f"DISP-PPM-BAD geometry {w}x{h}, want 640x480"); sys.exit(1)
if len(px) < w * h * 3:
    print(f"DISP-PPM-BAD short frame {len(px)} < {w*h*3}"); sys.exit(1)
def pix(x, y):
    o = (y * w + x) * 3
    return (px[o], px[o+1], px[o+2])
BG = (16, 32, 64)
want = {
    (16, 8):    (255, 0, 0),      # top-left square, scrolled
    (623, 8):   (0, 255, 0),      # top-right
    (16, 456):  (255, 255, 0),    # bottom-left
    (623, 456): (255, 0, 255),    # bottom-right
    (320, 224): (255, 255, 255),  # centre square, moved up 16
    (320, 240): BG,               # centre, vacated by scroll
    (100, 84):  (0, 255, 255),    # lone pixel, moved up 16
    (320, 100): BG,               # untouched background
    (16, 472):  BG,               # bottom band filled by scroll
}
bad = 0
for (x, y), rgb in sorted(want.items()):
    got = pix(x, y)
    if got != rgb:
        print(f"DISP-PPM-BAD pixel ({x},{y}) want {rgb} got {got}")
        bad = 1
white = 0
for y in range(160, 176):
    for x in range(16, 16 + 136):
        if pix(x, y) == (255, 255, 255):
            white += 1
if not (40 <= white <= 1500):
    print(f"DISP-PPM-BAD text white count {white}, want 40..1500")
    bad = 1
if bad:
    sys.exit(1)
print(f"DISP-PPM-OK points=9 text-white={white}")
PYEOF
}

finish_run() {  # $1 arch, $2 serial log, $3 ppm, $4 socket, $5 pid
    local name=$1 log=$2 ppm=$3 mon=$4 pid=$5
    if wait_drawn "$log" "$pid" && grab_ppm "$mon" "$ppm" \
       && check_ppm "$ppm"; then
        say_ok "$name: DISP-OK (pattern + scroll + text verified on screendump)"
    else
        say_fail "$name: display run; serial:"; sed 's/^/    /' "$log" 2>/dev/null | head -40
    fi
    mon_cmd "$mon" "quit" >/dev/null 2>&1 || true
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
}

# ----------------------------------------------------------------
# x86_64: BIOS boot on q35, VGA on the root bus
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
    # see tests/pci: SeaBIOS's AHCI path wants a mundane size
    truncate -s 16M "$img"
}

run_x86() {
    local img="$WORK/x86_64-display.img" log="$WORK/x86_64-display.serial"
    local ppm="$WORK/x86_64-display.ppm" mon="$WORK/x86_64.mon"
    build_x86_image "$WORK/x86_64-display.bin" "$img" \
        || { say_fail "x86_64: disk image build"; return; }
    rm -f "$mon" "$log"
    qemu-system-x86_64 -machine q35 -m 256 \
        -drive file="$img",format=raw,if=ide -boot order=c \
        -device VGA \
        -serial file:"$log" -display none \
        -monitor unix:"$mon",server,nowait \
        -device isa-debug-exit,iobase=0x501,iosize=0x04 \
        -no-reboot >/dev/null 2>&1 &
    finish_run x86_64 "$log" "$ppm" "$mon" $!
}

run_aarch64() {
    local log="$WORK/aarch64-display.serial"
    local ppm="$WORK/aarch64-display.ppm" mon="$WORK/aarch64.mon"
    rm -f "$mon" "$log"
    qemu-system-aarch64 -machine virt,gic-version=2,highmem=off \
        -cpu cortex-a57 -m 256 \
        -kernel "$WORK/a64-stub.bin" \
        -device loader,file="$WORK/aarch64-display.bin",addr=0x40100000 \
        -device VGA \
        -serial file:"$log" -display none -semihosting \
        -monitor unix:"$mon",server,nowait \
        -no-reboot >/dev/null 2>&1 &
    finish_run aarch64 "$log" "$ppm" "$mon" $!
}

run_riscv64() {
    local log="$WORK/riscv64-display.serial"
    local ppm="$WORK/riscv64-display.ppm" mon="$WORK/riscv64.mon"
    rm -f "$mon" "$log"
    qemu-system-riscv64 -machine virt -cpu rv64 -m 256 \
        -bios none -kernel "$WORK/rv-stub.bin" \
        -device loader,file="$WORK/riscv64-display.bin",addr=0x80200000 \
        -device VGA \
        -serial file:"$log" -display none \
        -monitor unix:"$mon",server,nowait \
        -no-reboot >/dev/null 2>&1 &
    finish_run riscv64 "$log" "$ppm" "$mon" $!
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

link_payload x86_64   0x100000   || say_fail "x86_64: flat link: $(cat "$WORK/x86_64-display.linklog")"
link_payload aarch64  0x40100000 || say_fail "aarch64: flat link: $(cat "$WORK/aarch64-display.linklog")"
link_payload riscv64  0x80200000 || say_fail "riscv64: flat link: $(cat "$WORK/riscv64-display.linklog")"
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
    echo "display: ALL PASS"
else
    echo "display: FAILURES (see above)"
fi
exit $FAIL
