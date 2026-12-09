#!/bin/sh
# mkrootfs.sh - build the synthetic target root filesystem
# the elfman acceptance runs against.  Every object's
# dynamic section is built to exercise one named rule of
# the search; the layout is the test's fixture, laid out
# in target space under $1 (the staging root):
#
#   /bin/app      interp /lib/ld-tinyc.so; NEEDED libbar
#                 (default paths), libsys (caller lib path)
#   /lib/ld-tinyc.so  the "interpreter": a shared object
#                 with its own NEEDED libfoo
#   /usr/lib/libbar.so.1   RUNPATH=$ORIGIN; NEEDED libfoo
#   /usr/lib/libfoo.so.1   no deps
#   /opt/syslib/libsys.so.1  no deps (caller-path only)
#   /bin/app2     DT_RPATH=/chain/lib (old-style dtags);
#                 NEEDED libmid
#   /chain/lib/libmid.so.1   no RPATH/RUNPATH; NEEDED
#                 libdeep - findable only through the
#                 ancestor (app2) RPATH: the chain rule
#   /chain/lib/libdeep.so.1  no deps
#   /bin/app3     DT_RUNPATH=/rt/lib; NEEDED libmid2
#   /rt/lib/libmid2.so.1     NEEDED libdeep2, which lives
#                 only in /rt/lib: app3's RUNPATH must NOT
#                 reach it (RUNPATH is not transitive)
#   /rt/lib/libdeep2.so.1    no deps
#   /bin/app4     NEEDED libbaz.so.1
#   /usr/lib/libbaz.so.1     symlink -> libbaz.so.1.3
#   /usr/lib/libbaz.so.1.3   NEEDED libfoo
#   /bin/app5     NEEDED sub/libslash.so (a name with '/')
#   /sub/libslash.so         SONAME sub/libslash.so
#   /bin/appbad   NEEDED libgone.so.1, DT_RPATH=/nowhere/lib;
#                 libgone is built outside the root and
#                 never placed in it (the negative case)
#   /probe/be64.so, /probe/le32.so  hand-built ELF blobs
#                 (64-bit big-endian, 32-bit little-endian)
#                 for the inspect probes
set -eu
R=$1
SRC=$2
rm -rf "$R"
mkdir -p "$R/bin" "$R/lib" "$R/usr/lib" "$R/opt/syslib" \
         "$R/chain/lib" "$R/rt/lib" "$R/sub" "$R/probe"
B=$(mktemp -d)
trap 'rm -rf "$B"' EXIT

LIB() { # name outfile [extra flags...]
    _out=$1; shift
    gcc -shared -nostdlib -fPIC -Wl,--no-as-needed -o "$_out" "$@"
}
APP() { # outfile [extra flags...]
    _out=$1; shift
    gcc -nostdlib -Wl,--no-as-needed -o "$_out" "$@"
}

cat > "$B/plain.c" <<'EOF'
int tinyc_elfman_fixture_symbol;
EOF
cat > "$B/start.c" <<'EOF'
void _start(void) { }
EOF

# libfoo: no deps
LIB "$R/usr/lib/libfoo.so.1" -Wl,-soname,libfoo.so.1 "$B/plain.c"
# libbar: RUNPATH=$ORIGIN, needs libfoo
LIB "$R/usr/lib/libbar.so.1" -Wl,-soname,libbar.so.1 \
    '-Wl,-rpath,$ORIGIN' "$B/plain.c" "$R/usr/lib/libfoo.so.1"
# libsys: caller-path only
LIB "$R/opt/syslib/libsys.so.1" -Wl,-soname,libsys.so.1 "$B/plain.c"
# the interpreter object: needs libfoo
LIB "$R/lib/ld-tinyc.so" "$B/plain.c" "$R/usr/lib/libfoo.so.1"
# app
APP "$R/bin/app" -Wl,--dynamic-linker,/lib/ld-tinyc.so \
    "$B/start.c" "$R/usr/lib/libbar.so.1" "$R/opt/syslib/libsys.so.1"

# RPATH chain case
LIB "$R/chain/lib/libdeep.so.1" -Wl,-soname,libdeep.so.1 "$B/plain.c"
LIB "$R/chain/lib/libmid.so.1" -Wl,-soname,libmid.so.1 \
    "$B/plain.c" "$R/chain/lib/libdeep.so.1"
APP "$R/bin/app2" -Wl,--dynamic-linker,/lib/ld-tinyc.so \
    -Wl,--disable-new-dtags -Wl,-rpath,/chain/lib \
    "$B/start.c" "$R/chain/lib/libmid.so.1"

# RUNPATH non-transitivity case
LIB "$R/rt/lib/libdeep2.so.1" -Wl,-soname,libdeep2.so.1 "$B/plain.c"
LIB "$R/rt/lib/libmid2.so.1" -Wl,-soname,libmid2.so.1 \
    "$B/plain.c" "$R/rt/lib/libdeep2.so.1"
APP "$R/bin/app3" -Wl,--dynamic-linker,/lib/ld-tinyc.so \
    -Wl,-rpath,/rt/lib \
    "$B/start.c" "$R/rt/lib/libmid2.so.1"

# symlink case
LIB "$R/usr/lib/libbaz.so.1.3" -Wl,-soname,libbaz.so.1 \
    "$B/plain.c" "$R/usr/lib/libfoo.so.1"
ln -s libbaz.so.1.3 "$R/usr/lib/libbaz.so.1"
APP "$R/bin/app4" -Wl,--dynamic-linker,/lib/ld-tinyc.so \
    "$B/start.c" "$R/usr/lib/libbaz.so.1"

# slash-in-NEEDED case
LIB "$R/sub/libslash.so" -Wl,-soname,sub/libslash.so "$B/plain.c"
APP "$R/bin/app5" -Wl,--dynamic-linker,/lib/ld-tinyc.so \
    "$B/start.c" "$R/sub/libslash.so"

# negative case: libgone exists only outside the root
LIB "$B/libgone.so.1" -Wl,-soname,libgone.so.1 "$B/plain.c"
APP "$R/bin/appbad" -Wl,--dynamic-linker,/lib/ld-tinyc.so \
    -Wl,--disable-new-dtags -Wl,-rpath,/nowhere/lib \
    "$B/start.c" "$B/libgone.so.1"

# hand-built parser probes
python3 "$SRC/mkblobs.py" "$R/probe"

echo "mkrootfs: staging root built at $R"
