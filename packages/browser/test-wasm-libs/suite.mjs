/* The wasm-libs suite, shared by the Node runner (simulated
 * tier) and the page runner (real tier in Chromium, simulated
 * on file://). The environment supplies:
 *   createProcess(options) — the package's createProcess
 *   guestBytes(name)       — unit-file bytes of a compiled guest
 *   units                  — Map: unit basename -> bytes, for
 *                            every loadable unit (the hybrid
 *                            units; the default libraries are
 *                            static archives linked into the
 *                            guests themselves)
 *   baseUrl                — where units are also served over
 *                            http (the remote-load cases)
 *   hitCount(name)         — how often the file server has
 *                            served that basename so far (the
 *                            read-through cases)
 *   tier                   — 'simulated' | 'real' to force
 * Every case runs in a fresh process. Guests print "ok <name>"
 * / "FAIL <name>" lines and exit with their failure count; a
 * case passes when the run exits 0 with no FAIL line.
 *
 * The case table is the single source of truth for the case
 * names, their order, and what each runs: runSuite runs them
 * all in this process (the page runner), runOneCase runs one
 * by name (the Node runner spawns one child process per case,
 * so a case that blows up its own isolate cannot take the
 * suite's other results with it).
 */

function makeHelpers(env) {
  const readModuleExcluding = (excluded) => (canonical) => {
    const base = canonical.slice(canonical.lastIndexOf('/') + 1);
    if (excluded && excluded.has(base)) return undefined;
    return env.units.get(base);
  };

  const freshProcess = (excluded) => {
    let text = '';
    const proc = env.createProcess({
      threads: true,
      threadTier: env.tier,
      baseUrl: env.baseUrl ?? undefined,
      readModule: readModuleExcluding(excluded),
      io: {
        out: (t) => { text += t; },
        err: (t) => { text += t; },
      },
    });
    return { proc, text: () => text };
  };

  const standard = (guest, excluded) => async () => {
    const { proc, text } = freshProcess(excluded);
    const res = await proc.runMainModule(await env.guestBytes(guest));
    if (res.exitCode !== 0) {
      return `exit ${res.exitCode}, want 0; output: ${text()}`;
    }
    if (/^FAIL /m.test(text())) return `guest reported failures: ${text()}`;
    if (!/^done: 0 failures$/m.test(text())) {
      return `guest did not complete cleanly: ${text()}`;
    }
    return null;
  };

  const expectReject = (guest, patterns, excluded) => async () => {
    const { proc, text } = freshProcess(excluded);
    let err = null;
    try {
      await proc.runMainModule(await env.guestBytes(guest));
    } catch (e) {
      err = e;
    }
    if (!err) return `run unexpectedly succeeded; output: ${text()}`;
    const msg = String(err.message ?? err);
    for (const p of patterns) {
      if (!msg.includes(p)) {
        return `rejection does not name ${JSON.stringify(p)}: ${msg}`;
      }
    }
    return null;
  };

  return { freshProcess, standard, expectReject };
}

/* An unthreaded process over the suite's units, with the
 * output captured the same way freshProcess captures it. The
 * clang cases run in one: a clang/wasi side module carries no
 * per-thread stack metadata, so a real-tier threaded process
 * refuses the form by name; an unthreaded process (and the
 * simulated tier) accepts it. */
function plainProcess(env, extra = {}) {
  let text = '';
  const proc = env.createProcess({
    baseUrl: env.baseUrl ?? undefined,
    readModule: (canonical) =>
      env.units.get(canonical.slice(canonical.lastIndexOf('/') + 1)),
    io: {
      out: (t) => { text += t; },
      err: (t) => { text += t; },
    },
    ...extra,
  });
  return { proc, text: () => text };
}

const CASE_DEFS = [
  // The default libraries, linked into the guest from their
  // static archives with the ordinary -l spellings.
  ['crypto-needed', (h) => h.standard('crypto_need')],
  ['regex-needed', (h) => h.standard('regex_need')],
  ['pqc-needed', (h) => h.standard('pqc_need')],
  // The coroutine library (libtinycoro): the guest is the
  // same battery source the native targets run
  // (tests/default_libs_coro.c).  A context switch suspends
  // the running chain through JSPI, so the case pins the
  // simulated tier — the tier whose process entry is
  // JSPI-wrapped — in both runners.  The real tier supplies
  // the switch pair as a named-error stub instead (its
  // worker entries run synchronously), and the Node runner
  // separately proves the named error an engine without
  // JSPI gives on the first switch (run-coro-nojspi.mjs).
  ['coro-ucontext', (h, env) => async () => {
    let text = '';
    const proc = env.createProcess({
      threads: true,
      threadTier: 'simulated',
      baseUrl: env.baseUrl ?? undefined,
      readModule: (canonical) =>
        env.units.get(canonical.slice(canonical.lastIndexOf('/') + 1)),
      io: {
        out: (t) => { text += t; },
        err: (t) => { text += t; },
      },
    });
    const res = await proc.runMainModule(
      await env.guestBytes('coro_ucontext'));
    if (res.exitCode !== 0) {
      return `exit ${res.exitCode}, want 0; output: ${text}`;
    }
    if (/^FAIL /m.test(text)) return `guest reported failures: ${text}`;
    if (!/^done: 0 failures$/m.test(text)) {
      return `guest did not complete cleanly: ${text}`;
    }
    return null;
  }],
  ['curl-needed', (h) => h.standard('curl_need')],
  ['curl-websocket', (h) => h.standard('curl_ws')],

  // Cross-library combinations: several archives in one link
  // whose symbol sets intersect (the compiler runtime helpers
  // are defined by both the libcurl and the libmbedtls
  // archives; the PSA core face is defined by both the
  // libmbedtls and the libpqc archives). Real symbols are
  // pulled from every archive.
  ['dual-needed', (h) => h.standard('dual_need')],
  ['trio-needed', (h) => h.standard('trio_need')],
  ['quad-needed', (h) => h.standard('quad_need')],

  // No declaration and no dlopen: the symbols have no
  // provider, and the failure names the missing function.
  ['curl-undeclared-fails', (h) => h.expectReject('curl_nodecl', ['curl_easy_init'])],

  // The full mbedTLS archives: a real TLS handshake against
  // a local OpenSSL server (CA loaded from the guest
  // filesystem, verification on, plus the wrong-CA rejection
  // leg), the TLS server machine in process with mutual
  // authentication, and the link surface of the three native
  // -l spellings.
  ['tls-client-openssl', (h) => h.standard('tls_client')],
  ['tls-server-inprocess', (h) => h.standard('tls_server')],
  ['tls-surface', (h) => h.standard('tls_surface')],

  // The hybrid (mixed-kind) unit: both kinds, both call
  // directions, function pointers across kinds, a callback
  // into the guest, and data shared through the module's
  // memory — in both usage forms.
  ['hybrid-needed', (h) => h.standard('hybrid_need')],
  ['hybrid-dlopen', (h) => h.standard('hybrid_dlopen')],
  // The same need, linked against the unit file itself - no
  // import library generated: once named explicitly, once
  // found through -l in a directory holding only the unit.
  ['hybrid-unit-file', (h) => h.standard('hybrid_unit_file')],
  ['hybrid-unit-lib', (h) => h.standard('hybrid_unit_lib')],

  // A duplicate definition (the same export from both kinds)
  // is refused at load, naming the export.
  ['hybrid-duplicate-refused', (h) => h.expectReject('hybrid_bad_need', ['wasm_double', 'defined twice'])],

  // Clang/wasi side modules: bare .wasm files built by
  // clang --target=wasm32-wasi -shared (fixtures/clang/ holds
  // the prebuilt modules with their sources and the rebuild
  // commands; CI runs the fixtures, it does not install a
  // clang toolchain). They load through the same
  // loadModule/dlopen path as units — flags below are
  // RTLD_NOW = 2 and RTLD_GLOBAL = 4.
  ['clang-calc-module', (h, env) => async () => {
    const { proc } = plainProcess(env);
    const hd = await proc.loadModule('libclangcalc.wasm', 2);
    if (proc.callExport(hd, 'calc_add', 19, 3) !== 42) return 'calc_add(19, 3) != 42';
    if (proc.callExport(hd, 'calc_counter') !== 7) return 'initial clang_counter != 7';
    if (proc.callExport(hd, 'calc_bump') !== 8) return 'calc_bump() != 8';
    if (proc.readExportI32(hd, 'clang_counter') !== 8) return 'host read of clang_counter != 8';
    proc.writeExportI32(hd, 'clang_counter', 100);
    if (proc.callExport(hd, 'calc_counter') !== 100) return 'the module does not see the host write';
    return null;
  }],
  ['clang-wasi-module', (h, env) => async () => {
    const { proc, text } = plainProcess(env, {
      args: ['clangwasi', 'alpha', 'beta'],
      env: { CLANG_WASI_ENV: 'present!' },
    });
    const hd = await proc.loadModule('libclangwasi.wasm', 2);
    if (proc.callExport(hd, 'wasi_hello') !== 42) return 'wasi_hello() != 42';
    if (!text().includes('hello from clang wasi module')) {
      return `stdout is missing the greeting: ${text()}`;
    }
    if (proc.callExport(hd, 'wasi_argc') !== 3) return 'wasi_argc() != 3';
    if (proc.callExport(hd, 'wasi_env_len') !== 8) return 'wasi_env_len() != 8';
    if (proc.callExport(hd, 'wasi_file_roundtrip') !== 150) return 'wasi_file_roundtrip() != 150';
    return null;
  }],
  ['clang-wasi-instance-fs', (h, env) => async () => {
    // The same module in a process attached to a Tinyc
    // instance: its file space is the instance's virtual FS
    // behind the instanceFileSystem adapter, not a
    // process-private memory store. The roundtrip's second
    // open reopens a file that already exists in that FS —
    // the shape the package-level cases cannot reach, since
    // their store is the memory one — and the directory leg
    // checks the distinction the other way: a real directory
    // still opens and lists as one.
    if (typeof env.attachedProcess !== 'function') {
      return 'the runner provides no instance-attached process';
    }
    const { proc, instance } = await env.attachedProcess({
      args: ['clangwasi', 'alpha', 'beta'],
      env: { CLANG_WASI_ENV: 'present!' },
    });
    const hd = await proc.loadModule('libclangwasi.wasm', 2);
    if (proc.callExport(hd, 'wasi_hello') !== 42) return 'wasi_hello() != 42';
    const rt1 = proc.callExport(hd, 'wasi_file_roundtrip');
    if (rt1 !== 150) return `first wasi_file_roundtrip() = ${rt1}, want 150`;
    const rt2 = proc.callExport(hd, 'wasi_file_roundtrip');
    if (rt2 !== 150) return `second wasi_file_roundtrip() = ${rt2}, want 150`;
    const dc = proc.callExport(hd, 'wasi_dir_check');
    if (dc !== 0) return `wasi_dir_check() = ${dc}, want 0`;
    const written = instance.exportFile('/clang-roundtrip.txt');
    if (new TextDecoder().decode(written) !== 'abc123') {
      return 'the host readback of the roundtrip file differs';
    }
    return null;
  }],
  ['clang-needed-chain', (h, env) => async () => {
    // The consumer's dylink.0 NEEDED names the provider;
    // loading the consumer pulls the provider in, and the
    // provider's counter is one address for the consumer,
    // the provider itself, and the host.
    const { proc } = plainProcess(env);
    const hd = await proc.loadModule('libclangcons.wasm', 2);
    if (proc.callExport(hd, 'cons_read') !== 100) return 'cons_read() != 100';
    if (proc.callExport(hd, 'cons_via_ptr') !== 100) return 'cons_via_ptr() != 100';
    if (proc.callExport(hd, 'cons_call', 37) !== 42) return 'cons_call(37) != 42';
    if (proc.callExport(hd, 'cons_addr_match') !== 1) return 'the provider data address differs across modules';
    const hProv = proc.moduleHandle('libclangprov.wasm');
    if (!hProv) return 'the provider has no handle after the needed load';
    proc.writeExportI32(hProv, 'shared_counter', 555);
    if (proc.callExport(hd, 'cons_read') !== 555) return 'the consumer does not see the host write to the provider';
    return null;
  }],
  ['clang-missing-import', (h, env) => async () => {
    // A module importing names no shim and no loaded module
    // provides is refused at load, naming each, and leaves
    // no half-built instance behind.
    const { proc } = plainProcess(env);
    let message = '';
    try {
      await proc.loadModule('libclangbad.wasm', 2);
    } catch (err) {
      message = String(err.message ?? err);
    }
    if (!message) return 'the load unexpectedly succeeded';
    if (!message.includes('tinyc_no_such_fn')) {
      return `the refusal does not name tinyc_no_such_fn: ${message}`;
    }
    if (!message.includes('wasi_snapshot_preview1.fd_not_a_function')) {
      return `the refusal does not name the WASI import: ${message}`;
    }
    if (proc.moduleHandle('libclangbad.wasm') !== 0) {
      return 'a half-built instance remains registered';
    }
    return null;
  }],
  ['clang-with-own-unit', (h, env) => async () => {
    // A clang module and one of the project's own units in
    // one process: interleaved calls, and each side's data
    // stays its own — the base allocation never collides.
    const { proc } = plainProcess(env);
    const hUnit = await proc.loadModule('libhybrid.tinyc.js', 2 | 4);
    const hCalc = await proc.loadModule('libclangcalc.wasm', 2);
    if (proc.callExport(hUnit, 'wasm_double', 21) !== 42) return 'the unit wasm_double broke';
    if (proc.callExport(hCalc, 'calc_add', 19, 3) !== 42) return 'the clang calc_add broke';
    if (proc.callExport(hUnit, 'wasm_bump') !== 1) return 'the unit counter broke';
    if (proc.callExport(hCalc, 'calc_bump') !== 8) return 'the clang counter broke';
    proc.writeExportI32(hCalc, 'clang_counter', 1000);
    if (proc.callExport(hCalc, 'calc_counter') !== 1000) return 'the clang module lost the host write';
    if (proc.callExport(hUnit, 'wasm_read_counter') !== 1) return 'the unit data was disturbed by the clang module';
    return null;
  }],
  ['clang-guest-dlopen', (h, env) => async () => {
    const { proc, text } = plainProcess(env);
    const res = await proc.runMainModule(await env.guestBytes('clang_dlopen'));
    if (res.exitCode !== 0) {
      return `exit ${res.exitCode}, want 0; output: ${text()}`;
    }
    if (/^FAIL /m.test(text())) return `guest reported failures: ${text()}`;
    if (!/^done: 0 failures$/m.test(text())) {
      return `guest did not complete cleanly: ${text()}`;
    }
    return null;
  }],

  // Remote units load like local ones: by dlopen fetch, and
  // as a needed dependency once the host has retrieved the
  // unit from the base URL into the registry (the unit-file
  // evaluation that is the registry's source). The unit is
  // the suite's own hybrid library — the default libraries
  // are static archives and travel inside the guest.
  ['remote-js-dlopen', (h) => h.standard('hybrid_dlopen', new Set(['libhybrid.tinyc.js']))],
  ['remote-js-needed', (h, env) => async () => {
    const { proc, text } = h.freshProcess(new Set(['libhybrid.tinyc.js']));
    await env.prefetchRemote('libhybrid.tinyc.js');
    const res = await proc.runMainModule(await env.guestBytes('hybrid_need'));
    if (res.exitCode !== 0) {
      return `exit ${res.exitCode}, want 0; output: ${text()}`;
    }
    if (/^FAIL /m.test(text())) return `guest reported failures: ${text()}`;
    return null;
  }],

  // Guest file read-through (the shared file resolution):
  // a read open of a file the process's file space does not
  // hold retrieves it from the process's base directory —
  // the base is the file space's root — and writes it back,
  // so the second open is local. The guest's own checks pin
  // the contents, the ENOENT miss and the local-file
  // priority; the host's per-name hit counts pin the
  // retrieval legs themselves: exactly one fetch for the
  // retrieved file across both opens and the later write
  // open, and none for the file the guest wrote itself.
  ['file-readthrough-process', (h, env) => async () => {
    if (typeof env.hitCount !== 'function') {
      return 'env.hitCount is not provided by this runner';
    }
    const { proc, text } = h.freshProcess();
    const res = await proc.runMainModule(await env.guestBytes('file_read'));
    if (res.exitCode !== 0) {
      return `exit ${res.exitCode}, want 0; output: ${text()}`;
    }
    if (/^FAIL /m.test(text())) return `guest reported failures: ${text()}`;
    if (!/^done: 0 failures$/m.test(text())) {
      return `guest did not complete cleanly: ${text()}`;
    }
    const dataHits = await env.hitCount('rt-data.txt');
    if (dataHits !== 1) {
      return `server hits for rt-data.txt: ${dataHits}, want 1`;
    }
    const localHits = await env.hitCount('rt-local.txt');
    if (localHits !== 0) {
      return `server hits for rt-local.txt: ${localHits}, want 0`;
    }
    return null;
  }],

  // The same resolution over an instance's virtual FS: the
  // first attached process retrieves the file into the
  // instance FS, the second attached process reads the
  // written-back copy — one server hit across both runs.
  ['file-readthrough-instance', (h, env) => async () => {
    if (typeof env.attachedProcess !== 'function' ||
        typeof env.hitCount !== 'function') {
      return 'env lacks attachedProcess/hitCount';
    }
    for (let i = 0; i < 2; i++) {
      const { proc, text } = await env.attachedProcess({
        baseUrl: env.baseUrl,
        threads: true,
      });
      const res = await proc.runMainModule(
        await env.guestBytes('file_read_once'));
      if (res.exitCode !== 0) {
        return `run ${i}: exit ${res.exitCode}, want 0; output: ${text()}`;
      }
      if (/^FAIL /m.test(text())) {
        return `run ${i}: guest reported failures: ${text()}`;
      }
    }
    const hits = await env.hitCount('rt-shared.txt');
    if (hits !== 1) {
      return `server hits for rt-shared.txt: ${hits}, want 1 across both runs`;
    }
    return null;
  }],
];

export const caseNames = CASE_DEFS.map(([name]) => name);

async function runDef(env, [name, makeFn]) {
  const helpers = makeHelpers(env);
  const fn = makeFn(helpers, env);
  try {
    const detail = await fn();
    return { name, ok: !detail, detail: detail ?? '' };
  } catch (err) {
    return { name, ok: false, detail: String(err && err.message || err) };
  }
}

export async function runSuite(env) {
  const results = [];
  for (const def of CASE_DEFS) results.push(await runDef(env, def));
  return results;
}

export async function runOneCase(env, name) {
  const def = CASE_DEFS.find(([n]) => n === name);
  if (!def) throw new Error(`unknown wasm-libs case: ${name}`);
  return runDef(env, def);
}

export function summarize(results) {
  let ok = true;
  for (const r of results) {
    console.log(`${r.ok ? 'PASS' : 'FAIL'} ${r.name}${r.ok ? '' : ` — ${r.detail}`}`);
    ok = ok && r.ok;
  }
  const passed = results.filter((r) => r.ok).length;
  console.log(`wasm-libs suite: ${passed}/${results.length} cases passed`);
  return ok;
}
