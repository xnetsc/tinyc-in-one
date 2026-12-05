// Minimal host for modules produced by the shipped wasm32
// compiler: the output is a dylink unit envelope whose body
// imports the dylink host entries (memory, the function
// table, the two base globals) and plain libc names from
// "env", and exports its entry points.  This harness decodes
// the unit, supplies the dylink environment plus the libc
// surface the coverage probes use (memory functions, printf
// with the format subset the probes print, and the libm
// functions the scalar models call), runs the module's
// dylink initializer and its _start/main, and exits with its
// return code.
// Usage: node wasm_harness.mjs <module.wasm>
import { readFileSync } from 'node:fs';

const text = readFileSync(process.argv[2], 'utf8');
const meta = JSON.parse(
  text.slice(text.indexOf('{'), text.lastIndexOf('}') + 1));
const bytes = Buffer.from(meta.body, 'base64');
let memory = new WebAssembly.Memory(
  { initial: Math.ceil((meta.mem_size | 0) / 65536) });
let out = '';
const mem = () => new Uint8Array(memory.buffer);
const cstr = (p) => {
  const m = mem();
  let s = '';
  while (m[p] !== 0) s += String.fromCharCode(m[p++]);
  return s;
};
// The compiler's variadic calling convention passes the
// format pointer and a pointer to the argument area; the
// arguments lie in memory at their natural alignments (C
// default promotions apply: float arrives as double).
function fmt(format, vaPtr) {
  const dv = () => new DataView(memory.buffer);
  let cur = vaPtr;
  const align = (n) => { cur = Math.ceil(cur / n) * n; };
  const read32 = () => { align(4); const v = dv().getInt32(cur, true); cur += 4; return v; };
  const readU32 = () => { align(4); const v = dv().getUint32(cur, true); cur += 4; return v; };
  const read64 = () => { align(8); const v = dv().getBigInt64(cur, true); cur += 8; return v; };
  const readD = () => { align(8); const v = dv().getFloat64(cur, true); cur += 8; return v; };
  return format.replace(/%[-+ 0#\d.]*(?:ll|l|hh|h)?[a-zA-Z%]/g,
    (spec) => {
      if (spec === '%%') return '%';
      const m = spec.match(/^%([-+ 0#]*)(\d*)(?:\.(\d+))?(ll|l|hh|h)?([a-zA-Z])$/);
      if (!m) return spec;
      const [, flags, width, prec, len, conv] = m;
      let s;
      if (conv === 's') s = cstr(readU32());
      else if (conv === 'c') s = String.fromCharCode(read32() & 0xff);
      else if (conv === 'f' || conv === 'g' || conv === 'e') {
        const d = readD();
        s = conv === 'f' ? d.toFixed(prec !== undefined ? +prec : 6)
          : d.toPrecision(prec !== undefined ? +prec : 6);
      } else if (len === 'll') {
        const v = read64();
        if (conv === 'x' || conv === 'X') {
          s = BigInt.asUintN(64, v).toString(16);
          if (conv === 'X') s = s.toUpperCase();
        } else if (conv === 'u') s = BigInt.asUintN(64, v).toString();
        else s = v.toString();
      } else if (conv === 'x' || conv === 'X') {
        s = readU32().toString(16);
        if (conv === 'X') s = s.toUpperCase();
      } else if (conv === 'u') s = String(readU32());
      else s = String(read32());
      if (width) {
        const w = +width;
        if (s.length < w) {
          s = flags.includes('0') && !flags.includes('-')
            ? s.padStart(w, '0') : s.padStart(w, ' ');
        }
      }
      return s;
    });
}
const env = {
  memcpy: (d, s, n) => { mem().copyWithin(d, s, s + n); return d; },
  memmove: (d, s, n) => { mem().copyWithin(d, s, s + n); return d; },
  memset: (d, v, n) => { mem().fill(v & 0xff, d, d + n); return d; },
  memcmp: (a, b, n) => {
    const m = mem();
    for (let i = 0; i < n; i++) if (m[a + i] !== m[b + i])
      return m[a + i] - m[b + i];
    return 0;
  },
  strlen: (p) => { const m = mem(); let n = 0; while (m[p + n]) n++; return n; },
  printf: (f, va) => { out += fmt(cstr(f), va); return 0; },
  puts: (p) => { out += cstr(p) + '\n'; return 0; },
  putchar: (c) => { out += String.fromCharCode(c & 0xff); return c; },
  // compiler-rt 64-bit shift helpers the backend imports
  // instead of linking libtcc1 in a freestanding module
  __ashldi3: (a, b) => a << BigInt(b & 63),
  __ashrdi3: (a, b) => a >> BigInt(b & 63),
  __lshrdi3: (a, b) => BigInt.asUintN(64, a) >> BigInt(b & 63),
  // compiler-rt 64-bit division helpers, same footing as
  // the shift helpers above (BigInt division truncates
  // toward zero, as in C)
  __divdi3: (a, b) => a / b,
  __moddi3: (a, b) => a % b,
  __udivdi3: (a, b) => BigInt.asUintN(64, a) / BigInt.asUintN(64, b),
  __umoddi3: (a, b) => BigInt.asUintN(64, a) % BigInt.asUintN(64, b),
  fabs: Math.abs, fabsf: Math.abs,
  sqrt: Math.sqrt, sqrtf: Math.sqrt,
  ceil: Math.ceil, ceilf: Math.ceil,
  floor: Math.floor, floorf: Math.floor,
  trunc: Math.trunc, truncf: Math.trunc,
  nearbyint: (x) => Math.round(x), nearbyintf: (x) => Math.round(x),
  rint: (x) => Math.round(x), rintf: (x) => Math.round(x),
};
env.memory = memory;
env.__indirect_function_table = new WebAssembly.Table({
  initial: 1 + (meta.table_size | 0), element: 'anyfunc' });
env.__memory_base = new WebAssembly.Global(
  { value: 'i32', mutable: false }, 0);
env.__table_base = new WebAssembly.Global(
  { value: 'i32', mutable: false }, 1);
const { instance } = await WebAssembly.instantiate(bytes, { env });
if (typeof instance.exports.__tinyc_dylink_init === 'function') {
  instance.exports.__tinyc_dylink_init();
}
const entry = instance.exports._start || instance.exports.main
  || instance.exports.__main_argc_argv;
let rc = 0;
if (entry) rc = entry() | 0;
process.stdout.write(out);
process.exit(rc);
