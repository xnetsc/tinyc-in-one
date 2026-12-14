#!/usr/bin/env bash
# fetch-sgx-docker-components.sh - fetch the components
# the SGX + Docker capability rows are made of, into the
# persistent cache ~/workspace/envs/sgx-docker, and check
# the build host carries the identical PSW versions
# (assemble-sgx-docker-rootfs computes the library closure
# against the host install).  build-peer-image-x86_64.sh
# runs this when the cache is incomplete; it is also the
# standalone provisioning step for a fresh build machine.
# Every piece is fetch-if-missing; a piece that cannot be
# fetched is a named failure, never a silent skip.
#
#   Docker Engine 27.5.1 official static build
#     https://download.docker.com/linux/static/stable/x86_64/docker-27.5.1.tgz
#   Intel SGX PSW 2.31.100.1-noble1, DCAP 1.28.100.1-noble1
#     https://download.01.org/intel-sgx/sgx_repo/ubuntu (noble)
#     packages: libsgx-enclave-common, libsgx-urts,
#     libsgx-launch, sgx-aesm-service,
#     libsgx-aesm-{launch,pce,ecdsa,quote-ex}-plugin,
#     libsgx-dcap-ql, libsgx-pce-logic, libsgx-qe3-logic,
#     libsgx-dcap-default-qpl, libsgx-ae-{qe3,pce,le},
#     libsgx-uae-service
#     A machine whose apt sources lack Intel's repository
#     gets it added below (key and source list), so the
#     downloads work on a stock noble machine.
#   Gramine is NOT fetched: it is not part of the image.
set -eu
CACHE="${SGX_DOCKER_CACHE:-$HOME/workspace/envs/sgx-docker}"
mkdir -p "$CACHE/docker-static" "$CACHE/sgx-psw"
SUDO=""
if [ "$(id -u)" != 0 ]; then
    command -v sudo >/dev/null && SUDO=sudo
fi

if [ ! -x "$CACHE/docker-static/docker/dockerd" ]; then
    curl -sSL -o "$CACHE/docker-static/docker.tgz" \
        https://download.docker.com/linux/static/stable/x86_64/docker-27.5.1.tgz
    tar -xzf "$CACHE/docker-static/docker.tgz" \
        -C "$CACHE/docker-static" --no-same-owner
fi
"$CACHE/docker-static/docker/dockerd" --version

cd "$CACHE/sgx-psw"
PKGS="libsgx-enclave-common libsgx-urts libsgx-launch
sgx-aesm-service libsgx-aesm-launch-plugin
libsgx-aesm-pce-plugin libsgx-aesm-ecdsa-plugin
libsgx-aesm-quote-ex-plugin libsgx-dcap-ql libsgx-pce-logic
libsgx-qe3-logic libsgx-dcap-default-qpl libsgx-ae-qe3
libsgx-ae-pce libsgx-ae-le libsgx-uae-service"
missing_pkgs() {
    local p
    for p in $PKGS; do
        ls ${p}_*.deb >/dev/null 2>&1 || echo "$p"
    done
}
for p in $PKGS; do
    ls ${p}_*.deb >/dev/null 2>&1 || apt-get download "$p" \
        >/dev/null 2>&1 || true
done
if [ -n "$(missing_pkgs)" ]; then
    # the apt sources do not carry Intel's SGX repository:
    # add it (key + source list) and retry once
    if [ ! -f /etc/apt/sources.list.d/intel-sgx.list ]; then
        curl -fsSL \
            https://download.01.org/intel-sgx/sgx_repo/ubuntu/intel-sgx-deb.key \
            | $SUDO gpg --dearmor --yes \
                  -o /usr/share/keyrings/intel-sgx.gpg
        echo "deb [signed-by=/usr/share/keyrings/intel-sgx.gpg] https://download.01.org/intel-sgx/sgx_repo/ubuntu noble main" \
            | $SUDO tee /etc/apt/sources.list.d/intel-sgx.list \
                  >/dev/null
    fi
    $SUDO apt-get update -qq
    for p in $(missing_pkgs); do
        apt-get download "$p"
    done
fi
if [ -n "$(missing_pkgs)" ]; then
    echo "fetch-sgx-docker-components: PSW packages still" \
         "missing after the fetch: $(missing_pkgs)" >&2
    exit 1
fi
# the host install must be the same versions (the closure
# source); print both for the CHECK
echo "deb versions:"; ls *.deb | sed 's/_amd64.deb//'
echo "host versions:"
dpkg-query -W -f='${Package} ${Version}\n' $PKGS 2>/dev/null || \
    echo "MISSING host install - apt-get install: $PKGS"

# Ubuntu noble libraries the PSW packages depend on but do
# not ship: libprotobuf (aesmd IPC, libsgx-launch).  Kept
# as extracted package files under noble-libs/ so the image
# assembly never depends on the build host's apt state.
mkdir -p "$CACHE/noble-libs"
if ! ls "$CACHE/noble-libs/libprotobuf.so.32" >/dev/null 2>&1; then
    d=$(mktemp -d)
    (cd "$d" && apt-get download libprotobuf32t64 \
        && dpkg -x libprotobuf32t64_*.deb x \
        && cp -rd x/usr/lib/x86_64-linux-gnu/libprotobuf.so.32* \
               "$CACHE/noble-libs/")
    rm -rf "$d"
fi
ls -la "$CACHE/noble-libs/"

# the iptables tooling the assembly copies from the build
# host: a host without it gets the distribution package
if [ ! -x /usr/sbin/xtables-nft-multi ]; then
    $SUDO apt-get install -y -qq iptables >/dev/null
fi
[ -x /usr/sbin/xtables-nft-multi ] || {
    echo "fetch-sgx-docker-components: /usr/sbin/xtables-nft-multi" \
         "missing and the iptables package did not provide it" >&2
    exit 1
}
