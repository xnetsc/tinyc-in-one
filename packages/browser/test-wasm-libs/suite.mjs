/* The wasm-libs suite, shared by the Node runner (simulated
 * tier) and the page runner (real tier in Chromium, simulated
 * on file://). The environment supplies:
 *   createProcess(options) — the package's createProcess
 *   guestBytes(name)       — unit-file bytes of a compiled guest
 *   units                  — Map: unit basename -> bytes, for
 *                            every loadable unit (the three
 *                            js-kind libraries and the hybrid
 *                            units)
 *   baseUrl                — where units are also served over
 *                            http (the remote-load cases)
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

const CASE_DEFS = [
  // The three libraries, both usage forms.
  ['crypto-needed', (h) => h.standard('crypto_need')],
  ['crypto-dlopen', (h) => h.standard('crypto_dlopen')],
  ['regex-needed', (h) => h.standard('regex_need')],
  ['regex-dlopen', (h) => h.standard('regex_dlopen')],
  ['pqc-needed', (h) => h.standard('pqc_need')],
  ['pqc-dlopen', (h) => h.standard('pqc_dlopen')],
  ['curl-needed', (h) => h.standard('curl_need')],
  ['curl-dlopen', (h) => h.standard('curl_dlopen')],
  ['curl-websocket', (h) => h.standard('curl_ws')],

  // Cross-unit combinations: several import libraries in one
  // link whose symbol tables intersect (the compiler runtime
  // helpers are listed by both the libcurl and the libmbedtls
  // tables; the PSA core face is listed by both the libmbedtls
  // and the libpqc tables). Real symbols are pulled from every
  // unit.
  ['dual-needed', (h) => h.standard('dual_need')],
  ['trio-needed', (h) => h.standard('trio_need')],
  ['quad-needed', (h) => h.standard('quad_need')],

  // No declaration and no dlopen: the symbols have no
  // provider, and the failure names the missing function.
  ['curl-undeclared-fails', (h) => h.expectReject('curl_nodecl', ['curl_easy_init'])],

  // The full mbedTLS unit: a real TLS handshake against a
  // local OpenSSL server (CA loaded from the guest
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

  // A duplicate definition (the same export from both kinds)
  // is refused at load, naming the export.
  ['hybrid-duplicate-refused', (h) => h.expectReject('hybrid_bad_need', ['wasm_double', 'defined twice'])],

  // Remote js-kind units load like local ones: by dlopen
  // fetch, and as a needed dependency once the host has
  // retrieved the unit from the base URL into the registry
  // (the unit-file evaluation that is the registry's source).
  ['remote-js-dlopen', (h) => h.standard('remote_dlopen', new Set(['libpcre2.tinyc.js']))],
  ['remote-js-needed', (h, env) => async () => {
    const { proc, text } = h.freshProcess(new Set(['libcurl.tinyc.js']));
    await env.prefetchRemote('libcurl.tinyc.js');
    const res = await proc.runMainModule(await env.guestBytes('curl_need'));
    if (res.exitCode !== 0) {
      return `exit ${res.exitCode}, want 0; output: ${text()}`;
    }
    if (/^FAIL /m.test(text())) return `guest reported failures: ${text()}`;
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
