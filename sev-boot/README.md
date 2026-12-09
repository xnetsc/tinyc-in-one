# sev-boot: the fixed boot item for measured SEV-SNP guests

This directory holds the fixed boot item and its test rig for
the bundled platform library's AMD SEV-SNP face
(`freestanding-include/tinycvirt-sev.h`). The boot item is
provided with the library: a fixed kernel plus a ramfs whose
first userland program is a checker. A user image contributes
only a root filesystem (pure userland) and a data partition;
it carries no kernel.

How a boot proceeds:

1. The VMM side measures and launches the boot item (kernel,
   ramfs, command line) as one SNP guest. The launch digest
   covers the checker and the manifest inside the ramfs.
2. The checker reads its manifest - a single measured file
   listing the root and data devices, the SHA-384 of every
   file and directory listing to verify, exclusions for
   runtime-mutable paths, the drivers to load in order, and
   the user agent's path.
3. The checker verifies the root filesystem against the
   manifest, then loads the listed drivers (from the ramfs,
   or from already-verified paths on the root), then execs
   the named agent. Any failure - a hash mismatch, a driver
   that will not load, a manifest that contradicts itself -
   stops the machine. There is no fallback path.
4. The agent may derive keys through the guest-side client
   (`sev-guest-client.h`, over /dev/sev-guest): the SNP
   GET_DERIVED_KEY request, with the derivation fields
   optionally bound to the launch measurement and to the
   root key selection (VCEK: this machine; VMRK: the key the
   user injected). The VMM only forwards the request; the
   key material exists only inside the guest.

Files:

- `kernel.fragment` - the kernel configuration delta over
  tinyconfig for the fixed kernel (SNP guest support,
  virtio block, serial console, module loading, ext4,
  device mapper).
- `checker.c` - the checker; it is the ramfs `/init`.
- `sev-guest-client.[ch]` - the guest-side derived-key
  client an agent links.
- `build-boot.sh` - assembles the boot item into `$WORK`:
  the static checker and test agent, the test module, the
  base ramfs (checker as `/init`, dm-mod / dm-crypt /
  sev-guest modules), and test root/data images. Needs
  `KERNEL_BUILD` pointing at a kernel build tree configured
  with `kernel.fragment`.
- `run-acceptance.sh` - the acceptance run for this
  directory and the library face: the ramfs tool executed
  by the tree's own compiler, measurement agreement between
  the tool, the shared library code and an independent
  model, and qemu boots of the happy, tamper, exclusion and
  module-failure paths.
- `agent-test.c`, `fake-init.c`, `testmod/` - the test
  agent, the planted decoy init, and the test module the
  acceptance run uses as its payload. Test rig only.
- `ld-model.py`, `test-ld.c` - the independent measurement
  model and the page-sequence harness the acceptance run
  cross-checks the library's measurement code against.

The manifest is produced and injected by the bundled ramfs
tool, `tools/sevramfs.c`; it also prints the expected launch
measurement for a boot item, computed with the same shared
code the library launches with.
