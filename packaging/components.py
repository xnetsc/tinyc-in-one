#!/usr/bin/env python3
"""Cut a full staged layout into on-demand components and base roots.

Round 212 packaging shape: a base package carries only the
combination(s) native to its host (host == target); every other
combination is a downloadable component, fetched on first use,
verified against the sha256 recorded in the base package's
packaging-manifest.json, and cached per user. This tool is the
build side of that shape; the runtimes (npm index.js, the Python
package, the Java Native class, the Android TinycComponents) are
the consumer side and implement the same rules.

Inputs are full staged roots produced by stage_layout.py
(packaging-manifest.json + natives/ + sysroot/). Commands:

  build --root <full-root> --out <dir> --version <v>
      Cut the component archives of one full root into <dir>:
        tinyc-comp-<host>-<target>-<v>.tar.gz    per combination
        tinyc-sysroot-<target>-<v>.tar.gz        per target
        tinyc-svcimg-<arch>-none-<v>.tar.gz      per flat target
      and write <dir>/components-index.json describing them.
      A sysroot archive holds the target's whole sysroot tree
      except the flat targets' lib/tcc/targets/*/sysroot/ copies
      (round 210's per-target sysroot duplicates never ship in a
      hosted component; a flat compiler running on a host is
      pointed at the downloaded sysroot components instead) and
      except the target's service pair: round 213 splits each
      flat target's service files into their own svcimg
      component, and round 236 makes the content the peer
      pair - service-<arch>-peer-none.img plus its partition
      plan peerplan-<arch>.bin - fetched only when a flat
      program actually references the service surface and
      the compiler asks its embedding layer for a file of
      the pair, by name (tcc_set_svc_image_provider).
      Archives are deterministic: entries sorted, mtime/uid/gid
      zeroed, gzip mtime zeroed, the gzip compression level
      pinned at 9 in write_archive, and each entry's mode derived
      from the file's content (see _content_mode), never from
      the staged tree's permission bits - same content, same
      bytes, same sha256, on every host and every run. The level
      is pinned because the interpreter default is not stable
      across Python versions: 3.15 lowered it from 9 to 6
      (round 276), which silently changed the archive bytes of
      every host whose Python had moved - same tar payload,
      different .tar.gz - and failed the release verify against
      a manifest hashed on another host. 9 is also the level
      every archive published so far was cut with, so unchanged
      content keeps its recorded hashes.

  base --full <full-root> --root <base-root> --version <v>
       --index <components-index.json> [--index ...]
       [--base-url <url>] [--manifest-only]
      Write a base package root: for every host in the full
      root's manifest, the native combination's binary and the
      native target's sysroot are copied from the full root; the
      manifest is rewritten with every combination of those hosts
      (native ones "included", the rest "component") plus the
      "components" section merged from the index files (sysroot
      items for every target, compiler items for those hosts).
      --manifest-only writes only packaging-manifest.json and
      marks every combination "component" (the Java jar carries
      no native files at all).

  manifest --out <file> --version <v> --index <idx> [--index ...]
           [--base-url <url>] [--hosts h1,h2]
      Write a bare {"components": {...}} document (the Android
      AAR's assets/packaging-manifest.json). With --hosts, only
      compiler items for those hosts are included.

  verify --manifest <packaging-manifest.json> --dir <dir>
  verify-package <package-file> --dir <dir>
      Check every item of a manifest's components section against
      the archives in <dir>: present, and sha256 equal to the
      recorded value. verify-package reads the manifest out of a
      .tgz/.whl/.jar/.zip package file first.

The component base URL is baked into the manifest at pack time:
CI passes the build's own release URL (the release tag is
build-<run number>, not the version). The default, for local
builds, is the canonical version-tag URL pattern. At runtime
$TINYC_COMPONENT_BASE_URL overrides the baked value; that is a
deployment configuration (mirrors, CI), not a user step.
"""
import argparse
import gzip
import hashlib
import io
import json
import os
import shutil
import sys
import tarfile

DEFAULT_BASE_URL = "https://github.com/xnetsc/tinyc-in-one/releases/download/v{version}"


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def _tar_add_bytes(tf, name, data, mode=0o644):
    info = tarfile.TarInfo(name)
    info.size = len(data)
    info.mode = mode
    info.mtime = 0
    info.uid = info.gid = 0
    info.uname = info.gname = ""
    tf.addfile(info, io.BytesIO(data))


def write_archive(path, entries):
    """Write a deterministic .tar.gz. entries: list of
    (arcname, source-path-or-None, mode); a None source writes a
    directory entry. Entries are sorted by arcname here, so the
    caller may collect them in any order. The gzip compression
    level is passed explicitly: left to the interpreter it
    follows the Python version's default, which 3.15 lowered
    from 9 to 6, and the archive bytes stopped being a pure
    function of the content (round 276)."""
    entries = sorted(entries, key=lambda e: e[0])
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode="w",
                      format=tarfile.GNU_FORMAT) as tf:
        for name, src, mode in entries:
            if src is None:
                info = tarfile.TarInfo(name)
                info.type = tarfile.DIRTYPE
                info.mode = 0o755
                info.mtime = 0
                info.uid = info.gid = 0
                info.uname = info.gname = ""
                tf.addfile(info)
            else:
                with open(src, "rb") as f:
                    data = f.read()
                _tar_add_bytes(tf, name, data, mode)
    with open(path, "wb") as f:
        with gzip.GzipFile(filename="", mode="wb", fileobj=f,
                           compresslevel=9, mtime=0) as gz:
            gz.write(raw.getvalue())


def _is_flat_sysroot_copy(rel):
    """True for lib/tcc/targets/<T>/sysroot/** inside a sysroot
    tree: round 210's per-target sysroot duplicates, which never
    ship in a hosted component."""
    parts = rel.split("/")
    return (len(parts) >= 5 and parts[0] == "lib" and parts[1] == "tcc"
            and parts[2] == "targets" and parts[4] == "sysroot")


def service_image_name(target):
    """The peer service image file a flat target's sysroot
    carries, or None for a hosted target:
    service-<arch>-peer-none.img for the target <arch>-none."""
    if target.endswith("-none"):
        return f"service-{target[:-len('-none')]}-peer-none.img"
    return None


def service_plan_name(target):
    """The partition plan file paired with the target's peer
    service image, or None for a hosted target:
    peerplan-<arch>.bin for the target <arch>-none. The image
    and the plan are one build's pair; neither ships without
    the other."""
    if target.endswith("-none"):
        return f"peerplan-{target[:-len('-none')]}.bin"
    return None


def _is_service_image(rel, target):
    """True for either file of the target's service pair inside
    its sysroot tree (lib/tcc/service-<arch>-peer-none.img,
    lib/tcc/peerplan-<arch>.bin): the svcimg component ships
    the pair, never inside the sysroot archive."""
    img = service_image_name(target)
    if img is not None and rel == f"lib/tcc/{img}":
        return True
    plan = service_plan_name(target)
    return plan is not None and rel == f"lib/tcc/{plan}"


def _content_mode(path):
    """Archive mode for one sysroot file, derived from its
    content alone: an ELF executable or shared object (e_type
    ET_EXEC / ET_DYN) is 0755, everything else is 0644.

    Round 226: the mode must not come from the staged tree's
    permission bits. Those bits are an accident of the staging
    path, not part of the single-source content - a locally
    built dist keeps the +x bits its build leaves on the
    android libc .so files, while the prefab-artifact staging
    the other host jobs use arrives with every file at 0644
    (actions/download-artifact does not preserve Unix modes).
    Taking the mode from the filesystem made the same sysroot
    component hash differently per producing host; deriving it
    from the bytes makes the archive a pure function of the
    content it carries."""
    with open(path, "rb") as f:
        head = f.read(18)
    if len(head) == 18 and head[:4] == b"\x7fELF":
        e_type = int.from_bytes(head[16:18],
                                "little" if head[5] == 1 else "big")
        if e_type in (2, 3):  # ET_EXEC, ET_DYN
            return 0o755
    return 0o644


def sysroot_entries(root, target):
    base = os.path.join(root, "sysroot", target)
    entries = []
    for dirpath, dirnames, filenames in os.walk(base):
        dirnames.sort()
        for fn in sorted(filenames):
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, base).replace(os.sep, "/")
            if _is_flat_sysroot_copy(rel):
                continue
            if _is_service_image(rel, target):
                continue
            arc = f"sysroot/{target}/{rel}"
            entries.append((arc, full, _content_mode(full)))
    return entries


def cmd_build(args):
    root = os.path.abspath(args.root)
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(root, "packaging-manifest.json")) as f:
        manifest = json.load(f)
    version = args.version
    items = []
    targets = sorted({c["target"] for c in manifest["combinations"]})
    sysroot_dirs = sorted(d for d in os.listdir(os.path.join(root, "sysroot"))
                          if os.path.isdir(os.path.join(root, "sysroot", d)))
    for target in sysroot_dirs:
        fname = f"tinyc-sysroot-{target}-{version}.tar.gz"
        path = os.path.join(out, fname)
        write_archive(path, sysroot_entries(root, target))
        items.append({
            "name": f"sysroot-{target}",
            "kind": "sysroot",
            "target": target,
            "file": fname,
            "sha256": sha256_file(path),
            "size": os.path.getsize(path),
        })
        print(f"built {fname}")
    for target in sysroot_dirs:
        img = service_image_name(target)
        if img is None:
            continue
        plan = service_plan_name(target)
        img_src = os.path.join(root, "sysroot", target, "lib", "tcc", img)
        plan_src = os.path.join(root, "sysroot", target, "lib", "tcc", plan)
        if not os.path.exists(img_src) and not os.path.exists(plan_src):
            continue
        if not os.path.exists(img_src) or not os.path.exists(plan_src):
            missing = img if not os.path.exists(img_src) else plan
            sys.exit(f"svcimg pair for {target} is half-formed: "
                     f"{missing} missing next to "
                     f"{os.path.join(root, 'sysroot', target, 'lib', 'tcc')}; "
                     f"the peer image and its partition plan are "
                     f"one build's pair and ship together or not "
                     f"at all (service-image/stage-images.sh "
                     f"stages both)")
        fname = f"tinyc-svcimg-{target}-{version}.tar.gz"
        path = os.path.join(out, fname)
        write_archive(path, [(f"sysroot/{target}/lib/tcc/{img}",
                              img_src, 0o644),
                             (f"sysroot/{target}/lib/tcc/{plan}",
                              plan_src, 0o644)])
        items.append({
            "name": f"svcimg-{target}",
            "kind": "svcimg",
            "target": target,
            "file": fname,
            "sha256": sha256_file(path),
            "size": os.path.getsize(path),
        })
        print(f"built {fname}")
    for c in manifest["combinations"]:
        host, target = c["host"], c["target"]
        fname = f"tinyc-comp-{host}-{target}-{version}.tar.gz"
        path = os.path.join(out, fname)
        bin_rel = c["binary"].replace("/", os.sep)
        src = os.path.join(root, bin_rel)
        if not os.path.exists(src):
            sys.exit(f"combination binary missing in full root: {src}")
        write_archive(path, [(c["binary"], src, 0o755)])
        items.append({
            "name": f"comp-{host}-{target}",
            "kind": "compiler",
            "host": host,
            "target": target,
            "file": fname,
            "sha256": sha256_file(path),
            "size": os.path.getsize(path),
        })
        print(f"built {fname}")
    index = {"version": version, "items": items}
    with open(os.path.join(out, "components-index.json"), "w") as f:
        json.dump(index, f, indent=2, ensure_ascii=False)
        f.write("\n")
    print(f"wrote components-index.json ({len(items)} items, "
          f"{len(sysroot_dirs)} sysroots, targets {targets})")
    return 0


def load_items(index_paths):
    items = {}
    for p in index_paths:
        with open(p) as f:
            idx = json.load(f)
        for it in idx["items"]:
            items[it["name"]] = it
    return items


def components_section(version, base_url, items, hosts):
    sel = []
    for it in items.values():
        if it["kind"] in ("sysroot", "svcimg"):
            sel.append(it)
        elif it["kind"] == "compiler" and it.get("host") in hosts:
            sel.append(it)
    sel.sort(key=lambda it: (it["kind"], it.get("host", ""), it["target"]))
    return {
        "version": version,
        "baseUrl": base_url or DEFAULT_BASE_URL.format(version=version),
        "items": sel,
    }


def cmd_base(args):
    full = os.path.abspath(args.full)
    root = os.path.abspath(args.root)
    with open(os.path.join(full, "packaging-manifest.json")) as f:
        manifest = json.load(f)
    hosts = manifest["hosts"]
    items = load_items(args.index or [])
    os.makedirs(root, exist_ok=True)
    combos = []
    for c in manifest["combinations"]:
        c = dict(c)
        native = c["host"] == c["target"]
        if args.manifest_only or not native:
            c["status"] = "component"
        else:
            c["status"] = "included"
            bin_rel = c["binary"].replace("/", os.sep)
            dst = os.path.join(root, bin_rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copy2(os.path.join(full, bin_rel), dst)
            os.chmod(dst, 0o755)
            sr_rel = c["sysroot"].replace("/", os.sep)
            dst_sr = os.path.join(root, sr_rel)
            if not os.path.exists(dst_sr):
                shutil.copytree(os.path.join(full, sr_rel), dst_sr)
        combos.append(c)
    out = dict(manifest)
    out["combinations"] = combos
    out["components"] = components_section(args.version, args.base_url,
                                           items, set(hosts))
    with open(os.path.join(root, "packaging-manifest.json"), "w") as f:
        json.dump(out, f, indent=2, ensure_ascii=False)
        f.write("\n")
    n_inc = sum(1 for c in combos if c["status"] == "included")
    print(f"base root {root}: {len(combos)} combinations "
          f"({n_inc} included, {len(combos) - n_inc} component), "
          f"{len(out['components']['items'])} component items")
    return 0


def cmd_manifest(args):
    items = load_items(args.index or [])
    hosts = set(args.hosts.split(",")) if args.hosts else None
    if hosts is None:
        hosts = {it["host"] for it in items.values()
                 if it["kind"] == "compiler"}
    doc = {"components": components_section(args.version, args.base_url,
                                            items, hosts)}
    with open(args.out, "w") as f:
        json.dump(doc, f, indent=2, ensure_ascii=False)
        f.write("\n")
    print(f"wrote {args.out} ({len(doc['components']['items'])} items)")
    return 0


def verify_items(manifest, dirpath):
    comp = manifest.get("components")
    if not comp:
        print("manifest has no components section", file=sys.stderr)
        return 1
    bad = 0
    for it in comp["items"]:
        path = os.path.join(dirpath, it["file"])
        if not os.path.exists(path):
            print(f"MISSING {it['file']} (component {it['name']})")
            bad += 1
            continue
        digest = sha256_file(path)
        if digest != it["sha256"]:
            print(f"HASH MISMATCH {it['file']}: manifest {it['sha256']}, "
                  f"file {digest}")
            bad += 1
    if bad:
        print(f"verify: {bad} of {len(comp['items'])} items bad")
        return 1
    print(f"verify: all {len(comp['items'])} component items match "
          f"the archives in {dirpath}")
    return 0


def cmd_verify(args):
    with open(args.manifest) as f:
        manifest = json.load(f)
    return verify_items(manifest, args.dir)


def read_package_manifest(path):
    if path.endswith((".tgz", ".tar.gz", ".whl", ".jar", ".zip")):
        import zipfile
        if zipfile.is_zipfile(path):
            with zipfile.ZipFile(path) as z:
                for name in z.namelist():
                    if name.endswith("packaging-manifest.json"):
                        return json.loads(z.read(name))
            sys.exit(f"no packaging-manifest.json in {path}")
        with tarfile.open(path) as tf:
            for m in tf.getmembers():
                if m.name.endswith("packaging-manifest.json"):
                    return json.loads(tf.extractfile(m).read())
        sys.exit(f"no packaging-manifest.json in {path}")
    sys.exit(f"unknown package file: {path}")


def cmd_verify_package(args):
    manifest = read_package_manifest(args.package)
    return verify_items(manifest, args.dir)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("build")
    p.add_argument("--root", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--version", required=True)
    p.set_defaults(fn=cmd_build)

    p = sub.add_parser("base")
    p.add_argument("--full", required=True)
    p.add_argument("--root", required=True)
    p.add_argument("--version", required=True)
    p.add_argument("--index", action="append")
    p.add_argument("--base-url", default=None)
    p.add_argument("--manifest-only", action="store_true")
    p.set_defaults(fn=cmd_base)

    p = sub.add_parser("manifest")
    p.add_argument("--out", required=True)
    p.add_argument("--version", required=True)
    p.add_argument("--index", action="append")
    p.add_argument("--base-url", default=None)
    p.add_argument("--hosts", default=None)
    p.set_defaults(fn=cmd_manifest)

    p = sub.add_parser("verify")
    p.add_argument("--manifest", required=True)
    p.add_argument("--dir", required=True)
    p.set_defaults(fn=cmd_verify)

    p = sub.add_parser("verify-package")
    p.add_argument("package")
    p.add_argument("--dir", required=True)
    p.set_defaults(fn=cmd_verify_package)

    args = ap.parse_args()
    return args.fn(args)


if __name__ == "__main__":
    sys.exit(main())
