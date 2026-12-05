/* The cstd2 suite, shared by the Node runner (simulated tier)
 * and the page runner (real tier in Chromium, simulated on
 * file://). It covers the wasm32 standard-surface batch:
 *   ④ the libtcc1 unit supplying the compiler's runtime
 *      helpers (__divdi3 and family) to processes;
 *   ⑤ taking an imported function's address;
 *   ⑥ time.h declaring time / clock / difftime;
 *   ⑦ errno as a working lvalue over the layer's accessor,
 *      and the same cell reached by the accessor's glibc name
 *      __errno_location called directly; h_errno the same way
 *      over __h_errno_location, with hstrerror's texts and
 *      herror reporting the cell;
 *   ⑧ getenv wired to the process environment, system with
 *      no-shell semantics;
 *   ⑨ structs passed by value in every size class.
 * The environment supplies:
 *   createProcess(options) — the package's createProcess
 *   guestBytes(name)       — unit-file bytes of a compiled guest
 *   units                  — Map: unit basename -> bytes for
 *                            readModule (libtcc1.tinyc.js)
 *   tier                   — 'simulated' | 'real' to force
 * Guests print "ok <name>" / "FAIL <name>" lines and exit with
 * their failure count; a case passes when the run exits 0 with
 * no FAIL line.
 */

export async function runSuite(env) {
  const results = [];
  const runCase = async (name, fn) => {
    if (env.onCase) env.onCase(name);
    try {
      const detail = await fn();
      results.push({ name, ok: !detail, detail: detail ?? '' });
    } catch (err) {
      results.push({ name, ok: false, detail: String(err && err.message || err) });
    }
  };

  const readModuleExcluding = (excluded) => (canonical) => {
    const base = canonical.slice(canonical.lastIndexOf('/') + 1);
    if (excluded && excluded.has(base)) return undefined;
    return env.units.get(base);
  };

  const freshProcess = (excluded, extra = {}) => {
    let out = '';
    let err = '';
    const proc = env.createProcess({
      threads: true,
      threadTier: env.tier,
      readModule: readModuleExcluding(excluded),
      io: {
        out: (t) => { out += t; },
        err: (t) => { err += t; },
      },
      ...extra,
    });
    return { proc, out: () => out, err: () => err };
  };

  const checkGuestOutput = (out, exitCode) => {
    if (exitCode !== 0) return `exit ${exitCode}, want 0; output: ${out}`;
    if (/^FAIL /m.test(out)) return `guest reported failures: ${out}`;
    if (!/^done: 0 failures$/m.test(out)) {
      return `guest did not complete cleanly: ${out}`;
    }
    return null;
  };

  const standardProcess = (guest, extra) => async () => {
    const { proc, out } = freshProcess(null, extra);
    const res = await proc.runMainModule(await env.guestBytes(guest));
    return checkGuestOutput(out(), res.exitCode);
  };

  // ④ in a process: long long division, remainder and shifts
  // resolve from the libtcc1 unit the loader places first.
  await runCase('lldiv-process', standardProcess('lldiv_probe'));

  // ④ negative control: with the unit withheld, the same guest
  // is refused and the refusal names the missing helper — the
  // unit is what supplies it, not something else in the stack.
  await runCase('lldiv-process-without-unit', async () => {
    const { proc } = freshProcess(new Set(['libtcc1.tinyc.js']));
    let err = null;
    try {
      await proc.runMainModule(await env.guestBytes('lldiv_probe'));
    } catch (e) {
      err = e;
    }
    if (!err) return 'run unexpectedly succeeded without the unit';
    const msg = String(err.message ?? err);
    if (!msg.includes('__divdi3')) {
      return `rejection does not name __divdi3: ${msg}`;
    }
    return null;
  });

  // ⑤ taking an imported function's address.
  await runCase('addr-process', standardProcess('addr_probe'));

  // ⑥ time declarations.
  await runCase('time-process', standardProcess('time_probe'));

  // ⑦ errno, including perror's message text.
  await runCase('errno-process', async () => {
    const { proc, out, err } = freshProcess(null);
    const res = await proc.runMainModule(await env.guestBytes('errno_probe'));
    const bad = checkGuestOutput(out(), res.exitCode);
    if (bad) return bad;
    if (!err().includes('cstd2-perror: No such file or directory')) {
      return `perror text missing or wrong: ${JSON.stringify(err())}`;
    }
    return null;
  });

  // ⑦ the accessor under its glibc name, called directly:
  // the same cell through the by-name declaration, with
  // perror reporting a value stored through the function.
  await runCase('errno-location-process', async () => {
    const { proc, out, err } = freshProcess(null);
    const res = await proc.runMainModule(await env.guestBytes('errno_location_probe'));
    const bad = checkGuestOutput(out(), res.exitCode);
    if (bad) return bad;
    if (!err().includes('locprobe: Invalid argument')) {
      return `perror text missing or wrong: ${JSON.stringify(err())}`;
    }
    return null;
  });

  // ⑦ the resolver error number in glibc's form: h_errno as
  // a macro over __h_errno_location called directly, with
  // hstrerror's texts and herror reporting the same cell.
  await runCase('h-errno-process', async () => {
    const { proc, out, err } = freshProcess(null);
    const res = await proc.runMainModule(await env.guestBytes('h_errno_probe'));
    const bad = checkGuestOutput(out(), res.exitCode);
    if (bad) return bad;
    if (!err().includes('herrprobe: Unknown host')) {
      return `herror text missing or wrong: ${JSON.stringify(err())}`;
    }
    return null;
  });

  // ⑧ getenv / system, in a process created with an environment.
  const envOption = { env: { CST2_GREETING: 'hello-42' } };
  await runCase('env-process', standardProcess('env_probe', envOption));

  // ⑨ structs by value.
  await runCase('struct-process', standardProcess('struct_probe'));

  return results;
}

export function summarize(results) {
  let failed = 0;
  for (const r of results) {
    console.log(`${r.ok ? 'PASS' : 'FAIL'} ${r.name}${r.ok ? '' : `: ${r.detail}`}`);
    if (!r.ok) failed++;
  }
  console.log(`cstd2 suite: ${results.length - failed}/${results.length} passed`);
  return failed === 0;
}

/* A mock native module with the libtcc export names, for
 * loadTinycWithNative. */
export function makeMockNative() {
  return {
    main() { return 3; },
    tinyc_main() { return 7; },
    tcc_new() { return { fakeState: true }; },
    tcc_delete() {},
    tcc_set_lib_path() {},
    tcc_set_error_func() {},
    tcc_set_options() { return 0; },
    tcc_add_include_path() { return 0; },
    tcc_add_sysinclude_path() { return 0; },
    tcc_define_symbol() {},
    tcc_undefine_symbol() {},
    tcc_add_file() { return 0; },
    tcc_compile_string() { return 0; },
    tcc_set_output_type() { return 0; },
    tcc_add_library_path() { return 0; },
    tcc_add_library() { return 0; },
    tcc_output_file() { return 0; },
    tcc_relocate() { return 0; },
    tcc_get_symbol() { return 0; },
  };
}
