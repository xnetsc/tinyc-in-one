#!/bin/sh
# run_tests.sh - acceptance for the ELF dependency-closure
# manifest surface (tools/tinycelfman.h + tools/elfman.c).
#
#   1. a synthetic root filesystem with a known closure is
#      built by mkrootfs.sh (each object exercises one
#      named search rule);
#   2. a user-style program (usergen.c - the caller's
#      shape: callbacks over a staging prefix, then library
#      calls) is built twice, by the tree's own compiler
#      and by the host gcc; the two builds' fragments must
#      be byte-identical;
#   3. the closure is compared against an independent
#      oracle (oracle.py: readelf + a second implementation
#      of the search) and against the host dynamic
#      linker's own --list resolution inside a chroot of
#      the staging root;
#   4. the fragment is fed, as part of a full manifest,
#      through the round-159 checker's own parse and
#      verify code (parsecheck.c drives checker.c in a
#      chroot): the happy path verifies, a one-byte
#      tamper is refused by name;
#   5. negative cases: a missing dependency and the
#      RUNPATH non-transitivity case, with the full
#      ordered search record in the error text;
#   6. parser probes on hand-built ELF32/ELF64,
#      little/big-endian blobs;
#   7. round-159 regression surface: the shipped ramfs
#      tool (run by the tree compiler, its own form) must
#      produce every fragment line verbatim for the same
#      tree, and the pristine checker still compiles.
#
# Environment: WORK (scratch dir), HOSTLD (host loader
# path for the --list leg).
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
WORK=${WORK:-$HERE/build-out}
HOSTLD=${HOSTLD:-/lib64/ld-linux-x86-64.so.2}
FAIL=0
say_ok()   { echo "ok: $*"; }
say_fail() { echo "FAIL: $*"; FAIL=1; }

rm -rf "$WORK"
mkdir -p "$WORK"
R=$WORK/rootfs

# the tree's own compiler (the package's form for its
# tools and for user programs alike)
TCC_DIR=$ROOT/vendor-tinycc
if [ ! -x "$TCC_DIR/tcc" ] || [ ! -f "$TCC_DIR/libtcc1.a" ]; then
    (cd "$TCC_DIR" && ./configure >/dev/null 2>&1 \
        && make -j4 >/dev/null 2>&1) \
        || { say_fail "tree compiler build"; exit 1; }
fi
TCC() { "$TCC_DIR/tcc" -B"$TCC_DIR" \
    -I"$ROOT/freestanding-include" -I"$ROOT/tools" "$@"; }

# ---- 1. fixture ----------------------------------------
sh "$HERE/mkrootfs.sh" "$R" "$HERE" >/dev/null \
    || { say_fail "fixture build"; exit 1; }
say_ok "fixture: synthetic rootfs built"

# ---- 2. user program, two compilers --------------------
# The user program's project surface is elfman + sha384
# only; it is staged apart so the tree's freestanding
# <stdio.h>/<sys/types.h> (cpu-only spellings) do not
# shadow the host C library both compilers compile it
# against here.
mkdir -p "$WORK/hostinc"
cp "$ROOT/freestanding-include/tinycsha384.h" "$WORK/hostinc/"
cp "$ROOT/freestanding-include/tinycsnp-ld.h" "$WORK/hostinc/"

gcc -O2 -w -I"$WORK/hostinc" -I"$ROOT/tools" \
    -o "$WORK/usergen-gcc" "$ROOT/tools/elfman.c" \
    "$TCC_DIR/lib/tinycsha384.c" "$HERE/usergen.c" \
    || { say_fail "usergen build (gcc)"; exit 1; }
"$TCC_DIR/tcc" -B"$TCC_DIR" -I"$WORK/hostinc" -I"$ROOT/tools" \
    -o "$WORK/usergen-tcc" "$ROOT/tools/elfman.c" \
    "$TCC_DIR/lib/tinycsha384.c" "$HERE/usergen.c" \
    || { say_fail "usergen build (tcc)"; exit 1; }
say_ok "usergen builds under host gcc and the tree compiler"

ROOTS="/bin/app /bin/app2 /bin/app4 /bin/app5"
"$WORK/usergen-gcc" "$R" manifest /opt/syslib $ROOTS \
    > "$WORK/frag-gcc.txt" || say_fail "manifest run (gcc)"
"$WORK/usergen-tcc" "$R" manifest /opt/syslib $ROOTS \
    > "$WORK/frag-tcc.txt" || say_fail "manifest run (tcc)"
cmp -s "$WORK/frag-gcc.txt" "$WORK/frag-tcc.txt" \
    && say_ok "cross-compiler: fragments byte-identical" \
    || say_fail "cross-compiler: fragments differ"

# ---- 3. oracles -----------------------------------------
"$WORK/usergen-gcc" "$R" entries /opt/syslib $ROOTS \
    > "$WORK/entries.txt" || say_fail "entries run"
python3 "$HERE/oracle.py" "$R" /opt/syslib \
    "$WORK/entries.txt" "$WORK/frag-gcc.txt" $ROOTS \
    && say_ok "oracle: closure matches the independent walk" \
    || say_fail "oracle: closure mismatch"

cp "$HOSTLD" "$R/probe-ld.so"
ldcheck() { # root, soname->path pairs...
    _root=$1; shift
    _env=$1; shift
    env $_env chroot "$R" /probe-ld.so --list \
        --inhibit-cache "$_root" > "$WORK/ldlist.txt" 2>/dev/null
    for _pair in "$@"; do
        _soname=${_pair%%=*}
        _path=${_pair#*=}
        grep -q "$_soname => $_path " "$WORK/ldlist.txt" \
            || { say_fail "ld.so --list $_root: $_pair"; return; }
    done
    say_ok "ld.so --list $_root: resolutions agree"
}
ldcheck /bin/app "LD_LIBRARY_PATH=/opt/syslib" \
    "libbar.so.1=/usr/lib/libbar.so.1" \
    "libsys.so.1=/opt/syslib/libsys.so.1" \
    "libfoo.so.1=/usr/lib/libfoo.so.1"
ldcheck /bin/app2 "" \
    "libmid.so.1=/chain/lib/libmid.so.1" \
    "libdeep.so.1=/chain/lib/libdeep.so.1"
ldcheck /bin/app4 "" \
    "libbaz.so.1=/usr/lib/libbaz.so.1" \
    "libfoo.so.1=/usr/lib/libfoo.so.1"

# resolve() probes: the RPATH chain and $ORIGIN legs
"$WORK/usergen-gcc" "$R" resolve - /bin/app2 \
    /chain/lib/libmid.so.1 libdeep.so.1 \
    | grep -qx 'resolved=/chain/lib/libdeep.so.1' \
    && say_ok "resolve probe: ancestor RPATH chain" \
    || say_fail "resolve probe: ancestor RPATH chain"
"$WORK/usergen-gcc" "$R" resolve /opt/syslib /bin/app \
    /usr/lib/libbar.so.1 libfoo.so.1 \
    | grep -qx 'resolved=/usr/lib/libfoo.so.1' \
    && say_ok "resolve probe: RUNPATH \$ORIGIN" \
    || say_fail "resolve probe: RUNPATH \$ORIGIN"

# ---- 4. the 159 checker eats the fragment ---------------
sed -e 's/^static //' \
    -e 's/^int main(void)/int sev_checker_main(void)/' \
    "$ROOT/sev-boot/checker.c" > "$WORK/checker_pub.c"
gcc -O2 -w -idirafter "$ROOT/freestanding-include" \
    -o "$WORK/parsecheck" "$WORK/checker_pub.c" \
    "$TCC_DIR/lib/tinycsha384.c" "$HERE/parsecheck.c" \
    || { say_fail "parsecheck build"; exit 1; }
rm -rf "$WORK/chk"
mkdir -p "$WORK/chk/newroot"
cp -a "$R/." "$WORK/chk/newroot/"
{ echo "root /dev/vda"; echo "agent /bin/app"
  cat "$WORK/frag-gcc.txt"; } > "$WORK/chk/manifest"
"$WORK/parsecheck" "$WORK/chk" > "$WORK/parsecheck.log" 2>&1
if [ $? -eq 0 ] && grep -q "SEVCHK: verify ok files=13" \
        "$WORK/parsecheck.log"; then
    say_ok "checker: fragment parsed and verified (13 files)"
else
    say_fail "checker: happy path"; cat "$WORK/parsecheck.log"
fi
rm -rf "$WORK/chk2"
cp -a "$WORK/chk" "$WORK/chk2"
printf 'X' | dd of="$WORK/chk2/newroot/usr/lib/libfoo.so.1" \
    bs=1 seek=100 conv=notrunc 2>/dev/null
"$WORK/parsecheck" "$WORK/chk2" > "$WORK/parsecheck2.log" 2>&1
if [ $? -eq 43 ] && grep -q \
        "SEVCHK: FAIL hash-mismatch /usr/lib/libfoo.so.1" \
        "$WORK/parsecheck2.log"; then
    say_ok "checker: one-byte tamper refused by name"
else
    say_fail "checker: tamper path"; cat "$WORK/parsecheck2.log"
fi

# ---- 5. negatives ----------------------------------------
"$WORK/usergen-gcc" "$R" addfail /bin/appbad \
    > "$WORK/appbad.txt" 2>&1
{ grep -q '^rc=-4$' "$WORK/appbad.txt" \
  && grep -q "/nowhere/lib/libgone.so.1 \[DT_RPATH of /bin/appbad\]; /opt/syslib/libgone.so.1 \[library path\]; /lib/libgone.so.1 \[default path\]; /usr/lib/libgone.so.1 \[default path\]" \
      "$WORK/appbad.txt"; } \
    && say_ok "negative: missing dep, full ordered search record" \
    || { say_fail "negative: missing dep"; cat "$WORK/appbad.txt"; }
"$WORK/usergen-gcc" "$R" addfail /bin/app3 \
    > "$WORK/app3.txt" 2>&1
{ grep -q '^rc=-4$' "$WORK/app3.txt" \
  && grep -q "needed by '/rt/lib/libmid2.so.1'" "$WORK/app3.txt" \
  && ! grep -q "/rt/lib/libdeep2.so.1" "$WORK/app3.txt"; } \
    && say_ok "negative: RUNPATH does not reach indirect deps" \
    || { say_fail "negative: RUNPATH transitivity"; cat "$WORK/app3.txt"; }

# ---- 6. parser probes ------------------------------------
"$WORK/usergen-gcc" "$R" inspect /probe/be64.so \
    > "$WORK/be64.txt" 2>&1
{ grep -qx 'class=64 endian=big dynamic=1' "$WORK/be64.txt" \
  && grep -qx 'runpath=/be/lib' "$WORK/be64.txt" \
  && grep -qx 'needed=libbe.so.1' "$WORK/be64.txt"; } \
    && say_ok "inspect probe: ELF64 big-endian" \
    || { say_fail "inspect probe: ELF64 BE"; cat "$WORK/be64.txt"; }
"$WORK/usergen-gcc" "$R" inspect /probe/le32.so \
    > "$WORK/le32.txt" 2>&1
{ grep -qx 'class=32 endian=little dynamic=1' "$WORK/le32.txt" \
  && grep -qx 'rpath=/r32' "$WORK/le32.txt" \
  && grep -qx 'needed=lib32.so.1' "$WORK/le32.txt"; } \
    && say_ok "inspect probe: ELF32 little-endian" \
    || { say_fail "inspect probe: ELF32 LE"; cat "$WORK/le32.txt"; }

# ---- 7. round-159 regression surface ---------------------
TCC -c "$TCC_DIR/lib/tinycsha384.c" -o "$WORK/s1.o" \
    && TCC -c "$TCC_DIR/lib/tinycsnp-ld.c" -o "$WORK/s2.o" \
    && "$TCC_DIR/tcc" -B"$TCC_DIR" \
        -I"$WORK/hostinc" \
        "$WORK/s1.o" "$WORK/s2.o" \
        -run "$ROOT/tools/sevramfs.c" gen --root "$R" \
        --out "$WORK/gen159.txt" --agent /bin/app \
        --root-dev /dev/vda >/dev/null 2>&1
miss=0
while IFS= read -r line; do
    grep -qxF "$line" "$WORK/gen159.txt" || miss=1
done < "$WORK/frag-gcc.txt"
[ $miss -eq 0 ] \
    && say_ok "159 regression: sevramfs gen emits every fragment line verbatim" \
    || say_fail "159 regression: sevramfs gen cross-check"
gcc -O2 -w -idirafter "$ROOT/freestanding-include" \
    -c "$ROOT/sev-boot/checker.c" -o "$WORK/checker-pristine.o" \
    && say_ok "159 regression: pristine checker.c compiles" \
    || say_fail "159 regression: checker.c compile"

echo
if [ $FAIL -eq 0 ]; then
    echo "elfman acceptance: ALL PASS"
else
    echo "elfman acceptance: FAILURES above"
fi
exit $FAIL
