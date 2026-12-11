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
      tools-manifest.json
                 every file in the package with its sha256; a
                 consumer whose copy disagrees does not use it
                 (the component manifest discipline)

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
  verify  PATH   a tinyc-tools-*.tar.gz (or a directory holding
          exactly one): every packaged file's bytes must match
          tools-manifest.json, and the manifest must name every
          file in the archive.
"""

import argparse
import json
import os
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


def write_manifest(stage, version):
    """Write tools-manifest.json into the staging tree: every
    file except the manifest itself, with its sha256 and size."""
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
    with open(os.path.join(stage, "tools-manifest.json"), "w") as f:
        json.dump(manifest, f, indent=1, sort_keys=True)
        f.write("\n")
    return manifest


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

        # Manifest: every file except the manifest itself.
        write_manifest(stage, args.version)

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
    v = sub.add_parser("verify")
    v.add_argument("path")
    args = ap.parse_args()
    if args.cmd == "build":
        return build(args)
    return verify(args.path)


if __name__ == "__main__":
    sys.exit(main())
