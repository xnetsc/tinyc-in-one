#!/usr/bin/env bash
# build-fixture.sh <rootfs-dir>
# Acceptance fixture ONLY - not part of the service image.
# A minimal container rootfs carrying Gramine 1.9 (direct +
# SGX PALs), the SGX user libraries a Gramine SGX run links,
# busybox, and the signed hello application, so the suite can
# prove: containers run, Gramine runs in a container, and a
# Gramine SGX run reaches the enclave device and fails only
# there when the hardware is absent.
set -eu
R="${1:?usage: build-fixture.sh <rootfs-dir>}"
FIX="${GRAMINE_FIXTURE:-$HOME/workspace/envs/sgx-docker/gramine/hello}"
mkdir -p "$R/usr/lib/x86_64-linux-gnu" "$R/app" "$R/bin" "$R/tmp"

cp /usr/bin/busybox "$R/bin/busybox"
ln -sf busybox "$R/bin/sh"

# Gramine: the two PALs, the LibOS, the runtime
cp -rd /usr/lib/x86_64-linux-gnu/gramine "$R/usr/lib/x86_64-linux-gnu/"
# SGX user libraries Gramine's SGX PAL links / dlopens
cp -rd /usr/lib/x86_64-linux-gnu/libsgx*.so* \
      "$R/usr/lib/x86_64-linux-gnu/" 2>/dev/null || true
cp -rd /usr/lib/x86_64-linux-gnu/libsgx_urts.so* \
      "$R/usr/lib/x86_64-linux-gnu/" 2>/dev/null || true

copy_closure() {
    local bin="$1"
    ldd "$bin" 2>/dev/null | grep -oE '/[^ ]+\.so[^ ]*' | \
    while read -r lib; do
        mkdir -p "$R$(dirname "$lib")"
        [ -f "$R$lib" ] || cp -rd "$lib" "$R$lib" 2>/dev/null || true
    done
    local interp
    interp=$(readelf -l "$bin" 2>/dev/null | \
             grep -oE '/[^ ]*ld-linux[^ ]*' | head -1 | sed 's/]$//' || true)
    if [ -n "$interp" ]; then
        mkdir -p "$R$(dirname "$interp")"
        [ -f "$R$interp" ] || cp -rd "$interp" "$R$interp" || true
    fi
}
# The /lib64 loader symlink in the closure is relative
# (../lib/x86_64-linux-gnu/ld-linux-x86-64.so.2) and no
# binary's closure names its target as a plain path, so
# place the loader file explicitly - without it every
# dynamically linked binary in the fixture (the SGX PAL
# loader, the hello app) fails to exec with ENOENT.
mkdir -p "$R/lib/x86_64-linux-gnu"
cp -L /lib64/ld-linux-x86-64.so.2 \
   "$R/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2"
# It must be the stock loader matching the fixture's
# stock libc: Gramine's runtime loader in that slot makes
# plain glibc binaries segfault (measured).

copy_closure /usr/lib/x86_64-linux-gnu/gramine/direct/loader
copy_closure /usr/lib/x86_64-linux-gnu/gramine/sgx/loader
copy_closure /usr/lib/x86_64-linux-gnu/gramine/libsysdb.so
copy_closure /usr/bin/busybox
for lib in "$R"/usr/lib/x86_64-linux-gnu/libsgx*.so*; do
    [ -f "$lib" ] && copy_closure "$lib" || true
done

# The closure copies bring SONAME symlinks whose target
# files no binary's ldd ever names (libprotobuf-c.so.1 ->
# libprotobuf-c.so.1.0.0 was the measured case: the SGX
# PAL loader would not start).  Sweep the system library
# dirs for dangling links and copy the targets in.
find "$R/lib" "$R/usr/lib" "$R/lib64" -xtype l 2>/dev/null | \
while read -r l; do
    tgt=$(readlink "$l")
    case "$tgt" in
        /*) hp="$tgt" ;;
        *)  hp=$(realpath -m "$(dirname "${l#$R}")/$tgt") ;;
    esac
    [ -f "$hp" ] && cp -L "$hp" "$R$hp" || true
done

# the application (pre-signed at fixture build time)
cp "$FIX/hello" "$FIX/hello.manifest" "$FIX/hello.manifest.sgx" \
   "$FIX/hello.sig" "$R/app/"
echo "fixture rootfs in $R"; du -sh "$R"
