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
//   TinycProduct.info()        -> { name, fileName, needed, bundled, identity }
//   TinycProduct.getLastRunTier() -> the thread tier the last
//     run's process actually ran on ('real' or 'simulated')
//   TinycProduct.dlopen(file, options?) -> Promise<handle|null>
//   TinycProduct.dlsym(handle, name)    -> callable | address | null
//   TinycProduct.dlclose(handle)        -> 0 | -1
//   TinycProduct.dlerror()              -> string | null
//
// The product does not start on load: entering main is the
// embedding page's one call, the same shape as running an
// executable being a separate step from placing it on disk.
//
// The trailer also records the product's identity, decided
// at link time: 'exe' for a main product, 'library' for a
// side module file (the same finished form, library
// identity: its own unit rides in the file beside its
// toolchain units), and 'dual' for either form linked
// -rdynamic — one file usable both ways, the way a native
// -rdynamic
// executable is both a program and a loadable library. The
// recorded identity, not the file's posture, judges each
// use: run() refuses a pure library by name, and refuses
// any product whose module exports no main; a load — a main
// product's needed list, a guest's dlopen, or the host's
// dlopen below — refuses a pure executable by name and runs
// a loaded module's initializers only, never its main,
// however the file was produced. A side module's needed
// list declares the user's other side modules, which stay
// independent files beside it.
//
// The host dl surface mirrors the native dl series, working
// on product files by name (never on module bytes):
//
//   TinycProduct.dlopen(file, options?) -> Promise<handle|null>
//   TinycProduct.dlsym(handle, name)    -> callable | address | null
//   TinycProduct.dlclose(handle)        -> 0 | -1
//   TinycProduct.dlerror()              -> string | null
//
// dlopen retrieves the named product file from the product
// directory (options.baseUrl overrides it, as for run),
// reads the identity its trailer records, and loads its
// module — with the closure its needed list declares,
// retrieved beside it the same way — into a host process
// this runtime keeps for the purpose, through the same
// loader a product's own loads use. dlsym of a function
// export returns a callable that invokes it in that
// process; of a variable export, its address in the
// process's memory. A failure returns null (dlopen, dlsym)
// or -1 (dlclose) and leaves its reason with dlerror(),
// which returns it once and clears it — the native
// contract. The standalone runtime carries no process
// machinery and therefore no loader: its dlopen fails by
// name through dlerror, like any other failure.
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
//   standalone run path (runStandaloneProduct in runtime-core.mjs)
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
// { args, env, stdin, io, baseUrl, shims, imports } — args
// defaults to [product name]; baseUrl overrides the product
// directory (default: the directory of the script that loaded
// this file, or of the current context). shims is the host's
// injection surface for the imports the product hard-requires
// from its host — a map { name: fn } (module "env") or
// { "module.name": fn }, each fn called as fn(ctx, ...cArgs)
// with the same ctx the package's own run paths give a shim —
// and imports is the raw import-object escape hatch, merged
// as-is; both are forwarded to whichever run path the product
// takes (the process machinery, or the standalone run path).
// Without them, a product importing a host function fails to
// load naming the import, exactly as in the package. The
// standalone form retrieves nothing from the product
// directory, so baseUrl has no effect there.

import {
  libraryFromBytes, libraryNameForms, parseManifestEnvelopes,
  simdVariantFile, manifestEnvelopeText, base64ToBytes,
  TinycError,
} from './runtime-core.mjs';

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
 *  (runStandaloneProduct from runtime-core.mjs). Exactly one of the
 *  two is given; run() follows it. */
export function createProductRuntime(deps = {}) {
  const createProcess = deps.createProcess ?? null;
  const runStandalone = deps.runStandalone ?? null;

  let product = null;
  let lastRunTier = null;
  let threadWorkerText = null;
  let threadWorkerUrl = null;
  // The host dl surface's state: one host process, created
  // by the first dlopen, into which every dlopened product
  // is loaded through the package's loader; the unit map its
  // readModule serves (the units the dlopened files carried
  // and the closure discovery retrieved); the live handles;
  // and the pending dlerror string, which dlerror() returns
  // once and clears.
  let dlProc = null;
  let dlUnits = null;
  let dlErrorState = null;
  const dlHandles = new Set();

  /** The thread tier the most recent run's process ran on, or
   *  null before the first run: 'real' where the environment
   *  provided the real tier's conditions, 'simulated' where it
   *  did not (see this file's header). A standalone-form run
   *  has no thread machinery and reports 'simulated'. */
  function getLastRunTier() {
    return lastRunTier;
  }

  /** Register the product this file carries. Called by the
   *  trailer Tinyc.exportRunnableJs appends to the runtime.
   *  The descriptor is also recorded on the global
   *  __TINYC_PRODUCT_DESCRIPTOR__: on a file: page a product
   *  file is retrieved by executing it (the script transport),
   *  and that record is how a retrieving runtime — the dl
   *  surface below, loading a sibling product — reads the
   *  file's descriptor back. It names the most recently
   *  executed product file's descriptor and nothing else. */
  function register(descriptor) {
    product = descriptor;
    try {
      globalThis.__TINYC_PRODUCT_DESCRIPTOR__ = descriptor;
    } catch { /* a frozen global: the record is best-effort */ }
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
      identity: product.identity ?? null,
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
  /** Retrieve one unit file from the product directory.
   *  Returns { manifest, carried } — the unit's own manifest,
   *  and the manifests of the other units the file carries
   *  (a complete side module file carries its toolchain units
   *  beside its own registration) as { file, manifest } pairs
   *  keyed by base name — or null when no such file is there. */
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
      // A complete side module file registers its toolchain
      // units as well as itself: the registration naming this
      // file (by full key or by path suffix) is its manifest;
      // a file that registered exactly one unit is that unit,
      // whatever key it chose. The rest are the units it
      // carries.
      const fresh = Object.keys(registry).filter((k) => !before.has(k));
      const key = fresh.includes(file) ? file
        : fresh.find((k) => k.endsWith(`/${file}`))
        ?? (fresh.length === 1 ? fresh[0] : null);
      if (key === null) {
        throw new TinycError(
          `tinyc: side module file "${file}" next to the product ` +
          `registered no unit manifest`);
      }
      const carried = fresh.filter((k) => k !== key).map((k) => ({
        file: k.slice(k.lastIndexOf('/') + 1),
        manifest: registry[k],
      }));
      return { manifest: registry[key], carried };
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
      const lib = libraryFromBytes(file, bytes);
      // The fetched text is not executed, so register every
      // unit it carries by hand: a complete side module file's
      // embedded toolchain units become visible to the same
      // registry lookups the script channel serves.
      const registry = dylinkRegistry();
      const envelopes = parseManifestEnvelopes(
        new TextDecoder().decode(bytes), file);
      for (const entry of envelopes) {
        registry[entry.key] ??= entry.manifest;
      }
      const carried = envelopes
        .filter((entry) => entry.manifest !== lib.manifest)
        .map((entry) => ({
          file: entry.key.slice(entry.key.lastIndexOf('/') + 1),
          manifest: entry.manifest,
        }));
      return { manifest: lib.manifest, carried };
    } catch (err) {
      throw new TinycError(
        `tinyc: side module file "${file}" next to the product ` +
        `is not a valid unit: ${err.message}`);
    }
  }

  /** Resolve one needed name to a unit, recording the unit —
   *  and its SIMD variant file, when one is available — in
   *  `units` (file name -> manifest). Returns the unit's
   *  manifest, or null when no form resolves. A unit a file
   *  loaded earlier already registered — the product's own
   *  bundled units, and the toolchain units a complete side
   *  module file carried in with it — is served from the
   *  registry; the rest are retrieved from the product
   *  directory under the name's staged file forms, in order. */
  async function discoverUnit(dirHref, name, units) {
    // A retrieved file's carried units join the unit map next
    // to the unit itself: they are part of that file, and the
    // process resolves them from the map like any other unit.
    const absorb = (got) => {
      for (const entry of got.carried) {
        if (!units.has(entry.file)) units.set(entry.file, entry.manifest);
      }
    };
    for (const form of libraryNameForms(name)) {
      if (units.has(form)) return units.get(form);
      const registered = bundledManifest(form);
      if (registered !== null) {
        units.set(form, registered);
        const variant = simdVariantFile(form);
        if (variant !== null && !units.has(variant)) {
          const variantManifest = bundledManifest(variant);
          if (variantManifest !== null) {
            units.set(variant, variantManifest);
          } else {
            const got = await retrieveUnitManifest(dirHref, variant);
            if (got !== null) {
              absorb(got);
              units.set(variant, got.manifest);
            }
          }
        }
        return registered;
      }
      const got = await retrieveUnitManifest(dirHref, form);
      if (got !== null) {
        absorb(got);
        units.set(form, got.manifest);
        const variant = simdVariantFile(form);
        if (variant !== null && !units.has(variant)) {
          const gotVariant = await retrieveUnitManifest(dirHref, variant);
          if (gotVariant !== null) {
            absorb(gotVariant);
            units.set(variant, gotVariant.manifest);
          }
        }
        return got.manifest;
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
   *  resolves level by level — a unit already registered (the
   *  product's bundled units, or the toolchain units a
   *  complete side module file carried in with it) is served
   *  from the registry, the rest are retrieved from the
   *  product directory. A declared module's absence is
   *  collected in `missing`. */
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
      // The discovery may have added carried units beside the
      // named one; their needed names queue like any other's.
      for (const added of units.values()) {
        for (const dep of added.needed ?? []) {
          if (!queued.has(dep)) {
            queued.add(dep);
            queue.push({ name: dep });
          }
        }
      }
    }
    return { units, missing };
  }

  /** The module a product descriptor carries, read back from
   *  its embedded bytes: the dylink unit's library shape when
   *  the bytes are a unit, null when they are a standalone
   *  module (or unreadable). */
  function productModule(descriptor) {
    try {
      return libraryFromBytes('/probe', base64ToBytes(descriptor.wasmBase64));
    } catch {
      return null;
    }
  }

  /** A product's identity: the one its trailer recorded.
   *  A product file exported before the trailer carried the
   *  identity derives it from the unit's manifest instead,
   *  where the link recorded the same facts. */
  function productIdentity(descriptor) {
    if (descriptor.identity) return descriptor.identity;
    const lib = productModule(descriptor);
    if (!lib) return 'exe';
    return lib.meta.dual ? 'dual'
      : (lib.meta.flavor === 2 ? 'library' : 'exe');
  }

  /** Whether the product's module exports an entry point a
   *  run can enter: main, or _start. Read from the module
   *  itself — a dylink unit's manifest export table, or a
   *  standalone module's wasm export table. */
  function productHasEntry(descriptor) {
    const lib = productModule(descriptor);
    if (lib) {
      return lib.meta.exports.some((e) =>
        e.kind === 0 && (e.name === 'main' || e.name === '_start'));
    }
    try {
      const names = new Set(
        WebAssembly.Module.exports(
          new WebAssembly.Module(base64ToBytes(descriptor.wasmBase64)))
          .map((e) => e.name));
      return names.has('main') || names.has('_start');
    } catch {
      return false;
    }
  }

  /** Run the registered product's main and resolve with its exit
   *  code. See this file's header for the options and the forms'
   *  rules. Two gates judge the run by the product's recorded
   *  identity and its module, in this order: a pure library
   *  cannot be run at all, and a product whose module exports
   *  no main cannot be entered — each refusal names its
   *  ground. */
  async function run(options = {}) {
    if (!product) {
      throw new TinycError('tinyc: this file carries no registered product');
    }
    const identity = productIdentity(product);
    if (identity === 'library') {
      throw new TinycError(
        `tinyc: product "${product.name}" is a pure library ` +
        `(linked -shared without -rdynamic): its recorded identity ` +
        `does not allow being run as a program — load it by name ` +
        `from a main product or with TinycProduct.dlopen, or link ` +
        `it -rdynamic for a dual identity`);
    }
    if (!productHasEntry(product)) {
      throw new TinycError(
        `tinyc: product "${product.name}" cannot be run: its module ` +
        `exports no main entry point — the recorded identity ` +
        `"${identity}" allows running, but there is no main to enter`);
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
        shims: options.shims,
        imports: options.imports,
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
      shims: options.shims,
      imports: options.imports,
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

  // -- the host dl surface --------------------------------------
  //
  // The native dl series over product files, as this file's
  // header describes. The loads go through one host process
  // (created by the first dlopen, with that call's io, shims
  // and imports) and the package's own loader — the same
  // _loadModule a product's needed entries and guest dlopen
  // calls pass through, identity gate included. Retrieval of
  // a target file follows the transport rule (§14): fetched
  // as text and parsed where the page is not a file: page,
  // executed and read back where it is.

  /** Parse a product file's text: the descriptor its trailer
   *  registers and the unit envelopes the file carries. */
  function parseProductText(text, file) {
    let descriptor = null;
    const marker = 'TinycProduct.register(';
    const at = text.lastIndexOf(marker);
    if (at >= 0) {
      try {
        descriptor = JSON.parse(
          text.slice(at + marker.length, text.lastIndexOf(');')));
      } catch { descriptor = null; }
    }
    let envelopes = [];
    try {
      envelopes = parseManifestEnvelopes(text, file);
    } catch { /* a file carrying no unit envelopes */ }
    return { descriptor, envelopes };
  }

  /** Retrieve a product file by executing it (the file:
   *  transport): the file's runtime takes over the
   *  TinycProduct global while it loads, so the host's own
   *  global is saved and restored around the load; the
   *  descriptor is the record register() left, and the unit
   *  envelopes are the registrations the load added to the
   *  dylink registry. Returns null when the file is not
   *  there. */
  async function retrieveProductViaScript(dirHref, file) {
    const registry = dylinkRegistry();
    const before = new Set(Object.keys(registry));
    const prevProduct = globalThis.TinycProduct;
    const prevDescriptor = globalThis.__TINYC_PRODUCT_DESCRIPTOR__;
    const loaded = await new Promise((resolve) => {
      const script = document.createElement('script');
      script.src = dirHref + file;
      script.onload = () => resolve(true);
      script.onerror = () => resolve(false);
      document.head.appendChild(script);
    });
    const descriptor =
      globalThis.__TINYC_PRODUCT_DESCRIPTOR__ !== prevDescriptor
        ? globalThis.__TINYC_PRODUCT_DESCRIPTOR__ : null;
    const envelopes = Object.keys(registry)
      .filter((k) => !before.has(k))
      .map((k) => ({ key: k, manifest: registry[k] }));
    try { globalThis.TinycProduct = prevProduct; } catch { /* frozen */ }
    try {
      if (prevDescriptor === undefined) {
        delete globalThis.__TINYC_PRODUCT_DESCRIPTOR__;
      } else {
        globalThis.__TINYC_PRODUCT_DESCRIPTOR__ = prevDescriptor;
      }
    } catch { /* frozen */ }
    if (!loaded) return null;
    return { descriptor, envelopes };
  }

  /** Retrieve a product file from the product directory:
   *  { descriptor, envelopes }, or null when no such file is
   *  there. */
  async function retrieveProduct(dirHref, file) {
    if (useScriptRetrieval()) {
      return retrieveProductViaScript(dirHref, file);
    }
    let text;
    try {
      const res = await fetch(dirHref + file);
      if (!res.ok) return null;
      text = await res.text();
    } catch {
      return null;
    }
    return parseProductText(text, file);
  }

  /** dlopen(file, options?) -> Promise<handle|null>: load the
   *  named product file as a library — its initializers run,
   *  its main never does, whatever identity the file carries
   *  beyond the gate below. On failure the promise resolves
   *  null and dlerror() returns the reason. options:
   *  { baseUrl, io, shims, imports } — baseUrl names the
   *  directory the file (and its declared closure) is
   *  retrieved from; io, shims and imports take effect when
   *  the first dlopen creates the host process and are the
   *  process's for its lifetime. */
  async function dlopen(file, options = {}) {
    const fail = (message) => { dlErrorState = message; return null; };
    if (createProcess === null) {
      return fail(
        `tinyc: dlopen: this file carries the standalone runtime, ` +
        `which has no library loader; dlopen is served by a product ` +
        `carrying the process runtime`);
    }
    if (typeof file !== 'string' || file.length === 0) {
      return fail('tinyc: dlopen: the file name must be a non-empty string');
    }
    let dirHref = PRODUCT_DIR_HREF;
    if (options.baseUrl) {
      const base = String(options.baseUrl);
      dirHref = new URL(base.endsWith('/') ? base : `${base}/`,
        PRODUCT_DIR_HREF ?? undefined).href;
    }
    if (!dirHref) {
      return fail(
        `tinyc: dlopen: cannot determine the product directory; ` +
        `pass dlopen(file, { baseUrl }) naming it`);
    }
    let got;
    try {
      got = await retrieveProduct(dirHref, file);
    } catch (err) {
      return fail(`tinyc: dlopen: cannot load "${file}": ${err.message}`);
    }
    if (got === null) {
      return fail(
        `tinyc: dlopen: no product file "${file}" was found in ` +
        `${dirHref}`);
    }
    const { descriptor } = got;
    if (!descriptor || typeof descriptor.wasmBase64 !== 'string') {
      return fail(
        `tinyc: dlopen: "${file}" is not a tinyc product file ` +
        `(it carries no product descriptor)`);
    }
    // The target's own module, from the descriptor's embedded
    // bytes — the same module run() would enter.
    const ownLib = productModule(descriptor);
    const identity = productIdentity(descriptor);
    if (identity === 'exe') {
      return fail(
        `tinyc: dlopen: "${file}" is a pure executable (linked ` +
        `without -rdynamic): its recorded identity does not allow ` +
        `being loaded as a library — run it as a program, or link ` +
        `it -rdynamic for a dual identity`);
    }
    if (ownLib === null) {
      return fail(
        `tinyc: dlopen: "${file}" carries no loadable dylink module`);
    }
    // The unit map the host process resolves from: the units
    // this file carries, its own unit, and the closure its
    // needed list declares — peer product files retrieved
    // beside it by the same discovery a run performs.
    if (dlUnits === null) dlUnits = new Map();
    const units = dlUnits;
    for (const entry of got.envelopes) {
      const base = entry.key.slice(entry.key.lastIndexOf('/') + 1);
      if (!units.has(base)) units.set(base, entry.manifest);
    }
    const ownBase = descriptor.fileName;
    if (!units.has(ownBase)) units.set(ownBase, ownLib.manifest);
    let missing;
    try {
      ({ missing } = await discoverClosure(
        dirHref, [...(ownLib.meta.needed ?? [])], units));
    } catch (err) {
      return fail(`tinyc: dlopen: cannot load "${file}": ${err.message}`);
    }
    if (missing.length) {
      return fail(
        `tinyc: dlopen: cannot load "${file}": ` +
        `${missing.map((m) => `"${m}"`).join(', ')} ` +
        `${missing.length === 1 ? 'is' : 'are'} declared in its ` +
        `needed list but no such side module file was found next ` +
        `to it in ${dirHref}`);
    }
    const registry = dylinkRegistry();
    for (const [f, manifest] of units) {
      registry[`/sysroot/lib/${f}`] ??= manifest;
      registry[`/${f}`] ??= manifest;
    }
    if (dlProc === null) {
      dlProc = createProcess({
        baseUrl: dirHref,
        io: options.io,
        shims: options.shims,
        imports: options.imports,
        readModule: (canonical) => {
          const f = canonical.slice(canonical.lastIndexOf('/') + 1);
          const manifest = units.get(f);
          return manifest
            ? textEncoder.encode(manifestEnvelopeText(f, manifest))
            : undefined;
        },
      });
    }
    let procHandle;
    try {
      procHandle = await dlProc.loadModule(`/sysroot/lib/${ownBase}`);
    } catch (err) {
      return fail(`tinyc: dlopen: cannot load "${file}": ${err.message}`);
    }
    const handle = {
      file, name: descriptor.name, identity,
      procHandle, meta: ownLib.meta, alive: true,
    };
    dlHandles.add(handle);
    return handle;
  }

  /** dlsym(handle, name): a function export resolves to a
   *  callable invoking it in the host process; a variable
   *  export resolves to its address in the process's memory.
   *  An unknown name or a closed handle resolves null, with
   *  the reason left for dlerror(). A callable obtained
   *  before dlclose refuses by name when called after it. */
  function dlsym(handle, name) {
    const fail = (message) => { dlErrorState = message; return null; };
    if (!handle || !dlHandles.has(handle) || !handle.alive) {
      return fail(
        `tinyc: dlsym: the handle is not an open dl handle ` +
        `(it was closed, or never came from dlopen)`);
    }
    const entry = (handle.meta.exports ?? []).find((e) => e.name === name);
    if (!entry) {
      return fail(
        `tinyc: dlsym: "${handle.file}" does not export "${name}"`);
    }
    if (entry.kind !== 0) {
      try {
        return dlProc.dlsym(handle.procHandle, name);
      } catch (err) {
        return fail(err.message);
      }
    }
    return (...args) => {
      if (!handle.alive) {
        const message =
          `tinyc: "${name}" of "${handle.file}" was called through ` +
          `a closed dl handle (after dlclose)`;
        dlErrorState = message;
        throw new TinycError(message);
      }
      return dlProc.callExport(handle.procHandle, name, ...args);
    };
  }

  /** dlclose(handle) -> 0 | -1: release the handle; the
   *  module is finalized and unloaded when its last handle
   *  closes, through the loader's own accounting. */
  function dlclose(handle) {
    if (!handle || !dlHandles.has(handle) || !handle.alive) {
      dlErrorState =
        `tinyc: dlclose: the handle is not an open dl handle ` +
        `(it was closed, or never came from dlopen)`;
      return -1;
    }
    try {
      dlProc.dlclose(handle.procHandle);
    } catch (err) {
      dlErrorState = err.message;
      return -1;
    }
    handle.alive = false;
    dlHandles.delete(handle);
    return 0;
  }

  /** dlerror() -> string | null: the last dl failure's
   *  reason, returned once and cleared — the native
   *  contract. */
  function dlerror() {
    const message = dlErrorState;
    dlErrorState = null;
    return message;
  }

  return {
    register, registerThreadWorker, info, run, getLastRunTier,
    dlopen, dlsym, dlclose, dlerror,
  };
}
