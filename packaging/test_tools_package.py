#!/usr/bin/env python3
"""Unit tests for packaging/tools_package.py (round 232).

Stages a small synthetic tools package tree (headers, two
per-target archives, the source-shipped tool, a stub asset),
then checks the package discipline end to end through the
module's own manifest writer, the shared deterministic
archive writer and the verify subcommand:

  - the archive is deterministic (two builds of the same
    staged tree, byte-identical);
  - verify accepts the intact package;
  - verify reports a tampered member by name (one byte
    flipped after the manifest was written);
  - verify reports a member missing from the archive by
    name, and a member the manifest does not list by name.

Round 233 adds the peer seat's pairs to the same tree
(synthetic TSVI images and plans, one pair per
architecture) and pins the pairing discipline:

  - a package whose plans belong to their images verifies,
    deterministically, pairs included;
  - a plan staged from a different build than its image
    (every file hash in the manifest honest) is named by
    the pairing check, not by a hash;
  - an image whose boot data component is empty - the
    nested seat's shape, which the stub refuses - is named
    as not a peer image.

The real build (compiling the libraries for every target,
building the peer images with the repository's scripts)
is exercised by the release workflow's tools-package step
and recorded in the round's CHECK; this suite pins the
packaging mechanics only.

Run: python3 packaging/test_tools_package.py
"""
import hashlib
import os
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import tools_package  # noqa: E402
from components import write_archive  # noqa: E402

TOOLS_PACKAGE = os.path.join(HERE, "tools_package.py")
VERSION = "0.5.21"

FILES = {
    "include/tinycdeploy.h": b"/* deploy surface */\n",
    "include/tinycelfman.h": b"/* elfman surface */\n",
    "include/tinycsha384.h": b"/* sha384 */\n",
    "lib/x86_64-linux-gnu/libtinycdeploy.a": b"!<arch>\n" + b"d" * 64,
    "lib/x86_64-linux-gnu/libtinycelfman.a": b"!<arch>\n" + b"e" * 64,
    "lib/wasm32-wasi/libtinycdeploy.a": b"!<arch>\n" + b"w" * 64,
    "src/sevramfs.c": b"int main(void) { return 0; }\n",
    "assets/BOOTX64.EFI": b"MZ" + b"s" * 128,
}


def stage_tree(root, files):
    for rel, data in files.items():
        p = os.path.join(root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data)


def build_archive(stage, out):
    tools_package.write_manifest(stage, VERSION)
    arc = os.path.join(out, "tinyc-tools-%s.tar.gz" % VERSION)
    write_archive(arc, tools_package.stage_entries(stage))
    return arc


KMS = {"x86_64": 14823424, "aarch64": 5570560,
       "riscv64": 4345856}
RISCV_HEAD_SPAN = 0x2000


def synth_kernel(arch):
    """A kernel component whose header declares the pair's
    footprint under the architecture's image format."""
    k = bytearray(0x10000)
    if arch == "x86_64":
        k[0x1FE:0x200] = b"\x55\xaa"
        k[0x202:0x206] = b"HdrS"
        struct.pack_into("<I", k, 0x260, KMS[arch])
    elif arch == "aarch64":
        struct.pack_into("<Q", k, 0x10, KMS[arch])
        k[0x38:0x3C] = b"ARM\x64"
    else:  # riscv64: image_size measures from _start
        struct.pack_into("<Q", k, 0x10,
                         KMS[arch] + RISCV_HEAD_SPAN)
    return bytes(k)


def synth_image(arch, boot_data=8192):
    """A TSVI container: header page, then 4096-aligned
    kernel / initrd / boot data components."""
    kernel = synth_kernel(arch)
    initrd = b"i" * 5000

    def align(n):
        return (n + 4095) & ~4095

    koff = 4096
    ioff = koff + align(len(kernel))
    doff = ioff + align(len(initrd))
    img = bytearray(doff + align(boot_data))
    struct.pack_into("<IIQQQQQQ", img, 0,
                     tools_package.TSVI_MAGIC, 1, koff,
                     len(kernel), ioff, len(initrd), doff,
                     boot_data)
    img[koff:koff + len(kernel)] = kernel
    img[ioff:ioff + len(initrd)] = initrd
    return bytes(img)


def synth_plan(arch, kms=None):
    if kms is None:
        kms = KMS[arch]
    return struct.pack(
        "<II12Q7I4x5Q",
        tools_package.PEER_PLAN_MAGIC,
        tools_package.PEER_PLAN_VERSION,
        0x100000, 0x40000000, 0x45000000, 0x43F00000,
        0x200000, 0x20000000, 0x20200000, 0x10000,
        0x21000000, 0x8000000, 0x200000,
        1, 1, 14, 3, 11, 243, 244, 0,
        0x40000000, 0x10000000, 0x100000, 0xFF00000,
        kms)


def peer_files():
    files = {}
    for arch, _s, _i, _p, pkg_img, pkg_plan in \
            tools_package.PEER_ARCHES:
        files[pkg_img] = synth_image(arch)
        files[pkg_plan] = synth_plan(arch)
    return files


def peer_records(stage):
    """The pairing records for a staged tree, produced the
    way the build produces them: check_peer_pair over the
    staged bytes, then the package paths."""
    records = []
    for arch, _s, _i, _p, pkg_img, pkg_plan in \
            tools_package.PEER_ARCHES:
        with open(os.path.join(stage, pkg_img), "rb") as f:
            image = f.read()
        with open(os.path.join(stage, pkg_plan), "rb") as f:
            plan = f.read()
        rec, problem = tools_package.check_peer_pair(
            arch, image, plan)
        assert problem is None, (arch, problem)
        rec["image"] = pkg_img
        rec["plan"] = pkg_plan
        records.append(rec)
    return records


def build_archive_peers(stage, out, records):
    tools_package.write_manifest(stage, VERSION, records)
    arc = os.path.join(out, "tinyc-tools-%s.tar.gz" % VERSION)
    write_archive(arc, tools_package.stage_entries(stage))
    return arc


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        h.update(f.read())
    return h.hexdigest()


def verify_cli(path):
    return subprocess.run([sys.executable, TOOLS_PACKAGE,
                           "verify", path],
                          capture_output=True, text=True)


class ToolsPackageTest(unittest.TestCase):
    def setUp(self):
        self.td = tempfile.TemporaryDirectory(
            prefix="tinyc-tools-test-")
        self.addCleanup(self.td.cleanup)
        self.stage = os.path.join(self.td.name, "pkg")
        os.makedirs(self.stage)
        stage_tree(self.stage, FILES)

    def test_deterministic_and_verifies(self):
        a = build_archive(self.stage, self.td.name)
        # A second, independently staged copy of the same tree
        # must produce the identical archive bytes.
        stage2 = os.path.join(self.td.name, "pkg2")
        os.makedirs(stage2)
        stage_tree(stage2, FILES)
        out2 = os.path.join(self.td.name, "out2")
        os.makedirs(out2)
        b = build_archive(stage2, out2)
        self.assertEqual(sha256(a), sha256(b))
        r = verify_cli(a)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("tools package verified", r.stdout)

    def test_tampered_member_named(self):
        arc = build_archive(self.stage, self.td.name)
        victim = os.path.join(
            self.stage, "lib/x86_64-linux-gnu/libtinycdeploy.a")
        with open(victim, "r+b") as f:
            f.seek(20)
            byte = f.read(1)
            f.seek(20)
            f.write(bytes([byte[0] ^ 0xFF]))
        arc2 = os.path.join(self.td.name, "tampered.tar.gz")
        write_archive(arc2, tools_package.stage_entries(self.stage))
        r = verify_cli(arc2)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("lib/x86_64-linux-gnu/libtinycdeploy.a",
                      r.stderr)
        self.assertIn("sha256 mismatch", r.stderr)

    def test_missing_member_named(self):
        arc = build_archive(self.stage, self.td.name)
        os.unlink(os.path.join(self.stage, "src/sevramfs.c"))
        arc2 = os.path.join(self.td.name, "missing.tar.gz")
        write_archive(arc2, tools_package.stage_entries(self.stage))
        r = verify_cli(arc2)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("src/sevramfs.c", r.stderr)
        self.assertIn("missing from the package", r.stderr)

    def test_unlisted_member_named(self):
        arc = build_archive(self.stage, self.td.name)
        extra = os.path.join(self.stage, "include/stray.h")
        with open(extra, "wb") as f:
            f.write(b"/* not in the manifest */\n")
        arc2 = os.path.join(self.td.name, "unlisted.tar.gz")
        write_archive(arc2, tools_package.stage_entries(self.stage))
        r = verify_cli(arc2)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("include/stray.h", r.stderr)
        self.assertIn("not in the manifest", r.stderr)


class PeerPairTest(unittest.TestCase):
    def setUp(self):
        self.td = tempfile.TemporaryDirectory(
            prefix="tinyc-tools-peer-test-")
        self.addCleanup(self.td.cleanup)
        self.stage = os.path.join(self.td.name, "pkg")
        os.makedirs(self.stage)
        files = dict(FILES)
        files.update(peer_files())
        stage_tree(self.stage, files)

    def test_pairs_verify_and_deterministic(self):
        records = peer_records(self.stage)
        a = build_archive_peers(self.stage, self.td.name,
                                records)
        stage2 = os.path.join(self.td.name, "pkg2")
        os.makedirs(stage2)
        files = dict(FILES)
        files.update(peer_files())
        stage_tree(stage2, files)
        out2 = os.path.join(self.td.name, "out2")
        os.makedirs(out2)
        b = build_archive_peers(stage2, out2,
                                peer_records(stage2))
        self.assertEqual(sha256(a), sha256(b))
        r = verify_cli(a)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("tools package verified", r.stdout)

    def test_swapped_plan_named_by_pairing(self):
        # A plan from a different build of the same
        # architecture: every file hash in the manifest is
        # honest (the manifest is written over the staged
        # tree), so only the pairing check can name it.
        victim = os.path.join(
            self.stage, "assets/peerplan-x86_64.bin")
        with open(victim, "wb") as f:
            f.write(synth_plan("x86_64",
                               kms=KMS["x86_64"] + 4096))
        arc = build_archive_peers(
            self.stage, self.td.name,
            _records_allowing(self.stage, "x86_64"))
        r = verify_cli(arc)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("peer pair x86_64", r.stderr)
        self.assertIn("does not belong to this image",
                      r.stderr)

    def test_nested_shaped_image_named(self):
        # The nested seat's image shape in a peer slot: the
        # boot data component is empty.  The manifest is
        # again honest; the pairing check names the shape.
        victim = os.path.join(
            self.stage,
            "assets/service-aarch64-peer-none.img")
        with open(victim, "wb") as f:
            f.write(synth_image("aarch64", boot_data=0))
        arc = build_archive_peers(
            self.stage, self.td.name,
            _records_allowing(self.stage, "aarch64"))
        r = verify_cli(arc)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("peer pair aarch64", r.stderr)
        self.assertIn("boot data component is empty",
                      r.stderr)


def _records_allowing(stage, skip_arch):
    """Pairing records for a tree one of whose pairs does
    not check: the record carries the plan's own declared
    footprint (the manifest's registration), so verify's
    pairing check is what judges the pair."""
    records = []
    for arch, _s, _i, _p, pkg_img, pkg_plan in \
            tools_package.PEER_ARCHES:
        with open(os.path.join(stage, pkg_img), "rb") as f:
            image = f.read()
        with open(os.path.join(stage, pkg_plan), "rb") as f:
            plan = f.read()
        if arch == skip_arch:
            parsed = tools_package.parse_peer_plan(plan)
            records.append({
                "arch": arch, "image": pkg_img,
                "plan": pkg_plan,
                "kernel_mem_size":
                    parsed["kernel_mem_size"]})
        else:
            rec, problem = tools_package.check_peer_pair(
                arch, image, plan)
            assert problem is None, (arch, problem)
            rec["image"] = pkg_img
            rec["plan"] = pkg_plan
            records.append(rec)
    return records


if __name__ == "__main__":
    unittest.main(verbosity=2)
