#!/bin/sh
# run-acceptance.sh - the round-159 acceptance run for the
# measured boot chain's bundled library face and tools.
#
# Three levels, matching what this environment can prove:
#   1. Pure computation, run for real: the shipped ramfs tool
#      - executed by the tree's own compiler in -run form -
#      generates the manifest, injects it (twice; the two
#      archives must be byte-identical), and prints the
#      expected measurement; the gcc-built harness over the
#      same shared sources and the independent Python model
#      over the same page sequence must agree with it.
#   2. qemu TCG boot of the fixed boot item (no SNP): the
#      happy path (verification passes, drivers load in
#      manifest order, the named agent runs, the planted
#      fake init does not), the tamper path (one byte of a
#      verified file differs: the checker stops the machine
#      and the agent never runs), the exclusion path (the
#      excluded area differs freely and the boot still
#      passes), and the module-failure path (a listed driver
#      cannot be loaded: stop, no agent).
#   3. SNP hardware: named, not run - this environment has
#      no AMD SNP machine and TCG does not model SNP.  The
#      library face's SNP paths are covered at encoding and
#      refusal level by tests/tinycplat/virtsev.c.
#
# Environment: KERNEL_BUILD (kernel build tree), WORK.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
: "${KERNEL_BUILD:?set KERNEL_BUILD to the kernel build tree}"
WORK=${WORK:-$HERE/build-out}
FAIL=0
say_ok()   { echo "ok: $*"; }
say_fail() { echo "FAIL: $*"; FAIL=1; }

MEM=0x20000000
RIP=0x100000
RSP=0x7FFFC000
CR3=0x101000
CMDLINE="console=ttyS0"

# ----------------------------------------------------------------
# level 1: the tool, run by the tree's compiler
# ----------------------------------------------------------------
TCC_DIR=$ROOT/vendor-tinycc
if [ ! -x "$TCC_DIR/tcc" ]; then
    (cd "$TCC_DIR" && ./configure >/dev/null 2>&1 \
        && make -j3 >/dev/null 2>&1) \
        || { say_fail "tree compiler build"; exit 1; }
fi
# The compiler's -run form takes its support objects before
# -run and the tool source after it; the two shared sources
# are compiled once, by the same compiler.
mkdir -p "$WORK"
"$TCC_DIR/tcc" -B"$TCC_DIR" -I"$ROOT/freestanding-include" \
    -c "$TCC_DIR/lib/tinycsha384.c" -o "$WORK/tinycsha384.o" \
    || { say_fail "support object build (sha384)"; exit 1; }
"$TCC_DIR/tcc" -B"$TCC_DIR" -I"$ROOT/freestanding-include" \
    -c "$TCC_DIR/lib/tinycsnp-ld.c" -o "$WORK/tinycsnp-ld.o" \
    || { say_fail "support object build (ld)"; exit 1; }
# sevramfs.c is a hosted tool: it takes the two project
# headers by quote, and the freestanding <stdint.h>/
# <sys/types.h> must not shadow the host C library's
# headers in front of tcc (glibc >= 2.36 <stdlib.h> does
# not survive the shadowing; this tcc has no -iquote).
# Stage just the two headers it quotes into a private
# include dir, the tests/elfman shape.
mkdir -p "$WORK/hostinc"
cp "$ROOT/freestanding-include/tinycsha384.h" \
   "$ROOT/freestanding-include/tinycsnp-ld.h" "$WORK/hostinc/"
TCC_RUN() {
    "$TCC_DIR/tcc" -B"$TCC_DIR" -I"$WORK/hostinc" \
        "$WORK/tinycsha384.o" "$WORK/tinycsnp-ld.o" \
        -run "$ROOT/tools/sevramfs.c" "$@"
}

WORK=$WORK sh "$HERE/build-boot.sh" >/dev/null \
    || { say_fail "build-boot assembly"; exit 1; }
say_ok "boot item assembled"

# manifest over the test root staging
TCC_RUN gen --root "$WORK/rootfs" --out "$WORK/manifest" \
    --agent /agent --root-dev /dev/vda --data-dev /dev/vdb \
    --exclude /var/log \
    --module /modules/dm-mod.ko \
    --module /modules/dm-crypt.ko \
    --module root:/modules/hello.ko >/dev/null \
    || say_fail "tool gen"
grep -q '^file .* /agent$' "$WORK/manifest" \
    && grep -q '^module root:/modules/hello.ko$' "$WORK/manifest" \
    && grep -q '^xclude /var/log$' "$WORK/manifest" \
    && say_ok "tool gen: manifest shape" \
    || say_fail "tool gen: manifest shape"

# injection, twice - determinism is part of the contract
TCC_RUN inject --ramfs "$WORK/ramfs-base.cpio" \
    --manifest "$WORK/manifest" --out "$WORK/ramfs.cpio" >/dev/null \
    || say_fail "tool inject (1)"
TCC_RUN inject --ramfs "$WORK/ramfs-base.cpio" \
    --manifest "$WORK/manifest" --out "$WORK/ramfs-2.cpio" >/dev/null \
    || say_fail "tool inject (2)"
cmp -s "$WORK/ramfs.cpio" "$WORK/ramfs-2.cpio" \
    && say_ok "tool inject: deterministic repack" \
    || say_fail "tool inject: repack differs between runs"

# measurement: tool vs harness vs independent model
TOOL_MEAS=$(TCC_RUN measure --kernel "$WORK/bzImage" \
    --ramfs "$WORK/ramfs.cpio" --mem $MEM --rip $RIP --rsp $RSP \
    --cr3 $CR3 --cmdline "$CMDLINE" | awk '{print $2}')
[ -n "$TOOL_MEAS" ] || say_fail "tool measure: no output"

gcc -O2 -w -o "$WORK/test-ld" "$HERE/test-ld.c" \
    "$TCC_DIR/lib/tinycsnp-ld.c" "$TCC_DIR/lib/tinycsha384.c" \
    -iquote "$ROOT/freestanding-include" || say_fail "harness build"
HARNESS_MEAS=$("$WORK/test-ld" measure "$WORK/bzImage" \
    "$WORK/ramfs.cpio" $MEM $RIP $RSP $CR3 "$CMDLINE")
[ "$TOOL_MEAS" = "$HARNESS_MEAS" ] \
    && say_ok "measure: tool == shared-code harness" \
    || say_fail "measure: tool $TOOL_MEAS != harness $HARNESS_MEAS"

# the model folds the layout's page sequence built from the
# same files (builder pages via the harness, image pages by
# the model's own reader logic in this script's helper)
python3 - "$WORK" $MEM $RIP $RSP $CR3 "$CMDLINE" <<'PYEOF' \
    > "$WORK/model-meas.txt"
import subprocess, sys
work, mem, rip, rsp, cr3, cmdline = sys.argv[1:7]
def page(kind):
    out = f"{work}/pg-{kind}.bin"
    subprocess.run([f"{work}/test-ld", "page", kind, mem, rip, rsp,
                    cr3, cmdline, out], check=True)
    return out
def pages(path, gpa0, ptype, seq):
    data = open(path, "rb").read()
    n = max(1, (len(data) + 4095) // 4096)
    for i in range(n):
        chunk = data[i*4096:(i+1)*4096]
        fn = f"{work}/imgpage-{gpa0 + i*4096:x}.bin"
        with open(fn, "wb") as f:
            f.write(chunk + b"\0" * (4096 - len(chunk)))
        seq.append(f"{ptype} {gpa0 + i*4096:x} {fn}")
seq = []
seq.append(f"1 60000 {page('cmdline')}")
seq.append(f"1 70000 {page('bootparams')}")
pages(f"{work}/bzImage", 0x100000, 1, seq)
pages(f"{work}/ramfs.cpio", 0x2000000, 1, seq)
seq.append("4 7FFFE000 ZERO")
seq.append(f"2 FFFFFFFFF000 {page('vmsa')}")
open(f"{work}/layout-seq.txt", "w").write("\n".join(seq) + "\n")
PYEOF
MODEL_MEAS=$(python3 "$HERE/ld-model.py" "$WORK/layout-seq.txt")
[ "$TOOL_MEAS" = "$MODEL_MEAS" ] \
    && say_ok "measure: tool == independent model ($TOOL_MEAS)" \
    || say_fail "measure: tool $TOOL_MEAS != model $MODEL_MEAS"

# ----------------------------------------------------------------
# level 2: qemu TCG boots
# ----------------------------------------------------------------
boot() { # <logname> <rootimg> <ramfs>
    timeout 90 qemu-system-x86_64 -machine pc -m 512 \
        -kernel "$WORK/bzImage" -initrd "$3" \
        -append "console=ttyS0 loglevel=7" \
        -drive file="$2",if=virtio,format=raw \
        -drive file="$WORK/data.img",if=virtio,format=raw \
        -serial file:"$WORK/$1.serial" -display none -no-reboot \
        >/dev/null 2>&1
    return $?
}

has()   { grep -q "$2" "$WORK/$1.serial"; }
hasnt() { ! grep -q "$2" "$WORK/$1.serial"; }

# happy path - which is also the entry path: the root image
# carries a planted /init, and only the manifest's agent may
# run.
boot happy "$WORK/root.img" "$WORK/ramfs.cpio"
has happy "SEVCHK: verify ok" \
    && has happy "SEVCHK: module loaded /modules/dm-mod.ko" \
    && has happy "SEVCHK: module loaded /modules/dm-crypt.ko" \
    && has happy "SEVCHK: module loaded root:/modules/hello.ko" \
    && has happy "R159HELLO: module alive" \
    && has happy "SEVAGENT: started entry=/agent" \
    && has happy "SEVAGENT: derive unavailable: no SNP guest device" \
    && hasnt happy "FAKE-INIT-RAN" \
    && hasnt happy "SEVCHK: FAIL" \
    && say_ok "boot happy+entry: verified, drivers loaded, agent ran, fake init did not" \
    || { say_fail "boot happy path"; sed 's/^/    /' "$WORK/happy.serial" | tail -25; }

# tamper path: one byte of a verified file differs from the
# manifest (the manifest is the original one)
RS2=$WORK/rootfs-tampered
rm -rf "$RS2"
cp -r "$WORK/rootfs" "$RS2"
printf 'agent-mode=tast\nderive=root-vcek-measurement\n' \
    > "$RS2/etc/agent.conf"
mke2fs -q -t ext4 -d "$RS2" -F "$WORK/root-tampered.img" 16M
boot tamper "$WORK/root-tampered.img" "$WORK/ramfs.cpio"
has tamper "SEVCHK: FAIL hash-mismatch /etc/agent.conf" \
    && hasnt tamper "SEVAGENT: started" \
    && say_ok "boot tamper: checker stopped the machine, agent absent" \
    || { say_fail "boot tamper path"; sed 's/^/    /' "$WORK/tamper.serial" | tail -25; }

# exclusion path: the excluded area differs freely, the
# same manifest must still pass
RS3=$WORK/rootfs-excluded
rm -rf "$RS3"
cp -r "$WORK/rootfs" "$RS3"
printf 'completely different runtime log content\n' \
    > "$RS3/var/log/agent.log"
printf 'extra runtime file\n' > "$RS3/var/log/other.log"
mke2fs -q -t ext4 -d "$RS3" -F "$WORK/root-excluded.img" 16M
boot excluded "$WORK/root-excluded.img" "$WORK/ramfs.cpio"
has excluded "SEVCHK: verify ok" \
    && has excluded "SEVAGENT: started entry=/agent" \
    && say_ok "boot exclusion: excluded area free to differ" \
    || { say_fail "boot exclusion path"; sed 's/^/    /' "$WORK/excluded.serial" | tail -25; }

# module-failure path: a listed driver does not exist
cp "$WORK/manifest" "$WORK/manifest-badmod"
printf 'module /modules/no-such.ko\n' >> "$WORK/manifest-badmod"
TCC_RUN inject --ramfs "$WORK/ramfs-base.cpio" \
    --manifest "$WORK/manifest-badmod" --out "$WORK/ramfs-badmod.cpio" \
    >/dev/null || say_fail "tool inject (badmod)"
boot badmod "$WORK/root.img" "$WORK/ramfs-badmod.cpio"
has badmod "SEVCHK: FAIL module-open" \
    && hasnt badmod "SEVAGENT: started" \
    && say_ok "boot module-failure: checker stopped the machine, agent absent" \
    || { say_fail "boot module-failure path"; sed 's/^/    /' "$WORK/badmod.serial" | tail -25; }

echo
if [ $FAIL -eq 0 ]; then
    echo "acceptance: ALL PASS (levels 1-2; level 3 SNP hardware named, not run)"
else
    echo "acceptance: FAILURES above"
fi
exit $FAIL
