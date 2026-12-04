// build-wasm-static.mjs - shared machinery for the wasm32
// sysroot's static library builds (build-wasm-curl.mjs,
// build-wasm-pcre2.mjs, build-wasm-mbedtls.mjs,
// build-wasm-pqc.mjs).
//
// The default libraries ship as true static archives, the same
// form the native targets ship: each library source is compiled
// to a relocatable object (the wasm32 compiler's -c output: an
// ELF32 object whose function bodies ride in its .wasmfuncs
// section), the objects are collected with the compiler's -ar,
// and a guest links the archive with the ordinary -l spelling -
// the linker pulls the members that resolve its undefined
// symbols, exactly as against the native archives.
//
// An archive whose objects depend on a sibling archive's
// symbols (libpqc's PSA slice calls libmbedcrypto's CTR-DRBG
// and entropy entry points) declares the dependency in a
// __.tinyc_deps member - one library name per line - which the
// linker follows through the same library search that found
// the archive itself, so a lone -lpqc closes over libmbedcrypto
// the way the native link of the same archives does.

import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';

/** Compile every source to an object file in buildDir and
 *  return the object paths. Object names are obj0000.o,
 *  obj0001.o, ... in source order: deterministic across builds
 *  and free of the basename collisions between source
 *  directories (the vendored PQClean scheme directories all
 *  carry a kem.c, a sign.c, ...). */
export function compileObjects(tcc, buildDir, sources, args) {
  fs.mkdirSync(buildDir, { recursive: true });
  const objs = [];
  sources.forEach((src, i) => {
    const obj = path.join(buildDir,
      `obj${String(i).padStart(4, '0')}.o`);
    execFileSync(tcc, [...args, '-c', src, '-o', obj],
      { stdio: 'inherit' });
    objs.push(obj);
  });
  return objs;
}

/** Create the static archive at outPath from objs with the
 *  compiler's -ar, then append the __.tinyc_deps member when
 *  deps (sibling library names, without the lib prefix or the
 *  .a suffix - the names a -l flag would carry) are given. */
export function writeArchive(tcc, outPath, objs, deps = null) {
  fs.rmSync(outPath, { force: true });
  execFileSync(tcc, ['-ar', 'rcs', outPath, ...objs],
    { stdio: 'inherit' });
  if (deps && deps.length) appendDepsMember(outPath, deps);
}

/** Append the __.tinyc_deps member to an ar archive. The
 *  member is not in the archive's symbol index (member
 *  selection never needs it); the linker's dependency walk
 *  reads the members in order and finds it wherever it sits. */
export function appendDepsMember(arPath, deps) {
  const body = Buffer.from(deps.join('\n') + '\n', 'utf8');
  const header = Buffer.alloc(60, 0x20);
  header.write('__.tinyc_deps', 0);
  header.write('0', 16);            // mtime
  header.write('0', 28);            // uid
  header.write('0', 34);            // gid
  header.write('100644', 40);       // mode
  header.write(String(body.length), 48);
  header.write('`\n', 58);
  const fd = fs.openSync(arPath, 'a');
  try {
    if (fs.fstatSync(fd).size % 2) fs.writeSync(fd, Buffer.from('\n'));
    fs.writeSync(fd, header);
    fs.writeSync(fd, body);
    if (body.length % 2) fs.writeSync(fd, Buffer.from('\n'));
  } finally {
    fs.closeSync(fd);
  }
}

/** The set of symbols an ar archive's "/" index defines. */
export function archiveSymbols(arPath) {
  const data = fs.readFileSync(arPath);
  if (data.subarray(0, 8).toString('latin1') !== '!<arch>\n')
    throw new Error(`${arPath}: not an archive`);
  const syms = new Set();
  let off = 8;
  while (off + 60 <= data.length) {
    const name = data.subarray(off, off + 16).toString('latin1').trim();
    const size = parseInt(
      data.subarray(off + 48, off + 58).toString('latin1').trim(), 10);
    if (Number.isNaN(size)) break;
    if (name === '/') {
      const body = data.subarray(off + 60, off + 60 + size);
      const n = body.readUInt32BE(0);
      let p = 4 + 4 * n;
      for (let i = 0; i < n; i++) {
        const end = body.indexOf(0, p);
        if (end < 0) break;
        syms.add(body.subarray(p, end).toString('utf8'));
        p = end + 1;
      }
    }
    off += 60 + size + (size % 2);
  }
  return syms;
}

/** Fail the build unless every name in `required` is defined
 *  by the archive at arPath. */
export function requireExports(label, arPath, required) {
  const syms = archiveSymbols(arPath);
  const missing = required.filter((n) => !syms.has(n));
  if (missing.length) {
    console.error(`${label}: ${path.basename(arPath)} is missing ` +
      `exports: ${missing.join(' ')}`);
    process.exit(1);
  }
}

/** The --check verdict for one output: compare the freshly
 *  built file at freshPath with the committed one at outPath.
 *  Returns true when they are byte-identical. */
export function checkCurrent(label, outPath, freshPath) {
  const committed = fs.existsSync(outPath)
    ? fs.readFileSync(outPath) : null;
  const fresh = fs.readFileSync(freshPath);
  if (!committed || !committed.equals(fresh)) {
    console.error(`${label}: committed ${path.basename(outPath)} ` +
      'has drifted; regenerate it');
    return false;
  }
  console.log(`${label}: committed ${path.basename(outPath)} is current`);
  return true;
}

/** Place a freshly built file at its committed path (the
 *  non-check path of the build scripts). */
export function commitOutput(outPath, freshPath) {
  fs.copyFileSync(freshPath, outPath);
  console.log(`wrote ${outPath} (${fs.statSync(outPath).size} bytes)`);
}
