#!/bin/bash
# Acceptance suite for the boot entry surface of the
# deployment library (round 275): querying a disk's
# boot entries, and deploying with the entry set,
# order and default under caller control.
#
# The fixture is a disk with a Linux-style ESP (two
# registered loaders, a rescue loader file, the unit's
# file, one long-named diagnostics loader) and a
# bystander partition.  The registered entries are
# seeded by a UEFI application running under the real
# firmware (seed.c), so the variable store the suite
# works on is firmware-written bytes, not a mock.
#
# Legs:
#   unit     byte-level parse/build and the named
#            caller-input failures (unit_boot.c)
#   query    the seeded disk's entry list, exactly
#   multi    coexist apply: keep both Linux entries,
#            register the rescue file, order and
#            default by parameter; the disk boots the
#            named default (LINUX-B)
#   single   single-entry apply with BACKUP: only the
#            unit remains, the dropped entries are in
#            the backup directory; the disk boots the
#            unit
#   restore  a backed-up entry restored from the
#            single leg's state boots again (LINUX-A)
#   deploy   a partition deployment carrying boot
#            options settles the entries in the same
#            call; the disk boots the unit
# The disk image is byte-identical after every pure
# boot-management leg: those calls read the disk and
# write only the variable store.
#
# A missing tool is a named failure, never a silent
# skip.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
TD=$ROOT/tests/deploy
TB=$ROOT/tests/deployboot
WORK=$ROOT/build/deployboot-tests
FAIL=0

say_fail() { echo "FAIL: $*"; FAIL=1; }
say_ok()   { echo "ok: $*"; }
say_named(){ echo "UNVERIFIED: $*"; FAIL=1; }

UEFI_CLANG=$(command -v clang || true)
UEFI_LLD=$(command -v lld-link || true)
if [ -z "$UEFI_LLD" ] && [ -x "$HOME/workspace/envs/wasi-sdk-25/bin/lld-link" ]; then
    UEFI_LLD="$HOME/workspace/envs/wasi-sdk-25/bin/lld-link"
fi
for t in qemu-system-x86_64 python3 mkfs.vfat mmd mcopy as ld objcopy sha256sum; do
    command -v "$t" >/dev/null \
        || say_named "$t missing - suite not run here"
done
if [ -z "$UEFI_CLANG" ] || [ -z "$UEFI_LLD" ]; then
    say_named "clang or lld-link missing - UEFI apps not built here"
fi
[ -f /usr/share/OVMF/OVMF_CODE_4M.fd ] \
    || say_named "OVMF firmware missing - boots not run here"
[ $FAIL -eq 0 ] || { echo "deployboot: FAILURES (see above)"; exit 1; }

mkdir -p "$WORK"

# ---- the host compiler (same recipe as tests/deploy) ----
# A fresh checkout has neither of the two files the
# vendored compiler's configure step generates; the
# main build generates them, a standalone suite run
# does it here, with the vendored tree's own tools.
if [ ! -f vendor-tinycc/config.h ]; then
    (cd vendor-tinycc && ./configure >/dev/null 2>&1) \
        || say_fail "vendor configure (config.h)"
fi
if [ ! -f vendor-tinycc/tccdefs_.h ]; then
    gcc -O2 -w -DC2STR -o "$WORK/c2str" \
        vendor-tinycc/conftest.c \
        && (cd vendor-tinycc && "$WORK/c2str" \
            include/tccdefs.h tccdefs_.h) \
        || say_fail "vendor tccdefs_.h generation"
fi
gcc -O2 -w -o "$WORK/host-tcc" vendor-tinycc/tcc.c \
    -Ivendor-tinycc -ldl -lm -lpthread \
    || say_fail "host compiler build"
mkdir -p "$WORK/tcc-lib"
"$WORK/host-tcc" -c vendor-tinycc/lib/runmain.c \
    -o "$WORK/tcc-lib/runmain.o" || say_fail "runmain build"
"$WORK/host-tcc" -c vendor-tinycc/lib/libtcc1.c \
    -o "$WORK/tcc-lib/libtcc1.o" || say_fail "libtcc1 build"
ar rcs "$WORK/tcc-lib/libtcc1.a" "$WORK/tcc-lib/libtcc1.o" \
    || say_fail "libtcc1 archive"
run_host() { # <program.c> <args...>
    local prog=$1; shift
    "$WORK/host-tcc" -B"$WORK/tcc-lib" \
        -I"$ROOT/vendor-tinycc/include" -I"$ROOT/tools" \
        -I"$TD" -I"$TB" \
        -DSEED_SIG=0x27500001 -DSEED_LBA=2048 \
        -DSEED_SECS=65536 \
        "$ROOT/tools/deploy.c" "$TD/glue_posix.c" \
        "$TB/glue_vars_ovmf.c" \
        -run "$TB/$prog" "$@"
}

# ---- the UEFI applications ----
efi_app() { # <src> <out> [extra -D...]
    local src=$1 out=$2; shift 2
    "$UEFI_CLANG" --target=x86_64-windows-msvc \
        -ffreestanding -fno-stack-protector -fno-builtin \
        -nostdlib -O2 "$@" -I"$TB" \
        -c "$src" -o "$WORK/app.o" \
        && "$UEFI_CLANG" --target=x86_64-windows-msvc \
            -ffreestanding -nostdlib \
            -c "$TB/serial.S" -o "$WORK/serial.o" \
        && "$UEFI_LLD" /subsystem:efi_application \
            /entry:efi_main /out:"$out" \
            "$WORK/app.o" "$WORK/serial.o"
}
efi_app "$TB/seed.c" "$WORK/seed.efi" \
    -DSEED_SIG=0x27500001 -DSEED_LBA=2048 -DSEED_SECS=65536 \
    || say_fail "seed app build"
efi_app "$TB/marker.c" "$WORK/marker-linux-a.efi" \
    '-DMARKER="LINUX-A"' || say_fail "marker A build"
efi_app "$TB/marker.c" "$WORK/marker-linux-b.efi" \
    '-DMARKER="LINUX-B"' || say_fail "marker B build"
efi_app "$TB/marker.c" "$WORK/marker-rescue.efi" \
    '-DMARKER="RESCUE"' || say_fail "marker rescue build"
efi_app "$TB/marker.c" "$WORK/marker-unit.efi" \
    '-DMARKER="TINYC-UNIT"' || say_fail "marker unit build"

# the BIOS stub blob for the settlement unit cases
# (the tests/deploy recipe: stage 1 + stage 2 in its
# 16-sector slot)
as --32 -o "$WORK/part-stage1.o" "$TD/stubs/part-stage1.S" \
    && ld -m elf_i386 -Ttext 0x7C00 \
        -o "$WORK/part-stage1.elf" "$WORK/part-stage1.o" \
    && objcopy -O binary "$WORK/part-stage1.elf" \
        "$WORK/part-stage1.bin" \
    || say_fail "partition stage 1 build"
as --32 -o "$WORK/stage2.o" \
    "$ROOT/tests/tinycplat/stubs/x86-stage2.S" \
    && ld -m elf_i386 -Ttext 0x7E00 -o "$WORK/stage2.elf" \
        "$WORK/stage2.o" \
    && objcopy -O binary "$WORK/stage2.elf" \
        "$WORK/stage2.bin" \
    || say_fail "stage 2 build"
cp "$WORK/part-stage1.bin" "$WORK/bios-stub.bin"
dd if="$WORK/stage2.bin" of="$WORK/bios-stub.bin" bs=512 \
    seek=1 conv=notrunc 2>/dev/null
truncate -s 8704 "$WORK/bios-stub.bin"
[ $FAIL -eq 0 ] && say_ok "host compiler and UEFI apps built"

# ---- fixtures ----
python3 "$TB/make_fixture.py" "$WORK" \
    || say_fail "fixture build"
[ $FAIL -eq 0 ] && say_ok "fixtures built"

boot_qemu() { # <disk> <vars> <marker> <log>
    local log=$4 mon="$WORK/boot.mon"
    rm -f "$log" "$mon"
    qemu-system-x86_64 -machine q35 -m 256 \
        -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
        -drive if=pflash,format=raw,file="$2" \
        -drive file="$1",format=raw,if=virtio \
        -vga std -display none \
        -serial file:"$log" -monitor unix:"$mon",server,nowait \
        -no-reboot >/dev/null 2>&1 &
    local pid=$! i
    for i in $(seq 1 240); do
        grep -q "$3" "$log" 2>/dev/null && break
        kill -0 $pid 2>/dev/null || break
        sleep 0.5
    done
    kill $pid 2>/dev/null
    wait $pid 2>/dev/null
    grep -q "$3" "$log" 2>/dev/null
}

# ---- seed the variable store with the real firmware ----
cp /usr/share/OVMF/OVMF_VARS_4M.fd "$WORK/vars-seed.fd"
if boot_qemu "$WORK/disk-seedboot.img" "$WORK/vars-seed.fd" \
        "SEED-DONE" "$WORK/seed.serial"; then
    say_ok "seed: firmware registered the Linux entries"
else
    say_fail "seed boot: no SEED-DONE; serial:"; tail -5 "$WORK/seed.serial" 2>/dev/null
fi

# ---- unit leg ----
cp "$WORK/disk-seed.img" "$WORK/unit-disk.img"
cp "$WORK/vars-seed.fd" "$WORK/unit-vars.fd"
cp "$WORK/disk-biospart.img" "$WORK/unit-bios-a.img"
cp "$WORK/disk-biospart.img" "$WORK/unit-bios-b.img"
mkdir -p "$WORK/unit-backups"
if run_host unit_boot.c "$WORK/unit-disk.img" \
        "$WORK/unit-vars.fd" "$WORK/unit-backups" \
        "$WORK/disk-bios.img" "$WORK/unit-bios-a.img" \
        "$WORK/unit-bios-b.img" "$WORK/bios-stub.bin" \
        "$WORK/marker-unit.efi" \
        >"$WORK/unit.log" 2>&1; then
    cat "$WORK/unit.log"
    grep -q "UNIT-OK" "$WORK/unit.log" \
        || say_fail "unit leg: no UNIT-OK marker"
else
    cat "$WORK/unit.log"
    say_fail "unit leg failed"
fi

expect_query() { # <log> <expected-file>
    if diff -u "$2" "$1" >"$WORK/query.diff"; then
        return 0
    fi
    cat "$WORK/query.diff"
    return 1
}

# ---- query leg ----
cp "$WORK/disk-seed.img" "$WORK/l1.img"
cp "$WORK/vars-seed.fd" "$WORK/l1.fd"
run_host deployboot.c query "$WORK/l1.img" "$WORK/l1.fd" \
    >"$WORK/l1.query" 2>&1 \
    || say_fail "query leg: $(cat "$WORK/l1.query")"
cat >"$WORK/l1.expected" <<'EOF'
REG num=0 label=LINUX-A active=1 path=\EFI\ubuntu\shimx64.efi part=1 pos=0 default=1
REG num=1 label=LINUX-B active=1 path=\EFI\ubuntu\grubx64.efi part=1 pos=1 default=0
FILE path=\EFI\diagnostics\memory-test.efi part=1
FILE path=\EFI\RESCUE\RESCUE.EFI part=1
FILE path=\EFI\TINYC\BOOTX64.EFI part=1
EOF
if expect_query "$WORK/l1.query" "$WORK/l1.expected"; then
    say_ok "query: the seeded disk's entries, exactly"
else
    say_fail "query: output differs from the seeded facts"
fi

# ---- multi leg ----
cp "$WORK/disk-seed.img" "$WORK/l2.img"
cp "$WORK/vars-seed.fd" "$WORK/l2.fd"
mkdir -p "$WORK/l2-backups"
DISK_HASH_BEFORE=$(sha256sum "$WORK/l2.img" | cut -d' ' -f1)
run_host deployboot.c apply-multi "$WORK/l2.img" \
    "$WORK/l2.fd" "$WORK/l2-backups" \
    >"$WORK/l2.apply.log" 2>&1 \
    || say_fail "multi apply: $(cat "$WORK/l2.apply.log")"
grep -q "APPLY-OK multi" "$WORK/l2.apply.log" \
    || say_fail "multi apply: no APPLY-OK marker"
run_host deployboot.c query "$WORK/l2.img" "$WORK/l2.fd" \
    >"$WORK/l2.query" 2>&1
cat >"$WORK/l2.expected" <<'EOF'
REG num=1 label=LINUX-B active=1 path=\EFI\ubuntu\grubx64.efi part=1 pos=0 default=1
REG num=7 label=Tinyc active=1 path=\EFI\TINYC\BOOTX64.EFI part=1 pos=1 default=0
REG num=0 label=LINUX-A active=1 path=\EFI\ubuntu\shimx64.efi part=1 pos=2 default=0
REG num=8 label=RESCUE active=1 path=\EFI\RESCUE\RESCUE.EFI part=1 pos=3 default=0
FILE path=\EFI\diagnostics\memory-test.efi part=1
EOF
if expect_query "$WORK/l2.query" "$WORK/l2.expected"; then
    say_ok "multi: keep set, registration, order and default as ordered"
else
    say_fail "multi: resulting entries differ"
fi
if boot_qemu "$WORK/l2.img" "$WORK/l2.fd" "LINUX-B" \
        "$WORK/l2.serial"; then
    say_ok "multi: the disk boots the named default (LINUX-B)"
else
    say_fail "multi boot: no LINUX-B; serial:"; tail -5 "$WORK/l2.serial" 2>/dev/null
fi
DISK_HASH_AFTER=$(sha256sum "$WORK/l2.img" | cut -d' ' -f1)
[ "$DISK_HASH_BEFORE" = "$DISK_HASH_AFTER" ] \
    || say_fail "multi: the boot-management leg wrote the disk"
[ "$DISK_HASH_BEFORE" = "$DISK_HASH_AFTER" ] \
    && say_ok "multi: disk bytes untouched by boot management"

# ---- single leg ----
cp "$WORK/disk-seed.img" "$WORK/l3.img"
cp "$WORK/vars-seed.fd" "$WORK/l3.fd"
mkdir -p "$WORK/l3-backups"
run_host deployboot.c apply-single "$WORK/l3.img" \
    "$WORK/l3.fd" "$WORK/l3-backups" \
    >"$WORK/l3.apply.log" 2>&1 \
    || say_fail "single apply: $(cat "$WORK/l3.apply.log")"
grep -q "APPLY-OK single" "$WORK/l3.apply.log" \
    || say_fail "single apply: no APPLY-OK marker"
[ -f "$WORK/l3-backups/BOOT0000" ] \
    && [ -f "$WORK/l3-backups/BOOT0001" ] \
    || say_fail "single: dropped entries were not backed up"
run_host deployboot.c query "$WORK/l3.img" "$WORK/l3.fd" \
    >"$WORK/l3.query" 2>&1
cat >"$WORK/l3.expected" <<'EOF'
REG num=7 label=Tinyc active=1 path=\EFI\TINYC\BOOTX64.EFI part=1 pos=0 default=1
FILE path=\EFI\diagnostics\memory-test.efi part=1
FILE path=\EFI\RESCUE\RESCUE.EFI part=1
FILE path=\EFI\UBUNTU\GRUBX64.EFI part=1
FILE path=\EFI\UBUNTU\SHIMX64.EFI part=1
EOF
if expect_query "$WORK/l3.query" "$WORK/l3.expected"; then
    say_ok "single: only the unit remains, as the default"
else
    say_fail "single: resulting entries differ"
fi
if boot_qemu "$WORK/l3.img" "$WORK/l3.fd" "TINYC-UNIT" \
        "$WORK/l3.serial"; then
    say_ok "single: the disk boots the unit"
else
    say_fail "single boot: no TINYC-UNIT; serial:"; tail -5 "$WORK/l3.serial" 2>/dev/null
fi

# ---- restore leg ----
# A fresh single-mode state, restored before any boot
# intervenes: a boot in between lets the firmware
# re-create its own entries (it took Boot0000 for
# "UiApp" when this leg first ran that way), which is
# exactly the occupation the restore refuses by name.
cp "$WORK/disk-seed.img" "$WORK/l4.img"
cp "$WORK/vars-seed.fd" "$WORK/l4.fd"
mkdir -p "$WORK/l4-backups"
run_host deployboot.c apply-single "$WORK/l4.img" \
    "$WORK/l4.fd" "$WORK/l4-backups" \
    >"$WORK/l4.apply.log" 2>&1 \
    || say_fail "restore-leg apply: $(cat "$WORK/l4.apply.log")"
run_host deployboot.c restore "$WORK/l4.fd" \
    "$WORK/l4-backups" BOOT0000 \
    >"$WORK/l4.restore.log" 2>&1 \
    || say_fail "restore: $(cat "$WORK/l4.restore.log")"
grep -q "RESTORE-OK num=0" "$WORK/l4.restore.log" \
    || say_fail "restore: no RESTORE-OK marker"
run_host deployboot.c query "$WORK/l4.img" "$WORK/l4.fd" \
    >"$WORK/l4.query" 2>&1
cat >"$WORK/l4.expected" <<'LEGEND'
REG num=0 label=LINUX-A active=1 path=\EFI\ubuntu\shimx64.efi part=1 pos=0 default=1
REG num=7 label=Tinyc active=1 path=\EFI\TINYC\BOOTX64.EFI part=1 pos=1 default=0
FILE path=\EFI\diagnostics\memory-test.efi part=1
FILE path=\EFI\RESCUE\RESCUE.EFI part=1
FILE path=\EFI\UBUNTU\GRUBX64.EFI part=1
LEGEND
if expect_query "$WORK/l4.query" "$WORK/l4.expected"; then
    say_ok "restore: the entry is back at its recorded position"
else
    say_fail "restore: resulting entries differ"
fi
if boot_qemu "$WORK/l4.img" "$WORK/l4.fd" "LINUX-A" \
        "$WORK/l4.serial"; then
    say_ok "restore: the restored entry boots again (LINUX-A)"
else
    say_fail "restore boot: no LINUX-A; serial:"; tail -5 "$WORK/l4.serial" 2>/dev/null
fi

# ---- deploy leg: a partition deployment carrying
# boot options ----
cp "$WORK/disk-seed.img" "$WORK/l6.img"
cp "$WORK/vars-seed.fd" "$WORK/l6.fd"
mkdir -p "$WORK/l6-backups"
run_host deployboot.c deploy "$WORK/l6.img" \
    "$WORK/l6.fd" "$WORK/l6-backups" \
    "$WORK/marker-unit.efi" "$WORK/marker-unit.efi" \
    >"$WORK/l6.deploy.log" 2>&1 \
    || say_fail "deploy-with-boot: $(cat "$WORK/l6.deploy.log")"
grep -q "DEPLOY-OK with-boot" "$WORK/l6.deploy.log" \
    || say_fail "deploy-with-boot: no DEPLOY-OK marker"
[ -f "$WORK/l6-backups/BOOT0001" ] \
    || say_fail "deploy-with-boot: the dropped entry was not backed up"
run_host deployboot.c query "$WORK/l6.img" "$WORK/l6.fd" \
    >"$WORK/l6.query" 2>&1
cat >"$WORK/l6.expected" <<'EOF'
REG num=7 label=Tinyc active=1 path=\EFI\TINYC\BOOTX64.EFI part=1 pos=0 default=1
REG num=0 label=LINUX-A active=1 path=\EFI\ubuntu\shimx64.efi part=1 pos=1 default=0
FILE path=\EFI\diagnostics\memory-test.efi part=1
FILE path=\EFI\RESCUE\RESCUE.EFI part=1
FILE path=\EFI\UBUNTU\GRUBX64.EFI part=1
EOF
if expect_query "$WORK/l6.query" "$WORK/l6.expected"; then
    say_ok "deploy: the deployment settled the entries in the same call"
else
    say_fail "deploy: resulting entries differ"
fi
if boot_qemu "$WORK/l6.img" "$WORK/l6.fd" "TINYC-UNIT" \
        "$WORK/l6.serial"; then
    say_ok "deploy: the disk boots the unit as the default"
else
    say_fail "deploy boot: no TINYC-UNIT; serial:"; tail -5 "$WORK/l6.serial" 2>/dev/null
fi

echo
if [ $FAIL -eq 0 ]; then
    echo "deployboot: ALL PASS"
else
    echo "deployboot: FAILURES (see above)"
fi
exit $FAIL
