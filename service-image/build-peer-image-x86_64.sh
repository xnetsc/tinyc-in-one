#!/usr/bin/env bash
# build-peer-image-x86_64.sh - build the x86_64 service
# image for the peer seat: the minimal service kernel,
# channel module, init and daemon, plus the resource
# worker, the boot parts the service restarts itself from,
# and the partition plan the entry stub partitions by.  The aarch64 peer image is
# build-peer-image.sh; the two scripts differ only in the
# architecture's own mechanics (a bzImage and its boot
# protocol in place of an Image and a device tree).  The
# full kernel and its rootfs also carry this seat's SGX
# and Docker capability rows (the two fragments merged
# below and the userland overlay assembled from the
# components cache); the first stage carries neither.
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
if [ ! -d "$LINUX_SRC" ]; then
    echo "build-peer-image-x86_64: kernel source tree not found: $LINUX_SRC" >&2
    echo "build-peer-image-x86_64: set LINUX_SRC to an unpacked Linux 6.6.58 tree" >&2
    exit 1
fi
SVC_OUT="${SVC_OUT:-$HOME/workspace/envs/linux-svc/out}"
BUILD="$HOME/workspace/envs/linux-svc/build-x86_64-peer"
JOBS="${JOBS:-3}"

# The two kernels of the two-stage start are built in two
# build trees, and the hibernation machinery will only
# restore an image the restoring kernel accepts as its
# own kind - on arm64 the recorded invariant is the
# UTS_VERSION string alone, and left to themselves the
# two trees stamp different build numbers and dates into
# it.  Pin both inputs so the two kernels carry the same
# version string; the pair is checked against each other
# after the builds, below.
export KBUILD_BUILD_VERSION=1
export KBUILD_BUILD_TIMESTAMP="tinyc service image"
KARCH=x86
CROSS=""
UCC="x86_64-linux-gnu-gcc"
KIMAGE=arch/x86/boot/bzImage

# ---- the partition (single source) ----
# RAM on the reference machine is 2 GiB.  The flat program
# keeps the low memory it has always used (its payload base
# is the x86_64 flat base); the shared regions sit above
# it; the service partition is the top half, placed as on
# the aarch64 seat so the two seats' maps read alike.  The
# half is sized by this seat's userland: the SGX + Docker
# closure the capability list carries weighs ~223 MiB
# unpacked, init's root move holds the image content twice
# (the initial rootfs and the tmpfs it is copied onto),
# and the container runtime works on top of that - the
# quarter this seat had before those rows landed left the
# full stage no room to unpack itself.
SVC_MEM_BASE=0x40000000
SVC_MEM_SIZE=0x40000000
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
# The first stage boots on a line of its own, the shared
# one plus nr_cpus=1.  maxcpus caps only the boot-time
# bring-up: the machine's other CPUs stay in the present
# mask, and the x86 hibernation restore path the first
# stage runs wakes every present but offline CPU before
# its jump (hibernate_resume_nonboot_cpu_disable in
# arch/x86/power/cpu.c calls cpuhp_smt_enable, both of
# whose gates pass unconditionally in the pinned tree).
# The first CPU it reaches is logical 1, the flat
# side's, and the INIT sent to wake it resets that CPU
# and reruns the firmware, so a restore never completes
# and the seat loops on restore and reset (round 255,
# measured on the snap seat).  The first stage owns one
# CPU for its whole life and is never the side a CPU
# handover is asked of - the handovers are the full
# kernel's work - so its kernel manages one CPU in
# total: nr_cpus bounds the managed set itself.  The
# full kernel keeps the shared line and the full set.
PARAMS="tinycsvc.window_pa=$WINDOW_PA"
PARAMS="$PARAMS tinycsvc.bell_gsi=$BELL_TO_SVC"
PARAMS="$PARAMS tinycsvc.bell_vec=$BELL_TO_FLAT"
PARAMS="$PARAMS tinycsvc.rsrc_vec=$RSRC_TO_FLAT"
PARAMS="$PARAMS tinycsvc.flat_apic=$FLAT_BOOT_APIC"
PARAMS="$PARAMS tinycsvc.ledger_pa=$LEDGER_PA"
PARAMS="$PARAMS tinycsvc.pool_pa=$POOL_PA"
PARAMS="$PARAMS tinycsvc.pool_size=$POOL_SIZE"
PARAMS="$PARAMS tinycsvc.pool_block=$POOL_BLOCK"
CMDLINE="console=hvc0 maxcpus=1 nohz=off $PARAMS"
STAGE1_CMDLINE="console=hvc0 maxcpus=1 nr_cpus=1 nohz=off $PARAMS"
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

mkdir -p "$BUILD" "$SVC_OUT"
# the full stage's initramfs lists are generated below by
# walking this directory, so it starts empty on every
# build: no file from an earlier build can leak into the
# image through the walk
rm -rf "$SVC_OUT/rootfs-peer-x86_64"
mkdir -p "$SVC_OUT/rootfs-peer-x86_64"

# the SGX + Docker userland components (the capability
# list's two rows for this seat) live in a persistent
# cache the fetch script fills; fetch what is missing
# before any long work, so an unprovisioned machine fails
# here with the remedy named, not after the kernel builds
SGX_CACHE="${SGX_DOCKER_CACHE:-$HOME/workspace/envs/sgx-docker}"
sgx_components_present() {
    [ -x "$SGX_CACHE/docker-static/docker/dockerd" ] \
    && ls "$SGX_CACHE"/sgx-psw/sgx-aesm-service_*.deb \
          >/dev/null 2>&1 \
    && ls "$SGX_CACHE"/sgx-psw/libsgx-urts_*.deb \
          >/dev/null 2>&1 \
    && [ -e "$SGX_CACHE/noble-libs/libprotobuf.so.32" ] \
    && [ -x /usr/sbin/xtables-nft-multi ]
}
if ! sgx_components_present; then
    bash "$HERE/fetch-sgx-docker-components.sh"
fi
if ! sgx_components_present; then
    echo "build-peer-image-x86_64: SGX + Docker components" \
         "still incomplete in $SGX_CACHE after the fetch" \
         "script ran" >&2
    exit 1
fi

# ----------------------------------------------------------------
# the kernel configurations are regenerated from the
# fragment set on every build.  A configuration is a
# pure function of the tinyconfig base, the fragments
# merged over it and the configurator's closure of
# both, and nothing else may shape it: a merge that
# runs only when a tree is created freezes whatever
# the tree's history holds, so a fragment that gains,
# drops or changes a symbol outside the contract
# lists below leaves an existing tree's configuration
# untouched, and a hand-edited .config survives the
# same way.  So the configuration is rebuilt from the
# fragments on every build, before the sentinel pass
# and the contract check judge it.  The rebuild runs
# in a scratch tree beside the build tree, with the
# creation flow's own commands, and replaces the
# tree's .config only when the result differs, so a
# build whose recipe did not change leaves the tree's
# incremental state untouched.
# ----------------------------------------------------------------
regen_config() {
    # $1 the kernel build tree; the rest are the
    # fragments of this kernel's recipe, in merge order
    local tree="$1"; shift
    local scratch="$tree.regen"
    rm -rf "$scratch"
    mkdir -p "$scratch"
    make -C "$LINUX_SRC" O="$scratch" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" tinyconfig
    "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m \
        -O "$scratch" "$scratch/.config" "$@"
    make -C "$LINUX_SRC" O="$scratch" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" olddefconfig
    if ! cmp -s "$scratch/.config" "$tree/.config"; then
        cp "$scratch/.config" "$tree/.config"
    fi
    rm -rf "$scratch"
}

regen_config "$BUILD" "$HERE/svc.fragment" \
    "$HERE/svc-peer.fragment" \
    "$HERE/svc-peer-x86_64.fragment" \
    "$HERE/svc-x86_64-sgx.fragment" \
    "$HERE/svc-docker.fragment"
# the sentinel pass runs on every build, over the
# regenerated configuration: as in build-peer-image.sh,
# merge_config.sh can silently drop the fragments;
# verify the sentinels actually landed and redo the
# merge with an explicit KCONFIG_CONFIG if any did
# not.
for sym in CONFIG_64BIT CONFIG_SMP CONFIG_ACPI \
           CONFIG_HOTPLUG_CPU CONFIG_KEXEC_FILE \
           CONFIG_VIRTIO_CONSOLE CONFIG_SYSFS \
           CONFIG_X86_SGX CONFIG_OVERLAY_FS; do
    if ! grep -q "^$sym=y" "$BUILD/.config"; then
        KCONFIG_CONFIG="$BUILD/.config" \
        "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m \
            "$BUILD/.config" "$HERE/svc.fragment" \
            "$HERE/svc-peer.fragment" \
            "$HERE/svc-peer-x86_64.fragment" \
            "$HERE/svc-x86_64-sgx.fragment" \
            "$HERE/svc-docker.fragment"
        make -C "$LINUX_SRC" O="$BUILD" ARCH=$KARCH \
             CROSS_COMPILE="$CROSS" olddefconfig
        break
    fi
done
# the peer seat's kernel contract, verified on every build,
# not just the first: a 64-bit SMP kernel with ACPI, the
# hotplug and file-kexec paths the seat's mechanics use,
# the block driver the service reaches the assigned disks
# through, the SGX driver and the container runtime's
# load-bearing symbols (the capability list's SGX and
# Docker rows: namespaces, cgroups, the nftables core,
# overlay storage, seccomp filtering, script binfmt,
# tmpfs), and no 16550 driver - the machine's serial
# console is an operator device, the flat program's alone.
for sym in CONFIG_64BIT CONFIG_SMP CONFIG_ACPI \
           CONFIG_X86_LOCAL_APIC CONFIG_X86_IO_APIC \
           CONFIG_RELOCATABLE \
           CONFIG_HOTPLUG_CPU CONFIG_KEXEC CONFIG_KEXEC_FILE \
           CONFIG_VIRTIO_MENU CONFIG_VIRTIO_PCI \
           CONFIG_VIRTIO_BLK \
           CONFIG_HIBERNATION CONFIG_HIBERNATION_SNAPSHOT_DEV \
           CONFIG_VIRTIO_CONSOLE CONFIG_SYSFS \
           CONFIG_X86_SGX CONFIG_KALLSYMS \
           CONFIG_MULTIUSER CONFIG_NAMESPACES CONFIG_USER_NS \
           CONFIG_CGROUPS CONFIG_MEMCG CONFIG_NF_TABLES \
           CONFIG_OVERLAY_FS CONFIG_SECCOMP_FILTER \
           CONFIG_BINFMT_SCRIPT CONFIG_TMPFS; do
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
# worker's kexec path reloads by file, so it is compiled
# with the very command line the stub will hand the first
# boot - since the two-stage start (round 237) the files
# it reloads are the stage-1 pair, and the stage-1 agent
# hands this same command line to the full kernel.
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
    -o "$SVC_OUT/rootfs-peer-x86_64/svcd" "$HERE/src/svcd.c" \
    "$ROOT/vendor-tinycc/lib/tinycsha384.c"
"$UCC" -nostdlib -ffreestanding -static -O2 $SVCUSERFLAGS \
    -I"$ROOT/freestanding-include" \
    -DSVCWORK_MIG_CPU=$MIG_CPU \
    -DSVCWORK_BLOCK_SIZE=$POOL_BLOCK \
    -DSVCWORK_CMDLINE="\"$STAGE1_CMDLINE\"" \
    -o "$SVC_OUT/rootfs-peer-x86_64/svcwork" "$HERE/src/svcwork.c"

# ----------------------------------------------------------------
# the channel module: one build per kernel, each in a
# module directory of its own beside src/, and each
# verified against its kernel before it ships.
#
# The two kernels' configurations diverge in fields
# struct module carries - the full kernel's KALLSYMS
# against the first stage's lack of it is this seat's
# standing case - and a module compiled against one
# kernel is refused by the other at load time over the
# struct's size alone.  A module directory shared by
# the two builds defeats the per-kernel builds the
# call sites intend: the second build finds the first
# build's artifacts in place (the .ko, its recorded
# provenance, its Module.symvers) and compiles
# nothing, and the one module lands in both rootfs.
# So each kernel's module is built fresh from the
# sources in a directory of its own (a sibling of
# src/, so the module Makefile's header path, written
# relative to src/'s place in the tree, resolves as
# it does for src/), and the product is checked
# against a probe module built against the same tree
# before it is copied anywhere: the probe's vermagic
# and its .gnu.linkonce.this_module section size are
# that tree's own by construction, and the channel
# module must match both.  The size is the very
# quantity the kernel itself checks at load time.
# ----------------------------------------------------------------
build_channel_module() {
    # $1 the kernel build tree; $2 the module build
    # directory (this kernel's alone); $3 the rootfs
    # directory the module ships in; $4 the kernel's
    # name, for error reports
    local tree="$1" moddir="$2" dest="$3" kname="$4"
    local probedir="$moddir-probe"
    rm -rf "$moddir" "$probedir"
    mkdir -p "$moddir" "$probedir"
    cp "$HERE/src/Makefile" "$HERE/src/tinycsvc.c" \
       "$moddir/"
    make -C "$LINUX_SRC" O="$tree" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" M="$moddir" modules
    printf '#include <linux/module.h>\nMODULE_LICENSE("GPL");\n' \
        > "$probedir/probe.c"
    printf 'obj-m := probe.o\n' > "$probedir/Makefile"
    make -C "$LINUX_SRC" O="$tree" ARCH=$KARCH \
         CROSS_COMPILE="$CROSS" M="$probedir" modules
    local ko_vm probe_vm ko_sz probe_sz
    ko_vm=$(readelf -p .modinfo "$moddir/tinycsvc.ko" |
            sed -n 's/.*vermagic=//p' |
            sed 's/[[:space:]]*$//')
    probe_vm=$(readelf -p .modinfo "$probedir/probe.ko" |
               sed -n 's/.*vermagic=//p' |
               sed 's/[[:space:]]*$//')
    ko_sz=$(readelf -SW "$moddir/tinycsvc.ko" |
            awk '{ for (i = 1; i <= NF; i++)
                     if ($i == ".gnu.linkonce.this_module")
                       print $(i + 4) }')
    probe_sz=$(readelf -SW "$probedir/probe.ko" |
               awk '{ for (i = 1; i <= NF; i++)
                     if ($i == ".gnu.linkonce.this_module")
                       print $(i + 4) }')
    if [ -z "$ko_vm" ] || [ -z "$probe_vm" ] ||
       [ -z "$ko_sz" ] || [ -z "$probe_sz" ] ||
       [ "$ko_vm" != "$probe_vm" ] ||
       [ "$ko_sz" != "$probe_sz" ]; then
        echo "build-peer-image-x86_64: the channel" \
             "module for the $kname kernel does not" \
             "match that kernel (vermagic '$ko_vm'" \
             "against the tree's own '$probe_vm'," \
             "struct module size $ko_sz against" \
             "$probe_sz)" >&2
        exit 1
    fi
    cp "$moddir/tinycsvc.ko" "$dest/"
}

# the stage-1 kernel and its agent (round 237): the stub
# boots this kernel, not the full one.  It carries the
# disk drivers, the channel module, the snapshot agent
# and the hibernation machinery - no network, no device
# probing beyond the boot path, everything built in; the
# serial console stays the flat side's here too (the
# agent reports over the virtio console, like the full
# service).  It reaches basic IO, publishes what the
# reserved area's snapshot header says, and waits for the
# flat side's decision: kexec the full kernel, or restore
# the snapshot.
SBUILD="$HOME/workspace/envs/linux-svc/build-x86_64-stage1"
mkdir -p "$SBUILD" "$SVC_OUT/rootfs-stage1-x86_64"
regen_config "$SBUILD" "$HERE/svc-stage1.fragment" \
    "$HERE/svc-stage1-x86_64.fragment"
# the same sentinel pass as the full kernel above,
# for the stage-1 config: verify the sentinels
# landed in the regenerated configuration, re-merge
# once if any did not, and only then is a
# still-missing sentinel a defect
for sym in CONFIG_HIBERNATION CONFIG_HIBERNATION_SNAPSHOT_DEV \
           CONFIG_KEXEC_FILE CONFIG_VIRTIO_BLK \
           CONFIG_VIRTIO_CONSOLE CONFIG_MODULES \
           CONFIG_ACPI CONFIG_RELOCATABLE CONFIG_DEVTMPFS; do
    if ! grep -q "^$sym=y" "$SBUILD/.config"; then
        KCONFIG_CONFIG="$SBUILD/.config" \
        "$LINUX_SRC/scripts/kconfig/merge_config.sh" -m \
            "$SBUILD/.config" "$HERE/svc-stage1.fragment" \
            "$HERE/svc-stage1-x86_64.fragment"
        make -C "$LINUX_SRC" O="$SBUILD" ARCH=$KARCH \
             CROSS_COMPILE="$CROSS" olddefconfig
        break
    fi
done
for sym in CONFIG_HIBERNATION CONFIG_HIBERNATION_SNAPSHOT_DEV \
           CONFIG_KEXEC_FILE CONFIG_VIRTIO_BLK \
           CONFIG_VIRTIO_CONSOLE CONFIG_MODULES \
           CONFIG_ACPI CONFIG_RELOCATABLE CONFIG_DEVTMPFS; do
    grep -q "^$sym=y" "$SBUILD/.config" || {
        echo "build-peer-image-x86_64: stage-1 $sym missing" \
             "in .config" >&2
        exit 1
    }
done
if grep -q "^CONFIG_SERIAL_8250=y" "$SBUILD/.config"; then
    echo "build-peer-image-x86_64: stage-1 CONFIG_SERIAL_8250" \
         "is on: the serial console is the flat side's" >&2
    exit 1
fi
make -C "$LINUX_SRC" O="$SBUILD" ARCH=$KARCH \
     CROSS_COMPILE="$CROSS" -j"$JOBS" \
     "$(basename "$KIMAGE")" modules
build_channel_module "$SBUILD" \
    "$HERE/mod-stage1-x86_64" \
    "$SVC_OUT/rootfs-stage1-x86_64" "first-stage"
"$UCC" -nostdlib -ffreestanding -static -O2 $SVCUSERFLAGS \
    -I"$ROOT/freestanding-include" \
    -DTINYCSVC_MODULE_PARAMS="\"$MODULE_PARAMS\"" \
    -DSNAPSTAGE_CMDLINE="\"$CMDLINE\"" \
    -o "$SVC_OUT/rootfs-stage1-x86_64/snapstage" \
    "$HERE/src/snapstage.c" \
    "$ROOT/vendor-tinycc/lib/tinycsha384.c"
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
build_channel_module "$BUILD" \
    "$HERE/mod-peer-x86_64" \
    "$SVC_OUT/rootfs-peer-x86_64" "full"

# the SGX + Docker userland overlay (the container
# runtime, the SGX platform software and the dynamic
# closure they link), assembled over the base files
# above: it is part of the full stage's rootfs, so it is
# in the core archive and in the image identity.  The
# assembly reports its library closure; the one missing
# entry it may legitimately report is an architectural
# enclave's interpreter string (a path from the vendor's
# build farm - enclave binaries are loaded by the CPU
# through the driver and never use a host interpreter).
# Any other missing entry is a hole in the closure and
# fails the build.
bash "$HERE/assemble-sgx-docker-rootfs.sh" \
     "$SVC_OUT/rootfs-peer-x86_64" \
     > "$SVC_OUT/overlay-x86_64.log" 2>&1 || {
    cat "$SVC_OUT/overlay-x86_64.log" >&2
    echo "build-peer-image-x86_64: overlay assembly failed" >&2
    exit 1
}
cat "$SVC_OUT/overlay-x86_64.log"
if grep "closure MISSING" "$SVC_OUT/overlay-x86_64.log" \
   | grep -v "(interp of " | grep -q .; then
    echo "build-peer-image-x86_64: the overlay's library" \
         "closure has missing entries (see" \
         "$SVC_OUT/overlay-x86_64.log)" >&2
    exit 1
fi

# the two kernels must carry the same UTS_VERSION (see
# the pinning note at the top)
UTS_FULL=$(grep '^#define UTS_VERSION' \
    "$BUILD/include/generated/utsversion.h")
UTS_S1=$(grep '^#define UTS_VERSION' \
    "$SBUILD/include/generated/utsversion.h")
if [ "$UTS_FULL" != "$UTS_S1" ]; then
    echo "build-peer-image-x86_64: kernel version strings" \
         "differ ($UTS_FULL vs $UTS_S1): a snapshot taken" \
         "by the full kernel would be refused by the" \
         "first stage's restore" >&2
    exit 1
fi

# initramfs, two stages (round 237): the full stage's
# core (F1) and the stage-1 core (S1) are built first;
# the image identity hashes both kernels and both cores.
# Then the carrying archives: the stage-1 restart
# archive (the full kernel with F1 as its initrd - what
# the full stage's final carries for the resource
# worker's kexec; a service restarted this way runs the
# core rootfs, the same one-restart shape the one-stage
# image had), the full stage's final (the stage-1 kernel
# and the restart archive), and the stage-1 boot archive
# the stub actually boots (the full kernel with the full
# final as its initrd - the handover is the primary boot
# path, so it delivers the full final, not the core).
# No archive nests another carrying archive's final
# form, so no size fixed point exists.
build_initrd() { # $1 = gen_init_cpio, $2 = list, $3 = out gz
    "$1" "$2" > "$3.cpio"
    gzip -9 -c "$3.cpio" > "$3"
}
write_list_full() { # $1 = list file, $2 = final (0/1)
    # the device nodes and mount points are list entries
    # of their own (they are not files in the rootfs
    # directory); everything else - the base programs and
    # the SGX + Docker overlay alike - is enumerated by
    # walking the assembled rootfs directory, so what the
    # walk sees is exactly what ships
    {
        echo "dir /dev 755 0 0"
        echo "nod /dev/console 600 0 0 c 5 1"
        echo "nod /dev/null 666 0 0 c 1 3"
        echo "dir /fat 755 0 0"
        echo "dir /ext4 755 0 0"
        echo "dir /ntfs 755 0 0"
        echo "dir /sys 755 0 0"
        (cd "$SVC_OUT/rootfs-peer-x86_64" && \
         find . -mindepth 1 | LC_ALL=C sort | \
         while read -r p; do
            rel="${p#./}"
            f="$SVC_OUT/rootfs-peer-x86_64/$rel"
            if [ -L "$f" ]; then
                echo "slink /$rel $(readlink "$f") 777 0 0"
            elif [ -d "$f" ]; then
                echo "dir /$rel 755 0 0"
            elif [ -f "$f" ]; then
                mode=644; [ -x "$f" ] && mode=755
                echo "file /$rel $f $mode 0 0"
            fi
        done)
        if [ "$2" = 1 ]; then
            echo "file /kernel $SBUILD/$KIMAGE 644 0 0"
            echo "file /initrd.img $SVC_OUT/initrd-stage1-x86_64.cpio.gz 644 0 0"
            echo "file /svcimageid $SVC_OUT/svcimageid 644 0 0"
        fi
    } > "$1"
}
write_list_stage1() { # $1 = list file, $2 = continuation
                      # initrd (empty for the core)
    {
        echo "dir /dev 755 0 0"
        echo "nod /dev/console 600 0 0 c 5 1"
        echo "nod /dev/null 666 0 0 c 1 3"
        echo "file /init $SVC_OUT/rootfs-stage1-x86_64/snapstage 755 0 0"
        echo "file /tinycsvc.ko $SVC_OUT/rootfs-stage1-x86_64/tinycsvc.ko 644 0 0"
        if [ -n "$2" ]; then
            echo "file /kernel $BUILD/$KIMAGE 644 0 0"
            echo "file /initrd.img $2 644 0 0"
            echo "file /svcimageid $SVC_OUT/svcimageid 644 0 0"
        fi
    } > "$1"
}
echo "${PEER_MARKER_TEXT:-tinyc service image, peer seat}" \
    > "$HERE/peer-marker"
cp "$HERE/peer-marker" "$SVC_OUT/rootfs-peer-x86_64/peer"

write_list_full "$SVC_OUT/list-full-pass1" 0
build_initrd "$BUILD/usr/gen_init_cpio" \
             "$SVC_OUT/list-full-pass1" \
             "$SVC_OUT/initrd-peer-x86_64-pass1.cpio.gz"
write_list_stage1 "$SVC_OUT/rootfs-stage1-x86_64/list1" ""
build_initrd "$SBUILD/usr/gen_init_cpio" \
             "$SVC_OUT/rootfs-stage1-x86_64/list1" \
             "$SVC_OUT/initrd-stage1-core.cpio.gz"
# the image identity: one hash over the two kernels and
# the two core archives (see build-peer-image.sh)
python3 - "$BUILD/$KIMAGE" "$SBUILD/$KIMAGE" \
        "$SVC_OUT/initrd-peer-x86_64-pass1.cpio.gz" \
        "$SVC_OUT/initrd-stage1-core.cpio.gz" \
        "$SVC_OUT/svcimageid" <<'EOF'
import hashlib, sys
h = hashlib.sha384()
for p in sys.argv[1:5]:
    with open(p, "rb") as f:
        h.update(f.read())
with open(sys.argv[5], "wb") as f:
    f.write(h.digest())
print(f"svcimageid: sha384 {h.hexdigest()[:16]}... "
      f"over kernel, stage-1 kernel, core initrds")
EOF
write_list_stage1 "$SVC_OUT/rootfs-stage1-x86_64/list2" \
    "$SVC_OUT/initrd-peer-x86_64-pass1.cpio.gz"
build_initrd "$SBUILD/usr/gen_init_cpio" \
             "$SVC_OUT/rootfs-stage1-x86_64/list2" \
             "$SVC_OUT/initrd-stage1-x86_64.cpio.gz"
write_list_full "$SVC_OUT/list-full-final" 1
build_initrd "$BUILD/usr/gen_init_cpio" \
             "$SVC_OUT/list-full-final" \
             "$SVC_OUT/initrd-peer-x86_64.cpio.gz"
write_list_stage1 "$SVC_OUT/rootfs-stage1-x86_64/list3" \
    "$SVC_OUT/initrd-peer-x86_64.cpio.gz"
build_initrd "$SBUILD/usr/gen_init_cpio" \
             "$SVC_OUT/rootfs-stage1-x86_64/list3" \
             "$SVC_OUT/initrd-stage1-boot.cpio.gz"

# the boot data template: the image's third component,
# where the aarch64 image carries a device tree.  Page 0 is
# the boot_params page (the stub zeroes it and copies the
# bzImage's own setup header into it), the command line
# sits at +0x1000, and the rest is the workspace the stub
# builds the service's ACPI table set in (+0x10000).
python3 - "$STAGE1_CMDLINE" "$SVC_OUT/svc-boot-data-x86_64.bin" <<'EOF'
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
# data, in the TSVI container.  The kernel component is
# the stage-1 kernel and the initrd its final archive:
# what the stub boots is stage 1 (round 237).
python3 - "$SBUILD/$KIMAGE" "$SVC_OUT/initrd-stage1-boot.cpio.gz" \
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
# The kernel the stub boots is the stage-1 kernel, so the
# footprint is the stage-1 bzImage's.
KERNEL_MEM_SIZE=$(python3 - "$SBUILD/$KIMAGE" <<'PYEOF'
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
