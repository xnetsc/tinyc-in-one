#!/bin/bash
# eVMCS route of the VT-x launch ladder: build the kernel-module
# carrier that presents the same tinycvirt x86 layer sources over
# a Hyper-V enlightened VMCS, and run its session on this
# machine.
#
# Exit 0 only when the module session reports EVMCS-PASS and the
# module unloads clean. When the hypervisor does not expose
# eVMCS to this guest, the module prints EVMCS-NOT-EXPOSED (with
# the EVMCS-CAP evidence line) and this script exits 1: that is
# an environment fact, reported as such, never papered over.
set -u
set -o pipefail

MOD_DIR=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$MOD_DIR/../../.." && pwd)
cd "$ROOT"
KREL=$(uname -r)
KDIR=/lib/modules/$KREL/build

log() { echo "module-evmcs: $*"; }

# 1. Stage the layer sources verbatim and prove they are the
#    vendor sources, byte for byte.
mkdir -p "$MOD_DIR/layer"
for f in tinycvirt-x86_64.c tinycvirt.c tinycvirt-internal.h; do
    cp "vendor-tinycc/lib/$f" "$MOD_DIR/layer/$f"
done
a=$(sha256sum vendor-tinycc/lib/tinycvirt-x86_64.c | cut -d' ' -f1)
b=$(sha256sum "$MOD_DIR/layer/tinycvirt-x86_64.c" | cut -d' ' -f1)
log "layer source sha256=$a staged sha256=$b"
if [ "$a" != "$b" ]; then
    log "FAIL staged layer differs from the vendor source"
    exit 1
fi

# 2. Prove the committed entry glue is exactly the vendor ops
#    file under the documented transform: drop the four VMCS
#    accessor wrappers evmcs_ops.c reimplements, rename the
#    entry glue. Anything else differing fails the build.
awk '
BEGIN {
    print "# evmcs_glue.S - the vendor tinycvirt-x86_64-ops.s under one"
    print "# documented transform (see run_evmcs_module.sh step 2, which"
    print "# re-derives this file from the vendor source and diffs): the"
    print "# four VMCS accessor wrappers (vmread/vmwrite/vmptrld/vmptrst)"
    print "# are removed - evmcs_ops.c reimplements them against the"
    print "# enlightened VMCS page - and the entry glue is renamed"
    print "# __tinycvirt_x86_enter -> evmcs_asm_enter. Every other line"
    print "# is byte-identical to the vendor file."
    drop = 0
}
/^[ \t]*\.globl[ \t]+/ {
    sym = $2
    if (sym == "tinycvirt_x86_vmread" || sym == "tinycvirt_x86_vmwrite" || \
        sym == "tinycvirt_x86_vmptrld" || sym == "tinycvirt_x86_vmptrst") {
        drop = 1; next
    }
    drop = 0
    if (sym == "__tinycvirt_x86_enter") { print "    .globl evmcs_asm_enter"; next }
    print; next
}
/^[ \t]*\.(section|bss|text)[ \t]/ { drop = 0; print; next }
{
    if (drop) next
    if ($0 ~ /^__tinycvirt_x86_enter:/) { print "evmcs_asm_enter:"; next }
    print
}
' vendor-tinycc/lib/tinycvirt-x86_64-ops.s > "$MOD_DIR/layer/glue-check.S"
if ! diff -q "$MOD_DIR/layer/glue-check.S" "$MOD_DIR/evmcs_glue.S" > /dev/null; then
    log "FAIL evmcs_glue.S is not the vendor ops file under the documented transform"
    diff "$MOD_DIR/layer/glue-check.S" "$MOD_DIR/evmcs_glue.S" | head -20
    exit 1
fi
log "glue provenance ok: evmcs_glue.S == transform(vendor ops)"

# 3. Prove every VMCS field the layer or the payload names has
#    an entry in the eVMCS v1 field table: a field the table
#    lacks would come back as a VMfailInvalid analog mid-run,
#    which must fail here, loudly, instead.
python3 - "$ROOT" "$MOD_DIR" <<'PYEOF'
import re, sys
root, mod = sys.argv[1], sys.argv[2]
hdr = open(root + "/freestanding-include/tinycvirt.h").read()
enc = {}
for m in re.finditer(r"(TINYCVIRT_X86_F_[A-Z0-9_]+)\s*=\s*(0x[0-9A-Fa-f]+)", hdr):
    enc[m.group(1)] = int(m.group(2), 16)
used = set()
for path in (mod + "/layer/tinycvirt-x86_64.c", mod + "/guest.c"):
    src = open(path).read()
    for name in re.findall(r"TINYCVIRT_X86_F_[A-Z0-9_]+", src):
        if name in enc:
            used.add(enc[name])
    for lit in re.findall(r"tinycvirt_x86_vm(?:read|write)\(\s*(0x[0-9A-Fa-f]+)", src):
        used.add(int(lit, 16))
table = open(mod + "/evmcs_table.h").read()
have = {int(m.group(1), 16) for m in re.finditer(r"\{\s*(0x[0-9a-f]+),", table)}
missing = sorted(used - have)
if missing:
    print("module-evmcs: FAIL fields used but absent from the eVMCS v1 table:",
          " ".join("0x%04x" % v for v in missing))
    sys.exit(1)
print("module-evmcs: field coverage ok: %d fields used, all in the eVMCS v1 table"
      % len(used))
PYEOF
if [ $? -ne 0 ]; then
    exit 1
fi

# 4. Kernel headers for the running kernel.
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

# 5. KVM must not own VMX (or an armed VP assist page) when this
#    module runs: unload it, so the module is the only VMX owner
#    on the machine.
if lsmod | grep -q '^kvm_intel'; then
    sudo rmmod kvm_intel || { log "FAIL rmmod kvm_intel"; exit 1; }
fi
if lsmod | grep -q '^kvm_amd'; then
    sudo rmmod kvm_amd || { log "FAIL rmmod kvm_amd"; exit 1; }
fi
if lsmod | grep -q '^kvm '; then
    sudo rmmod kvm || { log "FAIL rmmod kvm"; exit 1; }
fi
if lsmod | grep -q '^kvm'; then
    log "FAIL kvm still loaded"
    exit 1
fi
log "kvm modules unloaded; this module will be the VMX owner"

# 6. Build.
gcc_inc=$(gcc -print-file-name=include)
log "compiler include dir $gcc_inc (stddef.h: $(ls "$gcc_inc/stddef.h" 2>/dev/null || echo MISSING))"
if ! make -C "$KDIR" M="$MOD_DIR" modules > "$MOD_DIR/build.log" 2>&1; then
    log "FAIL module build"
    tail -40 "$MOD_DIR/build.log"
    exit 1
fi
log "module built"
tail -5 "$MOD_DIR/build.log"

# 7. Load, collect the module's own log lines, unload.
if ! sudo insmod "$MOD_DIR/tinycvirt_evmcs.ko"; then
    log "FAIL insmod"
    sudo dmesg | tail -20
    exit 1
fi
log "insmod ok"
sudo dmesg | grep 'tinycvirt-evmcs' | tail -40
if sudo dmesg | grep -q 'tinycvirt-evmcs: EVMCS-NOT-EXPOSED'; then
    log "RESULT eVMCS not exposed by this hypervisor (see EVMCS-CAP line above)"
    sudo rmmod tinycvirt_evmcs || true
    exit 1
fi
if ! sudo dmesg | grep -q 'tinycvirt-evmcs: EVMCS-PASS'; then
    # Bisect reload: when the session reached VM-entry and was
    # refused there (stage 7 or 11), run the whole session once
    # more with the carrier registering its own VP assist page
    # (assist_own=1) instead of reusing the host kernel's - the
    # last presentation axis that can differ. The second load's
    # lines land in the same log; the PASS check below applies
    # to either.
    if sudo dmesg | grep -qE 'tinycvirt-evmcs: EVMCS-FAIL stage=(7|11) '; then
        log "entry refused; bisect reload with assist_own=1"
        sudo rmmod tinycvirt_evmcs || true
        if ! sudo insmod "$MOD_DIR/tinycvirt_evmcs.ko" assist_own=1; then
            log "FAIL insmod (assist_own=1)"
            sudo dmesg | tail -20
            exit 1
        fi
        sudo dmesg | grep 'tinycvirt-evmcs' | tail -40
    fi
fi
if ! sudo dmesg | grep -q 'tinycvirt-evmcs: EVMCS-PASS'; then
    log "FAIL no EVMCS-PASS in the module log"
    sudo rmmod tinycvirt_evmcs || true
    exit 1
fi
if ! sudo rmmod tinycvirt_evmcs; then
    log "FAIL rmmod"
    exit 1
fi
if ! sudo dmesg | grep -q 'tinycvirt-evmcs: exit clean'; then
    log "FAIL no clean exit line after rmmod"
    exit 1
fi
log "PASS eVMCS module session verified and unloaded clean"
exit 0
