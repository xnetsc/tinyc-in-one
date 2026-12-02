#!/usr/bin/env python3
"""Compile, run and value-diff the generated macro probes.

Invoked by tests/run_macro_probes.sh with the work directory the
generator filled.  For every probe TU in the manifest:

  - compile and link it with the target's packaged compiler
    (build/dist/<triple>/bin/tinyc) against its staged sysroot;
  - where the target executes on this machine, run it;
  - where a reference compiler with reference headers exists,
    compile the probe's .ref twin (the same statements under
    #ifdef guards) with the reference, run it the same way, and
    require every reference output line to appear in the packaged
    output with the same value.  Packaged-only lines are macros
    the reference headers do not define; they are counted and
    listed, never failed.

Execution faces here: linux-gnu natively / qemu-user,
aarch64-linux-android under qemu with the extracted Bionic
rootfs, x86_64-windows under wine when present.  Other targets
are compile+link only in this driver; their value execution
belongs to the platform CI legs named in
tests/run_macro_probes.sh.
"""
import concurrent.futures
import json
import os
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(
    os.path.abspath(__file__)), ".."))
DIST = os.path.join(ROOT, "build", "dist")
NDK = os.environ.get("ANDROID_NDK_HOME",
                     os.path.expanduser(
                         "~/workspace/envs/android-toolchain/sdk/ndk"))

DIST_TRIPLE = {"x86_64-windows": "x86_64-w64-mingw32"}
ONLY = set()


def sh(cmd, timeout=120):
    r = subprocess.run(cmd, capture_output=True, text=True,
                       errors="replace", timeout=timeout)
    return r.returncode, r.stdout, r.stderr


def qemu_android_rootfs():
    # the same rootfs location the android qemu suite uses
    p = os.path.join(ROOT, "tests", "android_rootfs.py")
    rootfs = os.path.join(ROOT, "build", "android-arm64-qemu",
                          "rootfs")
    if not os.path.exists(p):
        return ""
    if os.path.exists(os.path.join(rootfs,
                                    ".tinyc-android-rootfs")):
        return rootfs
    rc, _, _ = sh([sys.executable, p, rootfs,
                   os.path.join(ROOT, "build", "android-sysimg")],
                  timeout=1800)
    return rootfs if rc == 0 else ""


ANDROID_ROOTFS = None  # lazy


def runner_for(target):
    """Returns (kind, prefix): kind 'run' with a command prefix,
    'android-qemu', or 'none'."""
    global ANDROID_ROOTFS
    if target == "x86_64-linux-gnu":
        return ("run", [])
    if target == "aarch64-linux-gnu":
        return ("run", ["qemu-aarch64", "-L", "/usr/aarch64-linux-gnu"])
    if target == "riscv64-linux-gnu":
        return ("run", ["qemu-riscv64", "-L", "/usr/riscv64-linux-gnu"])
    if target == "aarch64-linux-android":
        if ANDROID_ROOTFS is None:
            ANDROID_ROOTFS = qemu_android_rootfs()
        if ANDROID_ROOTFS:
            return ("android-qemu", ANDROID_ROOTFS)
        return ("none", None)
    if target == "x86_64-windows":
        rc, _, _ = sh(["which", "wine"])
        if rc == 0:
            return ("run", ["wine"])
        return ("none", None)
    if target == "wasm32-wasi":
        rc, _, _ = sh(["which", "node"])
        if rc == 0:
            return ("run", ["node", os.path.join(
                ROOT, "tests", "wasm_simd", "wasm_harness.mjs")])
        return ("none", None)
    return ("none", None)


def reference_for(target):
    """(cc, run-prefix) for the reference build, or None."""
    if target == "x86_64-linux-gnu":
        return ("gcc", [])
    if target == "aarch64-linux-gnu":
        return ("aarch64-linux-gnu-gcc",
                ["qemu-aarch64", "-L", "/usr/aarch64-linux-gnu"])
    if target == "riscv64-linux-gnu":
        return ("riscv64-linux-gnu-gcc",
                ["qemu-riscv64", "-L", "/usr/riscv64-linux-gnu"])
    if target in ("aarch64-linux-android", "x86_64-linux-android"):
        clang = os.path.join(
            NDK, "toolchains", "llvm", "prebuilt", "linux-x86_64",
            "bin", "clang")
        if not os.path.exists(clang):
            return None
        arch = "aarch64" if target.startswith("aarch64") else "x86_64"
        kind, prefix = runner_for(target)
        return ("%s --target=%s-linux-android30" % (clang, arch),
                prefix if kind != "none" else None)
    if target == "x86_64-windows":
        kind, prefix = runner_for(target)
        return ("x86_64-w64-mingw32-gcc",
                prefix if kind != "none" else None)
    return None


def run_binary(target, binary):
    kind, prefix = runner_for(target)
    if kind == "none":
        return None, ""
    if kind == "android-qemu":
        env = dict(os.environ)
        cmd = ["qemu-aarch64", "-L", prefix,
               "-E", "LD_LIBRARY_PATH=/system/lib64:"
                     "/apex/com.android.runtime/lib64/bionic",
               binary]
        try:
            r = subprocess.run(cmd, capture_output=True, text=True,
                               timeout=120, env=env,
                               stdin=subprocess.DEVNULL)
        except subprocess.TimeoutExpired:
            return None, ""
        return r.returncode, r.stdout
    try:
        # probes are non-interactive: never inherit the
        # terminal as stdin, or a probe that reads a stream
        # (getc on a zeroed FILE object, whose fd reads as 0)
        # blocks on input instead of seeing EOF
        r = subprocess.run(prefix + [binary], capture_output=True,
                           text=True, errors="replace",
                           timeout=120, stdin=subprocess.DEVNULL)
    except subprocess.TimeoutExpired:
        return None, ""
    return r.returncode, r.stdout


def do_probe(work, m):
    target = m["target"]
    triple = DIST_TRIPLE.get(target, target)
    tcc = os.path.join(DIST, triple, "bin", "tinyc")
    probe = os.path.join(work, "probes", m["probe"])
    outdir = os.path.join(work, "bin", target, m["flavor"])
    os.makedirs(outdir, exist_ok=True)
    base = os.path.join(outdir, os.path.basename(m["header"]))
    binary = base + ".prog"
    res = {"target": target, "header": m["header"],
           "flavor": m["flavor"], "macros": len(m["macros"]),
           "status": "ok", "detail": ""}
    tcc_args = []
    # headers that only parse under a target configuration
    # flag (the classifier's HEADER_CFLAGS in
    # scan_macro_coverage.py): the probe compiles under the
    # same flags it was classified under
    tcc_args += {"riscv_vector.h": ["-march=rv64gcv"]}.get(
        m["header"], [])
    if target == "wasm32-wasi":
        # freestanding module: the wasm32 compiler has no
        # object output and no crt files in its staging
        tcc_args += ["-nostdlib"]
        staged = os.path.join(DIST, triple, "lib", "tcc",
                              "include", m["header"])
        if not os.path.exists(staged):
            # the default-library headers live in
            # wasm-backend/include (the browser package's
            # sysroot is assembled from there)
            tcc_args += ["-I", os.path.join(
                ROOT, "wasm-backend", "include")]
    link = [tcc] + tcc_args + [probe, "-o", binary]
    if target.endswith(("-linux-gnu", "-linux-android")):
        # the tgmath and math probes call libm functions; the
        # android targets need the same explicit -lm the
        # linux-gnu targets get
        link.append("-lm")
    if target == "x86_64-windows":
        # the PE target links msvcrt and kernel32 by default;
        # the other import definitions the package ships are
        # named explicitly, as in any Windows build
        link += ["-luser32", "-lgdi32", "-lws2_32", "-lbcrypt",
                 "-ladvapi32", "-lversion", "-lwinspool",
                 "-lopengl32"]
    rc, _, err = sh(link)
    if rc != 0:
        res["status"] = "compile-fail"
        res["detail"] = "\n".join(err.strip().splitlines()[:4])
        return res
    kind, _ = runner_for(target)
    if kind == "none" or "--compile-only" in sys.argv:
        res["status"] = "compiled"
        return res
    rc, out = run_binary(target, binary)
    if rc is None or rc != 0:
        res["status"] = "run-fail"
        res["detail"] = "exit %s" % rc
        return res
    ref = reference_for(target)
    if not ref:
        res["status"] = "ran"
        return res
    cc, _ = ref
    refbin = base + ".refprog"
    refcmd = cc.split() + [probe + ".ref", "-o", refbin]
    if target.endswith("-linux-gnu"):
        refcmd.append("-lm")
    rc2, _, err2 = sh(refcmd)
    if rc2 != 0:
        res["status"] = "ran"
        res["detail"] = "reference build failed (not a product " \
                        "failure): %s" % err2.strip().splitlines()[-1:]
        return res
    rc2, rout = run_binary(target, refbin)
    if rc2 is None or rc2 != 0:
        res["status"] = "ran"
        res["detail"] = "reference run failed (exit %s)" % rc2
        return res
    mine = {}
    for line in out.splitlines():
        parts = line.split(" ", 2)
        if len(parts) >= 2:
            mine[parts[0]] = line
    bad = []
    for line in rout.splitlines():
        parts = line.split(" ", 2)
        if len(parts) < 2:
            continue
        name = parts[0]
        if name not in mine:
            bad.append("%s: missing (reference: %s)" % (name, line))
        elif mine[name] != line:
            bad.append("%s: packaged '%s' vs reference '%s'"
                       % (name, mine[name], line))
    extra = [n for n in mine if n not in
             {ln.split(" ", 2)[0] for ln in rout.splitlines()
              if len(ln.split(" ", 2)) >= 2}]
    res["extra"] = len(extra)
    if bad:
        res["status"] = "value-fail"
        res["detail"] = "\n".join(bad[:6])
    else:
        res["status"] = "diffed"
    return res


def main():
    work = sys.argv[1]
    only = {a for a in sys.argv[2:] if not a.startswith("--")}
    manifest = json.load(open(os.path.join(work, "probes",
                                           "manifest.json")))
    if only:
        manifest = [m for m in manifest if m["target"] in only]
    from collections import Counter
    counts = Counter()
    fails = []
    extra_total = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as ex:
        for res in ex.map(lambda m: do_probe(work, m), manifest):
            counts[res["status"]] += 1
            extra_total += res.get("extra", 0)
            if res["status"] in ("compile-fail", "run-fail",
                                 "value-fail"):
                fails.append(res)
    print("macro-probes: %d TUs: %s; packaged-only value lines: %d"
          % (len(manifest),
             ", ".join("%s %d" % kv for kv in sorted(counts.items())),
             extra_total))
    for f in fails[:30]:
        print("FAIL %s %s %s: %s" % (f["target"], f["header"],
                                     f["flavor"], f["detail"]))
    if len(fails) > 30:
        print("... and %d more failures" % (len(fails) - 30))
    with open(os.path.join(work, "failures.json"), "w") as fh:
        json.dump(fails, fh, indent=1)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
