#!/usr/bin/env python3
"""Unit tests for packaging/components.py (round 212).

Builds a small synthetic full staged root (two hosts x three
targets, one of them a flat target carrying round 210's
lib/tcc/targets/<T>/sysroot/ duplicates) and checks:
  - component archives are deterministic (two builds, same sha256);
  - archive modes come from file content, not staged permission
    bits (round 226: the same sysroot staged with flipped bits
    must produce byte-identical archives);
  - the flat sysroot duplicates are excluded from sysroot archives
    while targets/<T>/libtcc.a itself is kept;
  - a base root carries only the native combinations' files, marks
    the rest "component", and its manifest verifies against the
    component directory;
  - verify reports a tampered archive by name;
  - the archives do not move when the interpreter's gzip
    default compression level moves (round 276: Python 3.15
    lowered the gzip default from 9 to 6, and write_archive
    left the level to the interpreter, so one host's archives
    silently changed bytes - same tar payload, different
    .tar.gz - and the release verify failed 15 of 27 items);
  - verify still names an archive whose staged content
    genuinely diverged from the manifest's build.

Run: python3 packaging/test_components.py
"""
import hashlib
import io
import json
import os
import subprocess
import sys
import tarfile
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
COMPONENTS = os.path.join(HERE, "components.py")
VERSION = "0.5.21"
HOSTS = ["x86_64-linux-gnu", "aarch64-linux-gnu"]
TARGETS = ["x86_64-linux-gnu", "aarch64-linux-gnu", "x86_64-none"]


def run(*argv):
    r = subprocess.run([sys.executable, COMPONENTS, *argv],
                       capture_output=True, text=True)
    if r.returncode != 0:
        raise AssertionError(f"components.py {argv} failed:\n"
                             f"{r.stdout}\n{r.stderr}")
    return r


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def elf(e_type):
    head = bytearray(18)
    head[0:4] = b"\x7fELF"
    head[5] = 1  # little-endian
    head[16:18] = e_type.to_bytes(2, "little")
    return bytes(head) + b"\n"


def make_full_root(root):
    combos = []
    for host in HOSTS:
        for target in TARGETS:
            write(os.path.join(root, "natives", host, "toolchain",
                               target, "tinyc"),
                  f"bin {host} x {target}\n".encode())
            combos.append({
                "host": host, "target": target,
                "binary": f"natives/{host}/toolchain/{target}/tinyc",
                "sysroot": f"sysroot/{target}",
                "isa": "x86_64", "status": "included",
                "libPath": f"sysroot/{target}/lib/tcc",
                "libtcc1": f"sysroot/{target}/lib/tcc/libtcc1.a",
            })
    for target in TARGETS:
        write(os.path.join(root, "sysroot", target, "manifest.json"),
              b"{}\n")
        write(os.path.join(root, "sysroot", target, "include", "stdio.h"),
              f"/* {target} stdio */\n".encode())
        write(os.path.join(root, "sysroot", target, "lib", "tcc",
                           "libtcc1.a"), f"libtcc1 {target}\n".encode())
        # Round 226 fixtures: an ELF shared object staged with
        # its +x bit (the locally-built-dist shape) and an ELF
        # relocatable object. Their archive modes must come from
        # the content, not from these staged bits.
        so = os.path.join(root, "sysroot", target, "lib", "tcc",
                          "libc.so")
        write(so, elf(3))  # ET_DYN
        os.chmod(so, 0o755)
        write(os.path.join(root, "sysroot", target, "lib", "tcc",
                           "crt1.o"), elf(1))  # ET_REL
    # Round 210 flat content inside the none target's sysroot.
    write(os.path.join(root, "sysroot", "x86_64-none", "lib", "tcc",
                       "targets", "aarch64-linux-gnu", "libtcc.a"),
          b"flat cross libtcc\n")
    write(os.path.join(root, "sysroot", "x86_64-none", "lib", "tcc",
                       "targets", "aarch64-linux-gnu", "sysroot",
                       "lib", "tcc", "libtcc1.a"),
          b"DUPLICATE - must not ship\n")
    write(os.path.join(root, "sysroot", "x86_64-none", "lib", "tcc",
                       "service-x86_64-peer-none.img"),
          b"peer service image\n")
    write(os.path.join(root, "sysroot", "x86_64-none", "lib", "tcc",
                       "peerplan-x86_64.bin"), b"peer plan\n")
    manifest = {"name": "tinyc", "layout": 1, "kernelVersion": "0.9.28",
                "hosts": HOSTS, "combinations": combos, "pending": []}
    write(os.path.join(root, "packaging-manifest.json"),
          (json.dumps(manifest, indent=2) + "\n").encode())


def archive_names(path):
    with tarfile.open(path) as tf:
        return [m.name for m in tf.getmembers() if m.isfile()]


class ComponentsTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="tinyc-components-")
        self.full = os.path.join(self.tmp, "full")
        make_full_root(self.full)

    def build(self, out):
        run("build", "--root", self.full, "--out", out,
            "--version", VERSION)
        with open(os.path.join(out, "components-index.json")) as f:
            return json.load(f)

    def test_deterministic_and_index(self):
        a = self.build(os.path.join(self.tmp, "c1"))
        b = self.build(os.path.join(self.tmp, "c2"))
        sha = lambda idx: {i["name"]: i["sha256"] for i in idx["items"]}
        self.assertEqual(sha(a), sha(b))
        self.assertEqual(len(a["items"]), len(TARGETS) + 6 + 1)
        kinds = {i["name"]: i["kind"] for i in a["items"]}
        self.assertEqual(kinds["sysroot-x86_64-none"], "sysroot")
        self.assertEqual(kinds["svcimg-x86_64-none"], "svcimg")
        self.assertEqual(
            kinds["comp-x86_64-linux-gnu-aarch64-linux-gnu"], "compiler")

    def test_mode_comes_from_content_not_staged_bits(self):
        a = self.build(os.path.join(self.tmp, "c1"))
        # Flip the staged permission bits round 226 showed
        # leaking into the archives: the ET_DYN .so loses +x
        # (the prefab-artifact staging shape, where every file
        # arrives 0644), a header and an ET_REL object gain it.
        # The archives must not move.
        for target in TARGETS:
            sr = os.path.join(self.full, "sysroot", target)
            os.chmod(os.path.join(sr, "lib", "tcc", "libc.so"),
                     0o644)
            os.chmod(os.path.join(sr, "include", "stdio.h"), 0o755)
            os.chmod(os.path.join(sr, "lib", "tcc", "crt1.o"),
                     0o755)
        b = self.build(os.path.join(self.tmp, "c2"))
        sha = lambda idx: {i["name"]: i["sha256"]
                           for i in idx["items"]}
        self.assertEqual(sha(a), sha(b))
        with tarfile.open(os.path.join(
                self.tmp, "c2",
                f"tinyc-sysroot-x86_64-linux-gnu-{VERSION}.tar.gz")) as tf:
            modes = {m.name: m.mode for m in tf.getmembers()
                     if m.isfile()}
        self.assertEqual(
            modes["sysroot/x86_64-linux-gnu/lib/tcc/libc.so"],
            0o755)
        self.assertEqual(
            modes["sysroot/x86_64-linux-gnu/lib/tcc/crt1.o"],
            0o644)
        self.assertEqual(
            modes["sysroot/x86_64-linux-gnu/include/stdio.h"],
            0o644)

    def test_flat_sysroot_duplicates_excluded(self):
        out = os.path.join(self.tmp, "c")
        self.build(out)
        names = archive_names(os.path.join(
            out, f"tinyc-sysroot-x86_64-none-{VERSION}.tar.gz"))
        self.assertIn("sysroot/x86_64-none/lib/tcc/targets/"
                      "aarch64-linux-gnu/libtcc.a", names)
        # Round 213: the service files are not in the sysroot
        # archive; round 236: the svcimg component's payload
        # is the peer pair, image and partition plan.
        self.assertNotIn("sysroot/x86_64-none/lib/tcc/"
                         "service-x86_64-peer-none.img", names)
        self.assertNotIn("sysroot/x86_64-none/lib/tcc/"
                         "peerplan-x86_64.bin", names)
        self.assertFalse(any("/targets/" in n and "/sysroot/" in n
                             for n in names), names)
        svc = archive_names(os.path.join(
            out, f"tinyc-svcimg-x86_64-none-{VERSION}.tar.gz"))
        self.assertEqual(svc, ["sysroot/x86_64-none/lib/tcc/"
                               "peerplan-x86_64.bin",
                               "sysroot/x86_64-none/lib/tcc/"
                               "service-x86_64-peer-none.img"])

    def test_svcimg_half_pair_is_a_named_failure(self):
        # The peer image and its partition plan are one
        # build's pair: exactly one of them staged is a
        # named build failure, never a one-file component.
        os.unlink(os.path.join(self.full, "sysroot", "x86_64-none",
                               "lib", "tcc", "peerplan-x86_64.bin"))
        out = os.path.join(self.tmp, "c")
        r = subprocess.run([sys.executable, COMPONENTS, "build",
                            "--root", self.full, "--out", out,
                            "--version", VERSION],
                           capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("peerplan-x86_64.bin", r.stderr)
        self.assertIn("half-formed", r.stderr)

    def test_base_root(self):
        out = os.path.join(self.tmp, "c")
        idx = self.build(out)
        base = os.path.join(self.tmp, "base")
        run("base", "--full", self.full, "--root", base,
            "--version", VERSION,
            "--index", os.path.join(out, "components-index.json"),
            "--base-url", "https://example.invalid/build-1")
        with open(os.path.join(base, "packaging-manifest.json")) as f:
            mf = json.load(f)
        status = {(c["host"], c["target"]): c["status"]
                  for c in mf["combinations"]}
        for h in HOSTS:
            self.assertEqual(status[(h, h)], "included")
            for t in TARGETS:
                if t != h:
                    self.assertEqual(status[(h, t)], "component")
        # Only native files are in the base root.
        self.assertTrue(os.path.exists(os.path.join(
            base, "natives", "x86_64-linux-gnu", "toolchain",
            "x86_64-linux-gnu", "tinyc")))
        self.assertFalse(os.path.exists(os.path.join(
            base, "natives", "x86_64-linux-gnu", "toolchain",
            "aarch64-linux-gnu")))
        self.assertTrue(os.path.isdir(os.path.join(
            base, "sysroot", "aarch64-linux-gnu")))
        self.assertFalse(os.path.exists(os.path.join(
            base, "sysroot", "x86_64-none")))
        comp = mf["components"]
        self.assertEqual(comp["baseUrl"], "https://example.invalid/build-1")
        self.assertEqual(comp["version"], VERSION)
        self.assertEqual(len(comp["items"]), len(idx["items"]))
        r = run("verify", "--manifest",
                os.path.join(base, "packaging-manifest.json"),
                "--dir", out)
        self.assertIn("all 10 component items match", r.stdout)

    # A stand-in for a Python whose gzip default compression
    # level differs from this interpreter's (round 276: 3.15
    # lowered it from 9 to 6). It patches the GzipFile default
    # to 6 - exactly the 3.15 change, same library code, other
    # default constant - and then runs components.py as __main__.
    GZIP_DEFAULT6_DRIVER = (
        "import gzip, runpy, sys\n"
        "_init = gzip.GzipFile.__init__\n"
        "def init(self, filename=None, mode=None, compresslevel=6,\n"
        "         fileobj=None, mtime=None):\n"
        "    _init(self, filename, mode, compresslevel, fileobj,\n"
        "          mtime)\n"
        "gzip.GzipFile.__init__ = init\n"
        "target = sys.argv[1]\n"
        "sys.argv = [target] + sys.argv[2:]\n"
        "runpy.run_path(target, run_name='__main__')\n")

    def build_with_gzip_default6(self, out):
        driver = os.path.join(self.tmp, "gzip_default6.py")
        with open(driver, "w") as f:
            f.write(self.GZIP_DEFAULT6_DRIVER)
        r = subprocess.run([sys.executable, driver, COMPONENTS,
                            "build", "--root", self.full, "--out", out,
                            "--version", VERSION],
                           capture_output=True, text=True)
        if r.returncode != 0:
            raise AssertionError(f"build under gzip-default-6 "
                                 f"failed:\n{r.stdout}\n{r.stderr}")
        with open(os.path.join(out, "components-index.json")) as f:
            return json.load(f)

    def test_archives_do_not_follow_gzip_default_level(self):
        a = self.build(os.path.join(self.tmp, "c1"))
        b = self.build_with_gzip_default6(os.path.join(self.tmp, "c2"))
        sha = lambda idx: {i["name"]: i["sha256"] for i in idx["items"]}
        self.assertEqual(sha(a), sha(b))

    def test_verify_names_content_divergence(self):
        out = os.path.join(self.tmp, "c")
        self.build(out)
        base = os.path.join(self.tmp, "base")
        run("base", "--full", self.full, "--root", base,
            "--version", VERSION,
            "--index", os.path.join(out, "components-index.json"))
        # Change one staged sysroot file's content and rebuild
        # the archives over the same output directory: the base
        # manifest still promises the old build's hash, so the
        # verify must name the rebuilt archive as a mismatch -
        # the release gate's whole job is catching a manifest
        # that does not describe the shipped bytes.
        write(os.path.join(self.full, "sysroot", "aarch64-linux-gnu",
                           "include", "stdio.h"),
              b"/* diverged content */\n")
        self.build(out)
        r = subprocess.run(
            [sys.executable, COMPONENTS, "verify", "--manifest",
             os.path.join(base, "packaging-manifest.json"),
             "--dir", out],
            capture_output=True, text=True)
        self.assertEqual(r.returncode, 1)
        self.assertIn("HASH MISMATCH", r.stdout)
        self.assertIn("tinyc-sysroot-aarch64-linux-gnu", r.stdout)

    def test_verify_names_tampered_archive(self):
        out = os.path.join(self.tmp, "c")
        self.build(out)
        base = os.path.join(self.tmp, "base")
        run("base", "--full", self.full, "--root", base,
            "--version", VERSION,
            "--index", os.path.join(out, "components-index.json"))
        victim = os.path.join(
            out, f"tinyc-sysroot-aarch64-linux-gnu-{VERSION}.tar.gz")
        with open(victim, "r+b") as f:
            f.seek(64)
            f.write(b"X")
        r = subprocess.run(
            [sys.executable, COMPONENTS, "verify", "--manifest",
             os.path.join(base, "packaging-manifest.json"), "--dir", out],
            capture_output=True, text=True)
        self.assertEqual(r.returncode, 1)
        self.assertIn("HASH MISMATCH", r.stdout)
        self.assertIn("tinyc-sysroot-aarch64-linux-gnu", r.stdout)


if __name__ == "__main__":
    unittest.main(verbosity=2)
