# SGX + Docker components of the service image (round 158)

What the two capability rows in
`../CAPABILITIES-sgx-docker.md` are made of, where each piece
comes from, and the decisions that are not visible in the
file lists.

## Versions and sources

| Piece | Version | Source |
| --- | --- | --- |
| Service kernel | Linux 6.6.58 (the round-153/154 tree) | `~/workspace/envs/linux-svc/linux-6.6.58`, config = tinyconfig + round-154 `svc.fragment` + `../svc-x86_64-sgx.fragment` + `../svc-docker.fragment` |
| SGX driver | mainline, in-kernel | `CONFIG_X86_SGX=y`; no out-of-tree driver exists or is needed on 6.6 |
| SGX PSW | 2.31.100.1-noble1 (DCAP 1.28.100.1) | Intel's official Ubuntu repo `https://download.01.org/intel-sgx/sgx_repo/ubuntu`, noble component; package list in `build-components.sh` |
| Docker Engine | 27.5.1 | Docker's official static build `docker-27.5.1.tgz` from download.docker.com (dockerd, containerd, containerd-shim-runc-v2, runc, docker CLI, docker-init, docker-proxy) |
| iptables tooling | host build (Ubuntu 24.04, xtables-nft-multi) | the daemon programs it for the docker0 bridge NAT/filter rules |
| Dynamic-userland closure | glibc 2.39 / libstdc++ 13 / libprotobuf 32 / OpenSSL 3 (Ubuntu 24.04 builds) | computed by `assemble-rootfs.sh` as a DT_NEEDED closure of the PSW and iptables binaries; the image's own init/svcd do not use it (they are the base image's raw-syscall programs) - it exists only because the PSW is a stock dynamic userland |

Gramine is not a component. It is a payload the image can
run (in a container, or delivered through the file service);
the acceptance fixture uses Gramine 1.9 from
packages.gramineproject.io (noble) and is not in the image.

## Assembly notes

- `liburts_internal.so`: the launch-enclave bundle dlopens
  this name; the noble packages ship that code only as
  `libsgx_urts.so`. The aesm directory carries the alias
  symlink, the same arrangement Intel's own aesmd container
  entrypoint makes. Without it aesmd reports "Bundle start
  failed: liburts_internal.so" - a packaging gap in the
  noble set, closed here in assembly, not in code.
- aesmd is started by init with cwd and `LD_LIBRARY_PATH`
  set to its own directory (its bundles and libraries live
  there, as in Intel's systemd unit) and `--no-daemon`, so
  the image init's supervision sees its exits directly.
- The signed architectural enclaves (PCE, QE3) carry a
  PT_INTERP string naming a Nix-store path from Intel's
  build farm. Enclave binaries are loaded by the CPU
  through the driver and never use a host interpreter; the
  string is inert. It is the only "missing" entry the
  closure computation reports, and it is not a defect.
- The xtables tooling resolves its match/target
  extensions (the standard RETURN target among them) from
  dlopen'ed plugins; the `libxt_*`/`libipt_*` plugin
  directory is part of the tooling and is assembled with
  it. Without it the daemon's isolation-chain rules fail
  with `Chain 'RETURN' does not exist`.
- One closure member is an Ubuntu noble library the PSW
  packages declare but do not ship: `libprotobuf.so.32`
  (libprotobuf32t64 3.21.12-8.2ubuntu0.4). It is staged
  as its own component under `noble-libs/` by
  `build-components.sh` and copied in by
  `assemble-rootfs.sh`; the assembly never depends on
  what the build host happens to have installed.
- init moves the root filesystem before it spawns
  anything: the kernel's initial rootfs is its own
  parent, and pivot_root refuses (EINVAL) while the
  caller's root mount has no parent - and container
  runtimes jail their processes with pivot_root. init
  copies the image content onto a tmpfs, moves that
  mount over `/` (the switch_root arrangement), makes
  the root tree private, and only then starts the
  daemons. The old rootfs stays mounted underneath as
  the parent mount; its RAM (the image size, once more)
  is the standing price. `/var/run` is a symlink to
  `/run`, as on stock Linux, so the daemons' sockets
  answer under both spellings.

## Storage: where container data lives

`daemon.json` sets the data root to `/var/lib/docker`. The
rule for the deployment is: a filesystem must be in place
at `/var/lib/docker` before containers are used, and it
must be disk-backed and sized for the container working
set - container images and writable layers do not belong in
the initramfs RAM. In the framework's service machine the
assigned data disk's ext4 partition is that filesystem
(the round-154 image already serves that partition to the
file service at /ext4; the Docker data root is a directory
arrangement on the same class of storage). Because init
supervises dockerd, a data root mounted after boot is
picked up by restarting dockerd - the acceptance script
does exactly this dance against an attached NVMe disk and
verifies the daemon answers again with the disk as its
root. A tmpfs data root is a legitimate configuration for
ephemeral containers only; it is not the default.

## Container entry path (minimal shape)

The service Linux has no shell and no login; containers do
not arrive by anyone typing `docker load`. The path is:

1. A container image tar reaches the service Linux through
   the existing file service (the round-154 channel's file
   intents - the same path any other file takes).
2. The service daemon (svcd), or a same-level helper beside
   it, runs `docker load` on the tar and `docker run` with
   the requested specification, and returns the output and
   the exit code over the channel as a completion.

This round implements that path to acceptance depth inside
the acceptance image (the tar is pre-staged as a test
device) and no further: a productised container-management
surface on the channel (image lifecycle, logs, multiple
containers) is named future work in the CHECK, not built
here.

## SGX into containers

See `sgx-container.runspec.md`. The daemon configuration
does not restrict the SGX device nodes; a container that
runs an SGX application is given `/dev/sgx_enclave` and
`/dev/sgx_provision` with `--device` and the aesmd socket
directory bind-mounted at `/var/run/aesmd`. On a machine
without SGX the device nodes do not exist, `--device`
cannot name them, and the run is made without them: the
application then fails at opening the enclave device,
which is the hardware-absent signature the acceptance
asserts (distinct from a missing library, a missing aesmd
or a blocked device - those are stack defects).

## DCAP attestation

Local launch (Gramine `remote_attestation = "none"`) needs
no collateral and no network. DCAP remote attestation
needs collateral - PCK certificates and QE identity - from
Intel PCS or a local PCCS. The image carries the DCAP
quote-generation face (libsgx-dcap-ql, the PCE/QE3 logic,
the default QPL) and the QPL's configuration point
`/etc/sgx_default_qcnl.conf`, shipped unset. Whether
collateral is reachable is a deployment fact (a PCCS
address configured there), not something the image
pretends to provide.
