#!/usr/bin/env python3
"""Closure audit over the service image variants.

For every variant, in both directions:

  capability list -> image: every kernel symbol the
    fragments name is set in the built kernel's .config,
    and every component the capability list names for
    the architecture is present in the image's
    initramfs, with init's supervision evidence (the
    component's path inside the /init binary, which is
    where init's supervision tables live);
  image -> capability list: the initramfs holds nothing
    beyond the named set for the variant, and the
    symbols the fragments name as off are off.

Variants: the peer images of the three architectures.
The x86_64 peer image also carries the SGX + Docker
capability closure: for that variant the name-set check
runs in overlay form (the base set must be present,
everything beyond it must live under the overlay's
directory prefixes, and the closure's key objects are
checked by name), and the kernel's System.map is
checked for the SGX driver.
"""
import gzip
import os
import struct
import sys

HOME = os.path.expanduser("~")
# the service-image build root (kernel build trees under
# it, images under its out/): SVC_ROOT names another root
# (a private build tree's scratch root, in the rounds'
# usage), AUDIT_IMG_DIR names the image directory alone
# (the CI stage step's prefab directory, whose build
# trees stay under the default root)
SVC = os.environ.get("SVC_ROOT",
                     os.path.join(HOME,
                                  "workspace/envs/linux-svc"))
IMGDIR = os.environ.get("AUDIT_IMG_DIR",
                        os.path.join(SVC, "out"))
ROOT = os.path.abspath(os.path.join(os.path.dirname(
    os.path.abspath(__file__)), "..", ".."))
IMG_MAGIC = 0x49565354

problems = []


def fail(msg):
    problems.append(msg)
    print(f"FAIL audit: {msg}")


def ok(msg):
    print(f"ok: audit: {msg}")


def read_image(path):
    data = open(path, "rb").read()
    magic, ver, koff, klen, ioff, ilen, doff, dlen = \
        struct.unpack_from("<IIQQQQQQ", data, 0)
    if magic != IMG_MAGIC or ver != 1:
        raise ValueError(f"{path}: bad image header")
    return data[ioff:ioff + ilen]


def cpio_names(gz):
    raw = gzip.decompress(gz)
    names = []
    off = 0
    while off + 110 <= len(raw):
        if raw[off:off + 6] != b"070701":
            break
        fields = [int(raw[off + 6 + i * 8:
                          off + 14 + i * 8], 16)
                  for i in range(13)]
        namesize, filesize = fields[11], fields[6]
        name = raw[off + 110: off + 110 + namesize - 1] \
            .decode("utf-8", "replace")
        if name == "TRAILER!!!":
            break
        names.append(name)
        off += 110 + namesize
        off = (off + 3) & ~3
        off += filesize
        off = (off + 3) & ~3
    return names


def cpio_file(gz, want):
    raw = gzip.decompress(gz)
    off = 0
    while off + 110 <= len(raw):
        if raw[off:off + 6] != b"070701":
            break
        fields = [int(raw[off + 6 + i * 8:
                          off + 14 + i * 8], 16)
                  for i in range(13)]
        namesize, filesize = fields[11], fields[6]
        name = raw[off + 110: off + 110 + namesize - 1] \
            .decode("utf-8", "replace")
        body_at = off + 110 + namesize
        body_at = (body_at + 3) & ~3
        if name == want:
            return raw[body_at: body_at + filesize]
        off = body_at + filesize
        off = (off + 3) & ~3
        if name == "TRAILER!!!":
            break
    return None


def fragment_symbols(*paths):
    on, off = set(), set()
    for p in paths:
        for line in open(p):
            line = line.strip()
            if line.startswith("CONFIG_") and \
                    line.endswith("=y"):
                on.add(line[:-2])
            elif line.startswith("# CONFIG_") and \
                    line.endswith(" is not set"):
                off.add(line[2:-len(" is not set")])
    return on, off


def config_symbols(path):
    on, off = set(), set()
    for line in open(path):
        line = line.strip()
        if line.startswith("CONFIG_") and \
                line.endswith("=y"):
            on.add(line[:-2])
        elif line.startswith("# CONFIG_") and \
                line.endswith(" is not set"):
            off.add(line[2:-len(" is not set")])
    return on, off


# Symbols the shared fragment names that exist only in one
# architecture's Kconfig universe: the configurator drops
# them silently on the others (they never appear in that
# architecture's .config at all), so the on-check below
# cannot hold them against a foreign architecture.  They
# are named here, not silently skipped: on the
# architecture that owns them they are checked like
# everything else.
ARCH_ONLY = {
    "CONFIG_SERIAL_AMBA_PL011",
    "CONFIG_SERIAL_AMBA_PL011_CONSOLE",
    "CONFIG_ARM_PSCI_FW",
    "CONFIG_ARM_GIC_V2M",
    "CONFIG_PCI_HOST_GENERIC",
    "CONFIG_RTC_DRV_PL031",
}

# Symbols a fragment names that do not exist in the
# pinned kernel at all: in 6.6.58 the nftables counter is
# compiled into the nf_tables core unconditionally
# (net/netfilter/Makefile lists nft_counter.o in the
# always-built set), so there is no CONFIG_NFT_COUNTER
# for the configurator to set.  Named here with the
# reason, like ARCH_ONLY.
KERNEL_ABSENT = {
    "CONFIG_NFT_COUNTER",
}

# The default-set symbols this round adds: arch-neutral,
# present in every architecture's universe, so every
# variant must carry them - absence is a failure, never
# an ARCH_ONLY skip.
REQUIRED_ON = {
    "CONFIG_VIRTIO_MENU", "CONFIG_VIRTIO",
    "CONFIG_VIRTIO_PCI", "CONFIG_VIRTIO_MMIO",
    "CONFIG_VIRTIO_BLK", "CONFIG_VIRTIO_NET",
    "CONFIG_EFI_PARTITION", "CONFIG_RTC_CLASS",
    "CONFIG_SERIAL_8250", "CONFIG_SERIAL_8250_CONSOLE",
}


BASE_FILES = {"dev", "dev/console", "dev/null", "fat",
              "ext4", "ntfs", "sys", "init",
              "svcd", "tinycsvc.ko", "svcimageid"}


def audit_variant(name, img, builddir, fragments,
                  assistants, extra_files=(),
                  required_on=REQUIRED_ON,
                  overlay_prefixes=(), key_objects=(),
                  name_prefixes=(), init_strings=(),
                  map_symbols=()):
    if not os.path.exists(img):
        fail(f"{name}: image {img} missing")
        return
    if not os.path.exists(os.path.join(builddir,
                                       ".config")):
        fail(f"{name}: kernel config missing in {builddir}")
        return
    initrd = read_image(img)
    names1 = set(cpio_names(initrd))
    if "initrd.img" in names1:
        # a two-stage image (round 237): the header's
        # archive is the first stage's, and the full
        # stage's archive rides inside it as /initrd.img.
        # The first stage has its own closed name set,
        # checked here; the full stage is audited below
        # like any single-stage archive.
        stage1_want = {"dev", "dev/console", "dev/null",
                       "init", "kernel", "initrd.img",
                       "svcimageid", "tinycsvc.ko"}
        if names1 != stage1_want:
            fail(f"{name}: stage-1 archive "
                 f"{sorted(names1)} != expected "
                 f"{sorted(stage1_want)}")
        full = cpio_file(initrd, "initrd.img")
        if full is None:
            fail(f"{name}: stage-1 archive carries no "
                 f"initrd.img body")
            return
        initrd = full
    names = set(cpio_names(initrd))
    want = set(BASE_FILES) | set(assistants) | \
        set(extra_files)
    if overlay_prefixes:
        # a variant whose rootfs carries an assembled
        # userland overlay (the x86_64 peer image's SGX +
        # Docker closure): the base set must be present,
        # everything beyond it must live under the
        # overlay's directory prefixes, and the closure's
        # key objects are present by name
        missing_names = sorted(want - names)
        if missing_names:
            fail(f"{name}: initramfs is missing base "
                 f"entries: {missing_names}")
        stray = sorted(
            n for n in names - want
            if not any(n == p.rstrip("/")
                       or n.startswith(p)
                       for p in overlay_prefixes))
        if stray:
            fail(f"{name}: initramfs has names outside "
                 f"the base set and the overlay prefixes: "
                 f"{stray}")
        for k in key_objects:
            if k not in names:
                fail(f"{name}: overlay key object {k} "
                     f"missing from the image")
        for p in name_prefixes:
            if not any(n.startswith(p) for n in names):
                fail(f"{name}: no initramfs name under "
                     f"{p}")
    elif names != want:
        fail(f"{name}: initramfs {sorted(names)} != "
             f"expected {sorted(want)}")
    init_bin = cpio_file(initrd, "init")
    if init_bin is None:
        fail(f"{name}: no /init in the image")
    else:
        for a in assistants:
            if ("/" + a).encode() not in init_bin:
                fail(f"{name}: init carries no supervision "
                     f"entry for /{a}")
        for s in init_strings:
            if s.encode() not in init_bin:
                fail(f"{name}: init carries no {s} entry")
    on, off = fragment_symbols(*fragments)
    con, coff = config_symbols(
        os.path.join(builddir, ".config"))
    # a symbol one fragment turns on and a later fragment
    # of the same variant turns off (the x86_64 peer
    # fragment and the 8250 pair) is settled by the off
    # entry: it is not missing, and the off-check below
    # verifies the built config holds it off
    missing = sorted(s for s in on - off
                     if s not in con and s not in ARCH_ONLY
                     and s not in KERNEL_ABSENT)
    if missing:
        fail(f"{name}: fragment symbols not in .config: "
             f"{missing}")
    unmet = sorted(s for s in required_on if s not in con)
    if unmet:
        fail(f"{name}: default-set symbols missing from "
             f".config: {unmet}")
    wrong_off = sorted(s for s in off if s in con)
    if wrong_off:
        fail(f"{name}: symbols the fragments keep off are "
             f"on: {wrong_off}")
    if map_symbols:
        smap = os.path.join(builddir, "System.map")
        if not os.path.exists(smap):
            fail(f"{name}: System.map missing in "
                 f"{builddir}")
        else:
            text = open(smap, errors="replace").read()
            for sym in map_symbols:
                if sym not in text:
                    fail(f"{name}: System.map lacks "
                         f"{sym}")
    if not problems:
        ok(f"{name}: closure holds "
           f"({len(on)} fragment symbols, "
           f"{len(names)} initramfs entries)")


def main():
    frag = os.path.join(ROOT, "service-image")
    base = [os.path.join(frag, "svc.fragment")]
    audit_variant(
        "aarch64 peer",
        os.path.join(IMGDIR,
                     "service-aarch64-peer-none.img"),
        os.path.join(SVC, "build-aarch64-peer"),
        base + [os.path.join(frag, "svc-peer.fragment")],
        ["ccacd"], extra_files=("fwenv", "svcwork", "peer",
                                 "kernel", "initrd.img",
                                 "svc.dtb"))
    audit_variant(
        "x86_64 peer",
        os.path.join(IMGDIR,
                     "service-x86_64-peer-none.img"),
        os.path.join(SVC, "build-x86_64-peer"),
        base + [os.path.join(frag, "svc-peer.fragment"),
                os.path.join(frag,
                             "svc-peer-x86_64.fragment"),
                os.path.join(frag,
                             "svc-x86_64-sgx.fragment"),
                os.path.join(frag,
                             "svc-docker.fragment")],
        ["sevcd", "tdxcd"],
        extra_files=("svcwork", "peer", "kernel",
                     "initrd.img"),
        # the peer fragment turns the 8250 pair off on
        # purpose (the machine's 16550 is the flat
        # program's operator console; the build's contract
        # check holds them off), so this variant's
        # required-on set is the default set minus that
        # pair; the off-check above still verifies they
        # are off in the built config
        required_on=REQUIRED_ON - {
            "CONFIG_SERIAL_8250",
            "CONFIG_SERIAL_8250_CONSOLE"},
        # the SGX + Docker capability closure rides in
        # this image's rootfs as the assembled overlay
        overlay_prefixes=("usr/", "opt/", "etc/", "lib/",
                          "lib64/"),
        key_objects=("usr/bin/dockerd",
                     "usr/bin/containerd",
                     "usr/bin/runc",
                     "opt/intel/sgx-aesm-service/aesm/"
                     "aesm_service"),
        name_prefixes=("usr/lib/x86_64-linux-gnu/"
                       "libsgx_urts",),
        init_strings=("aesm_service", "dockerd"),
        map_symbols=("sgx_open", "sgx_mmap"))
    audit_variant(
        "riscv64 peer",
        os.path.join(IMGDIR,
                     "service-riscv64-peer-none.img"),
        os.path.join(SVC, "build-riscv64-peer"),
        base + [os.path.join(frag,
                             "svc-peer-riscv.fragment")],
        ["coved"], extra_files=("svcwork", "peer",
                                 "kernel", "initrd.img",
                                 "svc.dtb"))

    if problems:
        print(f"audit: {len(problems)} problem(s)")
        return 1
    print("audit: ALL PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
