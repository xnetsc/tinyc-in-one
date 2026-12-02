// The runnable JS product form: the runtime half.
//
// A wasm32 product exported with Tinyc.exportRunnableJs is a
// single JavaScript file: this runtime (bundled from this entry
// by build-product-runtime.mjs) followed by a trailer that
// registers the product descriptor — the program's name, its
// file name, the base64 of its compiled bytes, and the side
// modules it declares in its needed list. The file defines the
// global `TinycProduct` with:
//
//   TinycProduct.run(options?) -> Promise<exit code>
//   TinycProduct.info()        -> { name, fileName, needed }
//   TinycProduct.getLastRunTier() -> the thread tier the last
//     run's process actually ran on ('simulated'; see below)
//
// The product does not start on load: entering main is the
// embedding page's one call, the same shape as running an
// executable being a separate step from placing it on disk.
//
// run() executes the product with the package's own process
// machinery (createProcess / TinycProcess: the WASI and socket
// shims and the dylink loader), never a second runtime. The
// declared side modules are not part of the file: the loader
// retrieves them from the product's own directory at run time,
// following each module's own needed list in turn, so the whole
// dependency chain resolves beside the product and nothing is
// named by the embedding page. A declared module that is not
// there fails the run naming the module. The process runs on
// the simulated thread tier: the real tier's worker is a
// separate package file (worker.mjs), which the single-file
// form does not carry, so inside a product the Worker tier is
// unavailable by construction and threaded programs run on the
// cooperative tier, as they do on any page without the worker.
//
// stdio follows the process defaults: the package's console IO
// unless options.io supplies another text IO partial. options:
// { args, env, stdin, io, baseUrl } — args defaults to
// [product name]; baseUrl overrides the product directory
// (default: the directory of the script that loaded this file,
// or of the current context).

import {
  createProcess, libraryFromBytes, libraryNameForms,
  simdVariantFile, manifestEnvelopeText, base64ToBytes,
  TinycError,
} from './index.mjs';

const textEncoder = new TextEncoder();

/* The directory this product file was loaded from, captured
 * while the file executes: the loading script's own directory,
 * falling back to the current context's directory (a worker's
 * location, a page's address). */
const PRODUCT_DIR_HREF = (() => {
  try {
    const script = typeof document !== 'undefined'
      ? document.currentScript : null;
    if (script && script.src) return new URL('.', script.src).href;
  } catch { /* no usable script URL */ }
  try {
    return new URL('.', globalThis.location.href).href;
  } catch { /* no location either */ }
  return null;
})();

let product = null;
let lastRunTier = null;

/** The thread tier the most recent run's process ran on, or
 *  null before the first run. In this form it is always the
 *  simulated tier (see this file's header). */
export function getLastRunTier() {
  return lastRunTier;
}

/** Register the product this file carries. Called by the
 *  trailer Tinyc.exportRunnableJs appends to the runtime. */
export function register(descriptor) {
  product = descriptor;
}

/** The registered product's static facts: its program name,
 *  its file name, and the side module files it declares in its
 *  needed list (which the loader retrieves beside the product
 *  at run time). Null when no product is registered. */
export function info() {
  if (!product) return null;
  return {
    name: product.name,
    fileName: product.fileName,
    needed: [...(product.needed ?? [])],
  };
}

function dylinkRegistry() {
  return (globalThis.__TINYC_DYLINK_REGISTRY__ ??= Object.create(null));
}

/* The dependency retrieval channel follows the package
 * transport's rule (§14): on a file: page, units are classic
 * scripts and are injected; everywhere else they are fetched as
 * text and parsed without being executed. */
function useScriptRetrieval() {
  try {
    return typeof document !== 'undefined' &&
      globalThis.location?.protocol === 'file:';
  } catch {
    return false;
  }
}

/** Retrieve one unit file from the product directory and return
 *  its manifest, or null when the file is not there. A file that
 *  is there but is not a valid unit fails naming the file. */
async function retrieveUnitManifest(dirHref, file) {
  const url = dirHref + file;
  if (useScriptRetrieval()) {
    const registry = dylinkRegistry();
    const before = new Set(Object.keys(registry));
    const loaded = await new Promise((resolve) => {
      const script = document.createElement('script');
      script.src = url;
      script.onload = () => resolve(true);
      script.onerror = () => resolve(false);
      document.head.appendChild(script);
    });
    if (!loaded) return null;
    const fresh = Object.keys(registry).filter((k) => !before.has(k));
    const key = fresh.includes(file) ? file
      : (fresh.length === 1 ? fresh[0] : null);
    if (key === null) {
      throw new TinycError(
        `tinyc: side module file "${file}" next to the product ` +
        `registered no unit manifest`);
    }
    return registry[key];
  }
  let bytes;
  try {
    const res = await fetch(url);
    if (!res.ok) return null;
    bytes = new Uint8Array(await res.arrayBuffer());
  } catch {
    return null;
  }
  try {
    return libraryFromBytes(file, bytes).manifest;
  } catch (err) {
    throw new TinycError(
      `tinyc: side module file "${file}" next to the product ` +
      `is not a valid unit: ${err.message}`);
  }
}

/** Resolve one needed name to a unit file in the product
 *  directory (the name's staged file forms, in order), recording
 *  the unit — and its SIMD variant file, when one sits beside
 *  it — in `units` (file name -> manifest). Returns the unit's
 *  manifest, or null when no form is there. */
async function discoverUnit(dirHref, name, units) {
  for (const form of libraryNameForms(name)) {
    if (units.has(form)) return units.get(form);
    const manifest = await retrieveUnitManifest(dirHref, form);
    if (manifest !== null) {
      units.set(form, manifest);
      const variant = simdVariantFile(form);
      if (variant !== null && !units.has(variant)) {
        const variantManifest = await retrieveUnitManifest(dirHref, variant);
        if (variantManifest !== null) units.set(variant, variantManifest);
      }
      return manifest;
    }
  }
  return null;
}

/** Walk the dependency closure from the product's declared
 *  needed names: every discovered unit's own needed names are
 *  queued in turn, so the chain resolves level by level from
 *  the product directory alone. libtcc1 is attempted as well —
 *  the loader wants it from a local source whenever any unit in
 *  the closure uses its helpers — but its absence alone does
 *  not fail the walk; a declared module's absence is collected
 *  in `missing`. */
async function discoverClosure(dirHref, declaredNames) {
  const units = new Map();
  const missing = [];
  const queue = declaredNames.map((name) => ({ name, optional: false }));
  queue.push({ name: 'libtcc1.tinyc.js', optional: true });
  const queued = new Set(queue.map((q) => q.name));
  while (queue.length) {
    const { name, optional } = queue.shift();
    const manifest = await discoverUnit(dirHref, name, units);
    if (manifest === null) {
      if (!optional) missing.push(name);
      continue;
    }
    for (const dep of manifest.needed ?? []) {
      if (!queued.has(dep)) {
        queued.add(dep);
        queue.push({ name: dep, optional: false });
      }
    }
  }
  return { units, missing };
}

/** Run the registered product's main and resolve with its exit
 *  code. See this file's header for the options and the form's
 *  rules. */
export async function run(options = {}) {
  if (!product) {
    throw new TinycError('tinyc: this file carries no registered product');
  }
  let dirHref = PRODUCT_DIR_HREF;
  if (options.baseUrl) {
    const base = String(options.baseUrl);
    dirHref = new URL(base.endsWith('/') ? base : `${base}/`,
      PRODUCT_DIR_HREF ?? undefined).href;
  }
  if (!dirHref) {
    throw new TinycError(
      `tinyc: cannot determine the directory of product ` +
      `"${product.name}"; pass run({ baseUrl }) naming it`);
  }
  const mainBytes = base64ToBytes(product.wasmBase64);
  const { units, missing } = await discoverClosure(
    dirHref, product.needed ?? []);
  if (missing.length) {
    throw new TinycError(
      `tinyc: product "${product.name}" cannot run: ` +
      `${missing.map((m) => `"${m}"`).join(', ')} ` +
      `${missing.length === 1 ? 'is' : 'are'} declared in its ` +
      `needed list but no such side module file was found next ` +
      `to the product in ${dirHref} — place the side module ` +
      `files beside the product file`);
  }
  // Bridge the discovered units into the shared registry under
  // the canonical paths the loader computes, the same bridging
  // a host page's prefetch performs; the readModule below serves
  // the same units by canonical path as a second source.
  const registry = dylinkRegistry();
  for (const [file, manifest] of units) {
    registry[`/sysroot/lib/${file}`] ??= manifest;
    registry[`/${file}`] ??= manifest;
  }
  const proc = createProcess({
    threads: true,
    threadTier: 'simulated',
    baseUrl: dirHref,
    io: options.io,
    args: options.args ?? [product.name],
    env: options.env,
    stdin: options.stdin,
    readModule: (canonical) => {
      const file = canonical.slice(canonical.lastIndexOf('/') + 1);
      const manifest = units.get(file);
      return manifest
        ? textEncoder.encode(manifestEnvelopeText(file, manifest))
        : undefined;
    },
  });
  lastRunTier = proc.threadTier;
  const result = await proc.runMainModule(
    mainBytes, { path: `/${product.fileName}` });
  if (result && typeof result.exitCode === 'number') return result.exitCode;
  return typeof result === 'number' ? result : 0;
}
