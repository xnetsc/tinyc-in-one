#!/usr/bin/env node
'use strict';
/* Fetch one tinyc distribution component into the component cache.
 *
 * A component is a .tar.gz archive named by the packaging
 * manifest's components section (a cross compiler binary, or one
 * target's sysroot). This script is deliberately dependency-free
 * (no koffi, no package code): index.js runs it with spawnSync
 * when a combination is not bundled in the package and not yet in
 * the cache, so the package's synchronous resolution API can stay
 * synchronous.
 *
 *   node fetch-component.js --name comp-<host>-<target> \
 *     --file tinyc-comp-<host>-<target>-<version>.tar.gz \
 *     --sha256 <hex> --base-url <url> --cache <cache-root>
 *
 * Behaviour: the archive is expected at <cache>/downloads/<file>
 * (a manually placed or previously downloaded copy is reused);
 * when absent it is downloaded from <base-url>/<file> (http:,
 * https: with redirects, or file:). The archive's sha256 must
 * match --sha256 before anything is extracted. Extraction goes
 * to the cache root (the archives carry the unified layout:
 * natives/... or sysroot/...), then the marker
 * <cache>/.components/<name>.json is written last, so an
 * interrupted fetch never looks complete.
 *
 * Result is one JSON line on stdout: {"ok":true} or
 * {"ok":false,"error":"..."}. The error text names the component,
 * the URL tried and the cause; index.js wraps it with the manual
 * recovery steps.
 */
const fs = require('fs');
const path = require('path');
const http = require('http');
const https = require('https');
const zlib = require('zlib');
const crypto = require('crypto');

function parseArgs(argv) {
  const out = {};
  for (let i = 0; i < argv.length; i += 2) {
    const k = argv[i];
    if (!k.startsWith('--') || i + 1 >= argv.length) {
      throw new Error(`bad argument: ${k}`);
    }
    out[k.slice(2)] = argv[i + 1];
  }
  for (const k of ['name', 'file', 'sha256', 'base-url', 'cache']) {
    if (!out[k]) throw new Error(`--${k} is required`);
  }
  return out;
}

function sha256File(p) {
  return new Promise((resolve, reject) => {
    const h = crypto.createHash('sha256');
    const s = fs.createReadStream(p);
    s.on('data', (d) => h.update(d));
    s.on('end', () => resolve(h.digest('hex')));
    s.on('error', reject);
  });
}

function download(url, destTmp) {
  return new Promise((resolve, reject) => {
    const u = new URL(url);
    if (u.protocol === 'file:') {
      fs.copyFile(decodeURIComponent(u.pathname), destTmp, (e) =>
        e ? reject(new Error(`cannot read ${url}: ${e.message}`)) : resolve());
      return;
    }
    const lib = u.protocol === 'https:' ? https : http;
    const req = lib.get(u, { headers: { 'User-Agent': 'tinyc-component-fetch' } },
      (res) => {
        if (res.statusCode >= 300 && res.statusCode < 400 && res.headers.location) {
          res.resume();
          const next = new URL(res.headers.location, u).href;
          download(next, destTmp).then(resolve, reject);
          return;
        }
        if (res.statusCode !== 200) {
          res.resume();
          reject(new Error(`HTTP ${res.statusCode} for ${url}`));
          return;
        }
        const out = fs.createWriteStream(destTmp);
        res.pipe(out);
        out.on('finish', () => out.close(() => resolve()));
        out.on('error', reject);
      });
    req.on('error', (e) => reject(new Error(`cannot fetch ${url}: ${e.message}`)));
    req.setTimeout(120000, () => req.destroy(new Error(`timeout fetching ${url}`)));
  });
}

/* Minimal tar reader: ustar plus the GNU longname ('L') and pax
 * ('x', path record only) extensions - the shapes Python's
 * tarfile emits for the component archives. Returns a list of
 * {name, mode, data} for regular files. Absolute paths and '..'
 * entries are rejected: an archive never writes outside the
 * cache root. */
function parseTar(buf) {
  const files = [];
  let off = 0;
  let longName = null;
  let paxPath = null;
  const text = (a, b) => buf.toString('utf8', a, b).replace(/\0.*$/, '');
  while (off + 512 <= buf.length) {
    const header = buf.subarray(off, off + 512);
    if (header.every((b) => b === 0)) break;
    let name = text(off, off + 100);
    const mode = parseInt(text(off + 100, off + 108), 8) || 0o644;
    const size = parseInt(text(off + 124, off + 136), 8) || 0;
    const type = String.fromCharCode(header[156]);
    const prefix = text(off + 345, off + 500);
    if (prefix) name = `${prefix}/${name}`;
    const dataStart = off + 512;
    const data = buf.subarray(dataStart, dataStart + size);
    if (type === 'L') {
      longName = data.toString('utf8').replace(/\0.*$/, '');
    } else if (type === 'x') {
      const rec = data.toString('utf8');
      const m = /(?:^|\n)\d+ path=(.*)\n/.exec(rec);
      paxPath = m ? m[1] : null;
    } else if (type === '0' || type === '\0' || type === '') {
      const finalName = paxPath || longName || name;
      if (finalName.startsWith('/') || finalName.split('/').includes('..')) {
        throw new Error(`unsafe path in component archive: ${finalName}`);
      }
      files.push({ name: finalName, mode, data: Buffer.from(data) });
      longName = null;
      paxPath = null;
    } else {
      longName = null;
      paxPath = null;
    }
    off = dataStart + Math.ceil(size / 512) * 512;
  }
  return files;
}

function extract(archivePath, cacheRoot) {
  const gz = fs.readFileSync(archivePath);
  const tar = zlib.gunzipSync(gz);
  const files = parseTar(tar);
  for (const f of files) {
    const dest = path.join(cacheRoot, f.name);
    fs.mkdirSync(path.dirname(dest), { recursive: true });
    fs.writeFileSync(dest, f.data, { mode: f.mode & 0o777 });
  }
  return files.length;
}

async function main() {
  const args = parseArgs(process.argv.slice(2));
  const cacheRoot = args.cache;
  const downloads = path.join(cacheRoot, 'downloads');
  fs.mkdirSync(downloads, { recursive: true });
  const archive = path.join(downloads, args.file);
  const url = `${args['base-url'].replace(/\/+$/, '')}/${args.file}`;
  if (!fs.existsSync(archive)) {
    const tmp = `${archive}.tmp-${process.pid}`;
    try {
      await download(url, tmp);
      fs.renameSync(tmp, archive);
    } catch (e) {
      try { fs.unlinkSync(tmp); } catch { /* nothing to clean */ }
      throw new Error(`download of component ${args.name} failed: ${e.message}`);
    }
  }
  const digest = await sha256File(archive);
  if (digest !== args.sha256) {
    throw new Error(
      `component ${args.name}: sha256 mismatch for ${archive}: ` +
      `expected ${args.sha256}, got ${digest}; the file is not used`);
  }
  const n = extract(archive, cacheRoot);
  const markerDir = path.join(cacheRoot, '.components');
  fs.mkdirSync(markerDir, { recursive: true });
  fs.writeFileSync(path.join(markerDir, `${args.name}.json`),
    JSON.stringify({ name: args.name, file: args.file, sha256: digest }) + '\n');
  return { files: n, url };
}

main().then(
  (r) => { console.log(JSON.stringify({ ok: true, ...r })); },
  (e) => {
    console.log(JSON.stringify({ ok: false, error: String(e.message || e) }));
    process.exit(1);
  });
