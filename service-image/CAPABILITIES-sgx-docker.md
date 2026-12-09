# Capability list additions: SGX device stack + Docker runtime

Additive rows for CAPABILITIES.md (round 158).  At integration
these rows merge into the capability table of the round-154
CAPABILITIES.md, which stays the single authority; this file
is the merge input, in its format.  Kernel symbols named here
live in the additive fragments `svc-x86_64-sgx.fragment` and
`svc-docker.fragment`, merged on top of `svc.fragment` by the
image build for the architectures named per row.

## Capabilities (rows to add)

| Capability | What serves it |
| --- | --- |
| Run SGX enclaves from the service Linux, as on a stock Linux (x86_64 only - SGX is an Intel x86 facility; the row does not exist on aarch64/riscv64) | `CONFIG_X86_SGX=y` (mainline driver, `svc-x86_64-sgx.fragment`; /dev/sgx_enclave, /dev/sgx_provision, /dev/sgx_vepc under devtmpfs when the virtual CPU exposes SGX), its Kconfig dependencies `CONFIG_64BIT`, `CONFIG_CPU_SUP_INTEL` (base), `CONFIG_X86_X2APIC`, `CONFIG_HYPERVISOR_GUEST` (the x2APIC unlock for a guest), `CONFIG_CRYPTO` (base), `CONFIG_CRYPTO_SHA256`; plus `CONFIG_KALLSYMS=y` in the same fragment - with no SGX hardware the driver registers no device nodes, so /proc/kallsyms is how the running image shows the driver is compiled in |
| SGX platform software for enclave applications (Gramine class): launch, quote generation, attestation plumbing | Intel SGX PSW 2.31 (official noble packages, see sgx-docker/README.md): `aesm_service` (supervised by init, socket /var/run/aesmd/aesm.socket) with the launch / PCE / ECDSA / quote-ex plugins and the architectural enclaves (LE, PCE, QE3); user libraries `libsgx-urts`, `libsgx-enclave-common`, `libsgx-launch`; DCAP face `libsgx-dcap-ql`, `libsgx-pce-logic`, `libsgx-qe3-logic`, `libsgx-dcap-default-qpl`. Plus the dynamic-userland closure those binaries link (glibc + libstdc++ + libprotobuf + libssl/libcrypto + libcurl), present only because the PSW needs it |
| Run Docker containers inside the service Linux (`docker run` only - no build, no swarm, no compose) | Kernel: `svc-docker.fragment` - namespaces (`CONFIG_MULTIUSER`, `CONFIG_NAMESPACES`, `CONFIG_UTS_NS`, `CONFIG_IPC_NS`, `CONFIG_PID_NS`, `CONFIG_NET_NS`, `CONFIG_USER_NS`), cgroups (`CONFIG_CGROUPS`, `CONFIG_CGROUP_SCHED`, `CONFIG_FAIR_GROUP_SCHED`, `CONFIG_CFS_BANDWIDTH`, `CONFIG_CGROUP_PIDS`, `CONFIG_CGROUP_FREEZER`, `CONFIG_CGROUP_DEVICE`, `CONFIG_CPUSETS`, `CONFIG_CGROUP_CPUACCT`, `CONFIG_MEMCG`, `CONFIG_CGROUP_PERF`, `CONFIG_CGROUP_BPF`, `CONFIG_BLK_CGROUP`, `CONFIG_BLK_DEV_THROTTLING`, `CONFIG_BPF_SYSCALL`), container networking (`CONFIG_VETH`, `CONFIG_BRIDGE`, `CONFIG_BRIDGE_NETFILTER`, `CONFIG_NETFILTER` + the xtables set in the fragment, `CONFIG_NF_CONNTRACK`, `CONFIG_NF_NAT`, `CONFIG_IP_NF_*`), storage/misc (`CONFIG_OVERLAY_FS`, `CONFIG_EXT4_FS_POSIX_ACL`, `CONFIG_EXT4_FS_SECURITY`, `CONFIG_KEYS`, `CONFIG_POSIX_MQUEUE`, `CONFIG_SECCOMP`, `CONFIG_SECCOMP_FILTER`, `CONFIG_FHANDLE`, `CONFIG_EVENTFD`, `CONFIG_TIMERFD`, `CONFIG_TMPFS`), and the assumed-universal set check-config does not list because stock Linux always has it, which this kernel's tinyconfig base leaves off - each measured as a hard failure in the round-158 acceptance boot: `CONFIG_FUTEX` + `CONFIG_FUTEX_PI` (Go runtime and glibc pthread abort on futex ENOSYS), `CONFIG_PROC_FS` (aesmd's /proc/self/exe, Docker's /proc use), `CONFIG_EPOLL` (Go netpoll), `CONFIG_SIGNALFD`, `CONFIG_INOTIFY_USER`, `CONFIG_SHMEM` (unlocks `CONFIG_TMPFS`: /run and /dev/shm tmpfs, memfd), `CONFIG_UNIX` (AF_UNIX: the aesmd and dockerd sockets), `CONFIG_FILE_LOCKING` + `CONFIG_ADVISE_SYSCALLS` (flock for containerd's bbolt metadata store; without it the metadata plugin dies with ENOSYS and every dependent plugin follows), the nftables core (`CONFIG_NF_TABLES`, `CONFIG_NF_TABLES_IPV4`, `CONFIG_NFT_CT`, `CONFIG_NFT_NAT`, `CONFIG_NFT_COMPAT`, `CONFIG_NFT_COUNTER`-in-core, `CONFIG_NFT_LOG`, `CONFIG_NFT_LIMIT`, `CONFIG_NFT_MASQ`, `CONFIG_NFT_REDIR` - the shipped xtables tooling speaks nft; without the core, dockerd exits creating its NAT chain), `CONFIG_TMPFS_XATTR` (the overlay2 driver's trusted.* xattrs on the image root, a tmpfs after init's root move). Userland: Docker Engine 27.5.1 official static build - `dockerd`, `containerd`, `containerd-shim-runc-v2`, `runc`, `docker` CLI, `docker-init`, `docker-proxy`, and `iptables-legacy`/`nft` tooling - supervised by init; data root on the assigned data disk (see sgx-docker/README.md) |
| Run an SGX application inside a container (the Gramine-in-Docker shape) | The daemon's device configuration passes /dev/sgx_enclave and /dev/sgx_provision into the container and bind-mounts /var/run/aesmd, per the run specification in `sgx-docker/sgx-container.runspec.md`; no extra kernel component (the devices are the SGX row's, the runtime is the Docker row's) |

## What is not added

- Gramine itself: not in the image.  The image carries the
  ability to run it (driver + PSW + container runtime); a
  Gramine payload arrives as a container image or through the
  file service, like any other user payload.
- Docker build / buildx / compose / swarm / IPVS / macvlan:
  the capability is running containers, so the check-config
  items that serve only those stay off, and the `ctr`,
  `buildx` binaries do not ship.
- IPv6: still off, as in the base list; the daemon is
  configured `ipv6: false` to match.
- DCAP collateral: remote attestation needs collateral from
  Intel PCS or a local PCCS.  The default QPL is configured
  by `/etc/sgx_default_qcnl.conf` (a configuration point,
  shipped unset); nothing in the image pretends collateral
  is reachable, and local launch with attestation "none"
  needs none.
