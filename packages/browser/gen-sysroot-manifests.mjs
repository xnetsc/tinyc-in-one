#!/usr/bin/env node
/* Regenerate the per-target sysroot manifests
 * (sysroot-manifests/<target>.json) for the native targets
 * from the same sources the native dist is assembled
 * from, so the browser sysroot cannot drift from the dist
 * sysroot:
 *
 *   - includeFiles: the shared TCC builtin set (TCC's own
 *     headers from vendor-tinycc/include and
 *     wasm-backend/include, plus tcclib.h) overlaid by the
 *     target's libc header tree.
 *     The overlay wins on a shared path, mirroring the dist's
 *     search order (include-libc before include). The tree is
 *     the one build.sh copies into the dist's include-libc:
 *       *-linux-gnu     vendor-glibc/<target>/include
 *       *-linux-android vendor-android/include
 *       *-apple-darwin  vendor-darwin/include
 *       x86_64-windows  vendor-tinycc/win32/include
 *       *-none          freestanding-include
 *     The manifest records the tree's repo-relative path in
 *     libcIncludeRoot; the envelope builders resolve an
 *     include/<name> entry in the target's libc root first,
 *     then wasm-backend/include, then vendor-tinycc/include.
 *
 *   - libFiles: libtcc1.a (resolved from the dist build at
 *     envelope time, as before) plus every file of
 *     sysroot-lib/<target>/ -- the generated link inputs whose
 *     own generator (gen_sysroot_lib.py) draws them from the
 *     same platform sources the dist bundles.
 *
 * The wasm32-wasi manifest is not touched: its sysroot is the
 * wasm backend's own header set, not a native target's.
 *
 * Usage: node gen-sysroot-manifests.mjs [--check]
 *   --check: fail if a committed manifest differs from the
 *   generated one, without writing.
 */
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '..', '..');
const manifestsDir = path.join(here, 'sysroot-manifests');
const check = process.argv.includes('--check');

const LIBC_INCLUDE_ROOTS = {
  'x86_64-linux-gnu': 'vendor-glibc/x86_64-linux-gnu/include',
  'aarch64-linux-gnu': 'vendor-glibc/aarch64-linux-gnu/include',
  'riscv64-linux-gnu': 'vendor-glibc/riscv64-linux-gnu/include',
  'aarch64-linux-android': 'vendor-android/include',
  'x86_64-linux-android': 'vendor-android/include',
  'arm64-apple-darwin': 'vendor-darwin/include',
  'x86_64-apple-darwin': 'vendor-darwin/include',
  'x86_64-windows': 'vendor-tinycc/win32/include',
  /* The none targets' libc tree is the freestanding header set
   * build.sh stages into the dists' include-libc. */
  'x86_64-none': 'freestanding-include',
  'aarch64-none': 'freestanding-include',
  'riscv64-none': 'freestanding-include',
};

function walk(dir, base = dir, out = []) {
  for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, e.name);
    if (e.isDirectory()) walk(p, base, out);
    else if (e.isFile()) out.push(path.relative(base, p).split(path.sep).join('/'));
  }
  return out;
}

function loadManifest(target) {
  return JSON.parse(fs.readFileSync(path.join(manifestsDir, `${target}.json`), 'utf8'));
}

/* The shared builtin set: TCC's own headers -- every file of
 * vendor-tinycc/include (the directory the native dist ships
 * as its include/) plus tcclib.h -- and iso646.h, a C standard
 * header the libc trees below mostly do not carry (the native
 * dist lacks it for the same reason; closing that gap on the
 * native side is the standard-header work's, the browser set
 * keeps the header so this host is not the one missing it).
 * Their sources resolve in the target's libc root and the two
 * builtin roots; the order is each manifest's own (see
 * builtinHeadersFirst in gen-sysroot-manifests.mjs consumers):
 * the libc root first, then vendor-tinycc/include, then
 * wasm-backend/include -- except the Android targets, whose
 * dist compilers search the builtin directory before the libc
 * tree, so their manifests set builtinHeadersFirst and
 * vendor-tinycc/include goes first (its stdatomic.h is the one
 * name both trees carry with different content). limits.h,
 * math.h and stdint.h are not listed here: every libc tree
 * carries its own, and the overlay below supplies them. */
const BUILTIN_INCLUDE_FILES = [
  ...fs.readdirSync(path.join(repo, 'vendor-tinycc', 'include')).sort(),
  'iso646.h',
];
const builtinEntries = [
  ...new Set(BUILTIN_INCLUDE_FILES)].map((n) => ({
    path: `/sysroot/include/${n}`, source: `include/${n}`,
  })).concat([
  { path: '/sysroot/include/tcclib.h', source: 'tcclib.h' },
]);

/* Builtin headers a target's set does not carry.  tgmath.h is
 * the one exclusion: its whole content is type-generic wrappers
 * over <math.h> (and the <complex.h> functions), and the
 * cpu-only targets' freestanding set carries neither header, so
 * the wrapper can never resolve there; build.sh's build_none
 * removes it from the none dists' include/ for the same reason,
 * and the two omissions are the same shipped set stated in both
 * places. */
const BUILTIN_EXCLUDE = {
  'x86_64-none': ['tgmath.h'],
  'aarch64-none': ['tgmath.h'],
  'riscv64-none': ['tgmath.h'],
};

let failed = false;
for (const [target, root] of Object.entries(LIBC_INCLUDE_ROOTS)) {
  const manifest = loadManifest(target);
  const absRoot = path.join(repo, root);
  if (!fs.existsSync(absRoot)) {
    console.error(`${target}: libc include root missing: ${root}`);
    failed = true;
    continue;
  }
  const libcPaths = new Set(walk(absRoot));
  const excluded = new Set(BUILTIN_EXCLUDE[target] ?? []);
  const byPath = new Map();
  for (const e of builtinEntries) {
    if (excluded.has(e.path.slice('/sysroot/include/'.length))) continue;
    byPath.set(e.path, e);
  }
  for (const rel of [...libcPaths].sort()) {
    byPath.set(`/sysroot/include/${rel}`, {
      path: `/sysroot/include/${rel}`,
      source: `include/${rel}`,
    });
  }
  manifest.includeFiles = [...byPath.values()].sort(
    (a, b) => (a.path < b.path ? -1 : a.path > b.path ? 1 : 0));
  manifest.libcIncludeRoot = root;
  /* The Android dist compilers bake their include search as
   * builtin directory, libc tree, per-triple libc subtree; the
   * other targets' put the libc tree first. The flag records
   * the Android order in the manifest; the envelope builders
   * read it when they resolve an include/<name> entry. */
  /* The none dists also search the builtin directory before
   * their include-libc (build_none's baked sysinclude order),
   * so their manifests carry the flag too. */
  if (target.endsWith('-linux-android') || target.endsWith('-none')) {
    manifest.builtinHeadersFirst = true;
  } else delete manifest.builtinHeadersFirst;
  /* The bionic tree keeps the kernel asm headers in a
   * per-triple subtree (<triple>/asm/...), which the Android
   * dist compilers carry as a third search root
   * (include-libc/<triple>); the manifest records the matching
   * sysroot directory as an extra include dir for the glue to
   * register next to includeDir. */
  if (target.endsWith('-linux-android')) {
    manifest.extraIncludeDirs = [`/sysroot/include/${target}`];
  } else delete manifest.extraIncludeDirs;

  const sysrootLibDir = path.join(here, 'sysroot-lib', target);
  const libNames = fs.existsSync(sysrootLibDir)
    ? fs.readdirSync(sysrootLibDir).sort() : [];
  manifest.libFiles = [
    { binary: true, path: '/sysroot/lib/libtcc1.a', source: `lib/${target}/libtcc1.a` },
    ...libNames.map((n) => ({
      binary: true, path: `/sysroot/lib/${n}`, source: `lib/${target}/${n}`,
    })),
  ];
  /* The none targets carry three more dist build products next
   * to libtcc1.a -- the platform library, the flat start shim
   * and the compiler library for the target itself (libtcc.a,
   * the library half of the dual form built to run in the flat
   * environment; the cross-target archives and sysroots under
   * the dist's lib/tcc/targets/ are not enumerated here - they
   * are consumed on bare metal, not by the in-browser compiler);
   * the envelope builder resolves them from the dist like
   * libtcc1.a. */
  if (target.endsWith('-none')) {
    manifest.libFiles.push(
      { binary: true, path: '/sysroot/lib/libtinycplat.a', source: `lib/${target}/libtinycplat.a` },
      { binary: true, path: '/sysroot/lib/flatstart.o', source: `lib/${target}/flatstart.o` },
      { binary: true, path: '/sysroot/lib/libtcc.a', source: `lib/${target}/libtcc.a` },
    );
    /* Round 213: the service image is NOT part of the sysroot
     * envelope. It ships as its own component (svcimg-<arch>-none,
     * a separate envelope published next to the sysroot
     * envelopes) and is loaded only when a flat link actually
     * references the service surface (Tinyc.loadServiceImage);
     * the link hook looks for the files in a library path when a
     * flat program references the service, virtualization or
     * secure-world surface. Round 236: the component's content
     * is the deployment pair - the peer service image and its
     * partition plan - so the manifest names both entries here,
     * for the envelope builder and the loader to agree on. */
    const arch = target.slice(0, -'-none'.length);
    manifest.serviceImage = { binary: true, path: `/sysroot/lib/service-${arch}-peer-none.img`, source: `lib/${target}/service-${arch}-peer-none.img` };
    manifest.servicePlan = { binary: true, path: `/sysroot/lib/peerplan-${arch}.bin`, source: `lib/${target}/peerplan-${arch}.bin` };
  } else { delete manifest.serviceImage; delete manifest.servicePlan; }

  const text = JSON.stringify(manifest, null, 2) + '\n';
  const file = path.join(manifestsDir, `${target}.json`);
  if (check) {
    if (fs.readFileSync(file, 'utf8') !== text) {
      console.error(`${target}: manifest differs from its generated form`);
      failed = true;
    }
  } else {
    fs.writeFileSync(file, text);
    console.log(`${target}: ${manifest.includeFiles.length} include files, ` +
      `${manifest.libFiles.length} lib files, libc root ${root}`);
  }
}
process.exit(failed ? 1 : 0);
