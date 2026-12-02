// The runnable JS product form: the runtime half, shared by
// its two bindings (product-entry.mjs and
// product-entry-light.mjs, which build-product-runtime.mjs
// bundles into the two runtime texts the product-runtime
// asset envelope carries).
//
// A wasm32 product exported with Tinyc.exportRunnableJs is a
// single JavaScript file: a runtime (bundled from one of the
// bindings), a registration of the thread worker's script
// text when the runtime is the process form, the toolchain
// library units the product depends on (their unit files,
// registering themselves with the loader), and a trailer
// that registers the product descriptor — the program's
// name, its file name, the base64 of its compiled bytes, the
// bundled unit files, and the side modules it declares in
// its needed list. The file defines the global `TinycProduct`
// with:
//
//   TinycProduct.run(options?) -> Promise<exit code>
//   TinycProduct.info()        -> { name, fileName, needed, bundled }
//   TinycProduct.getLastRunTier() -> the thread tier the last
//     run's process actually ran on ('real' or 'simulated')
//
// The product does not start on load: entering main is the
// embedding page's one call, the same shape as running an
// executable being a separate step from placing it on disk.
//
// Which runtime a product carries follows the product's own
// surface, decided at export time (see
// runnableProductUnits in index.mjs):
//
// - The process form runs the product with the package's own
//   process machinery (createProcess / TinycProcess: the WASI
//   and socket shims and the dylink loader). The file is
//   independent of the compiler package at run time: the
//   toolchain's library units travel inside it,
//   pre-registered with the loader before the run starts.
//   The only files the loader retrieves from the product's
//   own directory are the declared side modules — the user's
//   own libraries — following each module's own needed list
//   in turn, so the user's dependency chain resolves beside
//   the product and nothing is named by the embedding page.
//   A declared module that is not there fails the run naming
//   the module.
//
// - The standalone form carries no process group: the
//   product declares no side modules and imports nothing
//   only the process machinery serves, so it runs on the
//   standalone run path (runStandaloneProduct in index.mjs)
//   with the bundled libtcc1 unit's exports under it. It has
//   no thread machinery; its runs report the simulated tier.
//
// The thread tier is the process's own availability decision:
// where the environment provides Worker and SharedArrayBuffer
// (a cross-origin-isolated page) the process runs the real
// tier, its thread workers spawned from the worker script text
// this file carries, through a Blob URL — the worker code is
// part of the product, not a package file it names. Where the
// environment does not provide them (a file: page, a page
// without isolation) the process runs the simulated tier, as
// it does in the package form. A runtime carrying no thread
// worker text (an envelope predating it, or a caller-supplied
// runtime) likewise runs the simulated tier.
//
// stdio follows the process defaults: the package's console IO
// unless options.io supplies another text IO partial. options:
// { args, env, stdin, io, baseUrl } — args defaults to
// [product name]; baseUrl overrides the product directory
// (default: the directory of the script that loaded this file,
// or of the current context). The standalone form retrieves
// nothing from the product directory, so baseUrl has no
// effect there.

import {
  libraryFromBytes, libraryNameForms,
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

/** Build one product runtime's API. deps carries the run
 *  machinery the binding supplies: { createProcess } for the
 *  process form, { runStandalone } for the standalone form
 *  (runStandaloneProduct from index.mjs). Exactly one of the
 *  two is given; run() follows it. */
export function createProductRuntime(deps = {}) {
  const createProcess = deps.createProcess ?? null;
  const runStandalone = deps.runStandalone ?? null;

  let product = null;
  let lastRunTier = null;
  let threadWorkerText = null;
  let threadWorkerUrl = null;

  /** The thread tier the most recent run's process ran on, or
   *  null before the first run: 'real' where the environment
   *  provided the real tier's conditions, 'simulated' where it
   *  did not (see this file's header). A standalone-form run
   *  has no thread machinery and reports 'simulated'. */
  function getLastRunTier() {
    return lastRunTier;
  }

  /** Register the product this file carries. Called by the
   *  trailer Tinyc.exportRunnableJs appends to the runtime. */
  function register(descriptor) {
    product = descriptor;
  }

  /** Register the thread worker's script text this file
   *  carries. Called by the trailer Tinyc.exportRunnableJs
   *  appends when the product runtime envelope provides one;
   *  run() spawns the real tier's workers from this text
   *  through a Blob URL, so the worker code travels with the
   *  product instead of naming a package file. */
  function registerThreadWorker(text) {
    threadWorkerText = String(text);
  }

  /** The Blob URL of this file's thread worker script, created
   *  on first use and kept for the file's lifetime (a process
   *  asks its coordinator for the URL once, and threads spawn
   *  across the whole run). Throws where the platform refuses
   *  the URL; run() treats that as the worker being unavailable
   *  and runs the simulated tier. */
  function threadWorkerBlobUrl() {
    if (threadWorkerUrl !== null) return threadWorkerUrl;
    threadWorkerUrl = URL.createObjectURL(
      new Blob([threadWorkerText], { type: 'text/javascript' }));
    return threadWorkerUrl;
  }

  /** The registered product's static facts: its program name,
   *  its file name, the side module files it declares in its
   *  needed list (the user's own libraries, which the loader
   *  retrieves beside the product at run time), and the
   *  toolchain unit files bundled into this file. Null when no
   *  product is registered. */
  function info() {
    if (!product) return null;
    return {
      name: product.name,
      fileName: product.fileName,
      needed: [...(product.needed ?? [])],
      bundled: [...(product.bundled ?? [])],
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

  /** The manifest a bundled unit file registered when this
   *  product file loaded, or null when the registry holds no
   *  such unit (the file was altered after export). The unit
   *  envelopes register under their own file name; a key naming
   *  the same file by a longer path is accepted as well. */
  function bundledManifest(file) {
    const registry = dylinkRegistry();
    if (registry[file] !== undefined) return registry[file];
    const suffix = `/${file}`;
    for (const key of Object.keys(registry)) {
      if (key.endsWith(suffix)) return registry[key];
    }
    return null;
  }

  /** Walk the dependency closure from the product's declared
   *  needed names, starting from the units already in `units`
   *  (the product's bundled units, pre-registered): every
   *  unit's own needed names are queued in turn, so the chain
   *  resolves level by level — bundled units from the file
   *  itself, the rest from the product directory. A declared
   *  module's absence is collected in `missing`. Toolchain
   *  units are never looked for beside the product: they are
   *  part of the file (see the header), so no directory probe
   *  exists for them. */
  async function discoverClosure(dirHref, declaredNames, units) {
    const missing = [];
    const queue = declaredNames.map((name) => ({ name }));
    const queued = new Set(queue.map((q) => q.name));
    for (const manifest of units.values()) {
      for (const dep of manifest.needed ?? []) {
        if (!queued.has(dep)) {
          queued.add(dep);
          queue.push({ name: dep });
        }
      }
    }
    while (queue.length) {
      const { name } = queue.shift();
      const manifest = await discoverUnit(dirHref, name, units);
      if (manifest === null) {
        missing.push(name);
        continue;
      }
      for (const dep of manifest.needed ?? []) {
        if (!queued.has(dep)) {
          queued.add(dep);
          queue.push({ name: dep });
        }
      }
    }
    return { units, missing };
  }

  /** Run the registered product's main and resolve with its exit
   *  code. See this file's header for the options and the forms'
   *  rules. */
  async function run(options = {}) {
    if (!product) {
      throw new TinycError('tinyc: this file carries no registered product');
    }
    if (createProcess === null) {
      // The standalone form: the product declares no side
      // modules and imports nothing only the process machinery
      // serves (the export composed this form on that basis),
      // so it runs on the standalone run path with the bundled
      // libtcc1 unit's exports under it. A descriptor naming
      // side modules contradicts the form — the file was
      // altered after export — and fails naming them.
      const declared = [...(product.needed ?? [])];
      if (declared.length) {
        throw new TinycError(
          `tinyc: product "${product.name}" declares side modules ` +
          `(${declared.map((m) => `"${m}"`).join(', ')}) but this file ` +
          `carries the standalone runtime, which loads none`);
      }
      const libtcc1 = bundledManifest('libtcc1.tinyc.js');
      const code = runStandalone(base64ToBytes(product.wasmBase64), {
        args: options.args ?? [product.name],
        env: options.env,
        stdin: options.stdin,
        io: options.io,
        libtcc1: libtcc1
          ? manifestEnvelopeText('libtcc1.tinyc.js', libtcc1)
          : undefined,
      });
      lastRunTier = 'simulated';
      return code;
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
    // The bundled toolchain units are already in this file:
    // their envelopes registered their manifests when the file
    // loaded. Seed the unit map with them; a bundled file whose
    // registration is missing (the file was altered after
    // export) falls back to being looked for beside the product
    // like a declared module, and fails by name if absent there
    // too.
    const units = new Map();
    const declared = [...(product.needed ?? [])];
    for (const file of product.bundled ?? []) {
      const manifest = bundledManifest(file);
      if (manifest !== null) units.set(file, manifest);
      else if (!declared.includes(file)) declared.push(file);
    }
    const { missing } = await discoverClosure(dirHref, declared, units);
    if (missing.length) {
      throw new TinycError(
        `tinyc: product "${product.name}" cannot run: ` +
        `${missing.map((m) => `"${m}"`).join(', ')} ` +
        `${missing.length === 1 ? 'is' : 'are'} declared in its ` +
        `needed list but no such side module file was found next ` +
        `to the product in ${dirHref} — place the side module ` +
        `files beside the product file`);
    }
    // Bridge the units into the shared registry under the
    // canonical paths the loader computes, the same bridging a
    // host page's prefetch performs; the readModule below serves
    // the same units by canonical path as a second source.
    const registry = dylinkRegistry();
    for (const [file, manifest] of units) {
      registry[`/sysroot/lib/${file}`] ??= manifest;
      registry[`/${file}`] ??= manifest;
    }
    // The thread tier is the process's availability decision.
    // The real tier's workers spawn from the worker script text
    // this file carries, through a Blob URL; without that text,
    // or where the platform refuses the URL, the process runs
    // the simulated tier (its probe reaches the same result
    // wherever Worker or SharedArrayBuffer is unavailable).
    const procOptions = {
      threads: true,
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
    };
    if (threadWorkerText !== null) {
      try {
        procOptions.workerUrl = threadWorkerBlobUrl();
      } catch {
        procOptions.threadTier = 'simulated';
      }
    } else {
      procOptions.threadTier = 'simulated';
    }
    const proc = createProcess(procOptions);
    lastRunTier = proc.threadTier;
    const result = await proc.runMainModule(
      mainBytes, { path: `/${product.fileName}` });
    if (result && typeof result.exitCode === 'number') return result.exitCode;
    return typeof result === 'number' ? result : 0;
  }

  return { register, registerThreadWorker, info, run, getLastRunTier };
}
