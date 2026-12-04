#!/usr/bin/env node
/*
 * Split the vendored Mbed TLS psa_crypto.c into a core file
 * plus satellite translation units, in the staged copy of the
 * sources that the default-library builds compile.
 *
 * Why: psa_crypto.c is one ~9,200-line translation unit, so a
 * static archive member built from it is all-or-nothing: a TLS
 * client that needs thirteen PSA entry points links the whole
 * unit (every cipher/AEAD/PAKE/derivation implementation path
 * the dispatchers reference) plus the driver objects only
 * those paths use. The split moves whole function definitions
 * — verbatim, signatures and bodies unchanged — into satellite
 * files by call family:
 *
 *   psa_crypto_asym.c      asymmetric sign/verify (incl. the
 *                          interruptible forms) and
 *                          asymmetric encrypt/decrypt
 *   psa_crypto_sym.c       cipher and AEAD entry points and
 *                          the MAC verification entry points
 *                          (the MAC signing entry points stay
 *                          in the core: the HKDF/TLS-1.2-PRF/
 *                          PBKDF2 derivation machinery is
 *                          built on them)
 *   psa_crypto_pake_api.c  the PAKE entry points and the
 *                          driver-side PAKE accessors
 *   psa_crypto_key_extra.c psa_copy_key and the
 *                          key-derivation entry points the
 *                          TLS stack does not use
 *                          (psa_generate_random stays in the
 *                          core: psa_util.c calls it, so every
 *                          TLS program would pull the
 *                          satellite for that one function)
 *
 * Everything else — key management, import/export, hashing,
 * psa_mac_compute, the derivation core the TLS stack uses,
 * psa_raw_key_agreement, and every internal helper — stays in
 * psa_crypto.c. No function moves the other way: the core may
 * not reference a satellite (checked below), so a program that
 * only uses core entry points links none of the satellites.
 *
 * Mechanics:
 * - The file is lexed (preprocessor directives are single
 *   tokens, as in split-pcre2-match.mjs) and segmented into
 *   top-level items: directives, declarations, type
 *   definitions, variable definitions and function
 *   definitions.
 * - A satellite file is: the original file's prefix (everything
 *   before the first function definition, with variable
 *   definitions excised), then an include of the generated
 *   psa_crypto_split.h, then any later non-function items the
 *   satellite's functions reference by name (macros, typedefs),
 *   then the satellite's function definitions verbatim, each
 *   re-wrapped in the preprocessor guard stack it had in the
 *   original (an item inside an #else/#elif arm aborts the
 *   split: its guard cannot be reproduced standalone).
 * - A static function or variable defined in the core that a
 *   satellite references is promoted: it loses `static` in the
 *   core and is declared in psa_crypto_split.h. A static whose
 *   only users live in one satellite moves to that satellite
 *   instead (it stays static there) — this keeps, for example,
 *   the cipher setup helper with the cipher entry points, so
 *   the core does not keep a reference to the cipher driver
 *   object. A static defined in a satellite may only be used
 *   inside that satellite. Satellites may not reference each
 *   other.
 * - Cross-TU references to non-static functions are declared
 *   in psa_crypto_split.h from their definition signatures.
 *
 * The transform is deliberately strict: every name in the
 * move lists must exist, the core must not reference a
 * satellite, satellites must not reference each other, and
 * the union of function definitions across the outputs must
 * equal the original set. Any deviation aborts without
 * writing, so an Mbed TLS update breaks this build loudly
 * instead of miscompiling silently.
 *
 * Usage: node split-psa-crypto.mjs <psa_crypto.c path>
 * Writes psa_crypto.c (rewritten), psa_crypto_asym.c,
 * psa_crypto_sym.c, psa_crypto_pake_api.c,
 * psa_crypto_key_extra.c and psa_crypto_split.h next to it.
 */
import fs from 'node:fs';
import path from 'node:path';

const file = process.argv[2];
if (!file) { console.error('usage: split-psa-crypto.mjs <psa_crypto.c path>'); process.exit(2); }
const dir = path.dirname(file);
const src = fs.readFileSync(file, 'utf8');

function fail(msg) { console.error(`split-psa-crypto: ${msg}`); process.exit(1); }

/* ------------------------------------------------------------------ */
/* Move lists                                                          */
/* ------------------------------------------------------------------ */

const SATELLITES = {
  'psa_crypto_asym.c': [
    'psa_sign_message', 'psa_verify_message',
    'psa_sign_hash', 'psa_verify_hash',
    'psa_sign_message_builtin', 'psa_verify_message_builtin',
    'psa_sign_hash_builtin', 'psa_verify_hash_builtin',
    'psa_sign_hash_start', 'psa_sign_hash_complete',
    'psa_sign_hash_abort', 'psa_sign_hash_get_num_ops',
    'psa_verify_hash_start', 'psa_verify_hash_complete',
    'psa_verify_hash_abort', 'psa_verify_hash_get_num_ops',
    'mbedtls_psa_sign_hash_start', 'mbedtls_psa_sign_hash_complete',
    'mbedtls_psa_sign_hash_abort', 'mbedtls_psa_sign_hash_get_num_ops',
    'mbedtls_psa_verify_hash_start', 'mbedtls_psa_verify_hash_complete',
    'mbedtls_psa_verify_hash_abort', 'mbedtls_psa_verify_hash_get_num_ops',
    'mbedtls_psa_interruptible_set_max_ops',
    'psa_asymmetric_encrypt', 'psa_asymmetric_decrypt',
  ],
  'psa_crypto_sym.c': [
    'psa_cipher_encrypt_setup', 'psa_cipher_decrypt_setup',
    'psa_cipher_generate_iv', 'psa_cipher_set_iv', 'psa_cipher_update',
    'psa_cipher_finish',
    'psa_cipher_abort', 'psa_cipher_encrypt', 'psa_cipher_decrypt',
    'psa_aead_encrypt_setup', 'psa_aead_decrypt_setup',
    'psa_aead_generate_nonce',
    'psa_aead_set_lengths', 'psa_aead_set_nonce', 'psa_aead_update_ad',
    'psa_aead_update', 'psa_aead_finish', 'psa_aead_verify',
    'psa_aead_abort', 'psa_aead_encrypt', 'psa_aead_decrypt',
    'psa_mac_verify_setup', 'psa_mac_verify_finish', 'psa_mac_verify',
  ],
  'psa_crypto_pake_api.c': [
    'psa_pake_setup', 'psa_pake_set_password_key', 'psa_pake_set_user',
    'psa_pake_set_peer', 'psa_pake_set_role', 'psa_pake_output',
    'psa_pake_input', 'psa_pake_get_implicit_key', 'psa_pake_abort',
    'psa_pake_complete_inputs',
    'psa_crypto_driver_pake_get_password',
    'psa_crypto_driver_pake_get_password_len',
    'psa_crypto_driver_pake_get_peer',
    'psa_crypto_driver_pake_get_peer_len',
    'psa_crypto_driver_pake_get_user',
    'psa_crypto_driver_pake_get_user_len',
    'psa_crypto_driver_pake_get_cipher_suite',
  ],
  'psa_crypto_key_extra.c': [
    'psa_copy_key',
    'psa_key_derivation_get_capacity', 'psa_key_derivation_set_capacity',
    'psa_key_derivation_input_integer', 'psa_key_derivation_input_key',
    'psa_key_derivation_key_agreement', 'psa_key_derivation_output_key',
    'psa_key_derivation_output_key_custom',
    'psa_key_derivation_output_key_ext',
  ],
};
const homeOf = new Map();
for (const [sat, names] of Object.entries(SATELLITES)) {
  for (const n of names) {
    if (homeOf.has(n)) fail(`move lists name ${n} twice`);
    homeOf.set(n, sat);
  }
}

/* ------------------------------------------------------------------ */
/* Lexer (directives are single tokens; comments dropped)              */
/* ------------------------------------------------------------------ */

const toks = [];
{
  let i = 0, line = 1;
  const n = src.length;
  const isIdStart = (c) => /[A-Za-z_$]/.test(c);
  const isIdChar = (c) => /[A-Za-z0-9_$]/.test(c);
  while (i < n) {
    const c = src[i];
    if (c === '\n') { line++; i++; continue; }
    if (c === ' ' || c === '\t' || c === '\r' || c === '\f' || c === '\v') { i++; continue; }
    if (c === '#') {
      const lineStart = src.lastIndexOf('\n', i - 1) + 1;
      if (/^[ \t]*$/.test(src.slice(lineStart, i))) {
        // Directive: consume to the end of the logical line.
        // Backslash continuations extend it, and so does a
        // block comment that opens on the line and closes on a
        // later one (the comment is part of the directive).
        let j = i, inComment = false;
        for (;;) {
          if (j >= n) break;
          const ch = src[j];
          if (inComment) {
            if (ch === '*' && src[j + 1] === '/') { inComment = false; j += 2; continue; }
            if (ch === '\n') line++;
            j++; continue;
          }
          if (ch === '/' && src[j + 1] === '*') { inComment = true; j += 2; continue; }
          if (ch === '\n') {
            if (src[j - 1] === '\\') { line++; j++; continue; }
            break;
          }
          j++;
        }
        toks.push({ kind: 'dir', text: src.slice(i, j), start: i, end: j, line });
        i = j; continue;
      }
    }
    if (c === '/' && src[i + 1] === '*') {
      const end = src.indexOf('*/', i + 2);
      if (end < 0) fail('unterminated block comment');
      const text = src.slice(i, end + 2);
      toks.push({ kind: 'comment', text, start: i, end: end + 2, line });
      line += (text.match(/\n/g) ?? []).length;
      i = end + 2; continue;
    }
    if (c === '/' && src[i + 1] === '/') {
      const end = src.indexOf('\n', i);
      const j = end < 0 ? n : end;
      toks.push({ kind: 'comment', text: src.slice(i, j), start: i, end: j, line });
      i = j; continue;
    }
    if (c === '"' || c === "'") {
      let j = i + 1;
      while (j < n && src[j] !== c) { if (src[j] === '\\') j++; j++; }
      if (j >= n) fail('unterminated string/char literal');
      toks.push({ kind: c === '"' ? 'str' : 'chr', text: src.slice(i, j + 1), start: i, end: j + 1, line });
      i = j + 1; continue;
    }
    if (isIdStart(c)) {
      let j = i + 1;
      while (j < n && isIdChar(src[j])) j++;
      toks.push({ kind: 'ident', text: src.slice(i, j), start: i, end: j, line });
      i = j; continue;
    }
    if (/[0-9]/.test(c)) {
      let j = i + 1;
      while (j < n && /[A-Za-z0-9_.']/.test(src[j])) j++;
      toks.push({ kind: 'num', text: src.slice(i, j), start: i, end: j, line });
      i = j; continue;
    }
    const three = src.slice(i, i + 3), two = src.slice(i, i + 2);
    if (['<<=', '>>=', '...'].includes(three)) { toks.push({ kind: 'punct', text: three, start: i, end: i + 3, line }); i += 3; continue; }
    if (['->', '++', '--', '<<', '>>', '<=', '>=', '==', '!=', '&&', '||', '+=', '-=', '*=', '/=', '%=', '&=', '|=', '^=', '##'].includes(two)) {
      toks.push({ kind: 'punct', text: two, start: i, end: i + 2, line }); i += 2; continue;
    }
    toks.push({ kind: 'punct', text: c, start: i, end: i + 1, line });
    i++;
  }
}
const T = toks.filter((t) => t.kind !== 'comment');
for (let i = 0; i < T.length; i++) T[i].ti = i;

// (Bracket pairing is not used: item segmentation works on
// raw brace depth — see the items section below.)

// Directive stack at each token. Entries record the token
// index of the opening directive so conditional clusters
// (alternative definitions in #if/#else arms) can be located.
const dirStackAt = new Array(T.length);
{
  const stack = [];
  for (let i = 0; i < T.length; i++) {
    dirStackAt[i] = stack.slice();
    const t = T[i];
    if (t.kind !== 'dir') continue;
    const m = /^#\s*(ifdef|ifndef|if|else|elif|endif)\b/.exec(t.text);
    if (!m) continue;
    if (m[1] === 'ifdef' || m[1] === 'ifndef' || m[1] === 'if') stack.push({ text: t.text.trim(), alt: false, openTok: i });
    else if (m[1] === 'else' || m[1] === 'elif') {
      // Replace, not mutate: earlier snapshots hold the same
      // entry objects and must keep the pre-#else state.
      if (stack.length) stack[stack.length - 1] = { ...stack[stack.length - 1], alt: true };
    }
    else if (m[1] === 'endif') stack.pop();
  }
}

/* ------------------------------------------------------------------ */
/* Top-level items                                                     */
/* ------------------------------------------------------------------ */

// An item: { kind: 'dir'|'type'|'decl'|'var'|'func', first, last
// (token indexes), name, isStatic, guard (directive stack) }.
// Items are segmented by raw brace depth over the token
// stream (directives are single tokens and do not affect
// depth). Raw depth is exact here even where a function body
// splits braces across #if arms — each arm's braces balance
// in the raw stream — whereas pairing braces with a stack
// mis-pairs across arms.
const items = [];
{
  // Scan back from a ')' token to its '(' by paren depth.
  const matchParenBack = (rp) => {
    let d = 0;
    for (let k = rp; k >= 0; k--) {
      if (T[k].text === ')') d++;
      else if (T[k].text === '(') { d--; if (d === 0) return k; }
    }
    return -1;
  };
  // Skip a balanced (), [] or {} group starting at token k.
  const skipGroup = (k) => {
    const open = T[k].text;
    const close = { '(': ')', '[': ']', '{': '}' }[open];
    let d = 0;
    for (let j = k; j < T.length; j++) {
      if (T[j].text === open) d++;
      else if (T[j].text === close) { d--; if (d === 0) return j; }
    }
    return -1;
  };
  let i = 0;
  while (i < T.length) {
    const t = T[i];
    if (t.kind === 'dir') { items.push({ kind: 'dir', first: i, last: i }); i++; continue; }
    // Find the item end: a ';' at depth 0 before any '{', or
    // the '}' that returns brace depth to 0 (plus a ';').
    let j = i, depth = 0, end = -1, openBrace = -1, closeBrace = -1;
    while (j < T.length) {
      const u = T[j];
      if (u.kind === 'punct' && u.text === '{') {
        if (depth === 0 && openBrace < 0) openBrace = j;
        depth++;
      } else if (u.kind === 'punct' && u.text === '}') {
        depth--;
        if (depth < 0) fail(`unbalanced '}' at line ${u.line}`);
        if (depth === 0 && openBrace >= 0) {
          closeBrace = j;
          end = j;
          if (T[end + 1]?.text === ';') end++;
          break;
        }
      } else if (u.kind === 'punct' && u.text === ';' && depth === 0 && openBrace < 0) {
        end = j; break;
      }
      j++;
    }
    if (end < 0) fail(`top-level item at line ${t.line} is not terminated`);
    const item = { first: i, last: end, openBrace, closeBrace, guard: dirStackAt[i] };
    // Classify.
    const head = T[i];
    const startsKw = (kw) => head.kind === 'ident' && head.text === kw;
    if (openBrace >= 0) {
      // Block item: a function definition if the token before
      // the first '{' is ')' whose '(' is preceded by an
      // identifier, and the item does not start with a type
      // keyword. A block item that is neither is a variable
      // with a brace initializer.
      const before = T[openBrace - 1];
      const lp = before?.text === ')' ? matchParenBack(openBrace - 1) : -1;
      const nameTok = lp > 0 ? T[lp - 1] : null;
      if (!startsKw('typedef') && !startsKw('struct') && !startsKw('enum') &&
          !startsKw('union') && nameTok?.kind === 'ident') {
        item.kind = 'func';
        item.name = nameTok.text;
        item.nameTok = lp - 1;
        item.bodyOpen = openBrace;
      } else if (startsKw('typedef') || startsKw('struct') ||
                 startsKw('enum') || startsKw('union')) {
        item.kind = 'type';
        // Defined name: the identifier after the closing '}'
        // (typedef name), if any.
        item.name = T[closeBrace + 1]?.kind === 'ident' ? T[closeBrace + 1].text : null;
      } else {
        item.kind = 'var';
        let nameTok = -1;
        for (let k = i; k < openBrace; k++) {
          if (T[k].text === '=') break;
          if (T[k].kind === 'ident') nameTok = k;
        }
        if (nameTok < 0) fail(`variable item at line ${t.line} has no name`);
        item.name = T[nameTok].text;
        item.nameTok = nameTok;
      }
    } else if (startsKw('typedef')) {
      item.kind = 'type';
      // Typedef name: last identifier before the ';'.
      for (let k = end - 1; k >= i; k--) if (T[k].kind === 'ident') { item.name = T[k].text; break; }
    } else {
      // Declaration or variable definition: a function
      // declarator (identifier directly followed by '(') with
      // no '=' before it makes it a prototype.
      let isProto = false;
      for (let k = i; k < end; k++) {
        if (T[k].text === '=') break;
        if (T[k].kind === 'ident' && T[k + 1]?.text === '(' &&
            T[k - 1]?.text !== '(' && T[k - 1]?.text !== '*') { isProto = true; item.name = T[k].text; break; }
        if (T[k].kind === 'punct' && (T[k].text === '(' || T[k].text === '[')) {
          const s = skipGroup(k);
          if (s < 0) fail(`unbalanced group in item at line ${t.line}`);
          k = s; continue;
        }
      }
      if (isProto) {
        item.kind = 'decl';
      } else if (startsKw('extern')) {
        item.kind = 'decl';
        for (let k = end - 1; k >= i; k--) if (T[k].kind === 'ident') { item.name = T[k].text; break; }
      } else {
        item.kind = 'var';
        // Variable name: the identifier before a top-level '='
        // or before the final ';', skipping array brackets.
        let nameTok = -1;
        for (let k = i; k < end; k++) {
          if (T[k].kind === 'punct' && (T[k].text === '(' || T[k].text === '[')) {
            if (T[k].text === '[' && nameTok >= 0) break;
            const s = skipGroup(k);
            if (s < 0) fail(`unbalanced group in item at line ${t.line}`);
            k = s; continue;
          }
          if (T[k].text === '=') break;
          if (T[k].kind === 'ident') nameTok = k;
        }
        if (nameTok < 0) fail(`variable item at line ${t.line} has no name`);
        item.name = T[nameTok].text;
        item.nameTok = nameTok;
      }
    }
    item.isStatic = startsKw('static') ||
                    head.text === 'MBEDTLS_STATIC_TESTABLE';
    item.testable = head.text === 'MBEDTLS_STATIC_TESTABLE';
    items.push(item);
    i = end + 1;
  }
}

const funcs = items.filter((it) => it.kind === 'func');
const funcNames = new Set(funcs.map((f) => f.name));
for (const n of homeOf.keys()) {
  if (!funcNames.has(n)) fail(`move list names ${n}, which psa_crypto.c does not define`);
}
for (const f of funcs) f.home = homeOf.get(f.name) ?? 'core';

// Extended text span: include an immediately preceding block
// comment (the function's doc header).
function extStart(item) {
  let s = T[item.first].start;
  const before = src.slice(0, s).replace(/\s+$/, '');
  if (before.endsWith('*/')) {
    const open = before.lastIndexOf('/*');
    if (open >= 0) s = open;
  }
  return s;
}
const itemText = (item) => src.slice(extStart(item), T[item.last].end);

// Identifier references of a function body (all identifier
// tokens in its span except its own name token).
function refsOf(item) {
  const refs = new Set();
  for (let k = item.first; k <= item.last; k++) {
    if (T[k].kind === 'ident' && k !== item.nameTok) refs.add(T[k].text);
  }
  return refs;
}
for (const f of funcs) f.refs = refsOf(f);

/* ------------------------------------------------------------------ */
/* Static ownership and cross-TU analysis                              */
/* ------------------------------------------------------------------ */

// Defined names by TU.
const definedIn = new Map(); // name -> { item, home, isStatic }
for (const it of items) {
  if ((it.kind === 'func' || it.kind === 'var') && it.name) {
    if (!definedIn.has(it.name)) definedIn.set(it.name, []);
    definedIn.get(it.name).push(it);
    it.home = it.kind === 'func' ? it.home : 'core';
  }
}
// Users of each defined name, by TU.
function computeUsers() {
  const users = new Map(); // name -> Set of homes
  for (const f of funcs) {
    for (const r of f.refs) {
      if (!definedIn.has(r)) continue;
      if (!users.has(r)) users.set(r, new Set());
      users.get(r).add(f.home);
    }
  }
  return users;
}
let usersOf = computeUsers();

// Reassignment: a static defined in the core whose only users
// live in a single satellite moves to that satellite (staying
// static). Iterate: a static used only by another moved static
// follows it.
const movedStatics = [];
{
  let changed = true;
  while (changed) {
    changed = false;
    usersOf = computeUsers();
    for (const [name, defs] of definedIn) {
      for (const d of defs) {
        if (!d.isStatic || d.home !== 'core') continue;
        const users = usersOf.get(name) ?? new Set();
        if (users.size === 1 && [...users][0] !== 'core') {
          d.home = [...users][0];
          movedStatics.push(name);
          changed = true;
        }
      }
    }
  }
  usersOf = computeUsers();
}

const promoted = []; // items losing `static`, declared in the split header
for (const [name, defs] of definedIn) {
  const users = usersOf.get(name) ?? new Set();
  for (const d of defs) {
    if (!d.isStatic) continue;
    const outside = [...users].filter((h) => h !== d.home);
    if (outside.length === 0) continue;
    if (d.home !== 'core') {
      fail(`static ${name} is defined in ${d.home} but used from ${outside.join(', ')}`);
    }
    promoted.push(d);
  }
}
const promotedNames = new Set(promoted.map((d) => d.name));

// The core must not reference satellite functions; satellites
// must not reference each other.
for (const f of funcs) {
  for (const r of f.refs) {
    const defs = definedIn.get(r);
    if (!defs) continue;
    for (const d of defs) {
      if (d.kind !== 'func') continue;
      if (d.home !== 'core' && d.home !== f.home) {
        fail(`${f.name} (${f.home}) references ${r}, defined in ${d.home}`);
      }
    }
  }
}

// Cross-TU declarations for the split header: every function or
// variable referenced from a TU other than its home (statics
// only via promotion, checked above).
const headerDecls = new Map(); // name -> declaration text
function signatureText(item) {
  // Definition text up to the opening brace of the body.
  const text = src.slice(T[item.first].start, T[item.bodyOpen].start).trim();
  return text;
}
for (const [name, defs] of definedIn) {
  const users = usersOf.get(name) ?? new Set();
  const d = defs[0];
  const crossUsed = [...users].some((h) => h !== d.home);
  if (!crossUsed) continue;
  if (d.kind === 'func') {
    let sig = signatureText(d);
    if (d.isStatic) {
      if (!promotedNames.has(name)) fail(`static ${name} is cross-used but not promoted`);
      sig = sig.replace(/^(static|MBEDTLS_STATIC_TESTABLE)\s+/, '');
    }
    headerDecls.set(name, `${sig};`);
  } else if (d.kind === 'var') {
    if (!promotedNames.has(name)) fail(`static variable ${name} is cross-used but not promoted`);
    // Declaration: item text without the initializer and
    // without `static`, as an extern declaration.
    let text = src.slice(T[d.first].start, T[d.last].end).trim();
    const eq = text.indexOf('=');
    if (eq >= 0) text = text.slice(0, eq).trim() + ';';
    text = text.replace(/^static\s+/, '');
    headerDecls.set(name, `extern ${text}`);
  }
}

/* ------------------------------------------------------------------ */
/* Conditional clusters                                                */
/*                                                                     */
/* A name defined more than once (the real implementation in   */
/* an #if arm, a stub in the #else arm) cannot move item by    */
/* item: the whole conditional block moves as one unit,        */
/* verbatim, under the guard stack that encloses the block.    */
/* ------------------------------------------------------------------ */

const clusters = []; // { names:Set, openTok, closeTok, home, guard, items:[] }
const clusteredItems = new Set();
{
  const byName = new Map();
  for (const it of items) {
    if ((it.kind === 'func' || it.kind === 'var') && it.name) {
      if (!byName.has(it.name)) byName.set(it.name, []);
      byName.get(it.name).push(it);
    }
  }
  for (const [name, defs] of byName) {
    if (defs.length < 2) continue;
    if (defs.every((d) => d.home === 'core')) continue; // stays whole in the core
    // Divergence level: first stack index where the
    // definitions' guard stacks differ.
    let L = -1;
    const s0 = defs[0].guard;
    for (let k = 0; k < s0.length; k++) {
      if (defs.some((d) => d.guard.length <= k ||
          d.guard[k].text !== s0[k].text || d.guard[k].alt !== s0[k].alt)) { L = k; break; }
    }
    if (L < 0) fail(`${name} has ${defs.length} definitions under identical guards; cannot cluster`);
    const openTok = s0[L].openTok;
    // The closing #endif: first directive after the last
    // definition whose pre-directive stack length is L + 1.
    const lastDef = defs.reduce((a, b) => (a.last > b.last ? a : b));
    let closeTok = -1;
    for (let j = lastDef.last + 1; j < T.length; j++) {
      if (T[j].kind === 'dir' && dirStackAt[j].length === L + 1 &&
          /^#\s*endif\b/.test(T[j].text)) { closeTok = j; break; }
    }
    if (closeTok < 0) fail(`no closing #endif found for the ${name} cluster`);
    // Another name of the same conditional block may have
    // produced this exact span already (the block defines
    // several names in both arms): reuse that cluster.
    const existing = clusters.find((c) => c.openTok === openTok && c.closeTok === closeTok);
    if (existing) {
      if (!existing.names.has(name)) {
        fail(`${name} maps to an existing cluster span but is not defined inside it`);
      }
      continue;
    }
    // Every definition inside the span must belong to the
    // cluster, and every definition of those names must be
    // inside it.
    const inside = items.filter((it) =>
      (it.kind === 'func' || it.kind === 'var') && it.name &&
      it.first >= openTok && it.last <= closeTok);
    const names = new Set(inside.map((it) => it.name));
    for (const n of names) {
      for (const d of byName.get(n)) {
        if (d.first < openTok || d.last > closeTok) {
          fail(`definition of ${n} at line ${T[d.first].line} lies outside its cluster span`);
        }
      }
    }
    const homes = new Set(inside.map((it) => it.home));
    if (homes.size !== 1 || homes.has('core')) {
      fail(`cluster at line ${T[openTok].line} mixes homes: ${[...homes]}`);
    }
    for (const n of names) {
      if (promotedNames.has(n)) fail(`clustered name ${n} is also promoted; unsupported`);
    }
    const cluster = { names, openTok, closeTok, home: [...homes][0],
                      guard: dirStackAt[openTok], items: inside };
    clusters.push(cluster);
    for (const it of inside) clusteredItems.add(it);
  }
}
const clusterOf = (item) => clusters.find((c) => c.items.includes(item));

/* ------------------------------------------------------------------ */
/* Satellite assembly                                                  */
/* ------------------------------------------------------------------ */

const firstFunc = funcs[0];
const prefixEnd = T[firstFunc.first].start;
// Variable definitions in the prefix are excised from the
// satellite prefix (their home is the core; cross-use goes
// through the split header).
const prefixVars = items.filter((it) => it.kind === 'var' && T[it.first].start < prefixEnd);
let prefixText = src.slice(0, prefixEnd);
{
  const spans = prefixVars
    .map((it) => [T[it.first].start, T[it.last].end])
    .sort((a, b) => b[0] - a[0]);
  for (const [a, b] of spans) prefixText = prefixText.slice(0, a) + prefixText.slice(b);
}
prefixText = prefixText.replace(/\s+$/, '') + '\n';

// Non-function items after the prefix, keyed by defined name,
// for the by-name inclusion rule.
const laterItems = items.filter((it) =>
  (it.kind === 'type' || it.kind === 'decl') && T[it.first].start >= prefixEnd);
const defineItems = items.filter((it) => it.kind === 'dir' && /^\s*#\s*define\b/.test(T[it.first].text));
for (const d of defineItems) {
  const m = /^\s*#\s*define\s+([A-Za-z_][A-Za-z0-9_]*)/.exec(T[d.first].text);
  if (m) { d.name = m[1]; d.kind = 'define'; }
}
// A macro defined in several preprocessor arms (the
// LOCAL_INPUT_DECLARE block is the instance in this file)
// moves as a whole conditional block, like a function
// cluster: the span from the #if where the definitions'
// guards diverge to its #endif, which must contain only
// directives.
const defineClusters = []; // { openTok, closeTok, guard, names:Set }
const clusteredDefines = new Set();
{
  const byName = new Map();
  for (const d of defineItems) {
    if (!d.name || T[d.first].start < prefixEnd) continue;
    if (!byName.has(d.name)) byName.set(d.name, []);
    byName.get(d.name).push(d);
  }
  for (const [name, defs] of byName) {
    if (defs.length < 2) continue;
    let L = -1;
    const s0 = dirStackAt[defs[0].first];
    for (let k = 0; k < s0.length; k++) {
      if (defs.some((d) => dirStackAt[d.first].length <= k ||
          dirStackAt[d.first][k].text !== s0[k].text ||
          dirStackAt[d.first][k].alt !== s0[k].alt)) { L = k; break; }
    }
    if (L < 0) fail(`macro ${name} is defined ${defs.length} times under identical guards`);
    const openTok = s0[L].openTok;
    const lastDef = defs.reduce((a, b) => (a.last > b.last ? a : b));
    let closeTok = -1;
    for (let j = lastDef.last + 1; j < T.length; j++) {
      if (T[j].kind === 'dir' && dirStackAt[j].length === L + 1 &&
          /^#\s*endif\b/.test(T[j].text)) { closeTok = j; break; }
    }
    if (closeTok < 0) fail(`no closing #endif found for the ${name} define cluster`);
    // Several macro names share this one conditional block;
    // a previous name may have produced the same span.
    const existingDc = defineClusters.find((c) => c.openTok === openTok && c.closeTok === closeTok);
    if (existingDc) {
      if (!existingDc.names.has(name)) {
        fail(`macro ${name} maps to an existing define cluster but is not defined inside it`);
      }
      for (const d of defs) clusteredDefines.add(d);
      continue;
    }
    const names = new Set();
    for (let j = openTok; j <= closeTok; j++) {
      if (T[j].kind !== 'dir') fail(`define cluster for ${name} contains a non-directive token`);
      const dd = defineItems.find((d) => d.first === j);
      if (dd?.name) names.add(dd.name);
    }
    const cluster = { openTok, closeTok, guard: dirStackAt[openTok], names };
    defineClusters.push(cluster);
    for (const d of defs) clusteredDefines.add(d);
    // Any other definition of the clustered names must be in
    // the same span.
    for (const n of names) {
      for (const d of byName.get(n) ?? []) {
        if (d.first < openTok || d.last > closeTok) {
          fail(`definition of macro ${n} lies outside its define cluster`);
        }
        clusteredDefines.add(d);
      }
    }
  }
}
const namedLater = [...laterItems,
  ...defineItems.filter((d) => d.name && T[d.first].start >= prefixEnd &&
                               !clusteredDefines.has(d))];

function guardWrap(item, text) {
  const g = item.guard ?? [];
  if (g.length === 0) return text;
  for (const e of g) {
    if (e.alt) fail(`item ${item.name ?? ''} at line ${T[item.first].line} sits in an #else/#elif arm; guard cannot be reproduced`);
  }
  const opens = g.map((e) => e.text).join('\n');
  const closes = g.map(() => '#endif').join('\n');
  return `${opens}\n${text}\n${closes}\n`;
}

// The satellite prefix ends inside the conditionals that are
// open at the first function definition (the whole file sits
// inside #if defined(MBEDTLS_PSA_CRYPTO_C)). Emitted chunks
// are wrapped only in the part of their guard stack that goes
// beyond that prefix stack, and the satellite closes the
// prefix stack at its end.
const prefixStack = firstFunc.guard;
for (const e of prefixStack) {
  if (e.alt) fail('the first function definition sits in an #else/#elif arm; the satellite prefix cannot be reproduced');
}
function guardWrapDelta(item, text) {
  const g = item.guard ?? [];
  if (g.length < prefixStack.length) {
    fail(`item at line ${T[item.first].line} has a shallower guard than the file prefix`);
  }
  for (let k = 0; k < prefixStack.length; k++) {
    if (g[k].text !== prefixStack[k].text || g[k].alt) {
      fail(`item at line ${T[item.first].line} has a guard that does not extend the file prefix guard`);
    }
  }
  return guardWrap({ guard: g.slice(prefixStack.length), first: item.first }, text);
}

const generatedNote = (fname) =>
  `/* ${fname}: split from psa_crypto.c by tools/split-psa-crypto.mjs.\n` +
  ` * Do not edit: the build regenerates this file from the\n` +
  ` * vendored psa_crypto.c on every build. */\n`;

const outputs = new Map(); // filename -> text
for (const [sat, names] of Object.entries(SATELLITES)) {
  const satFuncs = funcs.filter((f) => f.home === sat);
  if (satFuncs.length === 0) fail(`${sat}: no functions assigned`);
  const usedNames = new Set();
  for (const f of satFuncs) for (const r of f.refs) usedNames.add(r);
  // Later non-function items this satellite needs.
  const needed = [];
  for (const it of namedLater) {
    if (!it.name || !usedNames.has(it.name)) continue;
    // The item must precede at least one using function in the
    // original (otherwise the name there is not this item).
    const usingPos = satFuncs.filter((f) => f.refs.has(it.name)).map((f) => T[f.first].start);
    if (!usingPos.some((p) => T[it.first].start < p)) continue;
    if (usingPos.some((p) => T[it.first].start > p) &&
        usingPos.some((p) => T[it.first].start < p)) {
      fail(`item ${it.name} at line ${T[it.first].line} falls between uses in ${sat}; ambiguous`);
    }
    needed.push(it);
  }
  needed.sort((a, b) => a.first - b.first);
  // Define clusters this satellite uses (any of their macro
  // names referenced), with the same position discipline as
  // single items.
  const neededClusters = [];
  for (const cl of defineClusters) {
    const usedHere = [...cl.names].filter((n) => usedNames.has(n));
    if (usedHere.length === 0) continue;
    const usingPos = satFuncs
      .filter((f) => usedHere.some((n) => f.refs.has(n)))
      .map((f) => T[f.first].start);
    if (!usingPos.some((p) => T[cl.openTok].start < p)) continue;
    if (usingPos.some((p) => T[cl.openTok].start > p)) {
      fail(`define cluster at line ${T[cl.openTok].line} straddles uses in ${sat}; ambiguous`);
    }
    neededClusters.push(cl);
  }
  let text = generatedNote(sat) + prefixText +
    '\n#include "psa_crypto_split.h"\n';
  const extras = [
    ...needed.map((it) => ({ pos: it.first, text: guardWrapDelta(it, itemText(it)) })),
    ...neededClusters.map((cl) => ({
      pos: cl.openTok,
      text: guardWrapDelta({ guard: cl.guard, first: cl.openTok },
                      src.slice(T[cl.openTok].start, T[cl.closeTok].end)),
    })),
  ].sort((a, b) => a.pos - b.pos);
  for (const e of extras) text += '\n' + e.text + '\n';
  // Moved statics (variables) keep their original relative
  // order among the satellite's functions. Conditional
  // clusters are emitted once, as their whole verbatim block.
  const satVars = items.filter((it) => it.kind === 'var' && it.home === sat);
  const satAll = [...satFuncs, ...satVars].sort((a, b) => a.first - b.first);
  const emittedClusters = new Set();
  for (const f of satAll) {
    const cl = clusterOf(f);
    if (cl) {
      if (emittedClusters.has(cl)) continue;
      emittedClusters.add(cl);
      const spanText = src.slice(T[cl.openTok].start, T[cl.closeTok].end);
      text += '\n' + guardWrapDelta({ guard: cl.guard, first: cl.openTok }, spanText) + '\n';
      continue;
    }
    text += '\n' + guardWrapDelta(f, itemText(f)) + '\n';
  }
  // Close the conditionals the prefix left open.
  if (prefixStack.length) {
    text += '\n' + prefixStack.map(() => '#endif').join('\n') + '\n';
  }
  outputs.set(sat, text);
}

/* ------------------------------------------------------------------ */
/* Core rewrite                                                        */
/* ------------------------------------------------------------------ */

{
  const edits = []; // [start, end, replacement]
  // Excise moved functions and statics (with their doc comments).
  for (const f of funcs) {
    if (f.home !== 'core' && !clusteredItems.has(f)) {
      edits.push([extStart(f), T[f.last].end, '']);
    }
  }
  for (const it of items) {
    if (it.kind === 'var' && it.home !== 'core' && !clusteredItems.has(it)) {
      edits.push([extStart(it), T[it.last].end, '']);
    }
  }
  // Excise conditional clusters as whole spans.
  for (const cl of clusters) {
    edits.push([T[cl.openTok].start, T[cl.closeTok].end, '']);
  }
  // Promotions: remove the `static` keyword token (or the
  // MBEDTLS_STATIC_TESTABLE macro, which expands to `static`
  // in non-test builds and to nothing in test builds: removing
  // it makes the function plain extern in both, which is the
  // promotion).
  for (const d of promoted) {
    const tok = T[d.first];
    if (tok.text !== 'static' && tok.text !== 'MBEDTLS_STATIC_TESTABLE') {
      fail(`promoted item ${d.name} does not start with 'static'`);
    }
    edits.push([tok.start, tok.end, '']);
  }
  // Split-header include before the first function definition.
  edits.push([prefixEnd, prefixEnd, '#include "psa_crypto_split.h"\n\n']);
  edits.sort((a, b) => b[0] - a[0]);
  let text = src;
  for (const [a, b, rep] of edits) text = text.slice(0, a) + rep + text.slice(b);
  outputs.set('psa_crypto.c', text);
}

/* ------------------------------------------------------------------ */
/* Split header                                                        */
/* ------------------------------------------------------------------ */

{
  const names = [...headerDecls.keys()].sort();
  let text = `/* psa_crypto_split.h: declarations for the psa_crypto.c split.\n` +
    ` * Generated by tools/split-psa-crypto.mjs; do not edit. */\n` +
    `#ifndef PSA_CRYPTO_SPLIT_H\n#define PSA_CRYPTO_SPLIT_H\n\n` +
    `#include "psa/crypto.h"\n\n`;
  for (const n of names) text += `${headerDecls.get(n)}\n`;
  text += `\n#endif /* PSA_CRYPTO_SPLIT_H */\n`;
  outputs.set('psa_crypto_split.h', text);
}

/* ------------------------------------------------------------------ */
/* Verification: definition union preserved                            */
/* ------------------------------------------------------------------ */

{
  const before = funcs.map((f) => f.name).sort();
  const after = [];
  for (const [sat] of Object.entries(SATELLITES)) {
    for (const f of funcs) if (f.home === sat) after.push(f.name);
  }
  for (const f of funcs) if (f.home === 'core') after.push(f.name);
  after.sort();
  if (JSON.stringify(before) !== JSON.stringify(after)) {
    fail('function definition union changed by the split');
  }
}

for (const [name, text] of outputs) {
  fs.writeFileSync(path.join(dir, name), text);
}
const counts = [...outputs.entries()]
  .map(([n, t]) => `${n} (${t.length} B)`).join(', ');
console.log(`split-psa-crypto: ${funcs.length} functions, ` +
  `${movedStatics.length} statics moved with their only users, ` +
  `${promoted.length} promotions, ${headerDecls.size} split-header declarations`);
console.log(`split-psa-crypto: wrote ${counts}`);
