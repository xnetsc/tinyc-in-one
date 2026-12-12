#!/usr/bin/env bash
# build-peer-image-x86_64.sh - build the x86_64 service
# image for the peer seat: the minimal service kernel,
# channel module, init and daemon, plus the resource
# worker, the boot parts the service restarts itself from,
# and the partition plan the entry stub partitions by.  The aarch64 peer image is
# build-peer-image.sh; the two scripts differ only in the
# architecture's own mechanics (a bzImage and its boot
# protocol in place of an Image and a device tree).
#
# The partition constants below are the one source every
# consumer reads: the kernel command line (which carries
# the channel module's parameters) is generated from them,
# svcwork is compiled with them, and peerplan.bin is packed
# from them.  The stub and the flat library carry no
# partition of their own - they read the plan and the
# descriptor it produces.
#
# Usage: build-peer-image-x86_64.sh
# Environment overrides: LINUX_SRC, SVC_OUT.
set -eu

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
LINUX_SRC="${LINUX_SRC:-$HOME/workspace/envs/linux-svc/linux-6.6.58}"
SVC_OUT="${SVC_OUT:-$HOME/workspace/envs/linux-svc/out}"
BUILD="$HOME/workspace/envs/linux-svc/build-x86_64-peer"
JOBS="${JOBS:-3}"
KARCH=x86
CROSS=""
UCC="x86_64-linux-gnu-gcc"
KIMAGE=arch/x86/boot/bzImage

# ---- the partition (single source) ----
# RAM on the reference machine is 2 GiB.  The flat program
# keeps the low memory it has always used (its payload base
# is the x86_64 flat base); the shared regions sit above
# it; the service partition is the top slice, placed as on
# the aarch64 seat so the two seats' maps read alike.
SVC_MEM_BASE=0x40000000
SVC_MEM_SIZE=0x10000000
KERNEL_PA=0x40000000
# (the bzImage's protected-mode image is loaded here and
# entered at +0x200, the boot protocol's 64-bit entry; the
# decompressor relocates itself inside the reserved span)
BOOT_DATA_PA=0x43F00000
# (the boot data block the stub fills in at boot: the
# boot_params zero page, the kernel command line the build
# generates below, and the service's own ACPI table set -
# a copy of the firmware's with the flat side's CPU struck
# from the MADT, built by the stub from the live tables)
INITRD_PA=0x45000000
WINDOW_PA=0x20000000
LEDGER_PA=0x20200000
LEDGER_SIZE=0x10000
POOL_PA=0x21000000
POOL_SIZE=0x8000000
POOL_BLOCK=0x200000
FLAT_MEM_BASE=0x100000
FLAT_MEM_SIZE=0xFF00000
PAYLOAD_PA=0x100000
# the descriptor sits above the flat payload's whole
# memory image (file bytes plus its .bss tail): the
# payload's start shim clears [.bss, _end) before main,
# so a descriptor inside that span would be wiped before
# the program could read it.  The x86_64 peer payload's
# image measures ~757 KiB (its .bss alone is ~569 KiB),
# so the aarch64 seat's +0x80000 offset would land
# inside it here; +0x100000 leaves headroom and still
# sits below the window.
DESC_PA=0x200000
SVC_BOOT_APIC=1
FLAT_BOOT_APIC=0
FLAT_CPU_MASK=1
SVC_CPU_MASK=14
MIG_CPU=3
# the flat -> service doorbell is an IOAPIC input pin (a
# GSI), in the receiving side's interrupt-controller
# numbering as the plan's field requires; the service ->
# flat doorbells are local APIC interrupt vectors the flat
# side receives on (its LAPIC timer owns 240; 241 is the
# wait/set surface's IPI vector on the integration line,
# so the peer bells take 243 and 244).
BELL_TO_SVC=11
BELL_TO_FLAT=243
RSRC_TO_FLAT=244

# the service kernel's command line, generated from the
# same constants: the console is the virtio console (the
# machine's 16550 belongs to the flat program), the
# migratable CPU starts offline, the tick never stops (the
# peer seat's contract, carried from the aarch64 seat), and
# the channel module's partition facts arrive as its
# parameters - x86_64 has no device tree to carry them.
# maxcpus is 1, not the aarch64 seat's 2: the kernel numbers
# its logical CPUs in ACPI table scan order with the boot
# CPU first, so with every MADT entry enabled the CPUs the
# service operates keep the machine's numbering (the
# migratable CPU is logical 3, the flat side's CPU is
# logical 1 and is never onlined - the cap is what leaves
# it, and every other non-boot CPU, unstarted at boot).
CMDLINE="console=hvc0 maxcpus=1 nohz=off"
CMDLINE="$CMDLINE tinycsvc.window_pa=$WINDOW_PA"
CMDLINE="$CMDLINE tinycsvc.bell_gsi=$BELL_TO_SVC"
CMDLINE="$CMDLINE tinycsvc.bell_vec=$BELL_TO_FLAT"
CMDLINE="$CMDLINE tinycsvc.rsrc_vec=$RSRC_TO_FLAT"
CMDLINE="$CMDLINE tinycsvc.flat_apic=$FLAT_BOOT_APIC"
CMDLINE="$CMDLINE tinycsvc.ledger_pa=$LEDGER_PA"
CMDLINE="$CMDLINE tinycsvc.pool_pa=$POOL_PA"
CMDLINE="$CMDLINE tinycsvc.pool_size=$POOL_SIZE"
CMDLINE="$CMDLINE tinycsvc.pool_block=$POOL_BLOCK"
# the same facts in load-call form: command-line module
# parameters reach a loadable module only through its
# loader, and the image's init is the loader - it hands
# the module this string with the finit_module call (see
# init.c).  One source: the partition constants above.
MODULE_PARAMS="window_pa=$WINDOW_PA bell_gsi=$BELL_TO_SVC"
MODULE_PARAMS="$MODULE_PARAMS bell_vec=$BELL_TO_FLAT"
MODULE_PARAMS="$MODULE_PARAMS rsrc_vec=$RSRC_TO_FLAT"
MODULE_PARAMS="$MODULE_PARAMS flat_apic=$FLAT_BOOT_APIC"
MODULE_PARAMS="$MODULE_PARAMS ledger_pa=$LEDGER_PA"
MODULE_PARAMS="$MODULE_PARAMS pool_pa=$POOL_PA"
MODULE_PARAMS="$MODULE_PARAMS pool_size=$POOL_SIZE"
MODULE_PARAMS="$MODULE_PARAMS pool_block=$POOL_BLOCK"

mkdir -p "$BUILD" "$SVC_OUT" "$SVC_OUT/rootfs-peer-x86_64"

if [ ! -f "$BUILD/.config" ]; then
    make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" tinyconfig
    "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m -O "$BUILD" \
        "$BUILD/.config" "$HERE/svc.fragment" \
        "$HERE/svc-peer.fragment" \
        "$HERE/svc-peer-x86_64.fragment"
    make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" olddefconfig
    # as in build-peer-image.sh: merge_config.sh can
    # silently drop the fragments; verify the sentinels
    # actually landed and redo the merge with an explicit
    # KCONFIG_CONFIG if they did not
    for sym in CONFIG_64BIT CONFIG_SMP CONFIG_ACPI \
               CONFIG_HOTPLUG_CPU CONFIG_KEXEC_FILE \
               CONFIG_VIRTIO_CONSOLE CONFIG_SYSFS; do
        if ! grep -q "^$sym=y" "$BUILD/.config"; then
            KCONFIG_CONFIG="$BUILD/.config" \
            "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m \
                "$BUILD/.config" "$HERE/svc.fragment" \
                "$HERE/svc-peer.fragment" \
                "$HERE/svc-peer-x86_64.fragment"
            make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
                 CROSS_COMPILE="$CROSS" olddefconfig
            break
        fi
    done
fi
# the peer seat's kernel contract, verified on every build,
# not just the first: a 64-bit SMP kernel with ACPI, the
# hotplug and file-kexec paths the seat's mechanics use,
# the block driver the service reaches the assigned disks
# through, and no 16550 driver - the machine's serial
# console is an operator device, the flat program's alone.
for sym in CONFIG_64BIT CONFIG_SMP CONFIG_ACPI \
           CONFIG_X86_LOCAL_APIC CONFIG_X86_IO_APIC \
           CONFIG_RELOCATABLE \
           CONFIG_HOTPLUG_CPU CONFIG_KEXEC CONFIG_KEXEC_FILE \
           CONFIG_VIRTIO_MENU CONFIG_VIRTIO_PCI \
           CONFIG_VIRTIO_BLK \
           CONFIG_VIRTIO_CONSOLE CONFIG_SYSFS; do
    grep -q "^$sym=y" "$BUILD/.config" || {
        echo "build-peer-image-x86_64: $sym missing in .config" >&2
        exit 1
    }
done
if grep -q "^CONFIG_SERIAL_8250=y" "$BUILD/.config"; then
    echo "build-peer-image-x86_64: CONFIG_SERIAL_8250 is on: " \
         "the service kernel would claim the flat side's " \
         "serial console" >&2
    exit 1
fi
make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
     CROSS_COMPILE="$CROSS" -j"$JOBS" \
     "$(basename "$KIMAGE")" modules
# the 64-bit check on the artifact itself, not only on the
# configuration that was supposed to produce it (the
# round-154 image passed its build while being 32-bit)
readelf -h "$BUILD/vmlinux" | grep -q "Class:.*ELF64" || {
    echo "build-peer-image-x86_64: vmlinux is not ELF64" >&2
    exit 1
}
python3 - "$BUILD/$KIMAGE" <<'EOF'
import struct, sys
with open(sys.argv[1], "rb") as f:
    hdr = f.read(0x300)
assert hdr[0x1FE:0x200] == b"\x55\xaa", "no boot flag"
assert hdr[0x202:0x206] == b"HdrS", "no setup header magic"
ver = struct.unpack_from("<H", hdr, 0x206)[0]
assert ver >= 0x0206, f"boot protocol {ver:#x} too old"
print(f"bzImage: boot protocol {ver >> 8}.{ver & 0xff}, "
      f"setup_sects {hdr[0x1F1]}")
EOF

# init, the daemon, the resource worker: raw-syscall static
# programs.  The
# worker's kexec path reloads the kernel by file, so it is
# compiled with the very command line the stub will hand
# the first boot - the restarted kernel is the same kernel
# with the same parameters.
#
# The three are entered at their C _start with the kernel's
# own stack alignment, not the C ABI's call alignment, so
# on x86_64 the compiler must not emit aligned SSE spills
# (a movaps to the ABI-assumed offset faults #GP on the
# entry stack - the aarch64 seat's code has no such
# instruction).  These programs use no floating point;
# the flag set is the architecture's freestanding form.
SVCUSERFLAGS="-mno-sse -mno-sse2 -mno-mmx -mno-80387"
"$UCC" -nostdlib -ffreestanding -static -O2 $SVCUSERFLAGS \
    -I"$ROOT/freestanding-include" \
    -DTINYCSVC_MODULE_PARAMS="\"$MODULE_PARAMS\"" \
    -o "$SVC_OUT/rootfs-peer-x86_64/init" "$HERE/src/init.c"
"$UCC" -nostdlib -ffreestanding -static -O2 $SVCUSERFLAGS \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-peer-x86_64/svcd" "$HERE/src/svcd.c"
"$UCC" -nostdlib -ffreestanding -static -O2 $SVCUSERFLAGS \
    -I"$ROOT/freestanding-include" \
    -DSVCWORK_MIG_CPU=$MIG_CPU \
    -DSVCWORK_BLOCK_SIZE=$POOL_BLOCK \
    -DSVCWORK_CMDLINE="\"$CMDLINE\"" \
    -o "$SVC_OUT/rootfs-peer-x86_64/svcwork" "$HERE/src/svcwork.c"
# the confidential-computing assistants: sevcd and tdxcd,
# the service-side halves of the SEV and TDX assistant
# faces - the daemon reaches them with the operations the
# flat program executes.  Built from the same raw-syscall
# userland as the daemon.
"$UCC" -nostdlib -ffreestanding -static -O2 $SVCUSERFLAGS \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-peer-x86_64/sevcd" \
    "$HERE/src/sevcd.c" "$HERE/src/sevcd-core.c" \
    "$ROOT/vendor-tinycc/lib/tinycsnp-ld.c" \
    "$ROOT/vendor-tinycc/lib/tinycsha384.c"
"$UCC" -nostdlib -ffreestanding -static -O2 $SVCUSERFLAGS \
    -I"$ROOT/freestanding-include" \
    -o "$SVC_OUT/rootfs-peer-x86_64/tdxcd" \
    "$HERE/src/tdxcd.c" "$HERE/src/tdxcd-core.c"

# the channel module, against this kernel build
make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
     CROSS_COMPILE="$CROSS" M="$HERE/src" modules
cp "$HERE/src/tinycsvc.ko" "$SVC_OUT/rootfs-peer-x86_64/"

# initramfs: pass 1 without the boot parts, then the final
# image whose rootfs carries them for the self-restart.
# (No fixed-point iteration as on the aarch64 seat: nothing
# in the boot data names the initramfs size - the stub
# reads it from the service image header at boot and writes
# it into the boot parameters it builds.)
build_initrd() { # $1 = list file, $2 = out gz
    "$BUILD/usr/gen_init_cpio" "$1" > "$2.cpio"
    gzip -9 -c "$2.cpio" > "$2"
}
write_list() { # $1 = list file, $2 = with boot parts (0/1)
    {
        echo "dir /dev 755 0 0"
        echo "nod /dev/console 600 0 0 c 5 1"
        echo "nod /dev/null 666 0 0 c 1 3"
        echo "dir /fat 755 0 0"
        echo "dir /ext4 755 0 0"
        echo "dir /ntfs 755 0 0"
        echo "dir /sys 755 0 0"
        echo "file /init $SVC_OUT/rootfs-peer-x86_64/init 755 0 0"
        echo "file /svcd $SVC_OUT/rootfs-peer-x86_64/svcd 755 0 0"
        echo "file /svcwork $SVC_OUT/rootfs-peer-x86_64/svcwork 755 0 0"
        echo "file /sevcd $SVC_OUT/rootfs-peer-x86_64/sevcd 755 0 0"
        echo "file /tdxcd $SVC_OUT/rootfs-peer-x86_64/tdxcd 755 0 0"
        echo "file /tinycsvc.ko $SVC_OUT/rootfs-peer-x86_64/tinycsvc.ko 644 0 0"
        echo "file /peer $HERE/peer-marker 644 0 0"
        if [ "$2" = 1 ]; then
            echo "file /kernel $BUILD/$KIMAGE 644 0 0"
            echo "file /initrd.img $SVC_OUT/initrd-peer-x86_64-pass1.cpio.gz 644 0 0"
        fi
    } > "$1"
}
echo "tinyc service image, peer seat" > "$HERE/peer-marker"

write_list "$SVC_OUT/rootfs-peer-x86_64/list1" 0
build_initrd "$SVC_OUT/rootfs-peer-x86_64/list1" \
             "$SVC_OUT/initrd-peer-x86_64-pass1.cpio.gz"
write_list "$SVC_OUT/rootfs-peer-x86_64/list2" 1
build_initrd "$SVC_OUT/rootfs-peer-x86_64/list2" \
             "$SVC_OUT/initrd-peer-x86_64.cpio.gz"

# the boot data template: the image's third component,
# where the aarch64 image carries a device tree.  Page 0 is
# the boot_params page (the stub zeroes it and copies the
# bzImage's own setup header into it), the command line
# sits at +0x1000, and the rest is the workspace the stub
# builds the service's ACPI table set in (+0x10000).
python3 - "$CMDLINE" "$SVC_OUT/svc-boot-data-x86_64.bin" <<'EOF'
import sys
cmdline, out = sys.argv[1], sys.argv[2]
img = bytearray(0x110000)   # +0x10000: 1 MiB ACPI shadow workspace
enc = cmdline.encode() + b"\0"
assert len(enc) <= 0x1000, len(enc)
img[0x1000:0x1000 + len(enc)] = enc
with open(out, "wb") as f:
    f.write(img)
print(f"svc-boot-data-x86_64.bin: {len(img)} bytes, "
      f"cmdline {len(enc)} bytes")
EOF

# pack: header, then 4096-aligned kernel / initrd / boot
# data, in the TSVI container
python3 - "$BUILD/$KIMAGE" "$SVC_OUT/initrd-peer-x86_64.cpio.gz" \
        "$SVC_OUT/svc-boot-data-x86_64.bin" \
        "$SVC_OUT/service-x86_64-peer-none.img" <<'EOF'
import struct, sys

kpath, ipath, dpath, out = sys.argv[1:5]
def rd(p):
    with open(p, "rb") as f:
        return f.read()
kernel, initrd, dtb = rd(kpath), rd(ipath), rd(dpath)
def align(n):
    return (n + 4095) & ~4095
hdr = 4096
koff = hdr
ioff = koff + align(len(kernel))
doff = ioff + align(len(initrd))
total = doff + align(len(dtb))
img = bytearray(total)
struct.pack_into("<IIQQQQQQ", img, 0, 0x49565354, 1, koff,
                 len(kernel), ioff, len(initrd), doff,
                 len(dtb))
img[koff:koff + len(kernel)] = kernel
img[ioff:ioff + len(initrd)] = initrd
img[doff:doff + len(dtb)] = dtb
with open(out, "wb") as f:
    f.write(img)
print(f"service-x86_64-peer-none.img: total {len(img)} bytes "
      f"(kernel {len(kernel)}, initrd {len(initrd)}, "
      f"boot data {len(dtb)})")
EOF

# the partition plan the stub partitions by, packed from
# the same constants (layout: tinycsvc-peer.h; the C
# structure is 176 bytes with its alignment padding).
# The kernel's runtime footprint comes from the bzImage's
# own header: init_size, the bytes the decompressor and
# the kernel it extracts need from the load address - the
# stub reserves that span and zeroes everything past the
# file bytes, the loader's half of the boot contract.
KERNEL_MEM_SIZE=$(python3 - "$BUILD/$KIMAGE" <<'PYEOF'
import struct, sys
with open(sys.argv[1], "rb") as f:
    f.seek(0x260)
    print(struct.unpack("<I", f.read(4))[0])
PYEOF
)
python3 - "$SVC_OUT/peerplan-x86_64.bin" <<EOF
import struct

plan = struct.pack(
    "<II12Q7I4x5Q",
    0x31505054, 2,
    $PAYLOAD_PA, $KERNEL_PA, $INITRD_PA, $BOOT_DATA_PA,
    $DESC_PA,
    $WINDOW_PA, $LEDGER_PA, $LEDGER_SIZE,
    $POOL_PA, $POOL_SIZE, $POOL_BLOCK,
    $SVC_BOOT_APIC,
    $FLAT_CPU_MASK, $SVC_CPU_MASK, $MIG_CPU,
    $BELL_TO_SVC, $BELL_TO_FLAT, $RSRC_TO_FLAT, 0,
    $SVC_MEM_BASE, $SVC_MEM_SIZE,
    $FLAT_MEM_BASE, $FLAT_MEM_SIZE,
    $KERNEL_MEM_SIZE)
assert len(plan) == 176, len(plan)
with open("$SVC_OUT/peerplan-x86_64.bin", "wb") as f:
    f.write(plan)
print(f"peerplan-x86_64.bin: {len(plan)} bytes, "
      f"kernel footprint $KERNEL_MEM_SIZE")
EOF
