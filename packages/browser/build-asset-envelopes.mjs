#!/usr/bin/env node
/* Build the compiler asset envelopes (design §14: every byte the
 * package loads from its origin — library unit files and the
 * compiler's own assets alike — goes through one transport and
 * ships in one form, the envelope file: under file: the transport
 * is classic script injection, so each asset travels as an envelope
 * file that registers its payload in __TINYC_ASSET_REGISTRY__;
 * under http: the same envelope is fetched as text and parsed
 * without being executed. The envelopes are the only shipped form
 * of these assets — no standalone .wasm or glue .mjs is served.
 *
 * Two envelopes are produced:
 *
 *   tcc-<target>.tinyc.js — written next to the compiler module's
 *     intermediate pair. Registers under the key `tcc-<target>`:
 *     { glue, wasm } — the Emscripten glue source text and the
 *     module bytes as base64. loadTinyc builds the module factory
 *     from the glue text and hands the factory the bytes, so
 *     nothing else is fetched.
 *
 *   tcc-<target>-opfs.tinyc.js — the OPFS flavor of the same
 *     compiler (build.sh with OPFS_FLAVOR=1), under the key
 *     `tcc-<target>-opfs`: { glue, wasm, flavor: "opfs" }. The
 *     glue text carries one rewrite (rewritePthreadWorkerUrl
 *     below).
 *
 *   sysroot-<target>.tinyc.js — written into the served sysroot
 *     directory, next to the files it replaces. Registers under the
 *     key `sysroot-<target>`: { files, contentHash } — each sysroot
 *     file's bytes as base64, keyed by its manifest source, and a
 *     SHA-256 hash over those bytes (the canonical form
 *     sysrootContentHash below computes). loadSysroot reads the
 *     entries it needs out of the envelope under both transports;
 *     the loose sysroot files themselves are not retrieved at
 *     runtime.
 *
 *   sysroot-<target>.stamp.tinyc.js — the sysroot envelope's
 *     companion stamp, written next to it. Registers under the key
 *     `sysroot-<target>-stamp`: { contentHash } — the same hash
 *     the envelope payload carries, alone in a tiny file so
 *     loadSysroot can compare it against the stamp recorded in a
 *     persisted virtual FS without retrieving the whole envelope:
 *     a mismatch means the persisted sysroot was staged by a
 *     different sysroot build and is re-extracted (see loadSysroot
 *     in index.mjs). The envelope and the stamp are one output of
 *     this generator: both are written by the same run into the
 *     same directory and read back and verified against each
 *     other before the run succeeds (verifySysrootPair below), so
 *     no caller ever has to produce or copy the stamp as a
 *     separate step.
 *
 *   svcimg-<target>.tinyc.js — the service image envelope (none
 *     targets only), written next to the sysroot envelope when
 *     the manifest carries a serviceImage entry and the image was
 *     staged. Registers under the key `svcimg-<target>`:
 *     { files, contentHash } with the single image file. It is a
 *     separate component: loadSysroot never reads it;
 *     Tinyc.loadServiceImage fetches it on demand when a flat
 *     link references the service surface (round 213).
 *
 * Usage:
 *   node build-asset-envelopes.mjs [--target <target>]
 *     [--assets-dir <dir>]      where tcc-<target>.mjs/.wasm live
 *                               and the compiler envelope is written
 *                               (default: this package's directory)
 *     [--sysroot-src <dir>]     root the manifest sources resolve
 *                               against (default: the same layout
 *                               the sysroot is served from — the
 *                               directory given by --sysroot-out)
 *     [--sysroot-out <dir>]     the served sysroot directory the
 *                               sysroot envelope is written into;
 *                               without it no sysroot envelope is
 *                               built
 *     [--compiler-only]         skip the sysroot envelope
 *     [--sysroot-only]          skip the compiler envelope (for
 *                               callers that only need the sysroot
 *                               envelope and have no compiler module
 *                               pair, e.g. the release job
 *                               regenerating the macOS sysroot
 *                               envelopes from the macOS jobs' dist
 *                               tarballs)
 *
 * build.sh runs this for the compiler envelope after each target
 * build. The sysroot envelope is built wherever the served sysroot
 * is assembled, e.g.:
 *   node build-asset-envelopes.mjs --target wasm32-wasi \
 *     --sysroot-src /path/to/sysroot-sources \
 *     --sysroot-out /path/to/served/sysroot --compiler-only=false
 */
import { createHash } from 'node:crypto';
import { readFileSync, writeFileSync, existsSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));

function parseArgs(argv) {
  const out = { target: 'wasm32-wasi', assetsDir: here, compilerOnly: false, sysrootOnly: false };
  for (let i = 0; i < argv.length; i += 1) {
    const a = argv[i];
    const next = () => {
      i += 1;
      if (i >= argv.length) throw new Error(`${a} needs a value`);
      return argv[i];
    };
    if (a === '--target') out.target = next();
    else if (a === '--flavor') out.flavor = next();
    else if (a === '--assets-dir') out.assetsDir = next();
    else if (a === '--sysroot-src') out.sysrootSrc = next();
    else if (a === '--sysroot-out') out.sysrootOut = next();
    else if (a === '--compiler-only') out.compilerOnly = true;
    else if (a.startsWith('--compiler-only=')) {
      out.compilerOnly = a.endsWith('=true');
    } else if (a === '--sysroot-only') out.sysrootOnly = true;
    else if (a.startsWith('--sysroot-only=')) {
      out.sysrootOnly = a.endsWith('=true');
    } else {
      throw new Error(`unknown argument: ${a}`);
    }
  }
  return out;
}

function envelopeFile(key, payload) {
  return (
    'globalThis.__TINYC_ASSET_REGISTRY__ ??= Object.create(null);\n' +
    `globalThis.__TINYC_ASSET_REGISTRY__[${JSON.stringify(key)}] = ` +
    `${JSON.stringify(payload)};\n`
  );
}

/* The OPFS flavor is a pthread build (build.sh OPFS_FLAVOR=1).
 * Its glue spawns the pthread workers with
 *   new Worker(new URL("<base>.mjs", import.meta.url), ...)
 * — a sibling file next to the glue. The package never serves
 * the glue as a file: buildModuleFromAsset imports the glue text
 * from a blob URL, where that sibling URL names a blob that does
 * not exist and the workers could never start. Point the worker
 * at the glue's own URL instead: imported from a blob, that is
 * the same blob (which the package then keeps alive for the
 * module's lifetime); served as a file, it is the build's own
 * name, exactly what the generated expression resolves to. The
 * expression's shape is Emscripten 3.1.64's; if it changes, the
 * count check fails the build rather than shipping a flavor
 * whose workers cannot start. */
function rewritePthreadWorkerUrl(glue, base) {
  const pattern = new RegExp(
    `new URL\\("${base.replace(/[.]/g, '\\.')}\\.mjs",\\s*import\\.meta\\.url\\)`, 'g');
  const matches = glue.match(pattern) ?? [];
  if (matches.length !== 1) {
    throw new Error(
      `pthread worker URL expression found ${matches.length} times in ` +
      `${base}.mjs (expected exactly 1); the Emscripten glue shape ` +
      `changed — update rewritePthreadWorkerUrl`);
  }
  return glue.replace(pattern, 'new URL(import.meta.url)');
}

/* The sysroot content hash: SHA-256 over the envelope's files
 * map in canonical form — for each manifest source in sorted
 * order, the source name and its base64 text, NUL-separated.
 * Hashing the base64 text hashes the bytes (the encoding is a
 * bijection), and the sorted order makes the value a pure
 * function of the carried file set and contents: any content
 * change in any staged sysroot file, and any change to the set,
 * changes the hash. loadSysroot compares it against the stamp
 * recorded in a persisted virtual FS to decide whether the
 * persisted sysroot is still this envelope's (see index.mjs). */
function sysrootContentHash(files) {
  const hash = createHash('sha256');
  for (const source of Object.keys(files).sort()) {
    hash.update(source);
    hash.update('\0');
    hash.update(files[source]);
    hash.update('\0');
  }
  return hash.digest('hex');
}

/* Read one envelope file back and return the payload it registers
 * under key, or null when the file does not register that key with
 * a JSON payload. The parse is the shape envelopeFile writes: one
 * registry assignment whose value is the payload object. */
function readEnvelopePayload(file, key) {
  const text = readFileSync(file, 'utf8');
  const m = text.match(
    /__TINYC_ASSET_REGISTRY__\[("(?:[^"\\]|\\.)*")\]\s*=\s*(\{[\s\S]*\});?\s*$/);
  if (!m) return null;
  try {
    if (JSON.parse(m[1]) !== key) return null;
    return JSON.parse(m[2]);
  } catch {
    return null;
  }
}

/* The sysroot envelope and its stamp are one output: the envelope
 * is useless to a persisted-FS consumer without the stamp beside
 * it (loadSysroot can only compare what the deployment serves),
 * so the pair is verified where it is written — both files are
 * read back, the envelope's carried hash is recomputed from its
 * files map, and the stamp's hash must equal it. A pair that does
 * not verify fails the build here, naming the file at fault,
 * instead of surfacing later as a sysroot that never invalidates. */
function verifySysrootPair(envelopePath, stampPath, target, contentHash) {
  const envelope = readEnvelopePayload(envelopePath, `sysroot-${target}`);
  if (!envelope || typeof envelope.files !== 'object' || !envelope.files) {
    throw new Error(
      `sysroot envelope does not register a sysroot payload: ${envelopePath}`);
  }
  if (envelope.contentHash !== contentHash ||
      sysrootContentHash(envelope.files) !== contentHash) {
    throw new Error(
      `sysroot envelope content hash mismatch in ${envelopePath}: ` +
      `payload carries ${envelope.contentHash}, the files map hashes ` +
      `to ${sysrootContentHash(envelope.files)}, expected ${contentHash}`);
  }
  const stamp = readEnvelopePayload(stampPath, `sysroot-${target}-stamp`);
  if (!stamp) {
    throw new Error(
      `sysroot stamp does not register a stamp payload: ${stampPath} ` +
      `(the stamp is written with the envelope ${envelopePath}; ` +
      'a sysroot envelope never ships without it)');
  }
  if (stamp.contentHash !== contentHash) {
    throw new Error(
      `sysroot stamp content hash mismatch in ${stampPath}: ` +
      `carries ${stamp.contentHash}, expected ${contentHash} ` +
      `(the hash ${envelopePath} carries)`);
  }
}

function main() {
  const args = parseArgs(process.argv.slice(2));
  if (args.compilerOnly && args.sysrootOnly) {
    throw new Error('--compiler-only and --sysroot-only are mutually exclusive');
  }
  const target = args.target;

  if (!args.sysrootOnly) {
    const flavor = args.flavor ?? null;
    if (flavor !== null && flavor !== 'opfs') {
      throw new Error(`unknown flavor: ${flavor}`);
    }
    const base = flavor ? `tcc-${target}-${flavor}` : `tcc-${target}`;
    const gluePath = join(args.assetsDir, `${base}.mjs`);
    const wasmPath = join(args.assetsDir, `${base}.wasm`);
    for (const p of [gluePath, wasmPath]) {
      if (!existsSync(p)) {
        throw new Error(`compiler asset not found: ${p} (build it with build.sh)`);
      }
    }
    let glue = readFileSync(gluePath, 'utf8');
    if (flavor === 'opfs') glue = rewritePthreadWorkerUrl(glue, base);
    const compilerOut = join(args.assetsDir, `${base}.tinyc.js`);
    const payload = {
      glue,
      wasm: readFileSync(wasmPath).toString('base64'),
    };
    if (flavor) payload.flavor = flavor;
    writeFileSync(compilerOut, envelopeFile(base, payload));
    console.log(`built: ${compilerOut}`);
  }

  if (args.compilerOnly) return;
  if (!args.sysrootOut) {
    console.log('no --sysroot-out given: sysroot envelope skipped');
    return;
  }
  const manifestPath = join(here, 'sysroot-manifests', `${target}.json`);
  if (!existsSync(manifestPath)) {
    throw new Error(`sysroot manifest not found: ${manifestPath}`);
  }
  const manifest = JSON.parse(readFileSync(manifestPath, 'utf8'));
  const srcRoot = args.sysrootSrc ?? args.sysrootOut;
  const files = {};
  const entries = [
    ...(manifest.includeFiles ?? []),
    ...(manifest.libFiles ?? []),
  ];
  for (const entry of entries) {
    const p = join(srcRoot, entry.source);
    if (!existsSync(p)) {
      // A missing library entry leaves a headers-only envelope:
      // the library is a build output that may not exist where
      // the envelope is generated (the macOS targets' libtcc1.a
      // is built on macOS hosts). The omission is printed, and
      // callers that stage the sources (bundle_assets.py,
      // build-sysroot-envelopes.mjs) report or reject it at
      // their own layer. A missing header is a broken sysroot
      // and stays fatal.
      if (entry.source.startsWith('lib/')) {
        console.log(`notice: sysroot source not staged, entry omitted from the envelope: ${p} (entry ${entry.source})`);
        continue;
      }
      throw new Error(`sysroot source not found: ${p} (entry ${entry.source})`);
    }
    files[entry.source] = readFileSync(p).toString('base64');
  }
  const contentHash = sysrootContentHash(files);
  const sysrootOut = join(args.sysrootOut, `sysroot-${target}.tinyc.js`);
  writeFileSync(sysrootOut, envelopeFile(`sysroot-${target}`, { files, contentHash }));
  console.log(`built: ${sysrootOut} (${entries.length} files)`);
  const stampOut = join(args.sysrootOut, `sysroot-${target}.stamp.tinyc.js`);
  writeFileSync(stampOut, envelopeFile(`sysroot-${target}-stamp`, { contentHash }));
  console.log(`built: ${stampOut} (contentHash ${contentHash})`);
  verifySysrootPair(sysrootOut, stampOut, target, contentHash);
  console.log(`verified: sysroot envelope + stamp pair for ${target} (contentHash ${contentHash})`);

  // Round 213: the service image ships as its own envelope,
  // svcimg-<target>.tinyc.js, next to the sysroot envelope: it is
  // a separate component (svcimg-<arch>-none) that loadSysroot
  // never fetches - Tinyc.loadServiceImage fetches it only when a
  // flat link actually references the service surface. Round 236:
  // the envelope carries the deployment pair (the peer image and
  // its partition plan). A missing staged file omits the envelope
  // with a notice, like a missing library entry above; the
  // staging caller reports or rejects the omission at its own
  // layer.
  if (manifest.serviceImage) {
    const pairEntries = [manifest.serviceImage, manifest.servicePlan];
    const missing = pairEntries.filter((e) => !existsSync(join(srcRoot, e.source)));
    if (missing.length) {
      for (const e of missing) {
        console.log(`notice: service pair file not staged, svcimg envelope omitted: ${join(srcRoot, e.source)} (entry ${e.source})`);
      }
    } else {
      const imgFiles = {};
      for (const e of pairEntries) {
        imgFiles[e.source] = readFileSync(join(srcRoot, e.source)).toString('base64');
      }
      const imgHash = sysrootContentHash(imgFiles);
      const imgOut = join(args.sysrootOut, `svcimg-${target}.tinyc.js`);
      writeFileSync(imgOut, envelopeFile(`svcimg-${target}`, { files: imgFiles, contentHash: imgHash }));
      console.log(`built: ${imgOut} (service pair, contentHash ${imgHash})`);
    }
  }
}

main();
