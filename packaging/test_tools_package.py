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

The real build (compiling the libraries for every target)
is exercised by the release workflow's tools-package step
and recorded in the round's CHECK; this suite pins the
packaging mechanics only.

Run: python3 packaging/test_tools_package.py
"""
import hashlib
import os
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


if __name__ == "__main__":
    unittest.main(verbosity=2)
