#!/usr/bin/env python3
"""Bundle the tinyc-web build artifacts into tinyc_web/assets/.

The Python package is self-contained: it ships the tinyc-web JS
build and, per target, the compiler asset envelope and the sysroot
asset envelope with its content stamp (the generator writes the
pair in one run; targets.json names all three files, and the
bundle verifies each pair before recording it). Nothing is
written back into packages/browser: the
envelope generator (packages/browser/build-asset-envelopes.mjs)
runs against a staging directory, and the sysroot sources are the
repository's headers plus one libtcc1.a per target.

Two modes:

  python3 bundle_assets.py
      From this repository's browser package: the JS bundle is
      rebuilt from its sources with esbuild, and each target's
      compiler module pair (tcc-<target>.mjs + tcc-<target>.wasm)
      is taken from packages/browser. A target is bundled when its
      pair exists there and every sysroot source of its manifest
      is found; targets without a local compiler build are skipped
      and reported. Each target's libtcc1.a resolves as in
      find_libtcc1 below - the repository dist build (./build.sh
      at the repository root) is the usual source, so a full
      nine-target bundle needs that build first. See README.md
      for the full regeneration sequence.

  python3 bundle_assets.py --from-dir <dir> --libtcc1-dir <dir>
      From a built browser package directory (for example an
      unpacked release tinyc-web.zip): the compiler envelopes are
      copied from that directory verbatim, and the sysroot
      envelopes are generated from its target manifests. The
      per-target libtcc1.a files come from --libtcc1-dir, laid out
      as <target>/libtcc1.a. tinyc-web.js is built from this
      repository's browser sources with esbuild, as in the default
      mode. This mode bundles a release artifact, so every target
      the package's manifests name must bundle: a target whose
      compiler envelope or sysroot sources are missing fails the
      run, naming the target and the missing inputs. The
      skip-and-report behavior of the default mode applies only
      to local regeneration, where a partial build is a normal
      state.
"""
import argparse
import base64
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
BROWSER = os.path.join(REPO, "packages", "browser")
ASSETS = os.path.join(HERE, "tinyc_web", "assets")
ESBUILD_VERSION = "0.25.8"

# Where each sysroot source is looked up, in order. The browser
# manifests name sources as include/<name>, tcclib.h and
# lib/<target>/libtcc1.a.
INCLUDE_DIRS = [
    os.path.join(REPO, "wasm-backend", "include"),
    os.path.join(REPO, "vendor-tinycc", "include"),
]


def find_include(name, libc_root=None, builtin_first=False):
    vendor = os.path.join(REPO, "vendor-tinycc", "include")
    wasm = INCLUDE_DIRS[0]
    if libc_root:
        libc = os.path.join(REPO, libc_root)
        roots = [vendor, libc, wasm] if builtin_first else [libc, vendor, wasm]
    else:
        roots = INCLUDE_DIRS
    for d in roots:
        p = os.path.join(d, name)
        if os.path.exists(p):
            return p
    return None


def dist_triple(target):
    # The one target whose browser name differs from its dist
    # triple (see tools/target_hashes.py's BROWSER_NAME).
    return "x86_64-w64-mingw32" if target == "x86_64-windows" else target


def find_libtcc1(target):
    # The same resolution build-sysroot-envelopes.mjs uses for the
    # browser package's own sysroot envelopes: the wasm32 browser
    # build's native make (wasm32-wasi only), the repository dist
    # build, the Python package's staged sysroot, and the
    # wasm-backend install tree. The Windows target's archive sits
    # under lib/tcc/win32/lib in both dist-shaped trees.
    dt = dist_triple(target)
    sub = ["win32", "lib"] if target == "x86_64-windows" else []
    candidates = [
        os.path.join(BROWSER, "build", "wasm32-src", "libtcc1.a")
        if target == "wasm32-wasi" else None,
        os.path.join(REPO, "build", "dist", dt, "lib", "tcc",
                     *sub, "libtcc1.a"),
        os.path.join(REPO, "packages", "python", "tinyc", "sysroot",
                     dt, "lib", "tcc", *sub, "libtcc1.a"),
        os.path.join(REPO, "wasm-backend", "build-install", target,
                     "lib", "tcc", "libtcc1.a"),
    ]
    for p in candidates:
        if p and os.path.exists(p):
            return p
    return None


def build_js_bundle():
    out = os.path.join(ASSETS, "tinyc-web.js")
    cmd = ["npx", "--yes", f"esbuild@{ESBUILD_VERSION}",
           os.path.join(BROWSER, "web-entry.mjs"),
           "--bundle", "--format=iife", "--global-name=TinycWeb",
           "--platform=browser", f"--outfile={out}"]
    print("+", " ".join(cmd))
    subprocess.run(cmd, check=True)
    return out


def stage_sysroot(stage, target, manifest, libtcc1_override=None):
    """Copy the manifest's sysroot sources into stage/sysroot-src.
    Returns a list of missing sources (empty when complete)."""
    src_root = os.path.join(stage, "sysroot-src")
    missing = []
    entries = (manifest.get("includeFiles") or []) + \
              (manifest.get("libFiles") or [])
    for entry in entries:
        source = entry["source"]
        if source.startswith("include/"):
            found = find_include(source[len("include/"):],
                                 manifest.get("libcIncludeRoot"),
                                 manifest.get("builtinHeadersFirst", False))
        elif source == "tcclib.h":
            p = os.path.join(REPO, "vendor-tinycc", "tcclib.h")
            found = p if os.path.exists(p) else None
        elif source == f"lib/{target}/libtcc1.a":
            found = libtcc1_override or find_libtcc1(target)
            if found and not os.path.exists(found):
                found = None
        elif source.startswith(f"lib/{target}/"):
            # The sysroot's link inputs are either dist build
            # products staged in the dist's lib/tcc/ (the none
            # targets' platform library and flat start shim) or
            # committed sources under packages/browser/
            # sysroot-lib/<target>/ (crt objects, stub
            # libraries, import definitions, the Darwin text
            # stub); see that directory's README.md and
            # gen_sysroot_lib.py. The dist wins, as in
            # build-sysroot-envelopes.mjs.
            name = source[len(f"lib/{target}/"):]
            cands = [os.path.join(REPO, "build", "dist",
                                  dist_triple(target), "lib", "tcc", name)]
            if libtcc1_override:
                # The --libtcc1-dir layout holds one directory
                # per target; the none targets' extra products
                # are staged beside their libtcc1.a there.
                cands.append(os.path.join(
                    os.path.dirname(libtcc1_override), name))
            cands.append(os.path.join(BROWSER, "sysroot-lib", target, name))
            found = next((p for p in cands if os.path.exists(p)), None)
        else:
            found = None
        if not found:
            missing.append(source)
            continue
        dst = os.path.join(src_root, source)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(found, dst)
    # Round 213: the service image stages with the sysroot sources
    # (same dist-first resolution as the other lib/<target>/
    # products) but is not part of the sysroot envelope: the
    # envelope generator writes it as the separate svcimg
    # envelope. Round 236: both files of the deployment pair
    # (peer image + partition plan) stage this way. A missing
    # file is a missing source like any other, so the target is
    # skipped by name.
    for key in ("serviceImage", "servicePlan"):
        img = manifest.get(key)
        if not img:
            continue
        source = img["source"]
        name = source[len(f"lib/{target}/"):]
        cands = [os.path.join(REPO, "build", "dist",
                              dist_triple(target), "lib", "tcc", name)]
        if libtcc1_override:
            cands.append(os.path.join(
                os.path.dirname(libtcc1_override), name))
        cands.append(os.path.join(BROWSER, "sysroot-lib", target, name))
        found = next((p for p in cands if os.path.exists(p)), None)
        if not found:
            missing.append(source)
        else:
            dst = os.path.join(src_root, source)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copyfile(found, dst)
    return missing


def generate_sysroot_envelope(target, manifest, stage,
                              libtcc1_override=None):
    """Stage the sysroot sources and run the envelope generator.
    The compiler module pair must already be in the stage directory;
    the generator writes the sysroot envelope into ASSETS (and a
    compiler envelope into the stage directory). Returns a list of
    missing sysroot sources, or None on success."""
    missing = stage_sysroot(stage, target, manifest, libtcc1_override)
    if missing:
        return missing
    cmd = ["node", os.path.join(BROWSER, "build-asset-envelopes.mjs"),
           "--target", target,
           "--assets-dir", stage,
           "--sysroot-src", os.path.join(stage, "sysroot-src"),
           "--sysroot-out", ASSETS]
    print("+", " ".join(cmd))
    subprocess.run(cmd, check=True)
    return None


def load_manifest(manifest_dir, target):
    with open(os.path.join(manifest_dir, f"{target}.json")) as f:
        return json.load(f)


def envelope_payload(path):
    """The payload an envelope file registers, parsed the way
    decode_envelope_pair parses: the JSON object of the registry
    assignment. Raises ValueError on a file not in envelope form."""
    with open(path) as f:
        text = f.read()
    m = re.search(r"= (\{.*\});?\s*$", text, re.S)
    if not m:
        raise ValueError(f"cannot parse envelope: {path}")
    return json.loads(m.group(1))


def verify_sysroot_pair(target):
    """Assert the sysroot envelope this bundle just generated sits
    in ASSETS with its content stamp beside it, the two carrying
    the same contentHash. The envelope generator writes the pair
    in one run and verifies it there; this is the same assertion
    at this package's boundary, so a bundle whose stamp is missing
    or mismatched fails here, naming the file, instead of shipping
    a wheel whose sysroot can never be invalidated. Returns a
    problem string, or None when the pair verifies."""
    envelope = os.path.join(ASSETS, f"sysroot-{target}.tinyc.js")
    stamp = os.path.join(ASSETS, f"sysroot-{target}.stamp.tinyc.js")
    if not os.path.exists(stamp):
        return (f"{target}: sysroot stamp missing: {stamp} "
                f"(the envelope {envelope} ships without it)")
    try:
        envelope_hash = envelope_payload(envelope).get("contentHash")
        stamp_hash = envelope_payload(stamp).get("contentHash")
    except (ValueError, json.JSONDecodeError) as exc:
        return f"{target}: sysroot pair unparsable: {exc}"
    if not envelope_hash:
        return f"{target}: sysroot envelope carries no contentHash: {envelope}"
    if stamp_hash != envelope_hash:
        return (f"{target}: sysroot stamp contentHash {stamp_hash} does "
                f"not match the envelope's {envelope_hash}: {stamp}")
    return None


def bundle_target(target):
    """Produce assets/tcc-<target>.tinyc.js and
    assets/sysroot-<target>.tinyc.js from packages/browser.
    Returns True when bundled."""
    glue = os.path.join(BROWSER, f"tcc-{target}.mjs")
    wasm = os.path.join(BROWSER, f"tcc-{target}.wasm")
    if not (os.path.exists(glue) and os.path.exists(wasm)):
        print(f"skip {target}: no compiler module pair in packages/browser")
        return False
    manifest = load_manifest(os.path.join(BROWSER, "sysroot-manifests"),
                             target)
    with tempfile.TemporaryDirectory(prefix="tinyc-web-bundle-") as stage:
        shutil.copyfile(glue, os.path.join(stage, f"tcc-{target}.mjs"))
        shutil.copyfile(wasm, os.path.join(stage, f"tcc-{target}.wasm"))
        missing = generate_sysroot_envelope(target, manifest, stage)
        if missing:
            print(f"skip {target}: sysroot sources missing: "
                  + ", ".join(missing))
            return False
        shutil.copyfile(os.path.join(stage, f"tcc-{target}.tinyc.js"),
                        os.path.join(ASSETS, f"tcc-{target}.tinyc.js"))
    return True


def decode_envelope_pair(envelope_path, stage, target):
    """Write the compiler module pair (tcc-<target>.mjs/.wasm) held
    by a compiler asset envelope into the stage directory."""
    with open(envelope_path) as f:
        text = f.read()
    m = re.search(r"= (\{.*\});?\s*$", text, re.S)
    if not m:
        raise ValueError(f"cannot parse envelope: {envelope_path}")
    payload = json.loads(m.group(1))
    with open(os.path.join(stage, f"tcc-{target}.mjs"), "w") as f:
        f.write(payload["glue"])
    with open(os.path.join(stage, f"tcc-{target}.wasm"), "wb") as f:
        f.write(base64.b64decode(payload["wasm"]))


def bundle_target_from_package(target, pkg_dir, libtcc1_dir):
    """Produce both envelopes for one target of a built browser
    package directory: the compiler envelope is copied from the
    package verbatim, the sysroot envelope is generated from the
    package's manifest with the libtcc1.a held in libtcc1_dir.
    Returns None when bundled, or a string naming why the target
    could not be bundled."""
    envelope = os.path.join(pkg_dir, f"tcc-{target}.tinyc.js")
    if not os.path.exists(envelope):
        return f"no compiler envelope in {pkg_dir}"
    manifest = load_manifest(os.path.join(pkg_dir, "sysroot-manifests"),
                             target)
    libtcc1 = os.path.join(libtcc1_dir, target, "libtcc1.a")
    with tempfile.TemporaryDirectory(prefix="tinyc-web-bundle-") as stage:
        decode_envelope_pair(envelope, stage, target)
        missing = generate_sysroot_envelope(target, manifest, stage,
                                            libtcc1_override=libtcc1)
        if missing:
            return "sysroot sources missing: " + ", ".join(missing)
    shutil.copyfile(envelope, os.path.join(ASSETS,
                                           f"tcc-{target}.tinyc.js"))
    return None


def main():
    parser = argparse.ArgumentParser(
        description="Bundle the tinyc-web build artifacts into "
                    "tinyc_web/assets/.")
    parser.add_argument(
        "--from-dir", metavar="DIR",
        help="take tinyc-web.js, the compiler envelopes and the "
             "target manifests from this built browser package "
             "directory instead of building from packages/browser")
    parser.add_argument(
        "--libtcc1-dir", metavar="DIR",
        help="directory holding one libtcc1.a per target as "
             "<target>/libtcc1.a (required with --from-dir)")
    parser.add_argument(
        "--exclude-sysroot-envelopes", action="store_true",
        help="do not ship the per-target sysroot envelopes in the "
             "wheel (轮 212): the envelopes are still generated and "
             "verified, then removed from the assets, and "
             "targets.json entries carry no sysroot/stamp keys; "
             "the runtime fetches each target's sysroot envelope "
             "from the sysroot base URL instead")
    args = parser.parse_args()
    if args.from_dir and not args.libtcc1_dir:
        parser.error("--from-dir requires --libtcc1-dir")

    os.makedirs(ASSETS, exist_ok=True)
    for name in os.listdir(ASSETS):
        if name.endswith(".tinyc.js"):
            os.remove(os.path.join(ASSETS, name))
    build_js_bundle()
    # The runnable JS product runtime rides beside the compiler
    # envelopes: Tinyc.exportRunnableJs retrieves it by name
    # from the same asset base.
    runtime_src = os.path.join(args.from_dir or BROWSER,
                               "product-runtime.tinyc.js")
    if os.path.exists(runtime_src):
        shutil.copyfile(runtime_src,
                        os.path.join(ASSETS, "product-runtime.tinyc.js"))
    else:
        print(f"skip product runtime: not found at {runtime_src}")
    if args.from_dir:
        manifest_dir = os.path.join(args.from_dir, "sysroot-manifests")
        if not os.path.isdir(manifest_dir):
            manifest_dir = os.path.join(BROWSER, "sysroot-manifests")
    else:
        manifest_dir = os.path.join(BROWSER, "sysroot-manifests")
    manifests = sorted(f[:-5] for f in os.listdir(manifest_dir)
                       if f.endswith(".json"))
    bundled = []
    for target in manifests:
        if args.from_dir:
            problem = bundle_target_from_package(target, args.from_dir,
                                                 args.libtcc1_dir)
            if problem:
                print(f"error: {target}: {problem} (--from-dir "
                      "bundles a release package directory, where "
                      "every target's inputs must be staged)",
                      file=sys.stderr)
                return 1
            ok = True
        else:
            ok = bundle_target(target)
        if ok:
            problem = verify_sysroot_pair(target)
            if problem:
                print(f"error: {problem}", file=sys.stderr)
                return 1
            has_svcimg = bool(
                load_manifest(manifest_dir, target).get("serviceImage"))
            if has_svcimg and not os.path.exists(
                    os.path.join(ASSETS, f"svcimg-{target}.tinyc.js")):
                print(f"error: {target}: svcimg envelope missing: "
                      f"{os.path.join(ASSETS, f'svcimg-{target}.tinyc.js')} "
                      f"(the target's manifest names a service image, so "
                      f"its envelope must be generated with the sysroot "
                      f"envelope)", file=sys.stderr)
                return 1
            if args.exclude_sysroot_envelopes:
                for name in (f"sysroot-{target}.tinyc.js",
                             f"sysroot-{target}.stamp.tinyc.js",
                             f"svcimg-{target}.tinyc.js"):
                    p = os.path.join(ASSETS, name)
                    if os.path.exists(p):
                        os.remove(p)
                bundled.append({
                    "target": target,
                    "compiler": f"tcc-{target}.tinyc.js",
                })
            else:
                entry = {
                    "target": target,
                    "compiler": f"tcc-{target}.tinyc.js",
                    "sysroot": f"sysroot-{target}.tinyc.js",
                    "stamp": f"sysroot-{target}.stamp.tinyc.js",
                }
                if has_svcimg:
                    entry["svcimg"] = f"svcimg-{target}.tinyc.js"
                bundled.append(entry)
    with open(os.path.join(ASSETS, "targets.json"), "w") as f:
        json.dump({"targets": bundled}, f, indent=2)
        f.write("\n")
    print("bundled targets:", ", ".join(t["target"] for t in bundled)
          or "none")
    if not bundled:
        print("error: no target could be bundled", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
