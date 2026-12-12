'use strict';
/* Round 213 CI check, npm leg (pair since round 236): the
 * service deployment pair - the peer service image and its
 * partition plan - is a separate component
 * (svcimg-<arch>-none) that is fetched only when a flat link
 * actually references the service surface.
 *
 * Driven by run_svcimg_checks.sh with:
 *   TINYC_TARGET_TRIPLE=x86_64-none
 *   TINYC_COMPONENT_BASE_URL=file://<this job's components-out>
 *   TINYC_COMPONENT_CACHE=<fresh empty dir>
 * argv: <installed-package-root> <work-dir> <payload.c path>
 * Asserts, by cache contents and download records:
 *   (a) a flat program that does not reference the service
 *       surface downloads no svcimg archive, caches neither
 *       pair file and places neither beside its output;
 *   (b) example 05's payload (which references the surface)
 *       downloads exactly the x86_64 svcimg archive and forms
 *       the complete deployment unit (program + peer image
 *       + partition plan);
 *   (c) a second service compile, through the State API this
 *       time, downloads nothing again.
 */
const fs = require('fs');
const path = require('path');
const assert = require('assert');

const PKG = process.argv[2];
const WORK = process.argv[3];
const PAYLOAD = process.argv[4];
const CACHE_BASE = process.env.TINYC_COMPONENT_CACHE;
const tinyc = require(path.join(PKG, 'index.js'));

function versionDir() {
  const dirs = fs.readdirSync(CACHE_BASE, { withFileTypes: true })
    .filter((e) => e.isDirectory())
    .map((e) => path.join(CACHE_BASE, e.name))
    .filter((d) => fs.existsSync(path.join(d, 'downloads')));
  assert.equal(dirs.length, 1, 'expected exactly one cache version dir');
  return dirs[0];
}
function walk(dir, out = []) {
  if (!fs.existsSync(dir)) return out;
  for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, e.name);
    if (e.isDirectory()) walk(p, out); else out.push(p);
  }
  return out;
}
const cacheImgs = () => walk(versionDir()).filter((p) => p.endsWith('.img'));
const cachePlans = () => walk(versionDir())
  .filter((p) => path.basename(p).startsWith('peerplan-'));
const downloads = () => {
  const d = path.join(versionDir(), 'downloads');
  return fs.existsSync(d) ? fs.readdirSync(d).sort() : [];
};

fs.mkdirSync(WORK, { recursive: true });
process.chdir(WORK);
fs.writeFileSync('plain.c',
  '#include "tinycplat.h"\nint main(void){ tinycplat_puts("plain\\n"); return 0; }\n');
fs.copyFileSync(PAYLOAD, 'payload.c');

// (a) plain flat program via runCli: no image anywhere.
let [rc, out] = tinyc.runCliCapture(
  ['plain.c', '-Wl,-Ttext=0x100000', '-o', 'plain.bin']);
assert.equal(rc, 0, 'plain compile failed: ' + out);
assert.ok(fs.existsSync('plain.bin'), 'plain.bin missing');
assert.ok(!fs.existsSync('service-x86_64-peer-none.img'),
  'peer image placed beside a non-service program');
assert.ok(!fs.existsSync('peerplan-x86_64.bin'),
  'peerplan placed beside a non-service program');
assert.deepEqual(cacheImgs(), [], 'image present in cache after plain compile');
assert.deepEqual(cachePlans(), [], 'plan present in cache after plain compile');
assert.deepEqual(downloads().filter((f) => f.includes('svcimg')), [],
  'svcimg archive downloaded for a non-service program');
console.log('(a) plain: OK, downloads =', JSON.stringify(downloads()));

// (b) service-referencing program via runCli: exactly one svcimg.
[rc, out] = tinyc.runCliCapture(
  ['payload.c', '-Wl,-Ttext=0x100000', '-o', 'payload.bin']);
assert.equal(rc, 0, 'payload compile failed: ' + out);
assert.ok(fs.existsSync('payload.bin'), 'payload.bin missing');
assert.ok(fs.existsSync('service-x86_64-peer-none.img'),
  'peer image not placed beside the service program');
assert.ok(fs.existsSync('peerplan-x86_64.bin'),
  'peerplan not placed beside the service program');
const dl1 = downloads();
const svc = dl1.filter((f) => f.includes('svcimg'));
assert.equal(svc.length, 1, 'expected exactly one svcimg download, got ' + JSON.stringify(dl1));
assert.ok(svc[0].startsWith('tinyc-svcimg-x86_64-none-'),
  'expected the x86_64 svcimg archive, got ' + svc[0]);
assert.equal(cacheImgs().length, 1, 'expected exactly one image in cache');
assert.equal(cachePlans().length, 1, 'expected exactly one plan in cache');
console.log('(b) service via runCli: OK, svcimg downloads =', JSON.stringify(svc));

// (c) again via the State API: no further download.
const before = downloads().map((f) =>
  [f, fs.statSync(path.join(versionDir(), 'downloads', f)).mtimeMs]);
const st = new tinyc.State(tinyc.TCC_OUTPUT_EXE);
st.addFile('payload.c');
st.outputFile('payload2.bin');
st.close();
assert.ok(fs.existsSync('payload2.bin'), 'payload2.bin missing');
assert.ok(fs.existsSync('service-x86_64-peer-none.img'));
assert.ok(fs.existsSync('peerplan-x86_64.bin'));
const after = downloads().map((f) =>
  [f, fs.statSync(path.join(versionDir(), 'downloads', f)).mtimeMs]);
assert.deepEqual(after, before, 'second service compile re-downloaded');
console.log('(c) service via State, no re-download: OK');
console.log('SVCIMG NPM CHECK PASS');
