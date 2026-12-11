#!/usr/bin/env python3
"""Per-target content hashes for the single-source gate.

Target-side content (sysroot headers, libtcc1.a, the bundled
default libraries and licenses, crt/link stubs) is built once
per target and embedded byte-identically into every host
package. This tool emits a sha256 manifest of one tree's target
content and compares manifests across trees:

    target_hashes.py emit --layout dist --root build/dist \
        --label linux-x64-dist --out hashes.json
    target_hashes.py emit --layout stage --root <package root> \
        --label windows-npm --out hashes.json
    target_hashes.py emit --layout aar \
        --root packages/android/src/main/assets \
        --label aar --out hashes.json
    target_hashes.py emit --layout envelope \
        --root packages/browser/sysroot \
        --label browser --out hashes.json
    target_hashes.py emit --layout components \
        --root packages/npm/components-out \
        --label components --out hashes.json
    target_hashes.py merge hashes-a.json hashes-b.json \
        --label merged --layout aar --out hashes.json
    target_hashes.py compare hashes-a.json hashes-b.json [...]

Keys are normalized to the single-source dist layout
("include/...", "lib/...", "manifest.json") so different
package layouts compare directly:

  dist     <root>/<target>/{include,lib}/** and manifest.json
  stage    <root>/sysroot/<target>/** (already in dist shape)
  aar      the Android assets: toolchain/<target>/ and
           sysroot/<target>/ are mapped onto the dist paths
           they were staged from (the family header tree is
           lib/tcc/include-libc, the family lib tree is
           lib/tcc/libc for the ELF families, lib/tcc/win32
           for the PE target, lib/tcc/lib for darwin stubs and
           libraries). The AAR sysroot include tree is staged
           from two dist trees: the family header tree plus,
           at its top level, the embedder headers libtcc.h and
           tinyc_io.h from the dist's top-level include/ (the
           Android build stages them there and cmp-asserts them
           against the dist), so those two names keep their
           dist keys ("include/...") instead of the family
           prefix. The toolchain lib/ of the ELF targets also
           carries the crt objects (CRT_OBJECTS) that the
           Android build stages from the family lib tree next
           to libtcc1.a, because the device-side crt search
           consults only that directory; they keep their dist
           keys ("lib/tcc/libc/..."), and since the sysroot
           lib/ stages the same dist files, emit verifies that
           both staged copies of each crt object are present
           and byte-identical.
  envelope the browser sysroot envelopes, one opaque file per
           target (key "envelope")
  components the round-212 sysroot component archives in a
           components-out directory: each archive's entries
           (sysroot/<target>/<rel>) are hashed under their dist
           keys (<rel>), so an archive compares directly against
           the staged tree it was cut from. The round-213 svcimg
           archives (one service image per flat target) merge
           into the same target map under the same keys.

Compare rules: two manifests of copy layouts (dist/stage) must
agree on the full key set and every hash. An aar manifest is a
subset layout: every key it carries must match, and every
archive (.a) key of the other side except lib/libtcc.a (the
embedder library, which the AAR replaces with its .so bodies)
must be present in it; keys the AAR does not embed are listed,
not failed. Since round 212 the Android distribution is the AAR
body plus the on-demand component archives, so the CI step
merges the aar manifest with the Android components manifest
(the merge fails if a key both carriers hold disagrees) and
compares the union against the full manifests under the aar
rule: the per-target sysroot manifest and the target content
the AAR's device trees stage only a subset of (the x86_64
bounds-check/backtrace objects, the staged lib/libtcc.a) are
carried by the sysroot component archives, byte-identical to
the staged content. An envelope manifest compares per target
on its single "envelope" key only. A components manifest
compared against a copy layout must agree on every key it
carries. One key family is classified uniformly in every
comparison, the aar subset rule and the merged AAR union
included: the round-210 flat sysroot duplicates
(lib/tcc/targets/<target>/sysroot/**), which round 212 excludes
from hosted components by design and which the AAR does not
embed. A copy-side key of that family that the other side
lacks is listed, not failed - but only with coverage evidence:
each duplicate is a byte copy of the origin target's own file
(the key with the targets/<target>/sysroot prefix stripped),
and both manifests must carry that origin file with the
duplicate's hash. A duplicate whose origin is missing or
differs on either side fails: the duplicate may be absent by
design, the origin may not. An aar manifest compared against a components manifest is a
pair of complementary carriers of the same single-source
content, not two copies of it: only the keys both hold are
checked (they must agree), and keys held by one side only are
listed, not failed - each side's coverage is policed by its
own comparison against the copy layouts. Two aar manifests
(the raw assets manifest and the merged union, both swept
into the release gate) compare under the same complementary
discipline: shared keys must agree, and a key only one side
holds is listed only when a components manifest in the same
comparison carries it for the target with the same hash,
and fails otherwise.
"""
import argparse
import hashlib
import json
import os
import sys

TARGETS = [
    "x86_64-linux-gnu", "aarch64-linux-gnu", "riscv64-linux-gnu",
    "x86_64-w64-mingw32", "aarch64-linux-android",
    "x86_64-linux-android", "arm64-apple-darwin",
    "x86_64-apple-darwin", "wasm32-wasi",
    "x86_64-none", "aarch64-none", "riscv64-none",
]


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def hash_tree(base, prefix, out):
    for dirpath, dirnames, filenames in os.walk(base):
        dirnames.sort()
        for name in sorted(filenames):
            p = os.path.join(dirpath, name)
            rel = os.path.relpath(p, base).replace(os.sep, "/")
            out[prefix + rel] = sha256_file(p)


# The embedder headers: staged by the Android build from the
# dist's top-level include/ into the AAR sysroot include tree
# (and cmp-asserted against the dist there), so in the AAR
# manifest they keep their dist keys.
EMBEDDER_HEADERS = ("libtcc.h", "tinyc_io.h")


# The ELF crt objects: staged by the Android build from the
# dist's family lib tree (lib/tcc/libc/) into the AAR toolchain
# lib/ next to libtcc1.a, because the device-side crt search
# (tccelf_add_crtbegin/crtend) consults only that directory.
# The names are exactly the ones tccelf.c requests per target
# family. In the AAR manifest they keep their dist keys, and
# emit_aar checks the toolchain copy against the sysroot copy
# of the same dist file (the sysroot lib/ stages the whole
# family lib tree).
CRT_OBJECTS = {
    "aarch64-linux-android": ("crtbegin_dynamic.o", "crtbegin_so.o",
                              "crtend_android.o", "crtend_so.o"),
    "x86_64-linux-android": ("crtbegin_dynamic.o", "crtbegin_so.o",
                             "crtend_android.o", "crtend_so.o"),
    "x86_64-linux-gnu": ("crt1.o", "crti.o", "crtn.o"),
    "aarch64-linux-gnu": ("crt1.o", "crti.o", "crtn.o"),
    "riscv64-linux-gnu": ("crt1.o", "crti.o", "crtn.o"),
}


def hash_tree_mapped(base, keyfn, out):
    for dirpath, dirnames, filenames in os.walk(base):
        dirnames.sort()
        for name in sorted(filenames):
            p = os.path.join(dirpath, name)
            rel = os.path.relpath(p, base).replace(os.sep, "/")
            out[keyfn(rel)] = sha256_file(p)


def emit_dist(root):
    targets = {}
    for t in TARGETS:
        tdir = os.path.join(root, t)
        if not os.path.isdir(tdir):
            continue
        files = {}
        for sub in ("include", "lib"):
            sdir = os.path.join(tdir, sub)
            if os.path.isdir(sdir):
                hash_tree(sdir, sub + "/", files)
        mf = os.path.join(tdir, "manifest.json")
        if os.path.isfile(mf):
            files["manifest.json"] = sha256_file(mf)
        targets[t] = files
    return targets


def emit_stage(root):
    targets = {}
    sroot = os.path.join(root, "sysroot")
    for t in TARGETS:
        tdir = os.path.join(sroot, t)
        if not os.path.isdir(tdir):
            continue
        files = {}
        hash_tree(tdir, "", files)
        targets[t] = files
    return targets


def emit_aar(root):
    targets = {}
    problems = []
    for t in TARGETS:
        tc = os.path.join(root, "toolchain", t)
        sr = os.path.join(root, "sysroot", t)
        if not os.path.isdir(tc) and not os.path.isdir(sr):
            continue
        files = {}
        crt_toolchain = {}
        crt_sysroot = {}
        # Toolchain assets: the builtin headers are the dist's
        # lib/tcc/include tree (for the win32 target they are
        # staged inside the win32 tree); lib/ holds libtcc1.a
        # (and runmain.o for the android targets), the ELF
        # targets' crt objects (CRT_OBJECTS, staged there from
        # lib/tcc/libc/) plus, for darwin, the .tbd stubs and
        # bundled libraries of lib/tcc/lib.
        inc = os.path.join(tc, "include")
        if os.path.isdir(inc):
            if t == "x86_64-w64-mingw32":
                hash_tree(inc, "lib/tcc/win32/include/", files)
            else:
                hash_tree(inc, "lib/tcc/include/", files)
        lib = os.path.join(tc, "lib")
        if os.path.isdir(lib):
            for name in sorted(os.listdir(lib)):
                p = os.path.join(lib, name)
                if not os.path.isfile(p):
                    continue
                if t.endswith("-apple-darwin") and \
                        name not in ("libtcc1.a", "runmain.o"):
                    files["lib/tcc/lib/" + name] = sha256_file(p)
                elif t == "x86_64-w64-mingw32":
                    # The win32 toolchain lib/ holds the same
                    # libtcc1.a the win32 tree mapping below
                    # accounts at its dist path; skip the
                    # duplicate.
                    continue
                elif name in CRT_OBJECTS.get(t, ()):
                    # Staged from the family lib tree; keeps
                    # its dist key. The sysroot copy of the
                    # same file is cross-checked below.
                    crt_toolchain[name] = sha256_file(p)
                    files["lib/tcc/libc/" + name] = crt_toolchain[name]
                else:
                    files["lib/tcc/" + name] = sha256_file(p)
        win = os.path.join(tc, "win32")
        if os.path.isdir(win):
            hash_tree(win, "lib/tcc/win32/", files)
        # Sysroot assets, mapped back to the dist trees they
        # were staged from. The include tree is staged from the
        # family header tree, except its top-level embedder
        # headers (EMBEDDER_HEADERS), which the Android build
        # stages from the dist's top-level include/ into the
        # same directory; those keep their dist keys.
        sinc = os.path.join(sr, "include")
        if os.path.isdir(sinc):
            if t == "x86_64-w64-mingw32":
                family = "lib/tcc/win32/include/"
            elif t == "wasm32-wasi":
                family = "lib/tcc/include/"
            else:
                family = "lib/tcc/include-libc/"

            def sysroot_key(rel, family=family):
                if "/" not in rel and rel in EMBEDDER_HEADERS:
                    return "include/" + rel
                return family + rel

            hash_tree_mapped(sinc, sysroot_key, files)
        slib = os.path.join(sr, "lib")
        if os.path.isdir(slib):
            if t == "x86_64-w64-mingw32":
                hash_tree(slib, "lib/tcc/win32/lib/", files)
            else:
                hash_tree(slib, "lib/tcc/libc/", files)
                for name in CRT_OBJECTS.get(t, ()):
                    p = os.path.join(slib, name)
                    if os.path.isfile(p):
                        crt_sysroot[name] = sha256_file(p)
        # The crt objects are staged twice from the same dist
        # files (toolchain lib/ and sysroot lib/); both copies
        # must be present and byte-identical, so the manifest
        # hash recorded above stands for either of them.
        for name in CRT_OBJECTS.get(t, ()):
            key = "lib/tcc/libc/" + name
            if name not in crt_toolchain:
                problems.append(
                    f"{t}: {key} missing from the AAR toolchain lib")
            elif name not in crt_sysroot:
                problems.append(
                    f"{t}: {key} missing from the AAR sysroot lib")
            elif crt_toolchain[name] != crt_sysroot[name]:
                problems.append(
                    f"{t}: {key} staged copies in the AAR disagree "
                    f"(toolchain lib vs sysroot lib)")
        targets[t] = files
    if problems:
        for p in problems:
            print(f"MISMATCH: {p}")
        print(f"target content gate: {len(problems)} AAR-internal "
              f"mismatch(es)")
        sys.exit(1)
    return targets


# Dist triple -> browser target name (the browser package
# uses the windows name for the mingw target).
BROWSER_NAME = {"x86_64-w64-mingw32": "x86_64-windows"}


def emit_envelope(root):
    targets = {}
    for t in TARGETS:
        bt = BROWSER_NAME.get(t, t)
        p = os.path.join(root, f"sysroot-{bt}.tinyc.js")
        if os.path.isfile(p):
            targets[t] = {"envelope": sha256_file(p)}
    return targets


def emit_components(root):
    """Hash the sysroot component archives of a components-out
    directory under dist keys: an entry sysroot/<target>/<rel>
    keys as <rel>, the same key the stage layout gives that file,
    so the archive's content compares directly against the staged
    tree (and the single-source dist) it was cut from. A flat
    target's service image travels in its own svcimg archive
    (round 213) under the same sysroot/<target>/ entry path, so
    its entries merge into the same target map."""
    import tarfile
    targets = {}
    for t in TARGETS:
        files = {}
        for prefix in (f"tinyc-sysroot-{t}-", f"tinyc-svcimg-{t}-"):
            cands = sorted(f for f in os.listdir(root)
                           if f.startswith(prefix)
                           and f.endswith(".tar.gz"))
            if not cands:
                continue
            with tarfile.open(os.path.join(root, cands[0])) as tf:
                for m in tf.getmembers():
                    if not m.isfile():
                        continue
                    name = m.name
                    head = f"sysroot/{t}/"
                    rel = name[len(head):] if name.startswith(head) else name
                    files[rel] = hashlib.sha256(
                        tf.extractfile(m).read()).hexdigest()
        if files:
            targets[t] = files
    return targets


EMITTERS = {"dist": emit_dist, "stage": emit_stage,
            "aar": emit_aar, "envelope": emit_envelope,
            "components": emit_components}
COPY_LAYOUTS = ("dist", "stage")

# The one key family a carrier legitimately lacks against the
# staged tree: round 210's per-target sysroot duplicates inside
# the flat targets' lib/tcc (lib/tcc/targets/<T>/sysroot/**),
# excluded from hosted components by the round-212 shape and
# not embedded in the AAR either. Each duplicate is a byte copy
# of the origin target's own file: the key with the
# targets/<T>/sysroot prefix stripped, in <T>'s own map.
def _flat_sysroot_copy_origin(key):
    parts = key.split("/")
    if (len(parts) >= 6 and parts[0] == "lib" and parts[1] == "tcc"
            and parts[2] == "targets" and parts[4] == "sysroot"):
        return parts[3], "/".join(parts[5:])
    return None


def _is_flat_sysroot_copy(key):
    return _flat_sysroot_copy_origin(key) is not None


def _flat_copy_covered(a, b, key, h):
    """Coverage evidence for excluding a flat sysroot duplicate
    (hash h on the side that carries it): both manifests must
    carry the origin target's own file with the same hash. The
    duplicate may be absent by design; the origin may not be
    absent or different on either side."""
    origin = _flat_sysroot_copy_origin(key)
    if origin is None:
        return False
    ot, rel = origin
    for m in (a, b):
        files = m["targets"].get(ot)
        if files is None or files.get(rel) != h:
            return False
    return True


def _components_covered(carriers, t, key, h):
    """Coverage evidence for a key one aar manifest holds and
    another lacks: a components manifest in the same comparison
    carries the key for the target with the same hash (the
    complementary component carrier attests the content).
    Returns the covering manifest's label, or None."""
    for m in carriers:
        if m["layout"] != "components":
            continue
        files = m["targets"].get(t)
        if files is not None and files.get(key) == h:
            return m["label"]
    return None


def compare_pair(a, b, carriers=()):
    """Return (failures, notes) for two manifests. carriers is
    the full manifest set of the comparison, used only as
    coverage evidence by the aar/aar rule."""
    failures, notes = [], []
    la, lb = a["label"], b["label"]
    targets = sorted(set(a["targets"]) | set(b["targets"]))
    for t in targets:
        fa = a["targets"].get(t)
        fb = b["targets"].get(t)
        if fa is None or fb is None:
            if a["layout"] == "envelope" or b["layout"] == "envelope":
                continue
            # An aar/components pair holds complementary carriers
            # of the same content: a target only one of them
            # carries is listed, not failed (each side's coverage
            # is policed against the copy layouts).
            if {a["layout"], b["layout"]} == {"aar", "components"}:
                notes.append(
                    f"{t}: present in "
                    f"{la if fa is not None else lb} only "
                    f"(complementary AAR/component carriers)")
                continue
            # Round 212: the AAR bundles only its two android self
            # targets; a target absent from the aar side is a
            # component target, listed, not failed. A target the
            # AAR carries but the copy side lacks still fails.
            if fa is None and a["layout"] == "aar":
                notes.append(
                    f"{t}: not embedded in the AAR (component target)")
                continue
            if fb is None and b["layout"] == "aar":
                notes.append(
                    f"{t}: not embedded in the AAR (component target)")
                continue
            failures.append(
                f"{t}: present in {la if fa is not None else lb} only")
            continue
        if a["layout"] == "envelope" or b["layout"] == "envelope":
            for k in set(fa) & set(fb):
                if fa[k] != fb[k]:
                    failures.append(f"{t}: {k} differs ({la} vs {lb})")
            continue
        comp_side = None
        if a["layout"] == "components" and b["layout"] in COPY_LAYOUTS:
            comp_side, copy_side = (fa, fb), (fb, fa)
        elif b["layout"] == "components" and a["layout"] in COPY_LAYOUTS:
            comp_side, copy_side = (fb, fa), (fa, fb)
        if comp_side is not None:
            cfiles, kfiles = comp_side[0], copy_side[0]
            for k in sorted(set(cfiles) & set(kfiles)):
                if cfiles[k] != kfiles[k]:
                    failures.append(f"{t}: {k} differs ({la} vs {lb})")
            for k in sorted(set(kfiles) - set(cfiles)):
                if _is_flat_sysroot_copy(k) and \
                        _flat_copy_covered(a, b, k, kfiles[k]):
                    notes.append(
                        f"{t}: {k} not in the sysroot component "
                        f"(flat sysroot duplicate, excluded by design)")
                elif _is_flat_sysroot_copy(k):
                    ot, rel = _flat_sysroot_copy_origin(k)
                    failures.append(
                        f"{t}: {k} missing from the sysroot component "
                        f"(flat sysroot duplicate, origin {ot}: {rel} "
                        f"not covered)")
                else:
                    failures.append(
                        f"{t}: {k} missing from the sysroot component")
            for k in sorted(set(cfiles) - set(kfiles)):
                failures.append(
                    f"{t}: {k} in the sysroot component but not in "
                    f"the staged content")
            continue
        if {a["layout"], b["layout"]} == {"aar", "components"}:
            # Complementary carriers of the same single-source
            # content (the AAR body and the on-demand component
            # archives), not two copies of it: only the keys both
            # hold are checked here. One-sided keys are listed,
            # not failed; each side's coverage is policed by its
            # own comparison against the copy layouts (the aar
            # subset rule, the components rule).
            for k in sorted(set(fa) & set(fb)):
                if fa[k] != fb[k]:
                    failures.append(f"{t}: {k} differs ({la} vs {lb})")
            for k in sorted(set(fa) - set(fb)):
                notes.append(
                    f"{t}: {k} carried by {la} only "
                    f"(complementary carriers)")
            for k in sorted(set(fb) - set(fa)):
                notes.append(
                    f"{t}: {k} carried by {lb} only "
                    f"(complementary carriers)")
            continue
        aar_side = None
        if a["layout"] == "aar" and b["layout"] in COPY_LAYOUTS:
            aar_side, copy_side = (fa, fb), (fb, fa)
        elif b["layout"] == "aar" and a["layout"] in COPY_LAYOUTS:
            aar_side, copy_side = (fb, fa), (fa, fb)
        if aar_side is not None:
            afiles, cfiles = aar_side[0], copy_side[0]
            for k in sorted(set(afiles) & set(cfiles)):
                if afiles[k] != cfiles[k]:
                    failures.append(f"{t}: {k} differs ({la} vs {lb})")
            for k in sorted(set(cfiles) - set(afiles)):
                if _is_flat_sysroot_copy(k) and \
                        _flat_copy_covered(a, b, k, cfiles[k]):
                    notes.append(
                        f"{t}: {k} not embedded in the AAR "
                        f"(flat sysroot duplicate, excluded by design)")
                elif _is_flat_sysroot_copy(k):
                    ot, rel = _flat_sysroot_copy_origin(k)
                    failures.append(
                        f"{t}: {k} missing from the AAR manifest "
                        f"(flat sysroot duplicate, origin {ot}: {rel} "
                        f"not covered)")
                elif k.endswith(".a") and k != "lib/libtcc.a":
                    failures.append(
                        f"{t}: {k} missing from the AAR manifest")
                else:
                    notes.append(f"{t}: {k} not embedded in the AAR")
            for k in sorted(set(afiles) - set(cfiles)):
                failures.append(
                    f"{t}: {k} in the AAR but not in the single-source "
                    f"content")
            continue
        if a["layout"] == "aar" and b["layout"] == "aar":
            # Two aar manifests: the release gate compares the
            # raw assets manifest against the merged AAR union
            # (the raw manifest merged with the Android
            # components manifest). Keys both sides hold must
            # agree. A key only one side holds is the union's
            # component-carried complement: listed only with
            # coverage evidence - a components manifest in this
            # comparison carries the key for the target with
            # the same hash - and failed otherwise. The raw
            # side's own coverage is policed by the aar subset
            # rule against the copy layouts, the complement's
            # by the components rule.
            for k in sorted(set(fa) & set(fb)):
                if fa[k] != fb[k]:
                    failures.append(f"{t}: {k} differs ({la} vs {lb})")
            for holder, hfiles, missing, ofiles in (
                    (la, fa, lb, fb), (lb, fb, la, fa)):
                for k in sorted(set(hfiles) - set(ofiles)):
                    carrier = _components_covered(
                        carriers, t, k, hfiles[k])
                    if carrier is not None:
                        notes.append(
                            f"{t}: {k} carried by {holder} only "
                            f"(complementary carriers, covered by "
                            f"{carrier})")
                    else:
                        failures.append(
                            f"{t}: {k} missing from {missing} "
                            f"(not covered by any components "
                            f"manifest)")
            continue
        # Copy layouts: full key-set and hash equality, with
        # the flat sysroot duplicate classification applied to
        # keys one side lacks.
        for k in sorted(set(fa) | set(fb)):
            if k in fa and k in fb:
                if fa[k] != fb[k]:
                    failures.append(f"{t}: {k} differs ({la} vs {lb})")
                continue
            holder, missing = (fa, lb) if k in fa else (fb, la)
            if _is_flat_sysroot_copy(k) and \
                    _flat_copy_covered(a, b, k, holder[k]):
                notes.append(
                    f"{t}: {k} not in {missing} "
                    f"(flat sysroot duplicate, excluded by design)")
            elif _is_flat_sysroot_copy(k):
                ot, rel = _flat_sysroot_copy_origin(k)
                failures.append(
                    f"{t}: {k} missing from {missing} "
                    f"(flat sysroot duplicate, origin {ot}: {rel} "
                    f"not covered)")
            else:
                failures.append(f"{t}: {k} missing from {missing}")
    return failures, notes


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    pe = sub.add_parser("emit")
    pe.add_argument("--layout", required=True, choices=sorted(EMITTERS))
    pe.add_argument("--root", required=True)
    pe.add_argument("--label", required=True)
    pe.add_argument("--out", required=True)
    pm = sub.add_parser("merge")
    pm.add_argument("files", nargs="+")
    pm.add_argument("--label", required=True)
    pm.add_argument("--layout", required=True)
    pm.add_argument("--out", required=True)
    pc = sub.add_parser("compare")
    pc.add_argument("files", nargs="+")
    args = ap.parse_args()

    if args.cmd == "emit":
        if not os.path.isdir(args.root):
            sys.exit(f"root not found: {args.root}")
        targets = EMITTERS[args.layout](args.root)
        if not targets:
            sys.exit(f"no target content found under {args.root}")
        doc = {"label": args.label, "layout": args.layout,
               "targets": targets}
        with open(args.out, "w") as f:
            json.dump(doc, f, indent=1, sort_keys=True)
            f.write("\n")
        n = sum(len(v) for v in targets.values())
        print(f"{args.label}: {len(targets)} targets, {n} files "
              f"({args.layout}) -> {args.out}")
        return

    if args.cmd == "merge":
        # Union of complementary carriers (e.g. the AAR body and
        # the Android component archives) into one manifest. A
        # key two inputs both hold must carry the same hash: the
        # same file with different bytes in two carriers is a
        # real inconsistency and fails the merge.
        targets = {}
        failures = []
        for p in args.files:
            with open(p) as f:
                doc = json.load(f)
            for t, files in doc["targets"].items():
                tgt = targets.setdefault(t, {})
                for k, h in files.items():
                    if k in tgt and tgt[k] != h:
                        failures.append(
                            f"{t}: {k} differs across the merge "
                            f"inputs")
                    tgt[k] = h
        if failures:
            for f in failures:
                print(f"MISMATCH: {f}")
            print(f"target content merge: {len(failures)} "
                  f"mismatch(es) across {len(args.files)} manifests")
            sys.exit(1)
        doc = {"label": args.label, "layout": args.layout,
               "targets": targets}
        with open(args.out, "w") as f:
            json.dump(doc, f, indent=1, sort_keys=True)
            f.write("\n")
        n = sum(len(v) for v in targets.values())
        print(f"{args.label}: merged {len(args.files)} manifests, "
              f"{len(targets)} targets, {n} files "
              f"({args.layout}) -> {args.out}")
        return

    docs = []
    for p in args.files:
        with open(p) as f:
            docs.append(json.load(f))
    failures, notes = [], []
    for i in range(len(docs)):
        for j in range(i + 1, len(docs)):
            f2, n2 = compare_pair(docs[i], docs[j], carriers=docs)
            failures.extend(f2)
            notes.extend(n2)
    for note in notes:
        print(f"note: {note}")
    if failures:
        for f in failures:
            print(f"MISMATCH: {f}")
        print(f"target content gate: {len(failures)} mismatch(es) "
              f"across {len(docs)} manifests")
        sys.exit(1)
    print(f"target content gate: all {len(docs)} manifests agree "
          f"per target")


if __name__ == "__main__":
    main()
