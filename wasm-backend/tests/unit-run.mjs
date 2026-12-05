// unit-run.mjs - shared loader for the wasm backend's regression
// runners.  Every executable output of the compiler is a dylink
// unit: a JS envelope that registers one JSON manifest whose
// "body" field is the module's base64, whose "flavor" is 1 for a
// main module and 2 for a side module, whose "exe" / "dll" fields
// carry the unit's identity attributes, whose "needed" lists the
// units it depends on, and whose "exports" entries describe the
// unit's exports ({ name, kind }, kind 0 = function).
//
// parseUnit decodes an envelope; instantiateUnit builds the
// dylink host environment the body requires - memory and the
// indirect function table sized from the manifest (slot 0 of the
// table is reserved, so the table gets table_size + 1 slots),
// __memory_base 0 and __table_base 1 - merges the caller's
// extraEnv stubs into env, instantiates, and runs the module's
// __tinyc_dylink_init before returning.  extraEnv may be a plain
// object or a function of { memory, table, meta } returning one,
// for stubs (memset, printf, ...) that operate on the unit's
// memory.  With { stubUnknown: true } the env is wrapped in a
// Proxy that answers any further import with a () => 0 stub
// function.
import { readFileSync } from 'node:fs';

export function parseUnit(data) {
  const text = typeof data === 'string'
    ? data
    : Buffer.from(data).toString('utf8');
  const start = text.indexOf('{');
  const end = text.lastIndexOf('}');
  if (start < 0 || end <= start) {
    throw new Error('unit file carries no manifest object');
  }
  const meta = JSON.parse(text.slice(start, end + 1));
  if (typeof meta.body !== 'string') {
    throw new Error('unit manifest carries no body');
  }
  const bytes = Buffer.from(meta.body, 'base64');
  return { meta, bytes, module: new WebAssembly.Module(bytes) };
}

/** The unit's declared function exports (manifest kind 0). */
export function functionExports(meta) {
  return meta.exports.filter((e) => e.kind === 0).map((e) => e.name);
}

export function instantiateUnit(unit, { extraEnv, stubUnknown } = {}) {
  const { meta } = unit;
  const memory = new WebAssembly.Memory(
    { initial: Math.max(1, Math.ceil((meta.mem_size | 0) / 65536)) });
  const table = new WebAssembly.Table(
    { initial: 1 + (meta.table_size | 0), element: 'anyfunc' });
  const extra = typeof extraEnv === 'function'
    ? extraEnv({ memory, table, meta })
    : (extraEnv ?? {});
  let env = {
    memory,
    __indirect_function_table: table,
    __memory_base: new WebAssembly.Global(
      { value: 'i32', mutable: false }, 0),
    __table_base: new WebAssembly.Global(
      { value: 'i32', mutable: false }, 1),
    ...extra,
  };
  if (stubUnknown) {
    env = new Proxy(env, {
      get: (t, k) => (typeof k !== 'string' || k in t ? t[k] : () => 0),
    });
  }
  const instance = new WebAssembly.Instance(unit.module, { env });
  if (typeof instance.exports.__tinyc_dylink_init === 'function') {
    instance.exports.__tinyc_dylink_init();
  }
  return { instance, exports: instance.exports, memory, table, ...unit };
}

/** Read a unit file (path string or URL) and instantiate it. */
export function loadUnitFile(path, opts) {
  return instantiateUnit(parseUnit(readFileSync(path)), opts);
}
