#!/usr/bin/env bash
# assemble-sgx-docker-rootfs.sh <rootfs-dir>
#
# Assemble the userland overlay the SGX + Docker capability
# rows add to the service image: the container runtime, the
# SGX platform software, and the dynamic-userland closure
# those binaries link.  The base image's own files (/init,
# /svcd, /tinycsvc.ko) are NOT laid down here - the image
# build adds them; this overlay is exactly the two new
# capability rows of CAPABILITIES.md and nothing
# else.
#
# Sources (all under ~/workspace/envs/sgx-docker, fetched by
# fetch-sgx-docker-components.sh):
#   docker-static/docker/  Docker Engine 27.5.1 official
#                          static build
#   sgx-psw/*.deb          Intel SGX PSW 2.31, official
#                          noble packages
# The shared-library closure is computed with ldd against
# the same versions installed on the build host (the build
# host installs the identical package set; the fetch script
# checks the versions match before this script runs).
set -eu

ROOTFS="${1:?usage: assemble-sgx-docker-rootfs.sh <rootfs-dir>}"
CACHE="${SGX_DOCKER_CACHE:-$HOME/workspace/envs/sgx-docker}"
DOCKER_BIN="$CACHE/docker-static/docker"
PSW_DEBS="$CACHE/sgx-psw"
PSW_ROOT="$CACHE/psw-root"

mkdir -p "$ROOTFS"

# --- container runtime (Docker row) -------------------------
# dockerd + containerd + shim + runc + CLI + init + proxy.
# ctr (containerd's debug CLI) does not ship: no capability
# maps to it.
mkdir -p "$ROOTFS/usr/bin"
for b in dockerd containerd containerd-shim-runc-v2 runc \
         docker docker-init docker-proxy; do
    cp "$DOCKER_BIN/$b" "$ROOTFS/usr/bin/$b"
done
# iptables tooling the daemon programs (host build, dynamic;
# its library closure is copied below).  The tool resolves
# its match/target extensions (standard RETURN among them)
# from dlopen'ed plugins in the xtables directory at run
# time - the directory is part of the tooling, and without
# it the daemon's isolation-chain rules fail with
# "Chain 'RETURN' does not exist" (measured).
mkdir -p "$ROOTFS/usr/sbin" "$ROOTFS/usr/lib/x86_64-linux-gnu/xtables"
cp /usr/sbin/xtables-nft-multi "$ROOTFS/usr/sbin/"
cp /usr/lib/x86_64-linux-gnu/xtables/libxt_*.so \
   /usr/lib/x86_64-linux-gnu/xtables/libipt_*.so \
   "$ROOTFS/usr/lib/x86_64-linux-gnu/xtables/" 2>/dev/null || true
for n in iptables iptables-legacy iptables-nft ip6tables \
         ip6tables-legacy ip6tables-nft xtables-monitor; do
    ln -sf xtables-nft-multi "$ROOTFS/usr/sbin/$n"
done
mkdir -p "$ROOTFS/etc/docker"
cp "$(dirname "$0")/docker-daemon.json" "$ROOTFS/etc/docker/daemon.json"

# --- SGX platform software (SGX row) ------------------------
rm -rf "$PSW_ROOT"; mkdir -p "$PSW_ROOT"
for d in "$PSW_DEBS"/*.deb; do dpkg -x "$d" "$PSW_ROOT"; done
mkdir -p "$ROOTFS/opt/intel"
cp -rd "$PSW_ROOT/opt/intel/sgx-aesm-service" "$ROOTFS/opt/intel/"
mkdir -p "$ROOTFS/usr/lib/x86_64-linux-gnu"
cp -rd "$PSW_ROOT"/usr/lib/x86_64-linux-gnu/libsgx*.so* \
      "$ROOTFS/usr/lib/x86_64-linux-gnu/"
# The launch-enclave bundle dlopens liburts_internal.so;
# the noble packages ship that code only as libsgx_urts.so.
# The aesm directory carries the alias, as Intel's own
# aesmd container entrypoint arranges it.
ln -sf /usr/lib/x86_64-linux-gnu/libsgx_urts.so \
    "$ROOTFS/opt/intel/sgx-aesm-service/aesm/liburts_internal.so"
# aesmd's configuration and the DCAP quote-provider
# configuration point (shipped unset: collateral comes from
# Intel PCS or a local PCCS the operator configures here).
mkdir -p "$ROOTFS/etc"
[ -f "$PSW_ROOT/etc/aesmd.conf" ] && \
    cp "$PSW_ROOT/etc/aesmd.conf" "$ROOTFS/etc/aesmd.conf"
[ -f "$PSW_ROOT/etc/sgx_default_qcnl.conf" ] && \
    cp "$PSW_ROOT/etc/sgx_default_qcnl.conf" "$ROOTFS/etc/"
# The accounts the PSW expects: aesmd starts as root and
# drops to the aesmd user; device access groups as on a
# stock install (sgx for the enclave node, sgx_prv for the
# provision node, when the nodes exist).
cat > "$ROOTFS/etc/passwd" <<'PWEOF'
root:x:0:0:root:/root:/bin/sh
aesmd:x:997:993::/var/opt/aesmd:/usr/sbin/nologin
PWEOF
cat > "$ROOTFS/etc/group" <<'GREOF'
root:x:0:
aesmd:x:993:aesmd
sgx:x:994:aesmd
sgx_prv:x:995:aesmd
docker:x:996:
GREOF

# Ubuntu noble libraries the PSW packages declare as
# dependencies but do not themselves ship (libprotobuf for
# aesmd's IPC and libsgx-launch).  They are components in
# their own right (envs/sgx-docker/noble-libs, fetched by
# fetch-sgx-docker-components.sh from the noble
# libprotobuf32t64
# package), so the assembly does not depend on what the
# build host happens to have installed.
NOBLE_LIBS="${NOBLE_LIBS:-$HOME/workspace/envs/sgx-docker/noble-libs}"
if [ -d "$NOBLE_LIBS" ]; then
    cp -rd "$NOBLE_LIBS"/*.so* "$ROOTFS/usr/lib/x86_64-linux-gnu/"
fi

# --- dynamic-userland closure -------------------------------
# Everything the dynamic binaries above link, computed as a
# DT_NEEDED breadth-first closure (readelf) resolved against
# the host's library directories and the aesm directory -
# the same versions the packages install.  ldd alone is not
# used: it silently reports "not found" for the aesm bundles'
# own libraries when LD_LIBRARY_PATH is unset.  The static
# Go binaries (dockerd, containerd, runc, the CLI) have no
# DT_NEEDED and contribute nothing.
python3 - "$ROOTFS" <<'PYEOF2'
import os, re, subprocess, sys

rootfs = sys.argv[1]
search = ["/lib/x86_64-linux-gnu", "/usr/lib/x86_64-linux-gnu",
          "/opt/intel/sgx-aesm-service/aesm", "/lib", "/usr/lib"]

def backing(img_path):
    """A readable file for an image path: the overlay's own
    copy if present, else the host file at the same path,
    else the extracted-deb copy (PSW set)."""
    p = os.path.join(rootfs, img_path.lstrip("/"))
    if os.path.islink(p):
        # An in-image symlink (the liburts_internal alias):
        # its target is an image path too - rebase it into
        # the rootfs instead of following it onto the host.
        t = os.readlink(p)
        p2 = (os.path.join(rootfs, t.lstrip("/"))
              if os.path.isabs(t)
              else os.path.normpath(os.path.join(os.path.dirname(p), t)))
        if os.path.isfile(p2):
            return p2
    if os.path.isfile(p):
        return p
    if os.path.isfile(img_path):
        return img_path
    psw = os.path.join(os.environ.get(
        "SGX_PSW_ROOT",
        os.path.expanduser("~/workspace/envs/sgx-docker/psw-root")),
        img_path.lstrip("/"))
    if os.path.isfile(psw):
        return psw
    return None

def needed(path):
    try:
        out = subprocess.run(["readelf", "-d", path],
                             capture_output=True, text=True).stdout
    except Exception:
        return []
    return re.findall(r"Shared library: \[([^\]]+)\]", out)

def interp(path):
    try:
        out = subprocess.run(["readelf", "-l", path],
                             capture_output=True, text=True).stdout
    except Exception:
        return None
    m = re.search(r"interpreter: ([^\]]+)\]", out)
    return m.group(1) if m else None

seeds = ["/opt/intel/sgx-aesm-service/aesm/aesm_service",
         "/usr/sbin/xtables-nft-multi"]
bundles = os.path.join(rootfs,
                       "opt/intel/sgx-aesm-service/aesm/bundles")
if os.path.isdir(bundles):
    seeds += ["/opt/intel/sgx-aesm-service/aesm/bundles/" + f
              for f in os.listdir(bundles) if f.endswith(".so")]
sgx_dir = os.path.join(rootfs, "usr/lib/x86_64-linux-gnu")
if os.path.isdir(sgx_dir):
    seeds += ["/usr/lib/x86_64-linux-gnu/" + f
              for f in os.listdir(sgx_dir)
              if ".so" in f and not os.path.islink(os.path.join(sgx_dir, f))]
xt_dir = os.path.join(sgx_dir, "xtables")
if os.path.isdir(xt_dir):
    seeds += ["/usr/lib/x86_64-linux-gnu/xtables/" + f
              for f in os.listdir(xt_dir) if f.endswith(".so")]

seen, queue, missing = set(), list(seeds), []
while queue:
    img = queue.pop()
    if img in seen:
        continue
    seen.add(img)
    src = backing(img)
    if src is None:
        missing.append(img + " (seed/backing not found)")
        continue
    it = interp(src)
    if it:
        if backing(it) is None:
            missing.append(it + " (interp of " + img + ")")
        elif not os.path.exists(os.path.join(rootfs, it.lstrip("/"))):
            dst = os.path.join(rootfs, it.lstrip("/"))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            subprocess.run(["cp", "-L", backing(it), dst], check=False)
            queue.append(it)
    for name in needed(src):
        hit = None
        for d in [os.path.dirname(img)] + search:
            cand = os.path.join(d, name)
            if backing(cand) is not None:
                hit = cand
                break
        if hit is None:
            missing.append(name + " (needed by " + img + ")")
            continue
        dst = os.path.join(rootfs, hit.lstrip("/"))
        if not os.path.exists(dst):
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            subprocess.run(["cp", "-L", backing(hit), dst], check=False)
        queue.append(hit)
print("closure: %d objects" % len(seen))
for m in sorted(set(missing)):
    print("closure MISSING: " + m)
PYEOF2

echo "overlay assembled in $ROOTFS"
du -sh "$ROOTFS"
