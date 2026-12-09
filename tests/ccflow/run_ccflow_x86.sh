#!/usr/bin/env bash
# run_ccflow_x86.sh - the unified flow's own boot item on
# x86_64, in an ordinary (non-confidential) QEMU boot: the
# SEV-shaped leg of the round-192 acceptance.
#
# This is the direct counterpart of round 159's guest-boot
# acceptance, run with the unified pieces: the same fixed
# boot item shape (kernel + checker ramfs + rootfs), the
# unified checker (cc-boot/checker.c), the unified manifest
# tool and the unified agent, whose measurement seam here
# is the SEV guest client - in a plain VM there is no SNP
# device, so the agent must print the named refusal and
# still complete, exactly as 159's agent did.  The tamper
# case flips one byte of the rootfs after the manifest was
# generated and expects the fail-stop.
#
# What this leg proves is that the unified flow's boot item
# and checker behave identically to 159's on the technology
# 159 was built for; the SEV-SNP measured launch itself is
# 159's own acceptance (sev-boot/run-acceptance.sh), which
# the round's regression set re-runs unchanged.
set -u
cd "$(dirname "$0")/../.."
ROOT=$PWD
ENVS=${ENVS:-$HOME/workspace/envs}
WORK=${WORK:-$ROOT/build/ccflow-x86}
FAIL=0

X86_KBUILD=${X86_KBUILD:-$ENVS/linux-ccflow/build-x86_64}
CROSSBIN=${CROSSBIN:-$ENVS/cross-shim-bin}
HOSTTOOLS=${HOSTTOOLS:-$ENVS/host-tools/usr/bin}

say_ok()   { echo "ok - $1"; }
say_fail() { echo "FAIL - $1"; FAIL=1; }

[ -f "$X86_KBUILD/arch/x86/boot/bzImage" ] \
    || { echo "FAIL: missing x86 kernel build at $X86_KBUILD"; exit 1; }
mkdir -p "$WORK"
export PATH=$CROSSBIN:$HOSTTOOLS:$PATH
export BISON_PKGDATADIR=${BISON_PKGDATADIR:-$ENVS/host-tools/usr/share/bison}

# the fixed boot item (cc-boot), x86_64 flavour: no seam
# module (the SEV seam is the in-agent guest client)
BOOTW=$WORK/boot
mkdir -p "$BOOTW"
KERNEL_BUILD=$X86_KBUILD \
KERNEL_IMAGE=$X86_KBUILD/arch/x86/boot/bzImage \
GUEST_CC="gcc -static" \
AGENT_CLIENT=$ROOT/cc-boot/ccflow-client-sev.c \
AGENT_CLIENT_EXTRA=$ROOT/cc-boot/sev-guest-client.c \
ROOTFS_SIZE=8192 WORK=$BOOTW \
    sh $ROOT/cc-boot/build-boot.sh >"$WORK/build-boot.log" 2>&1 \
    || { say_fail "build-boot (see $WORK/build-boot.log)"; exit 1; }
say_ok "boot item assembled (kernel + checker ramfs + rootfs)"

TCC_DIR=$ROOT/vendor-tinycc
if [ ! -x "$TCC_DIR/tcc" ]; then
    (cd "$TCC_DIR" && ./configure >/dev/null 2>&1 \
        && make -j3 >/dev/null 2>&1) \
        || { say_fail "tree compiler build"; exit 1; }
fi
"$TCC_DIR/tcc" -B"$TCC_DIR" -I"$ROOT/freestanding-include" \
    -c "$TCC_DIR/lib/tinycsha384.c" -o "$WORK/tinycsha384.o" \
    || { say_fail "support object build (sha384)"; exit 1; }
"$TCC_DIR/tcc" -B"$TCC_DIR" -I"$ROOT/freestanding-include" \
    -c "$TCC_DIR/lib/tinycsnp-ld.c" -o "$WORK/tinycsnp-ld.o" \
    || { say_fail "support object build (ld)"; exit 1; }
# the tool's -I carries only the two headers it includes by
# quote: the whole freestanding-include directory would shadow
# the hosted <stdint.h>/<stdio.h> for the tree compiler too,
# which glibc >= 2.36 headers no longer tolerate
mkdir -p "$WORK/toolinc"
cp "$ROOT/freestanding-include/tinycsha384.h" \
   "$ROOT/freestanding-include/tinycsnp-ld.h" "$WORK/toolinc/"
TCC_RUN() {
    "$TCC_DIR/tcc" -B"$TCC_DIR" -I"$WORK/toolinc" \
        "$WORK/tinycsha384.o" "$WORK/tinycsnp-ld.o" \
        -run "$ROOT/tools/sevramfs.c" "$@"
}

TCC_RUN gen --root "$BOOTW/rootfs" --out "$WORK/manifest" \
    --agent /agent --root-dev /dev/vda --data-dev /dev/vdb \
    --module root:/modules/hello.ko \
    --container /biz.ccimg >/dev/null \
    || say_fail "manifest gen"
TCC_RUN inject --ramfs "$BOOTW/ramfs-base.cpio" \
    --manifest "$WORK/manifest" --out "$WORK/ramfs.cpio" >/dev/null \
    || say_fail "manifest inject"

# boot item sizes, reported for the round's size record
echo "sizes: kernel=$(stat -c %s "$BOOTW/kernel")" \
     "ramfs=$(stat -c %s "$WORK/ramfs.cpio")" \
     "rootfs=$(stat -c %s "$BOOTW/root.img")" \
     "checker=$(stat -c %s "$BOOTW/checker")" \
     "ccrun=$(stat -c %s "$BOOTW/ccrun")" \
     "bizimg=$(stat -c %s "$BOOTW/rootfs/biz.ccimg")"

now_ms() { date +%s%3N; }
boot() { # <rootimg> <logname>
    local t0 qpid
    t0=$(now_ms)
    timeout 120 qemu-system-x86_64 -machine pc -m 512 \
        -kernel "$BOOTW/kernel" -initrd "$WORK/ramfs.cpio" \
        -append "console=ttyS0 loglevel=7" \
        -drive file="$1",if=virtio,format=raw \
        -drive file="$BOOTW/data.img",if=virtio,format=raw \
        -serial file:"$WORK/$2.serial" -display none -no-reboot \
        >/dev/null 2>&1 &
    qpid=$!
    T_VERIFY_MS=""; T_BIZ_MS=""
    while kill -0 $qpid 2>/dev/null; do
        if [ -z "$T_VERIFY_MS" ] \
            && grep -qs "CCCHK: verify ok" "$WORK/$2.serial"; then
            T_VERIFY_MS=$(( $(now_ms) - t0 ))
        fi
        if [ -z "$T_BIZ_MS" ] \
            && grep -qs "CCBIZ: hello" "$WORK/$2.serial"; then
            T_BIZ_MS=$(( $(now_ms) - t0 ))
        fi
        sleep 0.05
    done
    wait $qpid 2>/dev/null
    echo "timing($2): verify_ok=${T_VERIFY_MS:-NA}ms" \
         "container_business=${T_BIZ_MS:-NA}ms" \
         "(host wall clock from qemu launch, marker first seen)"
    return 0
}
has()   { grep -q "$2" "$WORK/$1.serial"; }
hasnt() { ! grep -q "$2" "$WORK/$1.serial"; }

boot "$BOOTW/root.img" happy
if has happy "CCCHK: verify ok" \
    && has happy "CCFLOWHELLO" \
    && has happy "CCAGT: started" \
    && has happy "CCAGT: measurement unavailable: no guest channel" \
    && has happy "CCBIZ: hello from container pid=1 host=ccbiz" \
    && has happy "CCAGT: container /biz.ccimg exit=0"; then
    say_ok "happy: unified checker + agent, named refusal without SNP, verified container started by the runtime"
else
    say_fail "happy: sequence incomplete (see $WORK/happy.serial)"
    tail -20 "$WORK/happy.serial" 2>/dev/null
fi

cp "$BOOTW/root.img" "$WORK/root-tampered.img"
python3 - "$WORK/root-tampered.img" <<'EOF'
import sys
p = sys.argv[1]
data = bytearray(open(p, 'rb').read())
i = data.find(b"CCAGT: started")
assert i > 0, "agent marker not found in rootfs image"
data[i] ^= 0x01
open(p, 'wb').write(bytes(data))
print("tampered at offset", i)
EOF
boot "$WORK/root-tampered.img" tampered
if has tampered "CCCHK: FAIL hash-mismatch /agent" \
    && hasnt tampered "CCAGT: started"; then
    say_ok "tampered: checker fail-stops, agent never starts"
else
    say_fail "tampered: expected fail-stop not observed (see $WORK/tampered.serial)"
    tail -20 "$WORK/tampered.serial" 2>/dev/null
fi

# ---- tampered container image: flip one byte inside the
# container image on the rootfs; the checker must fail-stop
# on the container line and the business must never run
cp "$BOOTW/root.img" "$WORK/root-ctampered.img"
python3 - "$WORK/root-ctampered.img" <<'EOF'
import sys
p = sys.argv[1]
data = bytearray(open(p, 'rb').read())
i = data.find(b"tinyc-ccflow-business-1")
assert i > 0, "container id not found in rootfs image"
data[i] ^= 0x01
open(p, 'wb').write(bytes(data))
print("container tampered at offset", i)
EOF
boot "$WORK/root-ctampered.img" ctampered
if has ctampered "CCCHK: FAIL hash-mismatch /biz.ccimg" \
    && hasnt ctampered "CCBIZ: hello"; then
    say_ok "container-tampered: checker fail-stops on the container line, business never runs"
else
    say_fail "container-tampered: expected fail-stop not observed (see $WORK/ctampered.serial)"
    tail -20 "$WORK/ctampered.serial" 2>/dev/null
fi

[ $FAIL -eq 0 ] && echo "ccflow-x86: PASS" || echo "ccflow-x86: FAIL"
exit $FAIL
