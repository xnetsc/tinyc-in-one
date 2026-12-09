#!/usr/bin/env bash
# build-components.sh - fetch the components the SGX +
# Docker capability rows are made of, into the persistent
# cache ~/workspace/envs/sgx-docker, and check the build
# host carries the identical PSW versions (assemble-rootfs
# computes the library closure against the host install).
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
#   Gramine is NOT fetched: it is not part of the image.
#   (The acceptance fixture fetches Gramine 1.9 from
#   https://packages.gramineproject.io noble - fixture only.)
set -eu
CACHE="${SGX_DOCKER_CACHE:-$HOME/workspace/envs/sgx-docker}"
mkdir -p "$CACHE/docker-static" "$CACHE/sgx-psw"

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
for p in $PKGS; do
    ls ${p}_*.deb >/dev/null 2>&1 || apt-get download "$p"
done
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
