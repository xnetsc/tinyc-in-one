#!/usr/bin/env python3
"""Stage the unified (host x target) layout into tinyc/.

Round 212 shape: a base package carries only the combination
native to its host (host == target); every other combination is a
downloadable component, fetched on first use and verified against
the sha256 in the package's packaging-manifest.json. Bundling is
three stages (packaging/components.py does stages 2-3):
  1. stage_layout.py stages the full layout into .stage-full/;
  2. components.py build cuts it into component archives under
     components-out/ (compiler per combination, sysroot per
     target) plus components-index.json - the local component
     mirror CI uploads and the release job publishes;
  3. components.py base writes the base root into tinyc/: the
     native combination's binary and the native target's sysroot,
     the manifest rewritten ("component" for the rest, plus the
     components section with every archive's sha256).
The component base URL baked into the manifest comes from
$TINYC_PACK_BASE_URL (CI passes the build's own release URL);
without it components.py uses the canonical version-tag URL. At
runtime $TINYC_COMPONENT_BASE_URL overrides it (a deployment
setting for mirrors and CI, not a user step).

    tinyc/packaging-manifest.json
    tinyc/natives/<host>/toolchain/<host>/tinyc
    tinyc/sysroot/<host>/...

Usage: bundle_native.py [host-triple]   (default: the current host)
       bundle_native.py --merge-darwin  (stage both macOS hosts into
                                         one tinyc/ tree, for the
                                         universal2 wheel)
Run after ../../build.sh. Staging is done by ../../packaging/stage_layout.py.

The two macOS hosts share one wheel (pip platform tag universal2):
--merge-darwin stages both darwin hosts, each with its native
combination. The merged tree can only be assembled where both
darwin dists are present, so dists come from repeatable --dist,
TINYC_DIST_DIRS (space separated) or TINYC_DIST_DIR; with none
given, stage_layout falls back to its own default (TINYC_DIST_DIR
or build/dist).
"""
import json
import os
import shutil
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
pkg = os.path.join(here, "tinyc")
stage = os.path.normpath(os.path.join(here, "..", "..", "packaging",
                                      "stage_layout.py"))
components = os.path.normpath(os.path.join(here, "..", "..", "packaging",
                                           "components.py"))
stage_full = os.path.join(here, ".stage-full")
components_out = os.path.join(here, "components-out")

# The distribution version (component archive names, the manifest's
# components section, the cache key). This package's own version is
# permanently 0.1.0 and carries no distribution version, so take it
# from $TINYC_DIST_VERSION or from the npm package.json - one of the
# release bump set's version files, in the same repository.
VERSION = os.environ.get("TINYC_DIST_VERSION")
if not VERSION:
    _npm_pkg = os.path.normpath(os.path.join(here, "..", "npm",
                                             "package.json"))
    with open(_npm_pkg) as f:
        VERSION = json.load(f)["version"]

MERGE_DARWIN_HOSTS = ("arm64-apple-darwin", "x86_64-apple-darwin")


def detect_host():
    import platform
    machine = platform.machine().lower()
    if sys.platform.startswith("linux"):
        if machine in ("x86_64", "amd64"):
            return "x86_64-linux-gnu"
        if machine in ("aarch64", "arm64"):
            return "aarch64-linux-gnu"
        if machine == "riscv64":
            return "riscv64-linux-gnu"
    if sys.platform == "win32" and machine in ("amd64", "x86_64"):
        return "x86_64-w64-mingw32"
    if sys.platform == "darwin":
        if machine == "arm64":
            return "arm64-apple-darwin"
        if machine in ("x86_64", "amd64"):
            return "x86_64-apple-darwin"
    sys.exit(f"cannot detect a 64-bit host triple for "
             f"{sys.platform}/{machine}")


args = sys.argv[1:]
merge_darwin = "--merge-darwin" in args
dist_args = []
i = 0
while i < len(args):
    if args[i] == "--dist":
        if i + 1 >= len(args):
            sys.exit("--dist needs a directory")
        dist_args.append(args[i + 1])
        i += 2
    else:
        i += 1
if os.environ.get("TINYC_DIST_DIRS"):
    dist_args.extend(os.environ["TINYC_DIST_DIRS"].split())
if os.environ.get("TINYC_DIST_DIR"):
    dist_args.append(os.environ["TINYC_DIST_DIR"])
positional = [a for j, a in enumerate(args)
              if a != "--merge-darwin" and a != "--dist"
              and not (j > 0 and args[j - 1] == "--dist")]
if len(positional) > 1:
    sys.exit("bundle_native.py takes at most one host triple")
if merge_darwin and positional:
    sys.exit("--merge-darwin takes no host triple")
hosts = MERGE_DARWIN_HOSTS if merge_darwin else \
    (positional[0],) if positional else (detect_host(),)

for name in ("natives", "sysroot", "packaging-manifest.json", "native"):
    p = os.path.join(pkg, name)
    if os.path.isdir(p):
        shutil.rmtree(p)
    elif os.path.exists(p):
        os.remove(p)
# Stage 1: the full layout into .stage-full/.
shutil.rmtree(stage_full, ignore_errors=True)
# components_out is NOT wiped: build_wheel_matrix.sh bundles one
# host after another into the same package directory, and the
# directory doubles as the local component mirror for the
# consumer tests — the union of every bundled host's compiler
# archives (plus the host-independent sysroot archives, rewritten
# identically each run) is exactly what a mirror must hold. The
# per-run components-index.json is rewritten by stage 2 and names
# only this run's items, which is all stage 3 reads.
cmd = [sys.executable, stage, "--root", stage_full]
for h in hosts:
    cmd += ["--host", h]
for d in dict.fromkeys(dist_args):  # dedupe, keep order
    cmd += ["--dist", d]
subprocess.run(cmd, check=True)
# Stage 2: cut the component archives into components-out/.
subprocess.run([sys.executable, components, "build",
                "--root", stage_full, "--out", components_out,
                "--version", VERSION], check=True)
# Stage 3: write the base root into tinyc/.
base_cmd = [sys.executable, components, "base",
            "--full", stage_full, "--root", pkg,
            "--version", VERSION,
            "--index", os.path.join(components_out,
                                    "components-index.json")]
if os.environ.get("TINYC_PACK_BASE_URL"):
    base_cmd += ["--base-url", os.environ["TINYC_PACK_BASE_URL"]]
subprocess.run(base_cmd, check=True)

if merge_darwin:
    # The merged manifest must carry both darwin hosts, each with a
    # host == target native combination; otherwise the wheel would
    # silently serve only one arch. Fail naming the missing hosts
    # (TINYC_MERGE_ALLOW_PARTIAL=1 relaxes it for local dry runs).
    with open(os.path.join(pkg, "packaging-manifest.json")) as f:
        mf = json.load(f)
    staged = mf.get("hosts", [])
    combos = mf.get("combinations", [])
    missing = [h for h in MERGE_DARWIN_HOSTS if h not in staged]
    no_native = [h for h in MERGE_DARWIN_HOSTS
                 if not any(c["host"] == h and c["target"] == h
                            for c in combos)]
    print(f"merged staging: hosts {sorted(staged)} "
          f"({len(combos)} combinations)")
    if missing or no_native:
        print(f"ERROR: merged darwin staging is missing hosts {missing} / "
              f"hosts without a native combination {no_native}",
              file=sys.stderr)
        if os.environ.get("TINYC_MERGE_ALLOW_PARTIAL") != "1":
            sys.exit(1)
        print("WARNING: partial merged staging allowed by "
              "TINYC_MERGE_ALLOW_PARTIAL=1", file=sys.stderr)
else:
    print(f"staged host {hosts[0]} into {pkg}")
