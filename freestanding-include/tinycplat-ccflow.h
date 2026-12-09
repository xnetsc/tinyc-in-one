/* tinycplat-ccflow.h - the confidential-computing usage flow:
 * one measured-boot flow for every VM-shaped technology
 * (SEV-SNP, TDX, CCA, CoVE), defined once, here.
 *
 * Round 159 settled this flow for SEV-SNP: a fixed boot item
 * (a kernel and a ramfs this package ships), a checker
 * program inside the ramfs that verifies the guest's root
 * filesystem against a manifest before any unverified code
 * runs, and a handover to the caller's agent only after
 * every check has passed.  This header states that same
 * flow as the usage contract of all four VM-shaped
 * technologies.  The user-visible shape - the steps, their
 * order, the boot item's composition, the manifest format,
 * the checker's behaviour, the shape in which the
 * measurement comes back - is one, stated once, in this
 * file.  Technologies differ only underneath: how the
 * manager measures the boot item, and how the running guest
 * obtains its own measurement context, are implementation
 * seams named below, and user code never branches on them.
 *
 * SGX is not in this flow: an enclave is not a VM, there is
 * no guest kernel, no root filesystem and no checker to run;
 * its measured launch is the cc face's service-side form
 * (tinycplat-cc.h), a different shape for a different kind
 * of object, and no part of this header pretends otherwise.
 *
 * THE FLOW (the same steps, in the same order, on every
 * technology):
 *
 *   1. Prepare the boot item.  The fixed boot item is the
 *      kernel and the ramfs; the ramfs carries the checker
 *      as its /init, the manifest, and the base modules.
 *      The caller assembles the root filesystem image (the
 *      untrusted disk the checker will verify) and, where
 *      the technology's custody shape wants it, hands the
 *      pieces to the service side's component through the
 *      assistant face of the technology (tinycsev.h /
 *      tinyctdx.h / tinyccca.h / tinycove.h, over the
 *      intents of tinycsvc-proto.h).
 *   2. Measured launch.  The boot item is launched through
 *      the technology's own face (the cc convenience face,
 *      tinycplat-cc.h, selects it), and the manager measures
 *      the kernel and the ramfs - checker and manifest
 *      included - into the launch measurement before the
 *      first guest instruction runs.  Nothing the host does
 *      afterwards can change what was measured.
 *   3. In-guest verification.  The checker runs as the
 *      guest's first userland program.  It reads exactly
 *      one input - the manifest, which is inside the
 *      measurement - loads the manifest's ramfs-resident
 *      modules in manifest order (their bytes are inside
 *      the measurement, and one technology's root device
 *      needs its seam module to act before the first read:
 *      on CoVE the host may map content only into a range
 *      the guest itself converted to shared memory, which
 *      is that module's job), mounts the root device
 *      read-only, verifies every listed file and directory
 *      against the manifest's hashes, loads the manifest's
 *      root-resident modules in manifest order, and only
 *      then hands over to the agent the manifest names.
 *      Any failure at any step
 *      stops the machine at once: a message on the console
 *      and power off, no fallback, no shell, no second
 *      chance.  Verification happens before any unverified
 *      code executes and before any key is released: the
 *      data device is not touched by the checker at all,
 *      and opening it is the agent's work, with keys the
 *      agent derives or receives only after the handover.
 *      Business container images named by the manifest are
 *      verified in this same pass; after the handover the
 *      agent starts them through the boot image's
 *      container runtime, so no business code runs before
 *      its image's hash has been checked either.
 *   4. The measurement comes back.  The caller learns the
 *      launch measurement in the same shape on every
 *      technology: the cc handle's measurement field
 *      (measurement[64] + measurement_len of
 *      tinycplat-cc.h) - the SNP launch digest on SEV, the
 *      realm initial measurement (RIM) on CCA, the TVM's
 *      initial measurement on CoVE, the MRTD on TDX - and
 *      compares it against the value it computed offline
 *      for the boot item it prepared (for SEV, the shipped
 *      ramfs tool's measure subcommand over the shared
 *      tinycsnp-ld implementation; each technology's own
 *      offline model plays the same role).  Inside the
 *      guest, the agent obtains its own measurement context
 *      through the seam below and can bind keys and reports
 *      to it; what the agent does with it is the agent's.
 *
 * THE MANIFEST (one format, every technology):
 *
 *   Line-oriented text, one directive per line, '#'
 *   comments, fields separated by blanks.  Directives:
 *
 *     root   <device>            the root device to verify
 *     data   <device>            the data device (optional;
 *                                named for the agent, never
 *                                touched by the checker)
 *     agent  <path>              the agent to hand over to
 *     file   <sha384-hex> <path> a file and its SHA-384
 *     dir    <sha384-hex> <path> a directory and its
 *                                canonical digest (entry
 *                                names sorted byte-wise, '/'
 *                                after directory names, '\n'
 *                                after each name; SHA-384
 *                                over the concatenation)
 *     xclude <prefix>            a path prefix excluded
 *                                from verification; the
 *                                exclusion itself is in the
 *                                manifest, hence measured,
 *                                hence auditable
 *     module <path>              a driver to load, in
 *                                order; a plain path names
 *                                the measured ramfs, a
 *                                "root:" path names a file
 *                                on the root filesystem and
 *                                is loaded only if the
 *                                manifest itself verified
 *                                that exact file
 *     container <sha384> <path>  a business container
 *                                image file on the root,
 *                                verified in the same pass
 *                                as every "file" line and
 *                                additionally handed to the
 *                                agent (CC_CONTAINER), which
 *                                starts it through the
 *                                image's container runtime
 *                                after the handover
 *
 *   Hashes are SHA-384, 96 lowercase hex characters (the
 *   generator accepts either case).  A manifest that
 *   contradicts itself - an unknown directive, a duplicate
 *   root or agent, a listed entry under an excluded
 *   prefix - stops the machine like any other failure.
 *   Tools that generate manifests for this flow emit
 *   exactly this format (the SEV ramfs tool's gen
 *   subcommand does; the ELF dependency-closure face's
 *   output is this format's file lines), so a manifest is
 *   never re-spelled per technology.
 *
 * THE CHECKER (one program, every technology):
 *
 *   cc-boot/checker.c is the single checker source.  Its
 *   console markers are TINYCCCFLOW_MARKER_* below and its
 *   handover environment names are CC_ROOT_DEV / CC_DATA_DEV
 *   on every technology.  The checker's logic has exactly
 *   one per-technology seam, and it is not in the checker:
 *   the checker never asks for a measurement.  The seam is
 *   in the agent-side client (cc-boot/ccflow-client.h),
 *   whose one function hands the agent the guest's
 *   measurement context - how the bytes are obtained is
 *   the implementation's business:
 *
 *     SEV   the SNP attestation report through
 *           /dev/sev-guest (sev-guest-client.[ch]); the
 *           report's measurement field is the context, and
 *           the same device derives keys bound to it.
 *     CCA   the realm initial measurement (RSI
 *           MEASUREMENT_READ, index 0) through /dev/ccflow,
 *           served by the ccflow-rsi seam module.
 *     CoVE  the TVM's attestation evidence through
 *           /dev/ccflow, served by the ccflow-cove seam
 *           module over the TSM's attestation extension.
 *     TDX   the TD report through /dev/tdx_guest; the
 *           report's MRTD is the context.
 *
 *   The seam modules are manifest modules like any other:
 *   the checker loads them from the measured ramfs because
 *   the manifest lists them, in the same order everywhere,
 *   before the handover - so the agent finds /dev/ccflow
 *   (or the technology's device) already present, and a
 *   deployment that does not want the seam does not list
 *   the module.
 *
 * THE BOOT IMAGE'S COMPOSITION (one base set, settled
 * 2026-12-07):
 *
 *   The image is kept as small and fast to boot as the
 *   base set allows; anything not in the base set is not
 *   in the image.  The base set is:
 *
 *     - the base drivers, compiled into the kernel: the
 *       virtio transports and the virtio block, network
 *       and console devices over a minimal IP stack, the
 *       console and the one root filesystem, and the
 *       namespaces the container runtime needs.  Drivers
 *       beyond the base (a GPU, an accelerator, a special
 *       NIC) are NOT compiled in: they are modules, loaded
 *       by the checker in manifest order under the "module"
 *       directive, from the measured ramfs or from
 *       checker-verified root paths.
 *     - the checker, as the ramfs /init, and the manifest.
 *     - the container runtime (cc-boot/ccrun.c), in the
 *       verified root under the fixed name /ccrun: the
 *       smallest runtime over the kernel's namespace and
 *       root-switch primitives (unpack the image, fresh
 *       mount/PID/UTS/IPC namespaces, the image's root as
 *       the new root, its entrypoint as PID 1).  A larger
 *       runtime can take its place behind the same seam -
 *       the agent invokes /ccrun with the one argument of
 *       the verified image path.
 *
 *   The business workload and its environment are NOT in
 *   the image.  They arrive as a container image (a ustar
 *   root filesystem with the cc-entry/cc-hostname control
 *   files the runtime reads) on the root filesystem, are
 *   verified by the checker against the manifest's
 *   "container" line, and are started by the runtime only
 *   after verification.  Manifest generators that compute
 *   a workload's dependency closure emit this format's
 *   file lines for the workload's files; the container
 *   line is the same statement for the packaged image.
 *
 * WHAT THE HOST SIDE LOOKS LIKE (one shape):
 *
 *   The launch itself rides each technology's existing
 *   faces - this header adds no second launch API.  The
 *   caller's sequence is the cc face's: detect, load (the
 *   boot item as the image: kernel primary, ramfs
 *   secondary), run, read the measurement from the handle,
 *   destroy.  Where a technology's composition needs a
 *   host driver beyond the library's faces (an emulated
 *   console or interrupt controller for a realm or TVM
 *   Linux), that driver is implementation, in the test and
 *   rig layer, and the flow it drives is this one.
 */
#ifndef TINYCPLAT_CCFLOW_H
#define TINYCPLAT_CCFLOW_H

/* Console marker prefixes of the flow.  The checker prints
 * TINYCCCFLOW_MARKER_CHECK lines ("CCCHK: ...") from its
 * first instruction to the handover; the agent prints
 * TINYCCCFLOW_MARKER_AGENT lines ("CCAGT: ...").  Harnesses
 * on every technology read the same two prefixes. */
#define TINYCCCFLOW_MARKER_CHECK "CCCHK"
#define TINYCCCFLOW_MARKER_AGENT "CCAGT"

/* The device the CCA and CoVE seam modules serve the
 * measurement context on (SEV and TDX use their
 * technologies' own guest devices, named in the seam list
 * above).  Reading it returns the measurement context
 * bytes (up to 64) and nothing else; it has no write side
 * and no ioctls - the context is a fact, not a service. */
#define TINYCCCFLOW_SEAM_DEVICE "/dev/ccflow"

/* Handover environment names: the checker passes the
 * manifest's root and data device names to the agent under
 * these names, on every technology. */
#define TINYCCCFLOW_ENV_ROOT_DEV "CC_ROOT_DEV"
#define TINYCCCFLOW_ENV_DATA_DEV "CC_DATA_DEV"

/* Handover environment name for the verified business
 * container images: the checker passes their paths,
 * colon-separated in manifest order, under this name; the
 * agent starts each through the boot image's container
 * runtime (/ccrun) after the handover. */
#define TINYCCCFLOW_ENV_CONTAINER "CC_CONTAINER"

/* The container runtime's fixed name in the verified
 * root, and its console marker prefix. */
#define TINYCCCFLOW_RUNTIME_PATH "/ccrun"
#define TINYCCCFLOW_MARKER_RUNTIME "CCRUN"
#define TINYCCCFLOW_MARKER_BUSINESS "CCBIZ"

#endif /* TINYCPLAT_CCFLOW_H */
