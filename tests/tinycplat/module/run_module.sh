#!/bin/bash
# Route A of the VT-x launch ladder: build the kernel-module
# carrier around the same tinycvirt x86 layer sources and run its
# session on this machine.
#
# run_vtx_launch.sh engages this script only when the probe facts
# say VMX is visible to the runner and allowed by
# IA32_FEATURE_CONTROL. Exit 0 only when the module session
# reports ROUTEA-PASS and the module unloads clean.
set -u
set -o pipefail

MOD_DIR=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$MOD_DIR/../../.." && pwd)
cd "$ROOT"
KREL=$(uname -r)
KDIR=/lib/modules/$KREL/build

log() { echo "module: $*"; }

# 1. Stage the layer sources verbatim and prove they are the
#    vendor sources, byte for byte.
mkdir -p "$MOD_DIR/layer"
for f in tinycvirt-x86_64.c tinycvirt.c tinycvirt-internal.h; do
    cp "vendor-tinycc/lib/$f" "$MOD_DIR/layer/$f"
done
# The ops file is staged under a .S name: kbuild has an assembly
# rule for .S only, where the vendor tree spells it .s. The bytes
# are the vendor bytes; both hashes are printed and compared.
cp vendor-tinycc/lib/tinycvirt-x86_64-ops.s \
   "$MOD_DIR/layer/tinycvirt-x86_64-ops.S"
a=$(sha256sum vendor-tinycc/lib/tinycvirt-x86_64.c | cut -d' ' -f1)
b=$(sha256sum "$MOD_DIR/layer/tinycvirt-x86_64.c" | cut -d' ' -f1)
log "layer source sha256=$a staged sha256=$b"
a2=$(sha256sum vendor-tinycc/lib/tinycvirt-x86_64-ops.s | cut -d' ' -f1)
b2=$(sha256sum "$MOD_DIR/layer/tinycvirt-x86_64-ops.S" | cut -d' ' -f1)
log "layer ops source sha256=$a2 staged sha256=$b2"
if [ "$a" != "$b" ] || [ "$a2" != "$b2" ]; then
    log "FAIL staged layer differs from the vendor source"
    exit 1
fi

# 2. Kernel headers for the running kernel.
if [ ! -d "$KDIR" ]; then
    log "kernel headers for $KREL not present; installing linux-headers-$KREL"
    sudo apt-get update -qq
    sudo apt-get install -y -qq "linux-headers-$KREL" || true
fi
if [ ! -d "$KDIR" ]; then
    log "FAIL no kernel build tree at $KDIR"
    exit 1
fi
log "kernel build tree $KDIR"

# 3. KVM must not own VMX when this module runs: unload it, so the
#    module is the only VMX owner on the machine.
if lsmod | grep -q '^kvm_intel'; then
    sudo rmmod kvm_intel || { log "FAIL rmmod kvm_intel"; exit 1; }
fi
if lsmod | grep -q '^kvm '; then
    sudo rmmod kvm || { log "FAIL rmmod kvm"; exit 1; }
fi
if lsmod | grep -q '^kvm'; then
    log "FAIL kvm still loaded"
    exit 1
fi
log "kvm modules unloaded; this module will be the VMX owner"

# 4. Build.
gcc_inc=$(gcc -print-file-name=include)
log "compiler include dir $gcc_inc (stddef.h: $(ls "$gcc_inc/stddef.h" 2>/dev/null || echo MISSING))"
if ! make -C "$KDIR" M="$MOD_DIR" modules > "$MOD_DIR/build.log" 2>&1; then
    log "FAIL module build"
    tail -40 "$MOD_DIR/build.log"
    exit 1
fi
log "module built"
tail -5 "$MOD_DIR/build.log"

# 5. Load, collect the module's own log lines, unload.
if ! sudo insmod "$MOD_DIR/tinycvirt_routea.ko"; then
    log "FAIL insmod"
    sudo dmesg | tail -20
    exit 1
fi
log "insmod ok"
sudo dmesg | grep 'tinycvirt-mod' | tail -40
if ! sudo dmesg | grep -q 'tinycvirt-mod: ROUTEA-PASS'; then
    log "FAIL no ROUTEA-PASS in the module log"
    sudo rmmod tinycvirt_routea || true
    exit 1
fi
if ! sudo rmmod tinycvirt_routea; then
    log "FAIL rmmod"
    exit 1
fi
if ! sudo dmesg | grep -q 'tinycvirt-mod: exit clean'; then
    log "FAIL no clean exit line after rmmod"
    exit 1
fi
log "PASS route A module session verified and unloaded clean"
exit 0
