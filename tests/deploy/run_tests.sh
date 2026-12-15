#!/bin/bash
# Acceptance suite for the deployment interface
# (tools/tinycdeploy.h + tools/deploy.c): the deployment
# surface is a C function interface, so each case here is
# a user-style C program (uefi_overwrite.c and its three
# siblings) that implements the IO callbacks with its
# platform's disk IO (glue_posix.c) and makes one library
# call.  The programs and the library source are compiled
# and run with the package compiler at the point of use
# (tcc -run, no prebuilt binary), deploying {boot stub +
# flat payload + service image} into one named partition
# of a disk.
#
# A closing leg repeats the UEFI overwrite deployment
# through the second caller glue (glue_stdio.c) and
# requires the two resulting disks to be byte-identical:
# the same library under two caller IO implementations
# produces the same bytes.
#
# For each firmware type a two-partition disk fixture is
# built (target partition + a bystander partition holding
# known bytes) and the suite asserts, for both policies:
#   - the bystander partition is byte-identical afterwards;
#   - the partition table is untouched, except that BIOS
#     overwrite moves exactly the active-flag bytes;
#   - the target partition's content is the deployed unit
#     (tests/deploy/verify.py);
#   - the disk really boots: UEFI overwrite boots the
#     deployed payload (UEFI-OK), UEFI coexist still boots
#     the existing system (EXISTING-OK), BIOS overwrite
#     boots the payload through the partition boot sector
#     (PLAT-SMOKE, exit 42).
#
# A missing tool is a named failure, never a silent skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/deploy
PLAT=$ROOT/tests/tinycplat
WORK=$ROOT/build/deploy-tests
STAGE=$WORK/stage
SROOT=$STAGE/x86_64
CC=$STAGE/tcc-x86_64-none
SVC_IMG=${SVC_IMG:-$HOME/workspace/envs/linux-svc/out/service-x86_64-peer-none.img}
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

UEFI_CLANG=$(command -v clang || true)
UEFI_LLD=$(command -v lld-link || true)
if [ -z "$UEFI_LLD" ] && [ -x "$HOME/workspace/envs/wasi-sdk-25/bin/lld-link" ]; then
    UEFI_LLD="$HOME/workspace/envs/wasi-sdk-25/bin/lld-link"
fi
for t in qemu-system-x86_64 python3 mkfs.vfat mtype as ld objcopy; do
    command -v "$t" >/dev/null \
        || say_named "$t missing - suite not run here"
done
if [ -z "$UEFI_CLANG" ] || [ -z "$UEFI_LLD" ]; then
    say_named "clang or lld-link missing - UEFI stub not built here"
fi
[ -f /usr/share/OVMF/OVMF_CODE_4M.fd ] \
    || say_named "OVMF firmware missing - UEFI boots not run here"
[ $FAIL -eq 0 ] || { echo "deploy: FAILURES (see above)"; exit 1; }

mkdir -p "$SROOT/lib" "$SROOT/include" "$SROOT/include-libc" \
         "$WORK/obj"

# ---- the x86_64 test stage (payloads link against it) ----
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
cp -r freestanding-include/sys "$SROOT/include-libc/" 2>/dev/null || true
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
         tinycvirt-svc; do
    "$CC" -c "vendor-tinycc/lib/$f.c" -o "$WORK/obj/$f.o" \
        -Ivendor-tinycc/lib \
        || say_fail "x86_64: $f.c build"
    objs="$objs $WORK/obj/$f.o"
done
for f in tinycplat-x86_64-ops tinycplat-x86_64-vectors \
         tinycvirt-x86_64-ops; do
    "$CC" -c "vendor-tinycc/lib/$f.s" -o "$WORK/obj/$f.o" \
        || say_fail "x86_64: $f.s build"
    objs="$objs $WORK/obj/$f.o"
done
ar rcs "$SROOT/lib/libtinycplat.a" $objs \
    || say_fail "x86_64: libtinycplat archive"

# ---- the host compiler: the case programs run through
# it, -run ----
gcc -O2 -w -o "$WORK/host-tcc" vendor-tinycc/tcc.c \
    -Ivendor-tinycc -ldl -lm -lpthread \
    || say_fail "host compiler build"
# the -run runtime files (runmain.o, libtcc1.a), compiled by
# the host compiler itself into the directory -B points at
mkdir -p "$WORK/tcc-lib"
"$WORK/host-tcc" -c vendor-tinycc/lib/runmain.c \
    -o "$WORK/tcc-lib/runmain.o" || say_fail "runmain build"
"$WORK/host-tcc" -c vendor-tinycc/lib/libtcc1.c \
    -o "$WORK/tcc-lib/libtcc1.o" || say_fail "libtcc1 build"
ar rcs "$WORK/tcc-lib/libtcc1.a" "$WORK/tcc-lib/libtcc1.o" \
    || say_fail "libtcc1 archive"
run_case() { # <case.c> <glue.c> <disk> <stub> <payload> <svcimg>
    # tcc -run compiles the files listed before -run into
    # the program and runs the file after it: the library
    # and the caller glue go before, the case program
    # (which holds main) after.
    "$WORK/host-tcc" -B"$WORK/tcc-lib" \
        -I"$ROOT/vendor-tinycc/include" -I"$ROOT/tools" \
        -I"$TD" \
        "$ROOT/tools/deploy.c" "$TD/$2" \
        -run "$TD/$1" \
        "$3" "$4" "$5" "$6"
}

# ---- payloads and stubs ----
"$CC" "$PLAT/uefi.c" "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x100000 -o "$WORK/uefi-payload.bin" \
    2>"$WORK/uefi-payload.linklog" \
    || say_fail "uefi payload link: $(cat "$WORK/uefi-payload.linklog")"
"$CC" "$TD/existing.c" "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x100000 -o "$WORK/existing.bin" \
    2>"$WORK/existing.linklog" \
    || say_fail "existing payload link: $(cat "$WORK/existing.linklog")"
"$CC" "$PLAT/smoke.c" "$SROOT/lib/libtinycplat.a" \
    -Wl,-Ttext=0x100000 -o "$WORK/smoke.bin" \
    2>"$WORK/smoke.linklog" \
    || say_fail "smoke payload link: $(cat "$WORK/smoke.linklog")"

"$UEFI_CLANG" --target=x86_64-windows-msvc -ffreestanding \
    -fno-stack-protector -fno-builtin -nostdlib -O2 \
    -c "$PLAT/stubs/uefi-stub.c" -o "$WORK/uefi-stub.o" \
    && "$UEFI_CLANG" --target=x86_64-windows-msvc \
        -ffreestanding -nostdlib \
        -c "$PLAT/stubs/uefi-trampoline-x86_64.S" \
        -o "$WORK/uefi-tramp.o" \
    && "$UEFI_LLD" /subsystem:efi_application /entry:efi_main \
        /out:"$WORK/BOOTX64.EFI" "$WORK/uefi-stub.o" \
        "$WORK/uefi-tramp.o" \
    || say_fail "UEFI stub build"

as --32 -o "$WORK/part-stage1.o" "$TD/stubs/part-stage1.S" \
    && ld -m elf_i386 -Ttext 0x7C00 -o "$WORK/part-stage1.elf" \
         "$WORK/part-stage1.o" \
    && objcopy -O binary "$WORK/part-stage1.elf" \
         "$WORK/part-stage1.bin" \
    || say_fail "partition stage 1 build"
[ "$(stat -c %s "$WORK/part-stage1.bin")" = 512 ] \
    || say_fail "partition stage 1 is not 512 bytes"
as --32 -o "$WORK/stage2.o" "$PLAT/stubs/x86-stage2.S" \
    && ld -m elf_i386 -Ttext 0x7E00 -o "$WORK/stage2.elf" \
         "$WORK/stage2.o" \
    && objcopy -O binary "$WORK/stage2.elf" "$WORK/stage2.bin" \
    || say_fail "stage 2 build"
as --32 -o "$WORK/chain-mbr.o" "$TD/stubs/chain-mbr.S" \
    && ld -m elf_i386 -Ttext 0x7C00 -o "$WORK/chain-mbr.elf" \
         "$WORK/chain-mbr.o" \
    && objcopy -O binary "$WORK/chain-mbr.elf" \
         "$WORK/chain-mbr.bin" \
    || say_fail "chain MBR build"
[ "$(stat -c %s "$WORK/chain-mbr.bin")" = 512 ] \
    || say_fail "chain MBR is not 512 bytes"
# the BIOS stub blob: stage 1 sector, then stage 2 padded
# out to its 16-sector slot
cp "$WORK/part-stage1.bin" "$WORK/bios-stub.bin"
dd if="$WORK/stage2.bin" of="$WORK/bios-stub.bin" bs=512 \
    seek=1 conv=notrunc 2>/dev/null
truncate -s 8704 "$WORK/bios-stub.bin"
[ $FAIL -eq 0 ] && say_ok "stage, payloads and stubs built"

# a service image for the deployments: the package's own,
# when it has been built; its bytes are what matters here
if [ ! -f "$SVC_IMG" ]; then
    SVC_IMG="$WORK/svcimg.bin"
    python3 -c "
import sys
sys.stdout.buffer.write(bytes((i * 31 + 5) & 0xFF
                              for i in range(100000)))" \
        > "$SVC_IMG"
fi

# the UEFI boot VM's memory follows the content the stub
# must hold: the stub loads the payload and the service
# image whole into loader pages before it can describe
# them in the handoff, so the machine needs the two files
# plus the historical 256 MiB of firmware and working
# headroom over them (256 MiB is also the floor: with the
# small fallback image above the boot runs in the
# historical machine)
svc_bytes=$(stat -c %s "$SVC_IMG")
payload_bytes=$(stat -c %s "$WORK/uefi-payload.bin")
BOOT_MEM_MIB=$(( (svc_bytes + payload_bytes + 1048575) / 1048576 + 256 ))

# ---- fixtures ----
python3 "$TD/make_disks.py" uefi "$WORK" "$SVC_IMG" \
    || say_fail "uefi disk fixture"
python3 "$TD/make_disks.py" bios "$WORK" "$SVC_IMG" \
    || say_fail "bios disk fixture"
[ $FAIL -eq 0 ] && say_ok "disk fixtures built"

boot_uefi() { # <disk> <marker> <log>
    local log=$3 mon="$WORK/boot.mon"
    cp /usr/share/OVMF/OVMF_VARS_4M.fd "$WORK/ovmf-vars.fd"
    rm -f "$log" "$mon"
    qemu-system-x86_64 -machine q35 -m "$BOOT_MEM_MIB" \
        -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
        -drive if=pflash,format=raw,file="$WORK/ovmf-vars.fd" \
        -drive file="$1",format=raw,if=virtio \
        -vga std -display none \
        -serial file:"$log" -monitor unix:"$mon",server,nowait \
        -no-reboot >/dev/null 2>&1 &
    local pid=$! i
    for i in $(seq 1 480); do
        grep -q "$2" "$log" 2>/dev/null && break
        kill -0 $pid 2>/dev/null || break
        sleep 0.5
    done
    kill $pid 2>/dev/null
    wait $pid 2>/dev/null
    grep -q "$2" "$log" 2>/dev/null
}

# ---- UEFI overwrite ----
cp "$WORK/disk-uefi.img" "$WORK/uefi-ow.img"
run_case uefi_overwrite.c glue_posix.c "$WORK/uefi-ow.img" \
    "$WORK/BOOTX64.EFI" "$WORK/uefi-payload.bin" "$SVC_IMG" \
    >"$WORK/uefi-ow.deploy.log" 2>&1 \
    || say_fail "uefi overwrite deploy: $(cat "$WORK/uefi-ow.deploy.log")"
grep -q "DEPLOY-OK uefi overwrite" "$WORK/uefi-ow.deploy.log" \
    || say_fail "uefi overwrite: no DEPLOY-OK marker"
python3 "$TD/verify.py" uefi overwrite "$WORK/disk-uefi.img" \
    "$WORK/uefi-ow.img" 1 "$WORK/BOOTX64.EFI" \
    "$WORK/uefi-payload.bin" "$SVC_IMG" "$WORK/existing.bin" \
    || say_fail "uefi overwrite verification"
if boot_uefi "$WORK/uefi-ow.img" "UEFI-OK" "$WORK/uefi-ow.serial"; then
    say_ok "uefi/overwrite: disk boots the deployed payload (UEFI-OK)"
else
    say_fail "uefi/overwrite: no UEFI-OK; serial:"; tail -5 "$WORK/uefi-ow.serial" 2>/dev/null
fi

# ---- UEFI coexist ----
cp "$WORK/disk-uefi.img" "$WORK/uefi-cx.img"
run_case uefi_coexist.c glue_posix.c "$WORK/uefi-cx.img" \
    "$WORK/BOOTX64.EFI" "$WORK/uefi-payload.bin" "$SVC_IMG" \
    >"$WORK/uefi-cx.deploy.log" 2>&1 \
    || say_fail "uefi coexist deploy: $(cat "$WORK/uefi-cx.deploy.log")"
grep -q "DEPLOY-OK uefi coexist" "$WORK/uefi-cx.deploy.log" \
    || say_fail "uefi coexist: no DEPLOY-OK marker"
python3 "$TD/verify.py" uefi coexist "$WORK/disk-uefi.img" \
    "$WORK/uefi-cx.img" 1 "$WORK/BOOTX64.EFI" \
    "$WORK/uefi-payload.bin" "$SVC_IMG" "$WORK/existing.bin" \
    || say_fail "uefi coexist verification"
if boot_uefi "$WORK/uefi-cx.img" "EXISTING-OK" "$WORK/uefi-cx.serial"; then
    say_ok "uefi/coexist: disk still boots the existing system (EXISTING-OK)"
else
    say_fail "uefi/coexist: no EXISTING-OK; serial:"; tail -5 "$WORK/uefi-cx.serial" 2>/dev/null
fi

# ---- BIOS overwrite ----
cp "$WORK/disk-bios.img" "$WORK/bios-ow.img"
run_case bios_overwrite.c glue_posix.c "$WORK/bios-ow.img" \
    "$WORK/bios-stub.bin" "$WORK/smoke.bin" "$SVC_IMG" \
    >"$WORK/bios-ow.deploy.log" 2>&1 \
    || say_fail "bios overwrite deploy: $(cat "$WORK/bios-ow.deploy.log")"
grep -q "DEPLOY-OK bios overwrite" "$WORK/bios-ow.deploy.log" \
    || say_fail "bios overwrite: no DEPLOY-OK marker"
python3 "$TD/verify.py" bios overwrite "$WORK/disk-bios.img" \
    "$WORK/bios-ow.img" 1 "$WORK/bios-stub.bin" \
    "$WORK/smoke.bin" "$SVC_IMG" "$WORK/smoke.bin" \
    || say_fail "bios overwrite verification"
timeout 60 qemu-system-x86_64 -machine pc -m 32 \
    -drive file="$WORK/bios-ow.img",format=raw,if=ide \
    -boot order=c -serial file:"$WORK/bios-ow.serial" \
    -display none \
    -device isa-debug-exit,iobase=0x501,iosize=0x04 \
    -no-reboot >/dev/null 2>&1
rc=$?
if [ $rc -eq 85 ] && grep -q "PLAT-SMOKE" "$WORK/bios-ow.serial"; then
    say_ok "bios/overwrite: disk boots the payload through the partition boot sector (PLAT-SMOKE, exit 42)"
else
    say_fail "bios/overwrite: qemu exit $rc, want 85; serial:"; cat "$WORK/bios-ow.serial" 2>/dev/null | head -5
fi

# ---- BIOS coexist ----
cp "$WORK/disk-bios.img" "$WORK/bios-cx.img"
run_case bios_coexist.c glue_posix.c "$WORK/bios-cx.img" \
    "$WORK/bios-stub.bin" "$WORK/smoke.bin" "$SVC_IMG" \
    >"$WORK/bios-cx.deploy.log" 2>&1 \
    || say_fail "bios coexist deploy: $(cat "$WORK/bios-cx.deploy.log")"
grep -q "DEPLOY-OK bios coexist" "$WORK/bios-cx.deploy.log" \
    || say_fail "bios coexist: no DEPLOY-OK marker"
python3 "$TD/verify.py" bios coexist "$WORK/disk-bios.img" \
    "$WORK/bios-cx.img" 1 "$WORK/bios-stub.bin" \
    "$WORK/smoke.bin" "$SVC_IMG" "$WORK/smoke.bin" \
    || say_fail "bios coexist verification"

# ---- caller-glue equivalence ----
# The same deployment, driven through the second caller
# IO implementation (stdio streams), must produce a
# byte-identical disk: placement is the library's logic,
# the callbacks only move bytes.
cp "$WORK/disk-uefi.img" "$WORK/uefi-ow-stdio.img"
run_case uefi_overwrite.c glue_stdio.c "$WORK/uefi-ow-stdio.img" \
    "$WORK/BOOTX64.EFI" "$WORK/uefi-payload.bin" "$SVC_IMG" \
    >"$WORK/uefi-ow-stdio.deploy.log" 2>&1 \
    || say_fail "uefi overwrite (stdio glue) deploy: $(cat "$WORK/uefi-ow-stdio.deploy.log")"
if cmp -s "$WORK/uefi-ow.img" "$WORK/uefi-ow-stdio.img"; then
    say_ok "glue equivalence: posix and stdio caller glue produce byte-identical disks"
else
    say_fail "glue equivalence: disks differ between caller glue implementations"
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "deploy: ALL PASS"
else
    echo "deploy: FAILURES (see above)"
fi
exit $FAIL
