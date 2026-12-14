# Service image capability list

The default service image is a minimal service Linux: a kernel
plus an initramfs holding an init, the service daemon and the
SEV image component. Its

contents are the closure of the capability list below — every
kernel configuration symbol, driver, filesystem and userland
component in the image exists to serve one listed capability,
and every listed capability is served by the components named
for it. Where two compositions serve the same capability set,
the smaller one is the image.

The image is a package artifact (`service-<arch>-peer-none.img`
in the package environment, with its partition plan
`peerplan-<arch>.bin`). It is never part of a compiled flat
program; the compiler copies the pair beside a program's output
only when the program references the service surface, and the
entry stub starts the service from the plan at boot.

## Capabilities

| Capability | What serves it |
| --- | --- |
| Boot under the framework's service machine, console on the PL011 UART | `CONFIG_PRINTK`, `CONFIG_PRINTK_TIME`, `CONFIG_TTY`, `CONFIG_SERIAL_AMBA_PL011`, `CONFIG_SERIAL_AMBA_PL011_CONSOLE`, `CONFIG_ARM_PSCI_FW` (power-off through PSCI) |
| Run the initramfs init and load the channel module | `CONFIG_BLK_DEV_INITRD`, `CONFIG_BINFMT_ELF`, `CONFIG_MODULES`, `CONFIG_DEVTMPFS` (device nodes for the daemon) |
| Drive devices the framework assigns whole (PCI host, MSI) | `CONFIG_PCI`, `CONFIG_PCI_HOST_GENERIC`, `CONFIG_PCI_MSI`, `CONFIG_ARM_GIC_V2M` |
| Read and write the assigned NVMe disks | `CONFIG_BLOCK`, `CONFIG_BLK_DEV`, `CONFIG_BLK_DEV_NVME`, `CONFIG_MSDOS_PARTITION` (the MBR-partitioned data disk) |
| Read and write virtio disks and network cards, on both transports — the default set for deployed machines: a cloud instance presents its disk and NIC as virtio-pci devices, a QEMU virt machine presents the same functions over virtio-mmio; one image serves both | `CONFIG_VIRTIO`, `CONFIG_VIRTIO_PCI`, `CONFIG_VIRTIO_MMIO`, `CONFIG_VIRTIO_BLK`, `CONFIG_VIRTIO_NET`, `CONFIG_EFI_PARTITION` (the GPT table of a deployed disk image — the deployment image's own partitions are GPT) |
| Boot on the QEMU virt machine class's platform devices (the same image, where there is no cloud) | `CONFIG_RTC_CLASS`, `CONFIG_RTC_DRV_PL031` (the virt machine's PL031 RTC), `CONFIG_SERIAL_8250`, `CONFIG_SERIAL_8250_CONSOLE` (the 16550 UART class of the x86 machines; inert where the machine has none) |

| File service over the assigned disks: FAT, ext4, NTFS | `CONFIG_VFAT_FS`, `CONFIG_EXT4_FS`, `CONFIG_NTFS3_FS` (the kernel's ntfs3 driver), `CONFIG_NLS`, `CONFIG_NLS_CODEPAGE_437`, `CONFIG_NLS_ISO8859_1` (FAT name conversion) |
| Socket service: IPv4 TCP and UDP over the assigned NIC | `CONFIG_NET`, `CONFIG_INET`, `CONFIG_NETDEVICES`, `CONFIG_ETHERNET`, `CONFIG_E1000`, `CONFIG_SYSFS` (the daemon finds the NIC under `/sys/class/net` when a CONFIG intent applies the address) |
| DNS resolution for the socket service | The daemon's own resolver over UDP (no extra kernel component) |
| The service channel itself | The `tinycsvc` kernel module (`src/tinycsvc.c`): the shared window, the doorbell interrupt, `/dev/tinycsvc` |
| Snapshot management: the service snapshots its own memory into a reserved area on its own disk and restores it at boot, at the flat program's call and decision | The kernel hibernation machinery (`CONFIG_PM`, `CONFIG_SUSPEND`, `CONFIG_HIBERNATION`, `CONFIG_HIBERNATION_SNAPSHOT_DEV` in both kernels), the daemon's take (`src/svcd.c`), the first stage's report and restore (`src/snapstage.c`), the shared header format (`src/tinycsvc-snap.h`). On riscv64 the architecture gates hibernation to non-portable builds (`ARCH_HIBERNATION_POSSIBLE` is `NONPORTABLE`), so the machinery is absent there and the take answers with the named no-machinery error |
| Two-stage boot: a minimal first-stage kernel reports the recorded snapshot and awaits the flat program's decision before the full service kernel boots or the snapshot is restored | The first-stage kernel (`svc-stage1.fragment`: the disk drivers, the channel, the kexec handover, the hibernation machinery, no network), its one program (`src/snapstage.c`), and the full kernel's own kexec for the service's self-restart into the first stage |
| Intent execution | The service daemon (`src/svcd.c`), started and supervised by init (`src/init.c`), running as root inside the service VM |
| Confidential-computing assistance, per architecture: the assistant holds the guest images and fields the service-side requests; every operation itself is executed by the flat program | x86_64: `src/sevcd.c` + `src/sevcd-core.c` (SEV), `src/tdxcd.c` + `src/tdxcd-core.c` (TDX); aarch64: `src/ccacd.c` + `src/ccacd-core.c` (CCA); riscv64: `src/coved.c` + `src/coved-core.c` (CoVE). Each is built into its architecture's image and supervised by init like the daemon. Their relay dispatch joins the daemon when the channel protocol's single authoritative header lands at integration; the components' own acceptances stand on their rounds' evidence |
| Hold firmware bytes for the firmware-environment construction surface | The `/fwenv` directory on the service side's storage (created by init) and the firmware-byte server source (`src/fwenvsvc.c`, the construction rig's service half, kept verbatim): firmware files live on this side's storage and their bytes cross to the flat side over the shared window, the only thing the flat side ever receives. Wiring this server into the image as a supervised process joins the construction surface's channel integration at integration |
| Run SGX enclaves from the service Linux, as on a stock Linux (x86_64 peer image; SGX is an Intel x86 facility, the row does not exist on aarch64/riscv64) | `CONFIG_X86_SGX` (mainline driver, `svc-x86_64-sgx.fragment`, merged into the full kernel by `build-peer-image-x86_64.sh`; /dev/sgx_enclave, /dev/sgx_provision, /dev/sgx_vepc under devtmpfs when the virtual CPU exposes SGX) with its Kconfig dependencies `CONFIG_64BIT`, `CONFIG_X86_X2APIC`, `CONFIG_HYPERVISOR_GUEST`, `CONFIG_CRYPTO_SHA256`, and `CONFIG_KALLSYMS` (with no SGX hardware the driver registers no device nodes, so /proc/kallsyms is how the running image shows the driver is compiled in) |
| SGX platform software for enclave applications (Gramine class): launch, quote generation, attestation plumbing (x86_64 peer image) | Intel SGX PSW (official packages, see `SGX-DOCKER.md`): `aesm_service` (supervised by init, socket /var/run/aesmd/aesm.socket) with the launch / PCE / ECDSA / quote-ex plugins and architectural enclaves; user libraries `libsgx-urts`, `libsgx-enclave-common`, `libsgx-launch`; DCAP face `libsgx-dcap-ql`, `libsgx-pce-logic`, `libsgx-qe3-logic`, `libsgx-dcap-default-qpl`; plus the dynamic-userland closure those binaries link (glibc + libstdc++ + libprotobuf + libssl/libcrypto + libcurl), present only because the PSW needs it |
| Run Docker containers inside the service Linux (`docker run` only — no build, no swarm, no compose) (x86_64 peer image) | Kernel: `svc-docker.fragment` — namespaces, cgroups, container networking (veth/bridge/netfilter/NAT), overlay storage, seccomp, keys, and the assumed-universal set a tinyconfig base leaves off (futex, procfs, epoll, signalfd, inotify, shmem/tmpfs, AF_UNIX, file locking, the nftables core, tmpfs xattrs), each item measured as a hard failure without it in the SGX round's acceptance boot. Userland: Docker Engine official static build — `dockerd`, `containerd`, `containerd-shim-runc-v2`, `runc`, the `docker` CLI, `docker-init`, `docker-proxy`, iptables/nft tooling — supervised by init (`src/init.c`) |
| Run an SGX application inside a container (the Gramine-in-Docker shape) (x86_64 peer image) | The daemon's device configuration passes /dev/sgx_enclave and /dev/sgx_provision into the container and bind-mounts /var/run/aesmd, per `sgx-container.runspec.md`; no extra kernel component |

## Deployment seat requirements

The image and the boot stub are shaped so that nothing in
them pre-decides which seat the flat program ends up in.
After the stub's handoff the flat program sits at the
machine's highest privilege level of its partition, so
the operations that require the machine-owner seat —
running local guests under VT-x or SVM, TDX and SEV-SNP
guest launch — stay reachable wherever the machine
itself offers them: a bare-metal machine, or a cloud
instance whose confidential-computing facilities are
present. On an ordinary cloud instance without those
facilities the same image boots and serves; the
operations themselves report the facility absent, by
name, when called. Whether a given deployment target
has the hardware is a property of the target, not of
this image; the image's part is to never be the thing
that rules it out.


## What is not in the image

- IPv6: the capability list is IPv4-only, so `CONFIG_IPV6` is
  off.
- No shell, no login, no package management, no multi-user
  userland: the initramfs holds exactly `/init`, `/svcd`,
  the architecture's assistant (one of `/sevcd` + `/tdxcd`,
  `/ccacd`, `/coved`) and `/tinycsvc.ko` beside the device
  nodes and the mount points (`/fat`, `/ext4`, `/ntfs` for
  the served filesystems, `/fwenv` for held firmware
  bytes, `/sys` for the daemon's NIC enumeration). The
  first boot stage's initramfs holds exactly its one
  program (`/snapstage`, run as `/init`), the channel
  module, and the full stage's parts it hands over to or
  restores over. The
  x86_64 image's userland beyond the base set is the
  closure of its SGX and Docker rows above.
- Gramine itself: not in any image. The SGX rows carry
  the ability to run it (driver + PSW + container
  runtime); a Gramine payload arrives as a container
  image or through the file service, like any other user
  payload.
- DCAP collateral: not in any image. Remote attestation
  needs collateral from Intel PCS or a local PCCS; the
  default QPL's configuration point is
  `/etc/sgx_default_qcnl.conf`, shipped unset, and local
  launch with attestation "none" needs no collateral.

- No filesystem or network component beyond the rows above:
  a component that no capability maps to does not ship.
