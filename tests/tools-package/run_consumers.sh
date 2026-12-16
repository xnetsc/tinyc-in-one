#!/bin/bash
# Consumer verification for the standalone tools package
# (round 232). Everything consumed - headers, archives,
# sources, stub assets - comes out of the extracted
# package; nothing is taken from the tools/ source tree.
# The compilers are the tree's own dist builds (the same
# bodies the packages ship).
#
#   run_consumers.sh <tinyc-tools-VERSION.tar.gz> <dists-dir>
#                    <tinyc-svcimg-x86_64-none-VERSION.tar.gz>
#
# The third argument is the release's service-image
# component for x86_64-none: the deployment unit the
# deploy legs wrap is example 05's payload, whose link
# places the service pair beside it - the compiler finds
# the image in a library path, which is where the
# component's content lands in the packaged layout too.
#
# Legs:
#   (a) native deploy: a stdio-glue consumer linked
#       against the package's x86_64-linux-gnu deploy
#       archive builds a bootable disk image around a
#       real flat payload + peer service image, with the
#       package's BOOTX64.EFI as the stub; the image is
#       verified structurally (GPT, ESP, FAT contents
#       byte-identical to the inputs).
#   (b) wasm32 deploy: the same consumer compiled for
#       wasm32-wasi against the package's wasm32 archive
#       and run as a product by the shipped web package
#       (run_wasm_leg.mjs); its image must verify the
#       same way and be byte-identical to leg (a)'s - the
#       surface's own claim is that the same inputs
#       through the same callbacks produce the same bytes
#       on every host.
#   (c) elfman: a consumer linked against the package's
#       elfman archive prints the closure manifest for
#       the x86_64-linux-gnu dist compiler itself; the
#       fragment must carry that binary's own SHA-384.
#   (d) sevramfs: the package's src/ sources, compiled
#       at the point of use in the tool's own shipped
#       form (support objects first, then -run), generate
#       a manifest for a synthetic rootfs; the manifest
#       must carry the agent file's SHA-384.
#
# A leg that cannot run names itself and fails the run;
# there are no silent skips.
set -u
TAR=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
DISTS=$(cd "$2" && pwd)
SVC_TAR=$(cd "$(dirname "$3")" && pwd)/$(basename "$3")
cd "$(dirname "$0")"
TD=$PWD
WORK=${WORK:-$TD/../../build/tools-package-consumers}
FAIL=0
say_ok()   { echo "ok: $*"; }
say_fail() { echo "FAIL: $*"; FAIL=1; }

rm -rf "$WORK"
mkdir -p "$WORK/pkg"
tar -xzf "$TAR" -C "$WORK/pkg" \
    || { echo "FAIL: package does not extract"; exit 1; }
PKG=$WORK/pkg
python3 "$TD/../../packaging/tools_package.py" verify "$TAR" \
    >/dev/null || { echo "FAIL: package does not verify"; exit 1; }
say_ok "package extracts and verifies"

TC_X64="$DISTS/x86_64-linux-gnu/bin/tinyc"
B_X64="-B$DISTS/x86_64-linux-gnu/lib/tcc"
TC_NONE="$DISTS/x86_64-none/bin/tinyc"
for tc in "$TC_X64" "$TC_NONE"; do
    [ -x "$tc" ] || { echo "FAIL: dist compiler missing: $tc"; exit 1; }
done

# ---- the deployment unit: example 05's payload, compiled
# by the x86_64-none dist compiler; the link places the
# service pair (peer image + partition plan) beside it.
# The pair comes from the release's svcimg component,
# offered on a library path - the same place the component
# places it in a package.
UNIT=$WORK/unit
mkdir -p "$UNIT" "$WORK/svc"
tar -xzf "$SVC_TAR" -C "$WORK/svc" \
    || { echo "FAIL: svcimg component does not extract"; exit 1; }
SVC_IMG=$(find "$WORK/svc" -name "service-x86_64-peer-none.img" | head -1)
[ -n "$SVC_IMG" ] \
    || { echo "FAIL: no peer service image in the component"; exit 1; }
SVC_PLAN=$(find "$WORK/svc" -name "peerplan-x86_64.bin" | head -1)
[ -n "$SVC_PLAN" ] \
    || { echo "FAIL: no peerplan in the component"; exit 1; }
cp "$TD/../../packages/npm/examples/05-flat-virt/payload.c" "$UNIT/"
( cd "$UNIT" && "$TC_NONE" payload.c -Wl,-Ttext=0x100000 \
      -L"$(dirname "$SVC_IMG")" -o payload.bin ) \
    || { echo "FAIL: payload compile"; exit 1; }
[ -f "$UNIT/service-x86_64-peer-none.img" ] \
    || { echo "FAIL: no peer service image beside the payload"; exit 1; }
[ -f "$UNIT/peerplan-x86_64.bin" ] \
    || { echo "FAIL: no peerplan beside the payload"; exit 1; }
say_ok "deployment unit compiled (payload $(stat -c%s "$UNIT/payload.bin") bytes, peer pair beside it)"

# ---- (a) native deploy --------------------------------
A=$WORK/a
mkdir -p "$A"
"$TC_X64" $B_X64 -I"$PKG/include" \
    "$TD/deploy_image.c" \
    "$PKG/lib/x86_64-linux-gnu/libtinycdeploy.a" \
    -o "$A/deploy_image" \
    || say_fail "(a) consumer build"
if [ -x "$A/deploy_image" ]; then
    "$A/deploy_image" "$PKG/assets/BOOTX64.EFI" \
        "$UNIT/payload.bin" "$UNIT/service-x86_64-peer-none.img" \
        "$A/image.raw" x86_64 \
        || say_fail "(a) image build"
fi
if [ -f "$A/image.raw" ]; then
    python3 "$TD/verify_image.py" "$A/image.raw" BOOTX64.EFI \
        "$PKG/assets/BOOTX64.EFI" "$UNIT/payload.bin" \
        "$UNIT/service-x86_64-peer-none.img" \
        && say_ok "(a) native deploy image verified" \
        || say_fail "(a) image structure"
fi

# ---- (b) wasm32 deploy --------------------------------
# The guest is compiled and run by the shipped web
# package (the product form that runs wasm32 guests),
# driven through a browser against a deployed copy of it;
# see run_wasm_leg.mjs. TINYC_WEB_DEMO names the deployed
# copy, CHROME_PATH and PLAYWRIGHT_REQ the browser rig.
B=$WORK/b
mkdir -p "$B"
if [ -n "${TINYC_WEB_DEMO:-}" ] && [ -n "${CHROME_PATH:-}" ] \
   && [ -n "${PLAYWRIGHT_REQ:-}" ]; then
    node "$TD/run_wasm_leg.mjs" "$PKG" "$UNIT" "$B/image.raw" \
        || say_fail "(b) wasm leg"
else
    say_fail "(b) TINYC_WEB_DEMO, CHROME_PATH or PLAYWRIGHT_REQ unset"
fi
# The guest builds the full 254,803,968-byte image in its
# own memory and writes it into the instance's file space;
# what crosses back to the driver is the image's SHA-384,
# computed in the guest over the exact bytes it built.
# Byte-identity with leg (a)'s image - itself fully
# structure-verified above - is the structural evidence
# for this leg.
if [ -f "$B/image.raw.sha384" ] && [ -f "$A/image.raw" ]; then
    WANT=$(sha384sum "$A/image.raw" | cut -d' ' -f1)
    GOT=$(cat "$B/image.raw.sha384")
    if [ "$GOT" = "$WANT" ]; then
        say_ok "(b) wasm32 image byte-identical to native (sha384 $GOT)"
    else
        say_fail "(b) wasm32 image differs from native (guest $GOT, native $WANT)"
    fi
fi

# ---- (c) elfman ---------------------------------------
C=$WORK/c
mkdir -p "$C"
"$TC_X64" $B_X64 -I"$PKG/include" \
    "$TD/elfman_consumer.c" \
    "$PKG/lib/x86_64-linux-gnu/libtinycelfman.a" \
    -o "$C/elfman_consumer" \
    || say_fail "(c) consumer build"
if [ -x "$C/elfman_consumer" ]; then
    ROOT_ELF=$TC_X64
    "$C/elfman_consumer" "$ROOT_ELF" \
        /usr/lib/x86_64-linux-gnu /lib/x86_64-linux-gnu \
        > "$C/manifest.txt" \
        || say_fail "(c) manifest run"
    WANT=$(sha384sum "$ROOT_ELF" | cut -d' ' -f1)
    if [ -s "$C/manifest.txt" ] && \
       grep -q "file $WANT " "$C/manifest.txt"; then
        say_ok "(c) elfman manifest carries the root's sha384 ($(wc -l < "$C/manifest.txt") entries)"
    else
        say_fail "(c) manifest lacks the root's sha384"
    fi
fi

# ---- (d) sevramfs -------------------------------------
D=$WORK/d
mkdir -p "$D/rootfs/etc"
printf 'agent-bytes\n' > "$D/rootfs/agent"
printf 'issue\n' > "$D/rootfs/etc/issue"
"$TC_X64" $B_X64 -I"$PKG/include" -c "$PKG/src/tinycsha384.c" \
    -o "$D/tinycsha384.o" || say_fail "(d) sha384 build"
"$TC_X64" $B_X64 -I"$PKG/include" -c "$PKG/src/tinycsnp-ld.c" \
    -o "$D/tinycsnp-ld.o" || say_fail "(d) snp-ld build"
if [ -f "$D/tinycsha384.o" ] && [ -f "$D/tinycsnp-ld.o" ]; then
    "$TC_X64" $B_X64 -I"$PKG/include" \
        "$D/tinycsha384.o" "$D/tinycsnp-ld.o" \
        -run "$PKG/src/sevramfs.c" gen \
        --root "$D/rootfs" --out "$D/manifest" \
        --agent /agent --root-dev /dev/vda \
        || say_fail "(d) sevramfs gen"
fi
if [ -f "$D/manifest" ]; then
    WANT=$(sha384sum "$D/rootfs/agent" | cut -d' ' -f1)
    if grep -q "$WANT" "$D/manifest" && \
       grep -q "/agent" "$D/manifest"; then
        say_ok "(d) sevramfs manifest carries the agent's sha384"
    else
        say_fail "(d) sevramfs manifest lacks the agent entry"
    fi
fi

if [ $FAIL -eq 0 ]; then
    echo "tools-package consumers: ALL PASS"
else
    echo "tools-package consumers: FAILURES"
fi
exit $FAIL
