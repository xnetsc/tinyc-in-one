#!/usr/bin/env python3
"""Build and verify the standalone tools package (round 232).

The repository's tool libraries - the deployment surface
(tools/deploy.c + tools/tinycdeploy.h), the ELF closure manifest
surface (tools/elfman.c + tools/tinycelfman.h) and the detection
chain's ramfs manifest tool (tools/sevramfs.c) - ship as one
standalone package, next to the five ecosystem packages and not
inside any of them:

    tinyc-tools-<version>.tar.gz
      include/   the libraries' public headers, plus the two
                 freestanding support headers the implementations
                 and consumers include (tinycsha384.h,
                 tinycsnp-ld.h)
      lib/<target>/libtinycdeploy.a, libtinycelfman.a
                 one prebuilt archive per library per target,
                 compiled once with that target's own shipped
                 compiler and header set (the single-source rule:
                 every consumer of the package gets the same bytes)
      src/       sevramfs.c and its two implementation sources,
                 in the form the tool has always shipped: source,
                 compiled by the package's own compiler at use
                 time (the sev-boot shape), never a prebuilt host
                 binary
      assets/    BOOTX64.EFI / BOOTAA64.EFI, the UEFI stubs
                 tinyc_deploy_build_image's SRC_STUB consumes,
                 built here from the in-tree stub sources
                 (tests/tinycplat/stubs/) - never downloaded
      assets/service-<arch>-peer-none.img +
      assets/peerplan-<arch>.bin
                 the peer seat's service image and its
                 partition plan, one pair per none
                 architecture (x86_64, aarch64, riscv64),
                 built by the repository's own peer image
                 scripts (service-image/build-peer-image*.sh)
                 in one run of this build, so each plan is
                 the plan its image's build packed.  The
                 nested seat's service images are a separate
                 component and are not in this package.
      tools-manifest.json
                 every file in the package with its sha256; a
                 consumer whose copy disagrees does not use it
                 (the component manifest discipline).  The
                 manifest also carries a peer_pairs section:
                 per architecture, the image and plan paths
                 and the kernel footprint the plan declares.
                 verify re-derives the footprint from the
                 image's own kernel header and names a pair
                 whose plan does not belong to its image.

The peer image builds need the service-image kernel
source (Linux 6.6.58).  Resolution order for the tree:
--svc-kernel, $LINUX_SRC, <repo>/svc-kernel/linux-6.6.58
(the release workflow's layout: its service-image step
extracts the tarball there, earlier in the same job),
~/workspace/envs/linux-svc/linux-6.6.58 (the local
layout, and the build scripts' own default).  No tree
in any of those places is a named failure, never a
package without the peer assets.

Target coverage is measured, not assumed. deploy.c's only libc
dependency is <string.h> (memcpy/memset/memcmp); it builds for
every target, the flat (*-none) ones included - there the flat
header set carries no <string.h>, so the declarations come from
the same vendor-glibc header tree build.sh's flatlib build uses,
and the object's undefined symbols are checked to be exactly the
three string functions the flat archives provide. elfman.c needs
a hosted stdio/stdlib surface; it builds for the eight hosted
targets and wasm32-wasi. For the flat targets it is built only
when a probe consumer links closed against the flat archives
(libtinycplat.a + libtcc1.a) - the flatlib closure standard; a
target where the probe does not close is reported by name in the
build output and carries no libtinycelfman.a.

Subcommands:
  build   --repo DIR --dists DIR --out DIR --version V
          [--wasm32-tcc PATH] [--clang PATH] [--lld-link PATH]
          [--svc-kernel DIR]
  verify  PATH   a tinyc-tools-*.tar.gz (or a directory holding
          exactly one): every packaged file's bytes must match
          tools-manifest.json, the manifest must name every
          file in the archive, and every peer pair the
          manifest registers must check against its image.
"""

import argparse
import json
import os
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from components import _content_mode, sha256_file, write_archive  # noqa: E402

HOSTED_TARGETS = [
    "x86_64-linux-gnu",
    "aarch64-linux-gnu",
    "riscv64-linux-gnu",
    "x86_64-w64-mingw32",
    "aarch64-linux-android",
    "x86_64-linux-android",
    "arm64-apple-darwin",
    "x86_64-apple-darwin",
]
WASM_TARGET = "wasm32-wasi"
FLAT_TARGETS = ["x86_64-none", "aarch64-none", "riscv64-none"]
ALL_TARGETS = HOSTED_TARGETS + [WASM_TARGET] + FLAT_TARGETS

# arch of each flat target -> the gnu triplet whose vendor-glibc
# headers supply the declarations the flat header set lacks
FLAT_GNU = {
    "x86_64-none": "x86_64-linux-gnu",
    "aarch64-none": "aarch64-linux-gnu",
    "riscv64-none": "riscv64-linux-gnu",
}

PUBLIC_HEADERS = [
    ("tools/tinycdeploy.h", "include/tinycdeploy.h"),
    ("tools/tinycelfman.h", "include/tinycelfman.h"),
    ("freestanding-include/tinycsha384.h", "include/tinycsha384.h"),
    ("freestanding-include/tinycsnp-ld.h", "include/tinycsnp-ld.h"),
]
TOOL_SOURCES = [
    ("tools/sevramfs.c", "src/sevramfs.c"),
    ("vendor-tinycc/lib/tinycsha384.c", "src/tinycsha384.c"),
    ("vendor-tinycc/lib/tinycsnp-ld.c", "src/tinycsnp-ld.c"),
]

# The peer seat's deployable pair, per none architecture:
# the build script (under service-image/), the file names
# it leaves in SVC_OUT, and the names the files carry in
# the package.  The aarch64 script is the seat's first and
# names its plan without the architecture suffix; the
# package names every plan for its architecture, the same
# shape as the image names.
PEER_ARCHES = [
    # arch, script, svc_out image, svc_out plan,
    # package image, package plan
    ("x86_64", "build-peer-image-x86_64.sh",
     "service-x86_64-peer-none.img", "peerplan-x86_64.bin",
     "assets/service-x86_64-peer-none.img",
     "assets/peerplan-x86_64.bin"),
    ("aarch64", "build-peer-image.sh",
     "service-aarch64-peer-none.img", "peerplan.bin",
     "assets/service-aarch64-peer-none.img",
     "assets/peerplan-aarch64.bin"),
    ("riscv64", "build-peer-image-riscv64.sh",
     "service-riscv64-peer-none.img", "peerplan-riscv64.bin",
     "assets/service-riscv64-peer-none.img",
     "assets/peerplan-riscv64.bin"),
]

PEER_PLAN_MAGIC = 0x31505054   # "TPP1", tinycsvc-peer.h
PEER_PLAN_VERSION = 2
PEER_PLAN_SIZE = 176
TSVI_MAGIC = 0x49565354        # "TSVI", the image header


def stage_entries(stage):
    """(arcname, source, mode) for every file under the staging
    tree, the manifest included. Modes come from file content
    (components._content_mode), never from the staging tree's
    permission bits, so the archive is a pure function of the
    bytes it carries."""
    entries = []
    for root, _dirs, names in os.walk(stage):
        for n in names:
            p = os.path.join(root, n)
            rel = os.path.relpath(p, stage).replace(os.sep, "/")
            entries.append((rel, p, _content_mode(p)))
    return entries


def write_manifest(stage, version, peer_pairs=None):
    """Write tools-manifest.json into the staging tree: every
    file except the manifest itself, with its sha256 and size.
    peer_pairs, when given, is the list of pairing records
    check_peer_pair produced for the staged peer assets; it
    is carried verbatim as the manifest's peer_pairs section
    so verify can re-run the same checks on the packaged
    bytes."""
    files = []
    for root, _dirs, names in os.walk(stage):
        for n in names:
            p = os.path.join(root, n)
            rel = os.path.relpath(p, stage).replace(os.sep, "/")
            if rel == "tools-manifest.json":
                continue
            files.append({"path": rel,
                          "sha256": sha256_file(p),
                          "size": os.path.getsize(p)})
    files.sort(key=lambda e: e["path"])
    manifest = {"name": "tinyc-tools", "version": version,
                "files": files}
    if peer_pairs is not None:
        manifest["peer_pairs"] = peer_pairs
    with open(os.path.join(stage, "tools-manifest.json"), "w") as f:
        json.dump(manifest, f, indent=1, sort_keys=True)
        f.write("\n")
    return manifest


def parse_peer_plan(data):
    """The fields of a partition plan the pairing check
    reads.  The layout is tinycsvc-peer.h's struct
    tinycsvc_peer_plan, packed by every peer build script
    with the one format "<II12Q7I4x5Q": magic, version,
    twelve u64 (the partition addresses and sizes), seven
    u32 (cpu masks and doorbells), padding, five u64 (the
    two memory partitions, then the kernel footprint the
    build measured from its own kernel)."""
    if len(data) != PEER_PLAN_SIZE:
        return None
    magic, version = struct.unpack_from("<II", data, 0)
    kms, = struct.unpack_from("<Q", data, PEER_PLAN_SIZE - 8)
    return {"magic": magic, "version": version,
            "kernel_mem_size": kms}


def peer_image_kernel(data):
    """The kernel component of a TSVI service image and the
    size of its third component (the boot data the stub
    places for the peer kernel; the nested seat's image
    carries none, which is the fact that makes it unusable
    in this seat)."""
    if len(data) < 4096:
        return None
    magic, _ver, koff, ksz, _ioff, _isz, _doff, dsz = \
        struct.unpack_from("<IIQQQQQQ", data, 0)
    if magic != TSVI_MAGIC or koff + ksz > len(data):
        return None
    return {"kernel": data[koff:koff + ksz], "boot_data": dsz}


def kernel_header_footprint(arch, kernel):
    """The runtime footprint the kernel component's own
    header declares, by the architecture's image format:
    the x86_64 bzImage's init_size (setup header, offset
    0x260 - the span the boot protocol's decompressor
    needs from the load address); the aarch64 Image's
    image_size (offset 0x10 - _end - _text, and on arm64
    _start is _text).  riscv64's Image header also carries
    image_size at 0x10, but there it measures _end -
    _start: the plan measures _end - _text, and _text
    follows the head section at a page boundary, so the
    two differ by the image's head span - a small whole
    number of pages, returned here as the gap for the
    caller to judge."""
    if arch == "x86_64":
        if len(kernel) < 0x264 or \
                kernel[0x1FE:0x200] != b"\x55\xaa" or \
                kernel[0x202:0x206] != b"HdrS":
            return None
        return struct.unpack_from("<I", kernel, 0x260)[0]
    if len(kernel) < 0x18:
        return None
    return struct.unpack_from("<Q", kernel, 0x10)[0]


def check_peer_pair(arch, image, plan):
    """Judge one staged pair.  Returns (record, None) when
    the plan belongs to the image, (None, problem)
    otherwise.  The plan is a function of the build's
    partition constants - the same for every build of an
    architecture - and one measured value, the kernel
    footprint; a plan staged from a different build than
    its image is exactly the pair whose footprint
    disagrees with the image's own kernel header, which
    is what is checked here (the per-file hashes in the
    manifest cannot see it: they are written over
    whatever was staged)."""
    p = parse_peer_plan(plan)
    if p is None:
        return None, "plan is %d bytes, expected %d" \
            % (len(plan), PEER_PLAN_SIZE)
    if p["magic"] != PEER_PLAN_MAGIC or \
            p["version"] != PEER_PLAN_VERSION:
        return None, "plan magic/version is %#x/%d, expected " \
            "%#x/%d" % (p["magic"], p["version"],
                        PEER_PLAN_MAGIC, PEER_PLAN_VERSION)
    img = peer_image_kernel(image)
    if img is None:
        return None, "image carries no TSVI header"
    if img["boot_data"] == 0:
        return None, "image boot data component is empty: " \
            "not a peer image (the stub refuses it at " \
            "partition time)"
    hdr = kernel_header_footprint(arch, img["kernel"])
    if hdr is None:
        return None, "kernel component carries no %s header" \
            % arch
    kms = p["kernel_mem_size"]
    if arch == "riscv64":
        gap = hdr - kms
        if gap <= 0 or gap % 4096 or gap > 0x10000:
            return None, "plan kernel footprint %d does not " \
                "belong to this image: the header declares " \
                "%d (_end - _start), the plan %d (_end - " \
                "_text), and their difference %d is not the " \
                "image's head span" % (kms, hdr, kms, gap)
    elif hdr != kms:
        return None, "plan kernel footprint %d does not " \
            "belong to this image: its kernel header " \
            "declares %d" % (kms, hdr)
    return {"arch": arch, "kernel_mem_size": kms}, None


# The flat elfman probe consumer: a user-shaped program
# against the surface's real callback API (the shape
# tests/elfman's usergen.c uses), stdio callbacks over the
# flat binding. It is only ever linked, never run: the link
# closing against libtinycplat.a + libtcc1.a is the flatlib
# closure standard the probe exists to measure.
PROBE_C = r'''
#include "tinycelfman.h"
#include <stdio.h>
#include <string.h>

static int f_size(void *ctx, const char *path, uint64_t *out)
{
    FILE *f;
    long n;
    (void)ctx;
    f = fopen(path, "rb");
    if (!f) return 1;
    if (fseek(f, 0, SEEK_END)) { fclose(f); return 1; }
    n = ftell(f);
    fclose(f);
    if (n < 0) return 1;
    *out = (uint64_t)n;
    return 0;
}

static int f_read(void *ctx, const char *path, uint64_t off,
                  void *buf, size_t n)
{
    FILE *f;
    size_t got;
    (void)ctx;
    f = fopen(path, "rb");
    if (!f) return 1;
    if (fseek(f, (long)off, SEEK_SET)) { fclose(f); return 1; }
    got = fread(buf, 1, n, f);
    fclose(f);
    return got == n ? 0 : 1;
}

static int f_link(void *ctx, const char *path, char *buf,
                  size_t cap, size_t *len_out)
{
    (void)ctx; (void)path; (void)buf; (void)cap; (void)len_out;
    return 1; /* not a symlink */
}

static int f_emit(void *ctx, const char *text, size_t n)
{
    (void)ctx;
    return fwrite(text, 1, n, stdout) == n ? 0 : 1;
}

int main(void)
{
    struct tinyc_elfman_io io;
    struct tinyc_elfman_options o;
    const char *roots[] = { "/x" };
    char err[256];
    memset(&io, 0, sizeof io);
    io.file_size = f_size;
    io.file_read = f_read;
    io.file_link = f_link;
    io.emit = f_emit;
    tinyc_elfman_options_defaults(&o);
    (void)tinyc_elfman_manifest(&io, &o, roots, 1,
                                err, sizeof err);
    return 0;
}
'''


def run(cmd, what):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit("tools package: %s failed:\n  %s\n%s"
                 % (what, " ".join(cmd), (r.stdout + r.stderr)[:4000]))
    return r


def compile_obj(tc, src, obj, incs, extra=(), what=""):
    cmd = [tc, "-c", src, "-o", obj] + list(extra)
    for i in incs:
        cmd += ["-I", i]
    run(cmd, what or ("compile " + os.path.basename(src)))


def make_archive(tc, arc, objs, what):
    if os.path.exists(arc):
        os.unlink(arc)
    run([tc, "-ar", "rcs", arc] + objs, what)


def undefined_syms(nm, obj):
    r = run([nm, "-u", obj], "nm " + obj)
    return sorted(s.split()[-1] for s in r.stdout.splitlines() if s.strip())


def defined_syms(nm, path):
    """Every symbol a file or archive defines (any binding;
    undefined lines carry no address and are skipped)."""
    r = run([nm, path], "nm " + path)
    out = set()
    for line in r.stdout.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1] != "U":
            out.add(parts[2])
        elif len(parts) == 2 and parts[0] != "U":
            out.add(parts[1])
    return out


def build_uefi_stub(repo, clang, lld, arch, out_path, work):
    """The tests/deploy recipe: freestanding PE/COFF via clang's
    MSVC target and lld-link, from the in-tree stub sources."""
    stub = os.path.join(repo, "tests/tinycplat/stubs/uefi-stub.c")
    tramp = os.path.join(repo, "tests/tinycplat/stubs",
                         "uefi-trampoline-%s.S" % arch)
    stub_o = os.path.join(work, "uefi-stub-%s.o" % arch)
    tramp_o = os.path.join(work, "uefi-tramp-%s.o" % arch)
    cc = [clang, "--target=%s-windows-msvc" % arch,
          "-ffreestanding", "-fno-stack-protector", "-fno-builtin",
          "-nostdlib", "-O2"]
    run(cc + ["-c", stub, "-o", stub_o], "uefi stub %s" % arch)
    run(cc + ["-c", tramp, "-o", tramp_o], "uefi trampoline %s" % arch)
    # /Brepro: the package is byte-reproducible; the COFF
    # timestamp field is the one input that would break it.
    run([lld, "/Brepro", "/subsystem:efi_application",
         "/entry:efi_main",
         "/out:" + out_path, stub_o, tramp_o], "uefi link %s" % arch)


def resolve_svc_kernel(args, repo):
    """The service-image kernel tree, by the resolution
    order the module docstring states.  Returns the first
    candidate that is a kernel tree, or None."""
    cands = []
    if args.svc_kernel:
        cands.append(args.svc_kernel)
    if os.environ.get("LINUX_SRC"):
        cands.append(os.environ["LINUX_SRC"])
    cands.append(os.path.join(repo, "svc-kernel",
                              "linux-6.6.58"))
    cands.append(os.path.expanduser(
        "~/workspace/envs/linux-svc/linux-6.6.58"))
    for c in cands:
        if c and os.path.isfile(os.path.join(c, "Makefile")) \
                and os.path.isdir(os.path.join(c, "arch")):
            return os.path.abspath(c)
    return None


def provision_aarch64_toolchain():
    """build-peer-image.sh names its cross toolchain by an
    absolute path under ~/workspace/envs - the local
    layout, with no override (its nested sibling
    build-image.sh takes CROSS/UCC from the environment;
    the peer script does not).  Where that toolchain is
    absent but the system aarch64 cross compiler is
    installed - the release workflow's layout, where the
    same substitution reaches the nested image through
    stage-images.sh's SVCIMG_AARCH64_CROSS - lay down a
    link farm at the path the script reads: one link per
    tool, each pointing at the system tool of the same
    role.  An existing toolchain is never touched, and
    nothing is written when neither toolchain exists.
    Returns "present", the list of links made, or None."""
    bindir = os.path.expanduser(
        "~/workspace/envs/arm-gnu-toolchain/bin")
    if os.access(os.path.join(bindir, "aarch64-none-elf-gcc"),
                 os.X_OK):
        return "present"
    if not shutil.which("aarch64-linux-gnu-gcc"):
        return None
    tools = ["gcc", "g++", "cpp", "ld", "ld.bfd", "as", "ar",
             "nm", "objcopy", "objdump", "strip", "readelf",
             "size", "addr2line", "ranlib", "strings",
             "c++filt", "elfedit"]
    os.makedirs(bindir, exist_ok=True)
    made = []
    for t in tools:
        src = shutil.which("aarch64-linux-gnu-" + t)
        dst = os.path.join(bindir, "aarch64-none-elf-" + t)
        if src and not os.path.exists(dst):
            os.symlink(src, dst)
            made.append(t)
    return made


def build_peer_assets(repo, stage, work, args):
    """Build the three peer pairs with the repository's
    own peer image scripts and stage them under assets/.
    One invocation, one SVC_OUT scratch directory for all
    three scripts, so the images and plans the package
    carries are one batch; the pairing check then runs
    over the staged bytes before the manifest is written.
    Returns the manifest's peer_pairs records."""
    kernel = resolve_svc_kernel(args, repo)
    if kernel is None:
        sys.exit("tools package: no service-image kernel "
                 "tree found (looked for --svc-kernel, "
                 "$LINUX_SRC, <repo>/svc-kernel/linux-6.6.58, "
                 "~/workspace/envs/linux-svc/linux-6.6.58): "
                 "the peer image builds cannot run without "
                 "the Linux 6.6.58 source")
    farm = provision_aarch64_toolchain()
    if farm is None:
        sys.exit("tools package: the aarch64 peer build's "
                 "toolchain is absent: neither "
                 "~/workspace/envs/arm-gnu-toolchain nor a "
                 "system aarch64-linux-gnu- compiler was "
                 "found")
    if farm != "present":
        print("peer assets: aarch64 toolchain link farm "
              "provisioned (%d links to the system cross "
              "compiler)" % len(farm))
    svc_out = os.path.join(work, "svc-out")
    os.makedirs(svc_out, exist_ok=True)
    env = dict(os.environ)
    env["LINUX_SRC"] = kernel
    env["SVC_OUT"] = svc_out
    pairs = []
    for arch, script, img_name, plan_name, pkg_img, \
            pkg_plan in PEER_ARCHES:
        r = subprocess.run(
            ["bash", os.path.join(repo, "service-image",
                                  script)],
            env=env, capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit("tools package: peer image build %s "
                     "failed:\n%s"
                     % (script, (r.stdout + r.stderr)[-4000:]))
        img_src = os.path.join(svc_out, img_name)
        plan_src = os.path.join(svc_out, plan_name)
        for src in (img_src, plan_src):
            if not os.path.isfile(src):
                sys.exit("tools package: %s did not produce "
                         "%s" % (script, src))
        for src, dst in ((img_src, pkg_img),
                         (plan_src, pkg_plan)):
            d = os.path.join(stage, dst)
            os.makedirs(os.path.dirname(d), exist_ok=True)
            with open(src, "rb") as f:
                data = f.read()
            with open(d, "wb") as f:
                f.write(data)
        with open(img_src, "rb") as f:
            image = f.read()
        with open(plan_src, "rb") as f:
            plan = f.read()
        rec, problem = check_peer_pair(arch, image, plan)
        if problem:
            sys.exit("tools package: peer pair %s: %s"
                     % (arch, problem))
        rec["image"] = pkg_img
        rec["plan"] = pkg_plan
        pairs.append(rec)
        print("  peer %-8s image %d bytes, plan %d bytes, "
              "kernel footprint %d"
              % (arch, len(image), len(plan),
                 rec["kernel_mem_size"]))
    return pairs


def build(args):
    repo = os.path.abspath(args.repo)
    dists = os.path.abspath(args.dists)
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)

    wasm32_tcc = args.wasm32_tcc or os.path.join(
        repo, "wasm-backend", "build-src", "wasm32-tcc")
    if not os.path.isfile(wasm32_tcc):
        sys.exit("tools package: wasm32 compiler not found: %s "
                 "(build the wasm backend first: wasm-backend/build.sh)"
                 % wasm32_tcc)

    with tempfile.TemporaryDirectory(prefix="tinyc-tools-") as td:
        stage = os.path.join(td, "pkg")
        work = os.path.join(td, "work")
        os.makedirs(stage)
        os.makedirs(work)

        for src, dst in PUBLIC_HEADERS + TOOL_SOURCES:
            d = os.path.join(stage, dst)
            os.makedirs(os.path.dirname(d), exist_ok=True)
            with open(os.path.join(repo, src), "rb") as f:
                data = f.read()
            with open(d, "wb") as f:
                f.write(data)

        # The private header staging the tests/elfman shape uses:
        # only the support headers, so a hosted target's own libc
        # headers are never shadowed by the freestanding set.
        pinc = os.path.join(work, "inc")
        os.makedirs(pinc)
        for h in ("tinycsha384.h", "tinycsnp-ld.h"):
            with open(os.path.join(repo, "freestanding-include", h),
                      "rb") as f:
                data = f.read()
            with open(os.path.join(pinc, h), "wb") as f:
                f.write(data)

        deploy_src = os.path.join(repo, "tools", "deploy.c")
        elfman_src = os.path.join(repo, "tools", "elfman.c")
        sha_src = os.path.join(repo, "vendor-tinycc", "lib",
                               "tinycsha384.c")

        coverage = []  # (target, library, ok, note)

        def dist_tc(t):
            return os.path.join(dists, t, "bin", "tinyc")

        def dist_base(t):
            # -B names the directory holding include/ and
            # libtcc1.a directly; in a build dist that is
            # lib/tcc, not the dist root - and lib/tcc/win32
            # for the windows dist, whose runtime lives in
            # its win32 subdirectory.
            if t == "x86_64-w64-mingw32":
                return ["-B", os.path.join(dists, t, "lib",
                                           "tcc", "win32")]
            return ["-B", os.path.join(dists, t, "lib", "tcc")]

        def build_pair(t, tc, incs, extra, elfman):
            libdir = os.path.join(stage, "lib", t)
            os.makedirs(libdir, exist_ok=True)
            w = os.path.join(work, t)
            os.makedirs(w, exist_ok=True)
            d_o = os.path.join(w, "deploy.o")
            compile_obj(tc, deploy_src, d_o, incs, extra,
                        "deploy %s" % t)
            make_archive(tc, os.path.join(libdir, "libtinycdeploy.a"),
                         [d_o], "archive deploy %s" % t)
            coverage.append((t, "deploy", True, ""))
            if elfman:
                e_o = os.path.join(w, "elfman.o")
                s_o = os.path.join(w, "tinycsha384.o")
                compile_obj(tc, elfman_src, e_o, incs, extra,
                            "elfman %s" % t)
                compile_obj(tc, sha_src, s_o, incs, extra,
                            "tinycsha384 %s" % t)
                make_archive(tc,
                             os.path.join(libdir, "libtinycelfman.a"),
                             [e_o, s_o], "archive elfman %s" % t)
                coverage.append((t, "elfman", True, ""))

        # Hosted targets: the target's own shipped compiler and
        # header set, plus the private support-header staging.
        for t in HOSTED_TARGETS:
            tc = dist_tc(t)
            if not os.path.isfile(tc):
                sys.exit("tools package: dist compiler missing: %s" % tc)
            build_pair(t, tc, [pinc], dist_base(t), elfman=True)

        # wasm32-wasi: the backend's own object compiler (the
        # shipped dual-form compiler emits single modules only);
        # the include shape is build-wasm-static's.
        wincs = [os.path.join(repo, "wasm-backend", "include"),
                 os.path.join(repo, "vendor-tinycc", "include"),
                 pinc]
        build_pair(WASM_TARGET, wasm32_tcc, wincs, ["-nostdlib"],
                   elfman=True)

        # Flat targets: deploy always; elfman only where a probe
        # consumer links closed against the flat archives.
        nm = args.nm
        for t in FLAT_TARGETS:
            tc = dist_tc(t)
            if not os.path.isfile(tc):
                sys.exit("tools package: dist compiler missing: %s" % tc)
            gnu_inc = os.path.join(repo, "vendor-glibc", FLAT_GNU[t],
                                   "include")
            # The borrowed glibc tree comes first: the
            # freestanding <stdint.h> must not shadow the
            # hosted library's own headers (with glibc
            # >= 2.36 the shadowing breaks <stdlib.h> - the
            # same rule cc-boot/build-boot.sh states for its
            # -iquote). The freestanding set still supplies
            # the names glibc has no reason to carry.
            incs = [gnu_inc,
                    os.path.join(repo, "freestanding-include"),
                    pinc]
            libdir = os.path.join(stage, "lib", t)
            os.makedirs(libdir, exist_ok=True)
            w = os.path.join(work, t)
            os.makedirs(w, exist_ok=True)
            d_o = os.path.join(w, "deploy.o")
            compile_obj(tc, deploy_src, d_o, incs, dist_base(t),
                        "deploy %s" % t)
            und = undefined_syms(nm, d_o)
            if und != ["memcmp", "memcpy", "memset"]:
                sys.exit("tools package: deploy %s: undefined symbols "
                         "%s, expected exactly memcmp/memcpy/memset"
                         % (t, und))
            make_archive(tc, os.path.join(libdir, "libtinycdeploy.a"),
                         [d_o], "archive deploy %s" % t)
            coverage.append((t, "deploy", True,
                             "undefined = memcmp/memcpy/memset only"))
            # elfman probe: compile, then link a probe consumer
            # against the flat archives; only a closed link ships.
            e_o = os.path.join(w, "elfman.o")
            s_o = os.path.join(w, "tinycsha384.o")
            probe_c = os.path.join(w, "probe.c")
            with open(probe_c, "w") as f:
                f.write(PROBE_C)
            try:
                compile_obj(tc, elfman_src, e_o, incs, dist_base(t),
                            "elfman %s" % t)
                compile_obj(tc, sha_src, s_o, incs, dist_base(t),
                            "tinycsha384 %s" % t)
                probe_arc = os.path.join(w, "libtinycelfman.a")
                make_archive(tc, probe_arc, [e_o, s_o],
                             "archive elfman %s" % t)
                probe_cmd = [tc, "-B",
                             os.path.join(dists, t, "lib", "tcc"),
                             "-I", os.path.join(repo, "tools")]
                for d in incs:
                    probe_cmd += ["-I", d]
                probe_cmd += [probe_c, probe_arc, "-o",
                              os.path.join(w, "probe")]
                r = subprocess.run(probe_cmd,
                                   capture_output=True, text=True)
                if r.returncode != 0:
                    raise RuntimeError((r.stdout + r.stderr)[:2000])
                with open(probe_arc, "rb") as f:
                    data = f.read()
                with open(os.path.join(libdir, "libtinycelfman.a"),
                          "wb") as f:
                    f.write(data)
                coverage.append((t, "elfman", True,
                                 "probe consumer links closed"))
            except SystemExit:
                raise
            except Exception as exc:  # named, not silent
                # The named gap: what the tool objects need
                # that the flat archives do not provide (the
                # probe link above is the authority; this set
                # difference states its content).
                gap = []
                try:
                    libdir_t = os.path.join(dists, t, "lib", "tcc")
                    provided = \
                        defined_syms(nm, os.path.join(
                            libdir_t, "libtinycplat.a")) | \
                        defined_syms(nm, os.path.join(
                            libdir_t, "libtcc1.a"))
                    own = defined_syms(nm, e_o) | \
                        defined_syms(nm, s_o)
                    need = set(undefined_syms(nm, e_o)) | \
                        set(undefined_syms(nm, s_o))
                    gap = sorted(need - provided - own)
                except SystemExit:
                    pass
                coverage.append((t, "elfman", False,
                                 "flat link does not close: the "
                                 "flat archives do not provide "
                                 + (", ".join(gap) if gap else
                                    str(exc).splitlines()[-1][:160]
                                    if str(exc) else
                                    "see build log")))

        # UEFI stub assets, from the in-tree stub sources.
        assets = os.path.join(stage, "assets")
        os.makedirs(assets, exist_ok=True)
        build_uefi_stub(repo, args.clang, args.lld_link, "x86_64",
                        os.path.join(assets, "BOOTX64.EFI"), work)
        build_uefi_stub(repo, args.clang, args.lld_link, "aarch64",
                        os.path.join(assets, "BOOTAA64.EFI"), work)

        # Peer seat assets: the peer service image and its
        # partition plan per architecture, built and
        # pairing-checked above (the check runs before the
        # manifest exists: a mismatched pair fails the
        # build, it is not packaged and named later).
        peer_pairs = build_peer_assets(repo, stage, work, args)

        # Manifest: every file except the manifest itself.
        write_manifest(stage, args.version, peer_pairs)

        arc_name = "tinyc-tools-%s.tar.gz" % args.version
        arc_path = os.path.join(out, arc_name)
        write_archive(arc_path, stage_entries(stage))
        print("built %s" % arc_path)
        for t, lib, ok, note in coverage:
            print("  %-24s %-7s %s %s"
                  % (t, lib, "ok" if ok else "NOT SHIPPED", note))
    return 0


def verify(path):
    if os.path.isdir(path):
        hits = [f for f in sorted(os.listdir(path))
                if f.startswith("tinyc-tools-")
                and f.endswith(".tar.gz")]
        if len(hits) != 1:
            sys.exit("tools package verify: %s holds %d tools "
                     "packages, expected exactly one"
                     % (path, len(hits)))
        path = os.path.join(path, hits[0])
    bad = []
    with tempfile.TemporaryDirectory(prefix="tinyc-tools-verify-") as td:
        with tarfile.open(path, "r:gz") as tf:
            tf.extractall(td)
        mpath = os.path.join(td, "tools-manifest.json")
        if not os.path.isfile(mpath):
            sys.exit("tools package verify: %s carries no "
                     "tools-manifest.json" % path)
        with open(mpath) as f:
            manifest = json.load(f)
        listed = {}
        for e in manifest.get("files", []):
            listed[e["path"]] = e
        # The peer pairs: each registered pair must be in
        # the package, and its plan must still belong to
        # its image under the same check the build ran.
        by_arch = {t[0]: t for t in PEER_ARCHES}
        for pair in manifest.get("peer_pairs", []):
            arch = pair.get("arch")
            if arch not in by_arch:
                bad.append("peer pair %r: not an architecture "
                           "this package ships" % (arch,))
                continue
            _a, _s, _i, _p, pkg_img, pkg_plan = by_arch[arch]
            if pair.get("image") != pkg_img or \
                    pair.get("plan") != pkg_plan:
                bad.append("peer pair %s: registered as %s + "
                           "%s, expected %s + %s"
                           % (arch, pair.get("image"),
                              pair.get("plan"), pkg_img,
                              pkg_plan))
                continue
            img_p = os.path.join(td, pkg_img)
            plan_p = os.path.join(td, pkg_plan)
            if not (os.path.isfile(img_p)
                    and os.path.isfile(plan_p)):
                continue  # the file checks above name it
            with open(img_p, "rb") as f:
                image = f.read()
            with open(plan_p, "rb") as f:
                plan = f.read()
            rec, problem = check_peer_pair(arch, image, plan)
            if problem:
                bad.append("peer pair %s: %s" % (arch, problem))
            elif rec["kernel_mem_size"] != \
                    pair.get("kernel_mem_size"):
                bad.append("peer pair %s: manifest records "
                           "kernel footprint %s, the plan "
                           "declares %d"
                           % (arch, pair.get("kernel_mem_size"),
                              rec["kernel_mem_size"]))
        seen = set()
        for root, _dirs, names in os.walk(td):
            for n in names:
                p = os.path.join(root, n)
                rel = os.path.relpath(p, td).replace(os.sep, "/")
                if rel == "tools-manifest.json":
                    continue
                seen.add(rel)
                e = listed.get(rel)
                if e is None:
                    bad.append("%s: not in the manifest" % rel)
                elif sha256_file(p) != e["sha256"]:
                    bad.append("%s: sha256 mismatch (manifest %s)"
                               % (rel, e["sha256"]))
                elif os.path.getsize(p) != e["size"]:
                    bad.append("%s: size mismatch" % rel)
        for rel in listed:
            if rel not in seen:
                bad.append("%s: in the manifest, missing from the "
                           "package" % rel)
    if bad:
        for b in bad:
            print("tools package verify: " + b, file=sys.stderr)
        return 1
    print("tools package verified: %s (%d files)"
          % (path, len(listed)))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build")
    b.add_argument("--repo", required=True)
    b.add_argument("--dists", required=True,
                   help="directory holding one built dist per target")
    b.add_argument("--out", required=True)
    b.add_argument("--version", required=True)
    b.add_argument("--wasm32-tcc")
    b.add_argument("--clang", default="clang")
    b.add_argument("--lld-link", default="lld-link")
    b.add_argument("--nm", default="nm")
    b.add_argument("--svc-kernel",
                   help="the service-image kernel tree (Linux "
                        "6.6.58) the peer image builds consume; "
                        "default: $LINUX_SRC, then the release "
                        "workflow's svc-kernel layout, then "
                        "~/workspace/envs/linux-svc")
    v = sub.add_parser("verify")
    v.add_argument("path")
    args = ap.parse_args()
    if args.cmd == "build":
        return build(args)
    return verify(args.path)


if __name__ == "__main__":
    sys.exit(main())
