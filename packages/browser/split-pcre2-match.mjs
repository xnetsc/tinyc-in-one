#!/usr/bin/env node
/*
 * Split the vendored PCRE2 matcher interpreter (the static match()
 * function in pcre2_match.c) into a core function plus per-family
 * handler functions, in the scratch copy of the sources that
 * build-wasm-pcre2.mjs compiles into the wasm32 side module.
 *
 * Why: match() is a single ~6,200-line C function (the opcode
 * interpreter). Compiled by the wasm32 compiler it becomes one
 * ~548 KB wasm function, and V8's TurboFan tier-up of that function
 * allocates memory without bound (a single regex test case peaks
 * near 3.1 GB and can die with a Zone OOM). No other function in
 * the module is within 3.8x of that size. The split keeps every
 * byte of the interpreter's logic but moves the opcode cases into
 * handler functions of at most a few hundred lines each, so no
 * single wasm function is anywhere near the pathological size.
 *
 * How the split preserves semantics:
 *
 * - All of match()'s local variables and parameters move into a
 *   stack-allocated context struct (match_split_ctx) owned by the
 *   remaining core match(). Inside the transformed region each
 *   variable name is #defined to its context field, so the moved
 *   code — including the expansions of macros defined outside the
 *   region (RMATCH, RRETURN, the Fxxx frame-field macros) — reads
 *   and writes the same storage as before. A variable whose name
 *   is also a struct field name (group_frame_type, length) cannot
 *   be macro-renamed — the macro would rewrite the field name in
 *   F->length-style accesses too — so those names are rewritten
 *   textually instead, occurrence by occurrence, skipping field
 *   accesses. The transform computes that set itself and refuses
 *   a name that is used both as a field and inside a macro body.
 *
 * - The interpreter's "recursion" is already explicit in the
 *   original: RMATCH pushes a backtracking frame and jumps to
 *   MATCH_RECURSE; RRETURN jumps to RETURN_SWITCH, which pops the
 *   frame and jumps back to the statement after the RMATCH. The
 *   split turns those jumps into action codes returned to the
 *   core loop: RMATCH returns MT_ACT_RECURSE (the core runs the
 *   frame-push code, which is kept verbatim), RRETURN returns
 *   MT_ACT_RETURN (the core runs the RETURN_SWITCH code, also
 *   verbatim, and then re-enters the handler that owns the saved
 *   return id at its L_RMnn label). Handler functions therefore
 *   have three entry modes: by opcode (the core dispatches on
 *   Fop), by return id (resume), and by segment (a case that
 *   falls through into a case owned by another handler).
 *
 * - `continue` and `break` that target the main loop/switch are
 *   rewritten to `return MT_ACT_NEXT`; plain `return` inside a
 *   handler becomes "store to ctx->retval, return MT_ACT_FINAL".
 *   Control transfers inside a case (gotos to the shared
 *   REPEAT* tails, inner switches and loops) are untouched: the
 *   case groups are contiguous ranges chosen so every goto's
 *   target label lives in the same function as all its senders.
 *
 * - Block-scope variables that are live across an RMATCH (declared
 *   before it in an enclosing block, used after the resume point)
 *   would die with the handler's stack frame, so they are hoisted
 *   into the context struct under unique names and their uses in
 *   the block are rewritten. There are a handful in this version
 *   of the sources; the transform finds them itself.
 *
 * - The one giant case (OP_TYPEMINQUERY and its stacked OP_TYPE*
 *   labels, ~2,260 lines: the generic repeat engine) is split
 *   further along its own structure: a small dispatcher runs the
 *   setup, then the min-count phase, the REPTYPE_MIN phase and
 *   the maximal phase in sequence; each phase is a guard function
 *   whose property/EXTUNI/UTF/plain branches are separate
 *   functions again.
 *
 * The transform is deliberately strict: it parses the function,
 * checks every structural assumption it relies on (segment count,
 * goto locality, unique RMATCH ids, declaration shapes, fall-
 * through shapes, live-across set, directive nesting), and aborts
 * without writing if anything differs, so a future PCRE2 update
 * breaks this build loudly instead of miscompiling silently.
 *
 * Usage: node split-pcre2-match.mjs <pcre2_match.c path>
 * The file is rewritten in place. A summary is printed to stdout.
 */
import fs from 'node:fs';

const file = process.argv[2];
if (!file) { console.error('usage: split-pcre2-match.mjs <pcre2_match.c>'); process.exit(2); }
const src = fs.readFileSync(file, 'utf8');

function fail(msg) { console.error(`split-pcre2-match: ${msg}`); process.exit(1); }

/* ------------------------------------------------------------------ */
/* Lexer                                                               */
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
    // preprocessor directive: '#' first non-blank on its line, with
    // backslash continuations
    if (c === '#') {
      const lineStart = src.lastIndexOf('\n', i - 1) + 1;
      if (/^[ \t]*$/.test(src.slice(lineStart, i))) {
        let j = i;
        for (;;) {
          const eol = src.indexOf('\n', j);
          if (eol < 0) { j = n; break; }
          if (src[eol - 1] === '\\') { j = eol + 1; line++; continue; }
          j = eol; break;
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
    // punctuation: longest match among the multi-char operators
    const three = src.slice(i, i + 3), two = src.slice(i, i + 2);
    if (['<<=', '>>=', '...'].includes(three)) { toks.push({ kind: 'punct', text: three, start: i, end: i + 3, line }); i += 3; continue; }
    if (['->', '++', '--', '<<', '>>', '<=', '>=', '==', '!=', '&&', '||', '+=', '-=', '*=', '/=', '%=', '&=', '|=', '^=', '##'].includes(two)) {
      toks.push({ kind: 'punct', text: two, start: i, end: i + 2, line }); i += 2; continue;
    }
    toks.push({ kind: 'punct', text: c, start: i, end: i + 1, line });
    i++;
  }
}
// Code tokens: comments removed, directives kept (they matter for
// structure and are re-emitted verbatim).
const T = toks.filter((t) => t.kind !== 'comment');
for (let i = 0; i < T.length; i++) T[i].ti = i;

// Matching partners for (), [], {}. Tolerant: code outside
// match() contains parentheses split across preprocessor arms
// (a '(' before an #if, one ')' per arm), which cannot pair up
// in the raw token stream. Such tokens get partner -1; pairing
// inside the match() region is validated hard below, once the
// function is located.
const partner = new Array(T.length).fill(-1);
{
  const stack = [];
  const open = { '(': ')', '[': ']', '{': '}' };
  const close = { ')': '(', ']': '[', '}': '{' };
  for (let i = 0; i < T.length; i++) {
    const t = T[i];
    if (t.kind !== 'punct') continue;
    if (open[t.text]) stack.push(i);
    else if (close[t.text]) {
      // Find the nearest matching opener; anything above it is
      // an opener from another preprocessor arm: leave unpaired.
      let at = -1;
      for (let k = stack.length - 1; k >= 0; k--) {
        if (T[stack[k]].text === close[t.text]) { at = k; break; }
      }
      if (at < 0) continue; // closer from another arm
      const j = stack[at];
      stack.length = at;
      partner[j] = i; partner[i] = j;
    }
  }
}

// Directive stack at each token: the list of opening directive
// lines (#ifdef/#ifndef/#if) enclosing it. #else/#elif mark the
// top entry as an alternative arm; items we must re-emit under
// guard may not sit in an alternative arm.
const dirStackAt = new Array(T.length);
{
  const stack = [];
  for (let i = 0; i < T.length; i++) {
    dirStackAt[i] = stack.slice();
    const t = T[i];
    if (t.kind !== 'dir') continue;
    const m = /^#\s*(ifdef|ifndef|if|else|elif|endif)\b/.exec(t.text);
    if (!m) continue;
    if (m[1] === 'ifdef' || m[1] === 'ifndef' || m[1] === 'if') stack.push({ text: t.text.trim(), alt: false });
    else if (m[1] === 'else' || m[1] === 'elif') { if (stack.length) stack[stack.length - 1].alt = true; }
    else if (m[1] === 'endif') stack.pop();
  }
}
const stackKey = (s) => s.map((e) => `${e.alt ? '!' : ''}${e.text}`).join('|');

/* ------------------------------------------------------------------ */
/* Statement parser                                                    */
/*                                                                     */
/* Produces a light statement tree over a token range. Every node     */
/* records its first/last token index (span in the original text).    */
/* Directive tokens become 'dir' statements at list level and are     */
/* skipped inside statements (their text stays inside the span).      */
/* ------------------------------------------------------------------ */

function parseList(i, end) {
  // Parse statements until token index `end` (exclusive) or a '}'
  // that closes the enclosing block (the caller owns it).
  const stmts = [];
  while (i < end) {
    const t = T[i];
    if (t.kind === 'punct' && t.text === '}') break;
    if (t.kind === 'dir') { stmts.push({ type: 'dir', first: i, last: i }); i++; continue; }
    if (t.kind === 'ident' && (t.text === 'case' || t.text === 'default')) {
      // A case/default label inside a nested switch body: a leaf
      // node spanning just the label; the statements after it are
      // parsed as siblings. (The main switch is segmented by
      // parseSwitch instead and never reaches this path.)
      let j = i + 1;
      if (t.text === 'case') {
        while (j < end && T[j].text !== ':') {
          if (T[j].kind === 'punct' && (T[j].text === '(' || T[j].text === '[')) { j = partner[j] + 1; continue; }
          j++;
        }
      }
      if (T[j]?.text !== ':') fail(`case label without ':' at line ${t.line}`);
      stmts.push({ type: 'case', first: i, last: j });
      i = j + 1; continue;
    }
    const [node, next] = parseStmt(i, end);
    stmts.push(node);
    i = next;
  }
  return [stmts, i];
}

function parseStmt(i, end) {
  // Leading directives belong to this statement's span.
  let first = i;
  while (i < end && T[i].kind === 'dir') i++;
  if (i >= end) fail('statement expected but range ended');
  const t = T[i];
  const span = (node, last) => { node.first = first; node.last = last; return [node, last + 1]; };
  if (t.kind === 'punct' && t.text === '{') {
    const close = partner[i];
    if (close < 0 || close > end) fail(`block at line ${t.line} not closed in range`);
    const [stmts] = parseList(i + 1, close);
    return span({ type: 'block', stmts, open: i, close }, close);
  }
  if (t.kind === 'ident' && t.text === 'if') {
    const lp = i + 1;
    if (T[lp]?.text !== '(') fail(`if without '(' at line ${t.line}`);
    const rp = partner[lp];
    const [then, afterThen] = parseStmt(rp + 1, end);
    let els = null, last = then.last;
    // 'else' may be preceded by directives
    let j = afterThen;
    const dirSave = [];
    while (j < end && T[j].kind === 'dir') { dirSave.push(j); j++; }
    if (j < end && T[j].kind === 'ident' && T[j].text === 'else') {
      const [e, afterElse] = parseStmt(j + 1, end);
      els = e; last = e.last;
      return span({ type: 'if', condFirst: lp, condLast: rp, then, els }, last);
    }
    return span({ type: 'if', condFirst: lp, condLast: rp, then, els }, last);
  }
  if (t.kind === 'ident' && (t.text === 'for' || t.text === 'while')) {
    const lp = i + 1;
    if (T[lp]?.text !== '(') fail(`${t.text} without '(' at line ${t.line}`);
    const rp = partner[lp];
    const [body, after] = parseStmt(rp + 1, end);
    return span({ type: 'loop', kind: t.text, condFirst: lp, condLast: rp, body }, body.last);
  }
  if (t.kind === 'ident' && t.text === 'do') {
    const [body, after] = parseStmt(i + 1, end);
    let j = after;
    while (j < end && T[j].kind === 'dir') j++;
    if (!(T[j]?.kind === 'ident' && T[j].text === 'while')) fail(`do without while at line ${t.line}`);
    const lp = j + 1;
    if (T[lp]?.text !== '(') fail(`do-while without '(' at line ${t.line}`);
    const rp = partner[lp];
    if (T[rp + 1]?.text !== ';') fail(`do-while without ';' at line ${t.line}`);
    return span({ type: 'loop', kind: 'do', condFirst: lp, condLast: rp, body }, rp + 1);
  }
  if (t.kind === 'ident' && t.text === 'switch') {
    const lp = i + 1;
    if (T[lp]?.text !== '(') fail(`switch without '(' at line ${t.line}`);
    const rp = partner[lp];
    const [body, after] = parseStmt(rp + 1, end);
    if (body.type !== 'block') fail(`switch body is not a block at line ${t.line}`);
    return span({ type: 'switch', condFirst: lp, condLast: rp, body }, body.last);
  }
  if (t.kind === 'ident' && T[i + 1]?.text === ':') {
    const [inner, after] = parseStmt(i + 2, end);
    return span({ type: 'label', name: t.text, stmt: inner }, inner.last);
  }
  if (t.kind === 'ident' && (t.text === 'case' || t.text === 'default')) {
    fail(`case/default outside switch-body parse at line ${t.line}`);
  }
  // Simple statement: up to and including the ';' at nesting level 0.
  // Balanced (), [], {} groups inside (initializers, inline blocks
  // in macro-free code) are consumed via partner jumps.
  let j = i;
  while (j < end) {
    const u = T[j];
    if (u.kind === 'punct' && (u.text === '(' || u.text === '[' || u.text === '{')) { j = partner[j] + 1; continue; }
    if (u.kind === 'punct' && u.text === ';') return span({ type: 'simple', }, j);
    if (u.kind === 'punct' && u.text === '}') fail(`simple statement runs into '}' at line ${t.line}`);
    j++;
  }
  fail(`simple statement not terminated at line ${t.line}`);
}

// Parse a switch block into segments. The block's top level is a
// sequence of case/default labels, each starting a segment whose
// statements run to the next label or the block end.
function parseSwitch(blockNode) {
  const segments = [];
  let i = blockNode.open + 1;
  const close = blockNode.close;
  let cur = null;
  while (i < close) {
    const t = T[i];
    if (t.kind === 'dir') {
      // A directive between segments belongs to the previous
      // segment's text (e.g. the L-macro #define block for the
      // next family sits before its case label).
      if (cur) cur.trailingDirs.push(i);
      i++; continue;
    }
    if (t.kind === 'ident' && (t.text === 'case' || t.text === 'default')) {
      // label expression: tokens up to ':' at nesting level 0
      let j = i + 1;
      if (t.text === 'case') {
        while (j < close && T[j].text !== ':') {
          if (T[j].kind === 'punct' && (T[j].text === '(' || T[j].text === '[')) { j = partner[j] + 1; continue; }
          j++;
        }
      }
      if (T[j]?.text !== ':') fail(`case label without ':' at line ${t.line}`);
      cur = { labels: [src.slice(t.start, T[j].start).trim()], labelFirst: i, labelLast: j,
              stmts: [], trailingDirs: [], first: i, last: j };
      segments.push(cur);
      i = j + 1; continue;
    }
    if (!cur) fail(`statement in switch before any case label at line ${t.line}`);
    const [node, next] = parseStmt(i, close);
    cur.stmts.push(node);
    cur.last = node.last;
    i = next;
  }
  for (const s of segments) {
    // Segment text ends after its last statement, or after its
    // trailing directives when it has no statements.
    s.textLast = s.trailingDirs.length && (s.stmts.length === 0 || s.trailingDirs.at(-1) > s.last)
      ? s.trailingDirs.at(-1) : s.last;
  }
  return segments;
}

// Can control reach the end of this statement (fall out of its
// bottom)? Conservative: anything not provably transferring is
// treated as able to complete.
function canComplete(node) {
  switch (node.type) {
    case 'dir': return true;
    case 'simple': {
      const head = T[node.first];
      if (head.kind === 'ident') {
        if (head.text === 'return' || head.text === 'goto' ||
            head.text === 'continue' || head.text === 'break') return false;
        if (head.text === 'RRETURN') return false;
        // RMATCH "completes" via the resume path.
      }
      return true;
    }
    case 'block': return node.stmts.length === 0 || canComplete(node.stmts.at(-1));
    case 'if': return node.els ? (canComplete(node.then) || canComplete(node.els)) : true;
    case 'loop': return true;
    case 'switch': return true;
    case 'label': return canComplete(node.stmt);
    default: return true;
  }
}

// Walk a statement tree with context. cb(node, ctx) where ctx has
// { loops, switches, blocks[] } describing enclosing constructs
// *within the walked region* (the main loop/switch are not in the
// tree, so a continue/break with empty loops/switches targets them).
function walk(node, ctx, cb) {
  cb(node, ctx);
  const kids = [];
  if (node.type === 'block') {
    const c2 = { ...ctx, blocks: [...ctx.blocks, node] };
    for (const s of node.stmts) walk(s, c2, cb);
    return;
  }
  if (node.type === 'if') { walk(node.then, ctx, cb); if (node.els) walk(node.els, ctx, cb); return; }
  if (node.type === 'loop') { walk(node.body, { ...ctx, loops: ctx.loops + 1 }, cb); return; }
  if (node.type === 'switch') { walk(node.body, { ...ctx, switches: ctx.switches + 1 }, cb); return; }
  if (node.type === 'label') { walk(node.stmt, ctx, cb); return; }
}

/* ------------------------------------------------------------------ */
/* Locate match(), the RMATCH/RRETURN/SCHECK_PARTIAL definitions and   */
/* the RM id enums                                                     */
/* ------------------------------------------------------------------ */

function findIdent(text, from = 0) {
  for (let i = from; i < T.length; i++) if (T[i].kind === 'ident' && T[i].text === text) return i;
  return -1;
}

// Macro definitions to rewrite: RMATCH, RRETURN (action-returning
// forms) and the single `return` inside SCHECK_PARTIAL.
function findDefine(name) {
  for (let i = 0; i < T.length; i++) {
    if (T[i].kind === 'dir' && new RegExp(`^#\\s*define\\s+${name}\\b`).test(T[i].text)) return i;
  }
  return -1;
}
const rmatchDef = findDefine('RMATCH');
const rreturnDef = findDefine('RRETURN');
const scheckDef = findDefine('SCHECK_PARTIAL');
if (rmatchDef < 0 || rreturnDef < 0 || scheckDef < 0) fail('RMATCH/RRETURN/SCHECK_PARTIAL definition not found');
if (!/goto MATCH_RECURSE/.test(T[rmatchDef].text)) fail('RMATCH definition shape changed (no goto MATCH_RECURSE)');
if (!/goto RETURN_SWITCH/.test(T[rreturnDef].text)) fail('RRETURN definition shape changed (no goto RETURN_SWITCH)');
if (!/return PCRE2_ERROR_PARTIAL/.test(T[scheckDef].text)) fail('SCHECK_PARTIAL definition shape changed (no return PCRE2_ERROR_PARTIAL)');

// RM id numeric values from the enum blocks.
const rmValues = {};
{
  const re = /\bRM(\d+)\s*(?:=\s*(\d+))?/g;
  // Only scan the region before match(): the enum blocks live there.
  let upto = findIdent('match');
  const head = src.slice(0, T[upto].start);
  // Find each enum block and walk its enumerators in order.
  const enumRe = /enum\s*\{([^}]*)\}/g;
  let m;
  while ((m = enumRe.exec(head))) {
    if (!/RM\d/.test(m[1])) continue;
    let val = null;
    for (const part of m[1].split(',')) {
      const em = /^\s*(RM\d+)\s*(?:=\s*(\d+))?\s*$/.exec(part);
      if (!em) continue;
      val = em[2] !== undefined ? Number(em[2]) : (val === null ? fail(`enum ${em[1]} has no initial value`) : val + 1);
      rmValues[em[1]] = val;
    }
  }
  if (Object.keys(rmValues).length < 60) fail(`only ${Object.keys(rmValues).length} RM ids parsed from enums`);
}

// The match() definition: 'static int' then 'match' '(' ... ')' '{'
let fnDef = -1, fnOpen = -1, fnClose = -1, paramFirst = -1, paramLast = -1;
for (let i = 0; i + 2 < T.length; i++) {
  if (T[i].kind === 'ident' && T[i].text === 'static' &&
      T[i + 1].kind === 'ident' && T[i + 1].text === 'int' &&
      T[i + 2].kind === 'ident' && T[i + 2].text === 'match' &&
      T[i + 3]?.text === '(') {
    fnDef = i; paramFirst = i + 3; paramLast = partner[paramFirst];
    fnOpen = paramLast + 1;
    if (T[fnOpen]?.text !== '{') fail('match() body does not open after parameter list');
    fnClose = partner[fnOpen];
    break;
  }
}
if (fnDef < 0) fail('match() definition not found');
// Pairing must be complete and consistent inside match():
// every bracket there pairs with another token in the region.
if (fnClose < 0) fail('match() closing brace has no partner');
for (let i = fnDef; i <= fnClose; i++) {
  const t = T[i];
  if (t.kind === 'punct' && '([{)]}'.includes(t.text) && partner[i] < 0)
    fail(`unpaired '${t.text}' inside match() at line ${t.line}`);
}

// Parameters: split the list at top-level commas; each parameter's
// name is its last identifier.
const params = [];
{
  let start = paramFirst + 1;
  const parts = [];
  let j = start;
  while (j < paramLast) {
    if (T[j].kind === 'punct' && (T[j].text === '(' || T[j].text === '[')) { j = partner[j] + 1; continue; }
    if (T[j].kind === 'punct' && T[j].text === ',') { parts.push([start, j - 1]); start = j + 1; }
    j++;
  }
  parts.push([start, paramLast - 1]);
  for (const [a, b] of parts) {
    let nameTok = -1;
    for (let k = b; k >= a; k--) if (T[k].kind === 'ident') { nameTok = k; break; }
    if (nameTok < 0) fail('parameter without a name');
    params.push({ name: T[nameTok].text, typeText: src.slice(T[a].start, T[nameTok].start).trim(),
                  first: a, last: b, nameTok });
  }
}

// Body top-level statements; declarations run until the anchor
// statement (the frame_copy_size assignment).
const [bodyStmts] = parseList(fnOpen + 1, fnClose);
let anchorIdx = -1;
for (let i = 0; i < bodyStmts.length; i++) {
  const s = bodyStmts[i];
  if (s.type === 'simple' && T[s.first].kind === 'ident' && T[s.first].text === 'frame_copy_size') { anchorIdx = i; break; }
}
if (anchorIdx < 0) fail('frame_copy_size anchor statement not found in match()');

// Parse one declaration statement into {typeText, name, initText}.
// Shape problems throw DeclError (callers decide whether that is
// fatal: in the declaration region it is; in declShape probes it
// just means "not a declaration").
class DeclError extends Error {}
function derr(msg) { throw new DeclError(msg); }
function parseDecl(stmt) {
  if (stmt.type !== 'simple') derr(`declaration region holds a non-simple statement at line ${T[stmt.first].line}`);
  // Find the declarator name: the identifier right before the
  // top-level '=', ';' or '[' that ends the declarator.
  let nameTok = -1, eqTok = -1;
  for (let k = stmt.first; k <= stmt.last; k++) {
    const u = T[k];
    if (u.kind === 'punct' && (u.text === '(' || u.text === '[')) {
      if (u.text === '[' && nameTok >= 0 && eqTok < 0) break; // array suffix after name
      k = partner[k]; continue;
    }
    if (u.kind === 'punct' && u.text === '=') { eqTok = k; break; }
    if (u.kind === 'ident') nameTok = k;
  }
  if (nameTok < 0) derr(`declaration without a name at line ${T[stmt.first].line}`);
  const name = T[nameTok].text;
  // No multi-declarator statements (top-level commas) allowed.
  for (let k = stmt.first; k <= stmt.last; k++) {
    const u = T[k];
    if (u.kind === 'punct' && (u.text === '(' || u.text === '[' || u.text === '{')) { k = partner[k]; continue; }
    if (u.kind === 'punct' && u.text === ',') derr(`multi-declarator declaration for ${name} at line ${T[stmt.first].line}`);
  }
  const typeText = src.slice(T[stmt.first].start, T[nameTok].start).trim();
  if (typeText === '') derr(`statement at line ${T[stmt.first].line} has no type (not a declaration)`);
  // A type is only identifiers, whitespace and '*': anything else
  // (operators, dots, parens) means this is an expression
  // statement whose last identifier is not a declarator name.
  if (!/^[\w\s\*]+$/.test(typeText)) derr(`type text '${typeText}' at line ${T[stmt.first].line} is not a type`);
  if (/^(return|goto|if|else|for|while|do|switch|case|default|break|continue)\b/.test(typeText))
    derr(`statement at line ${T[stmt.first].line} starts with a statement keyword`);
  if (/\bstatic\b/.test(typeText)) derr(`static local ${name} in match()`);
  const initText = eqTok >= 0 ? src.slice(T[eqTok].end, T[stmt.last].start).trim() : null;
  // Array declarators are not expected among the locals.
  const after = src.slice(T[nameTok].end, eqTok >= 0 ? T[eqTok].start : T[stmt.last].start).trim();
  if (after !== '' && after !== ';') derr(`unexpected declarator suffix '${after}' for ${name}`);
  return { name, typeText, initText, stmt };
}

// Probe form of parseDecl for arbitrary statements: returns the
// declaration info or null when the statement is not a declaration.
function declShape(node) {
  if (node.type !== 'simple') return null;
  const h = T[node.first];
  if (h.kind !== 'ident') return null;
  if (['if', 'for', 'while', 'do', 'switch', 'return', 'goto', 'case', 'default',
       'RMATCH', 'RRETURN', 'CHECK_PARTIAL', 'SCHECK_PARTIAL'].includes(h.text)) return null;
  try { return parseDecl(node); } catch { return null; }
}

// Declaration items: directives interleaved with declarations,
// kept in order so the struct and the initializer block can both
// replay the directive structure verbatim.
const declItems = []; // {dir: tokIdx} | {decl}
for (let i = 0; i < anchorIdx; i++) {
  const s = bodyStmts[i];
  if (s.type === 'dir') { declItems.push({ dir: s.first }); continue; }
  try { declItems.push({ decl: parseDecl(s) }); }
  catch (e) { fail(`match() declaration region: ${e.message}`); }
}
const locals = declItems.filter((d) => d.decl).map((d) => d.decl);
const localNames = new Set(locals.map((l) => l.name));
const paramNames = new Set(params.map((p) => p.name));
// Initializers may reference parameters and constants only.
for (const l of locals) {
  if (!l.initText) continue;
  for (const m of l.initText.matchAll(/[A-Za-z_][A-Za-z0-9_]*/g)) {
    if (localNames.has(m[0])) fail(`initializer of ${l.name} references local ${m[0]}`);
  }
}
// A local/parameter whose name is also a struct field name
// cannot be macro-renamed: the macro would also rewrite the
// field name in `F->length`-style accesses (the Fxxx accessor
// macros expand to exactly that). Such names are token-renamed
// instead: every occurrence in the body that is not a field
// access is rewritten textually. A name qualifies when it is
// used as a field (after -> or .) in the body or in a macro
// definition in this file, and never used as a variable inside
// a macro definition (a variable use inside a macro body can
// only be reached by the preprocessor, i.e. needs the macro
// rename; a name in both positions cannot be renamed safely).
const dirTexts = T.filter((t) => t.kind === 'dir').map((t) => t.text);
function classifyName(name) {
  let field = false, variable = false;
  const re = new RegExp(`\\b${name}\\b`, 'g');
  for (const text of dirTexts) {
    for (const m of text.matchAll(re)) {
      const before = text.slice(0, m.index).replace(/\s+$/, '');
      if (before.endsWith('->') || before.endsWith('.')) field = true;
      else variable = true;
    }
  }
  for (let i = fnOpen + 1; i < fnClose; i++) {
    if (T[i].kind === 'ident' && T[i].text === name &&
        (T[i - 1].text === '->' || T[i - 1].text === '.')) field = true;
  }
  return { field, variable };
}
const TOKEN_RENAMED = new Set();
for (const n of [...paramNames, ...localNames]) {
  const c = classifyName(n);
  if (c.field && c.variable)
    fail(`variable ${n} is used both as a field name and inside a macro body; cannot rename safely`);
  if (c.field) TOKEN_RENAMED.add(n);
}
const macroRenamed = [...paramNames, ...localNames].filter((n) => !TOKEN_RENAMED.has(n));
// The generated code introduces the identifiers ctx, _ctx_store,
// _act and the ctx fields entry_kind/entry_seg/resume_id/retval;
// the original body must not use any of them.
for (const bad of ['ctx', '_ctx_store', '_act', 'entry_kind', 'entry_seg', 'resume_id', 'retval']) {
  if (localNames.has(bad) || paramNames.has(bad))
    fail(`match() already has a variable named ${bad}`);
  for (let i = fnOpen + 1; i < fnClose; i++) {
    if (T[i].kind === 'ident' && T[i].text === bad)
      fail(`identifier ${bad} already used in match() at line ${T[i].line}`);
  }
}

/* ------------------------------------------------------------------ */
/* Core structure: main loop, its switch, RETURN_SWITCH                */
/* ------------------------------------------------------------------ */

const restStmts = bodyStmts.slice(anchorIdx); // from the anchor to the function end
// Find within the top-level statement list: the label NEW_FRAME's
// statement (its inner statement is the for loop's preamble? No:
// the for loop is a top-level statement of the body). Locate the
// top-level 'loop' statement whose body contains switch(Fop).
let loopStmt = null, loopStmtIdx = -1;
for (let i = 0; i < restStmts.length; i++) {
  const s = restStmts[i];
  const inner = s.type === 'label' ? s.stmt : s;
  if (inner.type === 'loop' && inner.kind === 'for') { loopStmt = inner; loopStmtIdx = i; break; }
}
if (!loopStmt) fail('main for(;;) loop not found at match() top level');
// The loop body is a block whose statements are: [debug block],
// Fop assignment, switch(Fop).
if (loopStmt.body.type !== 'block') fail('main loop body is not a block');
const loopBodyStmts = loopStmt.body.stmts.filter((s) => s.type !== 'dir');
const switchStmt = loopBodyStmts.find((s) => s.type === 'switch');
if (!switchStmt) fail('switch(Fop) not found in main loop');
const fopAssign = loopBodyStmts.find((s) => s.type === 'simple' && T[s.first].text === 'Fop');
if (!fopAssign) fail('Fop assignment not found in main loop');
const loopHeadStmts = loopBodyStmts.filter((s) => s !== switchStmt && s !== fopAssign);
if (loopHeadStmts.length > 1) fail('unexpected extra statements in main loop head');
const segments = parseSwitch(switchStmt.body);
if (segments.length !== 155) fail(`expected 155 switch segments, parsed ${segments.length}`);
for (let i = 0; i < segments.length; i++) segments[i].idx = i;

// RETURN_SWITCH: a top-level label statement after the loop whose
// inner statements contain switch(Freturn_id).
let rsStmt = null;
for (let i = loopStmtIdx + 1; i < restStmts.length; i++) {
  const s = restStmts[i];
  if (s.type === 'label' && s.name === 'RETURN_SWITCH') { rsStmt = s; break; }
}
if (!rsStmt) fail('RETURN_SWITCH label not found');
// The LBL switch: search the raw token range from the
// RETURN_SWITCH label to the end of the function for
// `switch ( Freturn_id )` (the label node itself wraps only the
// first statement after it).
let lblSwitchFirst = -1, lblSwitchLast = -1;
for (let i = rsStmt.first; i <= fnClose; i++) {
  if (T[i].kind === 'ident' && T[i].text === 'switch' && T[i + 1]?.text === '(' &&
      T[i + 2]?.kind === 'ident' && T[i + 2].text === 'Freturn_id') {
    lblSwitchFirst = i;
    lblSwitchLast = partner[partner[i + 1] + 1]; // close of the switch block
    break;
  }
}
if (lblSwitchFirst < 0) fail('switch(Freturn_id) not found in RETURN_SWITCH block');

/* ------------------------------------------------------------------ */
/* Analysis over segments                                              */
/* ------------------------------------------------------------------ */

// Effective entry segment for stacked (statement-free) segments.
function segHasBody(s) { return s.stmts.some((n) => n.type !== 'dir'); }
for (const s of segments) {
  let e = s.idx;
  while (!segHasBody(segments[e])) {
    e++;
    if (e >= segments.length) fail(`segment ${s.idx} falls off the end of the switch`);
  }
  s.effective = e;
}
// Fall-through: control can reach a segment's bottom.
for (const s of segments) {
  s.mayFall = s.stmts.length === 0 ? true : canComplete(s.stmts.at(-1));
}

// Collect per-segment facts by walking statement trees.
// A label name may be defined in several segments: the switch
// contains whole segment ranges in alternative preprocessor
// arms (e.g. HSPACE_CASES in the UTF and non-UTF variants of the
// character-class code), so in any one configuration only one
// definition exists. A goto resolves to the definitions whose
// directive stack is prefix-compatible with its own (one stack
// is a prefix of the other, comparing directive text and arm);
// all compatible definitions must lie in a single segment.
const labelDefs = new Map();  // label name -> [{seg, stack}]
const gotoSites = [];         // {target, seg, node, stack, home}
const rmatchSites = [];       // {id, value, seg, node, stack}
const resumeIdSeg = new Map();// numeric id -> segment idx
function stacksCompatible(a, b) {
  const n = Math.min(a.length, b.length);
  for (let i = 0; i < n; i++) {
    if (a[i].text !== b[i].text || a[i].alt !== b[i].alt) return false;
  }
  return true;
}
for (const s of segments) {
  const ctx0 = { loops: 0, switches: 0, blocks: [] };
  for (const stmt of s.stmts) {
    walk(stmt, ctx0, (node, ctx) => {
      if (node.type === 'label') {
        if (!labelDefs.has(node.name)) labelDefs.set(node.name, []);
        labelDefs.get(node.name).push({ seg: s.idx, stack: dirStackAt[node.first] });
      }
      if (node.type === 'simple') {
        const h = T[node.first];
        if (h.kind === 'ident' && h.text === 'goto') {
          const target = T[node.first + 1];
          if (target?.kind !== 'ident') fail(`goto without label at line ${h.line}`);
          gotoSites.push({ target: target.text, seg: s.idx, node, stack: dirStackAt[node.first], home: -1 });
        }
        if (h.kind === 'ident' && h.text === 'RMATCH') {
          // RMATCH ( expr , RMnn )
          let comma = -1, depth = 0;
          for (let k = node.first + 1; k <= node.last; k++) {
            if (T[k].text === '(') depth++;
            if (T[k].text === ')') depth--;
            if (T[k].text === ',' && depth === 1) { comma = k; break; }
          }
          const idTok = T[comma + 1];
          if (!idTok || idTok.kind !== 'ident' || !(idTok.text in rmValues))
            fail(`RMATCH with unparsable id at line ${h.line}`);
          const value = rmValues[idTok.text];
          if (resumeIdSeg.has(value)) fail(`RMATCH id ${idTok.text} used twice`);
          resumeIdSeg.set(value, s.idx);
          rmatchSites.push({ id: idTok.text, value, seg: s.idx, node, stack: dirStackAt[node.first] });
        }
      }
    });
  }
}
if (rmatchSites.length !== 68) fail(`expected 68 RMATCH sites, found ${rmatchSites.length}`);

// Goto resolution: every goto target must have at least one
// definition, and all definitions compatible with the goto's
// directive stack must lie in a single segment (its home).
for (const g of gotoSites) {
  const defs = labelDefs.get(g.target);
  if (!defs) fail(`goto ${g.target} in segment ${g.seg} has no home segment`);
  const compat = defs.filter((d) => stacksCompatible(d.stack, g.stack));
  if (!compat.length) fail(`goto ${g.target} in segment ${g.seg} has no definition in its configuration`);
  const homes = new Set(compat.map((d) => d.seg));
  if (homes.size !== 1) fail(`goto ${g.target} in segment ${g.seg} resolves to multiple segments: ${[...homes]}`);
  g.home = [...homes][0];
}

// Live-across-RMATCH block declarations: for each RMATCH, walk its
// enclosing blocks (within the segment); a declaration in such a
// block that precedes the RMATCH and whose name is used later in
// the same block must be hoisted.
const hoists = []; // {name, typeText, initText, declNode, blockNode, seg, field}
{
  for (const s of segments) {
    for (const stmt of s.stmts) {
      // Track ancestor blocks while walking.
      const visit = (node, blocks) => {
        if (node.type === 'block') {
          for (const st2 of node.stmts) visit(st2, [...blocks, node]);
          return;
        }
        if (node.type === 'if') { visit(node.then, blocks); if (node.els) visit(node.els, blocks); return; }
        if (node.type === 'loop' || node.type === 'switch') { visit(node.body, blocks); return; }
        if (node.type === 'label') { visit(node.stmt, blocks); return; }
        if (node.type === 'simple' && T[node.first].text === 'RMATCH') {
          for (const blk of blocks) {
            // Iterate blk's top-level statements; for each statement
            // fully before the RMATCH token, test whether it is a
            // declaration whose variable is used after the RMATCH.
            for (const st2 of blk.stmts) {
              if (st2.last >= node.first) break;
              const d = declShape(st2);
              if (!d) continue;
              if (localNames.has(d.name) || paramNames.has(d.name))
                fail(`block declaration shadows context name ${d.name} at line ${T[st2.first].line}`);
              // Used after the RMATCH within this block?
              let used = false;
              for (let k = node.last + 1; k <= blk.last; k++) {
                if (T[k].kind === 'ident' && T[k].text === d.name &&
                    T[k - 1].text !== '->' && T[k - 1].text !== '.') { used = true; break; }
              }
              if (used && !hoists.some((h) => h.declNode === st2)) {
                hoists.push({ name: d.name, typeText: d.typeText, initText: d.initText,
                              declNode: st2, blockNode: blk, seg: s.idx,
                              field: `hv_${d.name}_${T[st2.first].line}` });
              }
            }
          }
        }
        // recurse into children that may contain RMATCH
        if (node.type === 'block') { for (const st2 of node.stmts) visit(st2, blocks); }
      };
      visit(stmt, []);
    }
  }
}

/* ------------------------------------------------------------------ */
/* Group partition (contiguous segment ranges; every goto cluster     */
/* is contained in one group — validated below)                        */
/* ------------------------------------------------------------------ */

const SEG93 = 93;
const GROUPS = [
  { fn: 'match_split_g1', from: 0, to: 10 },
  { fn: 'match_split_g2', from: 11, to: 36 },   // REPEATCHAR cluster
  { fn: 'match_split_g3', from: 37, to: 62 },   // REPEATNOTCHAR cluster
  { fn: 'match_split_g4', from: 63, to: 64 },   // OP_CLASS
  { fn: 'match_split_g5', from: 65, to: 66 },   // OP_XCLASS / OP_ECLASS
  { fn: 'match_split_g6', from: 67, to: 80 },   // character types / properties
  { fn: 'match_split_g7', from: 81, to: 92 },   // OP_TYPE* feeders -> REPEATTYPE
  { fn: 'match_split_g9', from: 94, to: 97 },   // references (REF_REPEAT cluster)
  { fn: 'match_split_g10', from: 98, to: 112 }, // groups (POSSESSIVE/GROUPLOOP)
  { fn: 'match_split_g11', from: 113, to: 119 },// assertions
  { fn: 'match_split_g12', from: 120, to: 126 },// callout / condition / alt
  { fn: 'match_split_g13', from: 127, to: 135 },// KET + anchors (ASSERT_NL_OR_EOS)
  { fn: 'match_split_g14', from: 136, to: 153 },// anchors / word boundary / verbs
];
const segGroup = new Array(segments.length).fill(null);
for (const g of GROUPS) for (let i = g.from; i <= g.to; i++) {
  if (segGroup[i]) fail(`segment ${i} in two groups`);
  segGroup[i] = g;
}
segGroup[SEG93] = { fn: 'match_split_seg93', from: SEG93, to: SEG93 };
segGroup[154] = 'core-default';
for (let i = 0; i < segments.length; i++) if (!segGroup[i]) fail(`segment ${i} has no group`);

// Goto locality validation.
for (const g of gotoSites) {
  if (g.target === 'REPEATTYPE') {
    if (!(g.seg >= 81 && g.seg <= 92)) fail(`goto REPEATTYPE from unexpected segment ${g.seg}`);
    continue;
  }
  if (segGroup[g.home] !== segGroup[g.seg])
    fail(`goto ${g.target} crosses groups: sender segment ${g.seg}, home segment ${g.home}`);
}
// Fall-through into segment 154 (default) would need core routing;
// the last verb segment must not fall through.
if (segments[153].mayFall) fail('segment 153 may fall through into default');
// Any segment whose effective entry differs must chain within the
// dispatch table only (handled by construction).

/* ------------------------------------------------------------------ */
/* Segment 93 decomposition                                            */
/* ------------------------------------------------------------------ */

// Top-level statements of segment 93:
//   [setup..., REPEATTYPE label, setup...] if(Lmin>0){chain}
//   if (Lmin == Lmax) continue;
//   if (reptype == REPTYPE_MIN) {chain} else {setups, chain}
//   break;
const s93 = segments[SEG93];
const s93stmts = s93.stmts.filter((s) => s.type !== 'dir');
const s93labelPos = s93stmts.findIndex((s) => s.type === 'label' && s.name === 'REPEATTYPE');
if (s93labelPos < 0) fail('REPEATTYPE label not found in segment 93');
const s93preA = s93stmts.slice(0, s93labelPos + 1);       // fc setup + label
const s93rest = s93stmts.slice(s93labelPos + 1);
const s93p1Pos = s93rest.findIndex((s) => s.type === 'if' &&
  /Lmin\s*>\s*0/.test(src.slice(T[s.condFirst].start, T[s.condLast].end)));
if (s93p1Pos < 0) fail('phase-1 if (Lmin > 0) not found in segment 93');
const s93preB = s93rest.slice(0, s93p1Pos);              // Lctype setup
const s93p1 = s93rest[s93p1Pos];
if (!/Lmin\s*>\s*0/.test(src.slice(T[s93p1.condFirst].start, T[s93p1.condLast].end)))
  fail('phase-1 condition is not (Lmin > 0)');
const s93mid = s93rest[s93p1Pos + 1];
if (!(s93mid?.type === 'if' && s93mid.els === null &&
      /Lmin\s*==\s*Lmax/.test(src.slice(T[s93mid.condFirst].start, T[s93mid.condLast].end)) &&
      s93mid.then.type === 'simple' && T[s93mid.then.first].text === 'continue'))
  fail('segment 93 middle statement is not `if (Lmin == Lmax) continue;`');
const s93p23 = s93rest[s93p1Pos + 2];
if (!(s93p23?.type === 'if' && s93p23.els &&
      /reptype\s*==\s*REPTYPE_MIN/.test(src.slice(T[s93p23.condFirst].start, T[s93p23.condLast].end))))
  fail('segment 93 phase-2/3 statement is not if (reptype == REPTYPE_MIN) ... else ...');
if (s93p23.then.type !== 'block' || s93p23.els.type !== 'block')
  fail('segment 93 phase blocks are not blocks');
const s93tail = s93rest[s93p1Pos + 3];
if (!(s93tail?.type === 'simple' && T[s93tail.first].text === 'break') || s93rest.length !== s93p1Pos + 4)
  fail('segment 93 does not end with a single break; after the phases');

// Flatten an if/else-if chain into links [{condText|null, branch}].
// First non-directive token of a statement's span (a statement
// may absorb leading directives; for an else branch after an
// `#endif`, that directive belongs to the chain structure, not
// to the branch).
function firstCodeTok(node) {
  let k = node.first;
  while (T[k].kind === 'dir') k++;
  return k;
}
function chainLinks(ifNode) {
  const links = [];
  let node = ifNode;
  while (node && node.type === 'if') {
    links.push({ condText: src.slice(T[node.condFirst].start, T[node.condLast].end), branch: node.then,
                 condFirst: node.condFirst, stack: dirStackAt[node.condFirst] });
    node = node.els;
  }
  if (node) {
    const fc = firstCodeTok(node);
    links.push({ condText: null, branch: node, condFirst: fc, stack: dirStackAt[fc] });
  }
  return links;
}
// A phase block: leading simple statements (setups), then exactly
// one if-chain statement, then optionally trailing
// PCRE2_DEBUG_UNREACHABLE() markers (nothing else).
function phaseParts(blockNode, phaseName) {
  const stmts = blockNode.stmts.filter((s) => s.type !== 'dir');
  const chainPos = stmts.findIndex((s) => s.type === 'if');
  if (chainPos < 0) fail(`${phaseName}: no if-chain in phase block`);
  const trailers = stmts.slice(chainPos + 1);
  for (const t of trailers) {
    if (!(t.type === 'simple' && T[t.first].text === 'PCRE2_DEBUG_UNREACHABLE'))
      fail(`${phaseName}: unexpected statement after the if-chain at line ${T[t.first].line}`);
  }
  const setups = stmts.slice(0, chainPos);
  for (const s of setups) if (s.type !== 'simple' && s.type !== 'label')
    fail(`${phaseName}: non-simple setup statement`);
  const links = chainLinks(stmts[chainPos]);
  if (links.length !== 4) fail(`${phaseName}: chain has ${links.length} links, expected 4`);
  const roles = ['prop', 'extuni', 'utf', 'plain'];
  links.forEach((l, i) => {
    const want = roles[i];
    if (want === 'prop' && !/proptype/.test(l.condText ?? '')) fail(`${phaseName}: link 0 is not the property branch`);
    if (want === 'extuni' && !/OP_EXTUNI/.test(l.condText ?? '')) fail(`${phaseName}: link 1 is not the EXTUNI branch`);
    if (want === 'utf' && !/^\(\s*utf\s*\)$/.test(l.condText ?? '')) fail(`${phaseName}: link 2 is not the UTF branch`);
    if (want === 'plain' && l.condText !== null) fail(`${phaseName}: link 3 is not the plain else branch`);
    l.role = want;
  });
  return { setups, links, trailers };
}
const phMin = phaseParts(s93p1.then.type === 'block' ? s93p1.then : fail('phase-1 body not a block'), 'phase-min');
const phMinrep = phaseParts(s93p23.then, 'phase-minrep');
const phMax = phaseParts(s93p23.els, 'phase-max');
// The chains' directive pattern must be exactly the one the
// generated guard chain reproduces: property/EXTUNI/UTF links
// under a single #ifdef SUPPORT_UNICODE, the plain link unguarded.
for (const [nm, ph] of [['min', phMin], ['minrep', phMinrep], ['max', phMax]]) {
  ph.links.forEach((l, i) => {
    const st = dirStackAt[l.condFirst];
    if (i < 3) {
      if (!(st.length === 1 && st[0].text === '#ifdef SUPPORT_UNICODE' && !st[0].alt))
        fail(`segment 93 phase ${nm} link ${i} has an unexpected directive stack: ${stackKey(st)}`);
    } else if (st.length !== 0) {
      fail(`segment 93 phase ${nm} plain link is guarded: ${stackKey(st)}`);
    }
  });
}
// RMATCH confinement per phase (for resume routing).
function seg93PhaseOf(line) {
  if (line >= T[s93p1.first].line && line <= T[s93p1.last].line) return 'min';
  if (line >= T[s93p23.then.first].line && line <= T[s93p23.then.last].line) return 'minrep';
  return 'max';
}
const s93rmatch = rmatchSites.filter((r) => r.seg === SEG93);
for (const r of s93rmatch) r.phase = seg93PhaseOf(T[r.node.first].line);
if (s93rmatch.some((r) => r.phase === 'min')) fail('phase-min unexpectedly contains RMATCH sites');
// Goto confinement inside segment 93: all within the max phase.
for (const g of gotoSites.filter((g) => g.seg === SEG93)) {
  const line = T[g.node.first].line;
  if (seg93PhaseOf(line) !== 'max') fail(`segment 93 goto ${g.target} at line ${line} is not in the max phase`);
}

/* ------------------------------------------------------------------ */
/* Edit registry: token/span replacements applied when emitting any    */
/* token range of the original function body.                          */
/* ------------------------------------------------------------------ */

const edits = []; // {start, end, text} in source offsets
function addEdit(startTok, endTok, text) {
  edits.push({ start: T[startTok].start, end: T[endTok].end, text });
}
function addTokenEdit(tok, text) { addEdit(tok, tok, text); }

// (f) token renames for field-colliding names, across the whole
// body: every occurrence that is not a field access and not in
// the (removed) declaration itself becomes ctx->name.
for (let i = fnOpen + 1; i < fnClose; i++) {
  if (T[i].kind === 'ident' && TOKEN_RENAMED.has(T[i].text) &&
      T[i - 1].text !== '->' && T[i - 1].text !== '.') {
    const isDecl = locals.some((l) => l.stmt.first <= i && i <= l.stmt.last);
    if (!isDecl) addTokenEdit(i, `ctx->${T[i].text}`);
  }
}

// (a)(b)(c)(d) transfer rewrites inside segments, found by walking
// each segment's statements with loop/switch context.
for (const s of segments) {
  // Segment 154 (default) is included: its body is emitted inline
  // in the dispatch function, where the same rewrites apply.
  for (const stmt of s.stmts) {
    walk(stmt, { loops: 0, switches: 0, blocks: [] }, (node, ctx) => {
      if (node.type !== 'simple') return;
      const h = T[node.first];
      if (h.kind !== 'ident') return;
      if (h.text === 'continue' && ctx.loops === 0) addTokenEdit(node.first, 'return MT_ACT_NEXT');
      else if (h.text === 'break' && ctx.loops === 0 && ctx.switches === 0) addTokenEdit(node.first, 'return MT_ACT_NEXT');
      else if (h.text === 'return') {
        const expr = src.slice(T[node.first].end, T[node.last].start).trim();
        if (!expr) fail(`bare return in segment ${s.idx} at line ${h.line}`);
        addEdit(node.first, node.last, `{ ctx->retval = (${expr}); return MT_ACT_FINAL; }`);
      } else if (h.text === 'goto' && T[node.first + 1]?.text === 'REPEATTYPE') {
        addEdit(node.first, node.last, 'return MT_ACT_REPEATTYPE;');
      }
    });
  }
}

// (e) hoisted declarations: replace the declaration statement and
// rename the variable's uses within its block.
for (const h of hoists) {
  // No nested redeclaration of the hoisted name inside the block.
  for (let i = h.declNode.last + 1; i <= h.blockNode.last; i++) {
    if (T[i].kind === 'ident' && T[i].text === h.name) {
      // A use is fine; a redeclaration would be `type name` — the
      // declShape scan over the block's statements catches it:
    }
  }
  const blkStmts = h.blockNode.stmts ?? [];
  const checkDecl = (n) => {
    if (n.type === 'block') { for (const x of n.stmts) checkDecl(x); return; }
    if (n.type === 'simple' && n !== h.declNode && n.first > h.declNode.last) {
      const d2 = declShape(n);
      if (d2 && d2.name === h.name)
        fail(`nested redeclaration of hoisted variable ${h.name} at line ${T[n.first].line}; transform needs manual review`);
    }
    if (n.type === 'if') { checkDecl(n.then); if (n.els) checkDecl(n.els); }
    if (n.type === 'loop' || n.type === 'switch') checkDecl(n.body);
    if (n.type === 'label') checkDecl(n.stmt);
  };
  for (const st2 of blkStmts) checkDecl(st2);
  addEdit(h.declNode.first, h.declNode.last,
          h.initText !== null && h.initText !== undefined
            ? `ctx->${h.field} = (${h.initText});` : '');
  for (let i = h.declNode.last + 1; i <= h.blockNode.last; i++) {
    if (T[i].kind === 'ident' && T[i].text === h.name &&
        T[i - 1].text !== '->' && T[i - 1].text !== '.') addTokenEdit(i, `ctx->${h.field}`);
  }
}

// Emit the original text of a token range with all registered
// edits inside it applied.
function emitRange(firstTok, lastTok) {
  const start = T[firstTok].start, end = T[lastTok].end;
  const inside = edits.filter((e) => e.start >= start && e.end <= end)
    .sort((a, b) => a.start - b.start);
  let out = '', pos = start;
  for (const e of inside) {
    if (e.start < pos) fail(`overlapping edits at offset ${e.start}`);
    out += src.slice(pos, e.start) + e.text;
    pos = e.end;
  }
  return out + src.slice(pos, end);
}
// Emit text from a token's start to an absolute offset (used for
// segment chunks that run up to the next segment's first token).
function emitToOffset(firstTok, endOffset) {
  return emitSpan(T[firstTok].start, endOffset);
}
// Emit the raw text between two absolute offsets with edits
// applied. Starting at an offset (rather than a token start)
// preserves the trivia — newlines in particular — that precedes
// a directive: a `#` that lands mid-line is not a directive.
function emitSpan(start, endOffset) {
  const inside = edits.filter((e) => e.start >= start && e.end <= endOffset)
    .sort((a, b) => a.start - b.start);
  let out = '', pos = start;
  for (const e of inside) {
    if (e.start < pos) fail(`overlapping edits at offset ${e.start}`);
    out += src.slice(pos, e.start) + e.text;
    pos = e.end;
  }
  return out + src.slice(pos, endOffset);
}

// Guarded-case emission helper: items are {stack, text}; emits the
// texts with #ifdef transitions between differing stacks. Stacks
// must be simple (no alternative arms).
function emitGuarded(items) {
  let out = '', cur = [];
  const transition = (want) => {
    if (stackKey(cur) === stackKey(want)) return;
    let common = 0;
    while (common < cur.length && common < want.length &&
           cur[common].text === want[common].text && !cur[common].alt && !want[common].alt) common++;
    for (let i = cur.length; i > common; i--) out += '#endif\n';
    for (let i = common; i < want.length; i++) {
      if (want[i].alt) fail('guarded emission into an #else arm is not supported');
      out += `${want[i].text}\n`;
    }
    cur = want.slice();
  };
  for (const it of items) { transition(it.stack); out += it.text; }
  transition([]);
  return out;
}
function simpleStack(stack) {
  return stack.every((e) => !e.alt);
}

/* ------------------------------------------------------------------ */
/* Emission                                                            */
/* ------------------------------------------------------------------ */

const CTX = 'match_split_ctx';
const ACT = { NEXT: 'MT_ACT_NEXT', RETURN: 'MT_ACT_RETURN', RECURSE: 'MT_ACT_RECURSE',
              FINAL: 'MT_ACT_FINAL', SEG: 'MT_ACT_SEG', REPEATTYPE: 'MT_ACT_REPEATTYPE',
              FALLTHROUGH: 'MT_ACT_FALLTHROUGH' };
const ENTRY = { OPCODE: 'MT_ENTRY_OPCODE', RESUME: 'MT_ENTRY_RESUME',
                SEG: 'MT_ENTRY_SEG', REPEATTYPE: 'MT_ENTRY_REPEATTYPE' };

// Cross-group fall-through edges: body segment k with mayFall whose
// effective next segment belongs to another owner.
const segEntryTargets = new Map(); // effective seg idx -> owner fn
for (const s of segments) {
  if (s.idx === 154 || !segHasBody(s) || !s.mayFall) continue;
  const next = segments[s.idx + 1];
  if (!next) continue;
  const target = next.effective;
  if (target === SEG93) fail(`segment ${s.idx} falls through into segment 93`);
  if (segGroup[target] !== segGroup[s.idx]) segEntryTargets.set(target, segGroup[target].fn);
}

// Resume/entry prologue for a handler function.
function prologue(fnSegs, fnRmatch) {
  let out = '';
  let needElse = false;
  if (fnRmatch.length) {
    const items = fnRmatch.map((r) => {
      if (!simpleStack(r.stack)) fail(`RMATCH ${r.id} sits in an #else arm`);
      return { stack: r.stack, text: `    case ${r.value}: goto L_${r.id};\n` };
    });
    out += `  if (entry_kind == ${ENTRY.RESUME})\n    {\n    switch (entry_id)\n      {\n${emitGuarded(items)}      }\n    ctx->retval = PCRE2_ERROR_INTERNAL;\n    return ${ACT.FINAL};\n    }\n`;
    needElse = true;
  }
  const entries = fnSegs.filter((i) => segEntryTargets.has(i));
  if (entries.length) {
    out += `  ${needElse ? 'else if' : 'if'} (entry_kind == ${ENTRY.SEG})\n    {\n    switch (entry_id)\n      {\n`;
    for (const i of entries) out += `    case ${i}: goto SEG_${i};\n`;
    out += `      }\n    ctx->retval = PCRE2_ERROR_INTERNAL;\n    return ${ACT.FINAL};\n    }\n`;
  }
  return out;
}

// Emit one group's function.
function emitGroup(g) {
  const fnSegs = [];
  for (let i = g.from; i <= g.to; i++) fnSegs.push(i);
  const fnRmatch = rmatchSites.filter((r) => r.seg >= g.from && r.seg <= g.to);
  let out = `static int\n${g.fn}(${CTX} *ctx, int entry_kind, int entry_id)\n{\n`;
  out += prologue(fnSegs, fnRmatch);
  out += '  switch (Fop)\n    {\n';
  let pending = ''; // stacked labels of statement-free segments
  for (let i = g.from; i <= g.to; i++) {
    const s = segments[i];
    const chunkEnd = T[segments[i + 1].first].start;
    if (!segHasBody(s)) {
      if (segGroup[s.effective] !== g) {
        // Stacked labels whose body lives in another handler
        // (segments 88-92 stack onto segment 93): the core
        // dispatch routes them there directly; nothing is
        // emitted here. Their text must be labels/comments only.
        for (let k = s.first; k < segments[i + 1].first; k++) {
          if (T[k].kind === 'dir')
            fail(`statement-free segment ${i} (stacking onto ${s.effective}) contains a directive`);
        }
        continue;
      }
      pending += `    SEG_${i}:\n` + emitToOffset(s.first, chunkEnd);
      continue;
    }
    out += pending; pending = '';
    out += `    SEG_${i}:\n`;
    // Segment text: from its first token to the next segment's
    // first token, with the fall-through action inserted right
    // after its last statement.
    const lastStmt = s.stmts.at(-1);
    const head = emitRange(s.first, lastStmt.last);
    out += head;
    if (s.mayFall) {
      const target = segments[i + 1].effective;
      if (segGroup[target] === g) out += `\n    goto SEG_${target};`;
      else out += `\n    MT_FALLINTO(${target});`;
    }
    out += emitSpan(T[lastStmt.last].end, chunkEnd);
  }
  if (pending) fail(`group ${g.fn} ends with statement-free segments`);
  out += '    }\n  return MT_ACT_NEXT;\n}\n\n';
  return out;
}

/* ------------------------- segment 93 ------------------------- */

const FN93 = {
  disp: 'match_split_seg93',
  min: 'match_split_93_min', minrep: 'match_split_93_minrep', max: 'match_split_93_max',
  sub: (phase, role) => `match_split_93_${phase}_${role}`,
};
function emit93Chain(phaseFn, parts) {
  const [p, e, u, pl] = parts.links;
  return `    if ${p.condText} return ${FN93.sub(phaseFn, 'prop')}(ctx, entry_kind, entry_id);\n` +
    `    else if ${e.condText} return ${FN93.sub(phaseFn, 'extuni')}(ctx, entry_kind, entry_id);\n` +
    `    else\n#endif\n#ifdef SUPPORT_UNICODE\n` +
    `    if ${u.condText} return ${FN93.sub(phaseFn, 'utf')}(ctx, entry_kind, entry_id);\n` +
    `    else\n#endif\n` +
    `    return ${FN93.sub(phaseFn, 'plain')}(ctx, entry_kind, entry_id);`;
}
function emit93Sub(phaseFn, parts, link) {
  const fn = FN93.sub(phaseFn, link.role);
  const mine = rmatchSites.filter((r) => r.seg === SEG93 && r.phase === phaseFn &&
    T[r.node.first].start >= T[link.branch.first].start && T[r.node.first].start <= T[link.branch.last].start);
  let out = `static int\n${fn}(${CTX} *ctx, int entry_kind, int entry_id)\n{\n`;
  if (mine.length) {
    const items = mine.map((r) => ({ stack: r.stack, text: `    case ${r.value}: goto L_${r.id};\n` }));
    out += `  if (entry_kind == ${ENTRY.RESUME})\n    {\n    switch (entry_id)\n      {\n${emitGuarded(items)}      }\n    ctx->retval = PCRE2_ERROR_INTERNAL;\n    return ${ACT.FINAL};\n    }\n`;
  }
  // The branch text starts at its first code token: leading
  // directives absorbed into the span can only be the chain's
  // own #endif (reproduced by the generated guard chain).
  let bFirst = link.branch.first;
  while (T[bFirst].kind === 'dir') {
    if (!/^#\s*endif\b/.test(T[bFirst].text))
      fail(`segment 93 sub-branch for ${fn} starts with an unexpected directive: ${T[bFirst].text}`);
    bFirst++;
  }
  out += emitRange(bFirst, link.branch.last);
  out += `\n  return ${ACT.FALLTHROUGH};\n}\n\n`;
  return out;
}
function emit93Guard(phaseFn, guardFn, condNode, parts) {
  const mine = rmatchSites.filter((r) => r.seg === SEG93 && r.phase === phaseFn);
  let out = `static int\n${guardFn}(${CTX} *ctx, int entry_kind, int entry_id)\n{\n`;
  if (mine.length) {
    const items = parts.links.map((l) => {
      const sub = mine.filter((r) => T[r.node.first].start >= T[l.branch.first].start &&
                                     T[r.node.first].start <= T[l.branch.last].start);
      if (!sub.length) return null;
      return { stack: [], text: sub.map((r) => `    case ${r.value}: return ${FN93.sub(phaseFn, l.role)}(ctx, ${ENTRY.RESUME}, entry_id);\n`).join('') };
    }).filter(Boolean);
    out += `  if (entry_kind == ${ENTRY.RESUME})\n    {\n    switch (entry_id)\n      {\n${emitGuarded(items)}      }\n    ctx->retval = PCRE2_ERROR_INTERNAL;\n    return ${ACT.FINAL};\n    }\n`;
  }
  if (parts.setups.length) out += emitRange(parts.setups[0].first, parts.setups.at(-1).last) + '\n';
  if (condNode) {
    const condText = src.slice(T[condNode.condFirst].start, T[condNode.condLast].end);
    out += `  if ${condText}\n    {\n#ifdef SUPPORT_UNICODE\n${emit93Chain(phaseFn, parts)}\n    }\n`;
  } else {
    out += `#ifdef SUPPORT_UNICODE\n${emit93Chain(phaseFn, parts)}\n`;
  }
  for (const t of parts.trailers) out += emitRange(t.first, t.last) + '\n';
  out += `  return ${ACT.FALLTHROUGH};\n}\n\n`;
  // sub-functions first (they are called above; order in file is
  // free thanks to forward declarations, but keep guards before
  // subs is fine too — emit subs right after their guard)
  for (const l of parts.links) out += emit93Sub(phaseFn, parts, l);
  return out;
}
function emitSeg93() {
  let out = '';
  out += emit93Guard('min', FN93.min, s93p1, phMin);
  out += emit93Guard('minrep', FN93.minrep, s93p23, phMinrep);
  out += emit93Guard('max', FN93.max, null, phMax);
  // Dispatcher
  out += `static int\n${FN93.disp}(${CTX} *ctx, int entry_kind, int entry_id)\n{\n`;
  const mine = rmatchSites.filter((r) => r.seg === SEG93);
  if (mine.length) {
    // A resumed sub-branch that runs to its end returns
    // MT_ACT_FALLTHROUGH ("phase completed"): on the resume
    // path that means the whole segment is done, exactly as
    // on the opcode path, so convert it to MT_ACT_NEXT here.
    const items = mine.map((r) => ({ stack: [], text: `    case ${r.value}: act = ${r.phase === 'minrep' ? FN93.minrep : FN93.max}(ctx, ${ENTRY.RESUME}, entry_id); break;\n` }));
    out += `  if (entry_kind == ${ENTRY.RESUME})\n    {\n    int act = -1;\n    switch (entry_id)\n      {\n${items.map((i) => i.text).join('')}      }\n    if (act == ${ACT.FALLTHROUGH}) return ${ACT.NEXT};\n    if (act >= 0) return act;\n    ctx->retval = PCRE2_ERROR_INTERNAL;\n    return ${ACT.FINAL};\n    }\n`;
  }
  out += `  if (entry_kind == ${ENTRY.REPEATTYPE}) goto REPEATTYPE;\n`;
  // Setup before the REPEATTYPE label, the label's own statement,
  // then the remaining setup — each emitted as one token range so
  // interleaved directives (the SUPPORT_UNICODE proptype setup in
  // preB) keep their text and position.
  const labelNode = s93preA.at(-1);
  if (s93preA.length > 1) out += emitRange(s93preA[0].first, s93preA.at(-2).last) + '\n';
  out += 'REPEATTYPE:\n';
  out += emitRange(labelNode.stmt.first, labelNode.stmt.last) + '\n';
  if (s93preB.length) out += emitRange(s93preB[0].first, s93preB.at(-1).last) + '\n';
  out += `  { int act = ${FN93.min}(ctx, ${ENTRY.OPCODE}, 0);\n`;
  out += `    if (act != ${ACT.FALLTHROUGH}) return act; }\n`;
  out += emitRange(s93mid.first, s93mid.last) + '\n';
  out += `  if (reptype == REPTYPE_MIN)\n    { int act = ${FN93.minrep}(ctx, ${ENTRY.OPCODE}, 0);\n`;
  out += `      return (act == ${ACT.FALLTHROUGH}) ? ${ACT.NEXT} : act; }\n`;
  out += `  { int act = ${FN93.max}(ctx, ${ENTRY.OPCODE}, 0);\n`;
  out += `    return (act == ${ACT.FALLTHROUGH}) ? ${ACT.NEXT} : act; }\n`;
  out += '}\n\n';
  // Trailing directives of segment 93 (#undef block etc.) keep
  // their place in the preprocessor stream, after the cluster.
  const chunkEnd = T[segments[SEG93 + 1].first].start;
  out += emitSpan(T[s93tail.last].end, chunkEnd) + '\n';
  return out;
}

/* ------------------------- core ------------------------- */

function emitCore() {
  const anchorNode = bodyStmts[anchorIdx];
  const topLoopStmt = restStmts[loopStmtIdx];
  let out = '{\n';
  out += '  match_split_ctx _ctx_store;\n  match_split_ctx *ctx = &_ctx_store;\n';
  // Parameter/field copies (ctx fields share the source names;
  // the rename macros are only defined after these copies, so the
  // right-hand sides still denote the real parameters). The
  // local initializers replay the declaration region's directive
  // structure: `utf` is declared in both arms of an #ifdef (a
  // poptions-derived value with Unicode, FALSE without), and
  // emitting both initializers unconditionally would let the
  // second overwrite the first.
  for (const p of params) out += `  ctx->${p.name} = ${p.name};\n`;
  for (const it of declItems) {
    if (it.dir !== undefined) out += `${T[it.dir].text}\n`;
    else if (it.decl.initText !== null && it.decl.initText !== undefined)
      out += `  ctx->${it.decl.name} = (${it.decl.initText});\n`;
  }
  out += '  ctx->entry_kind = 0;\n  ctx->resume_id = 0;\n  ctx->entry_seg = 0;\n  ctx->retval = 0;\n';
  out += macroRenamed.map((n) => `#define ${n} (ctx->${n})`).join('\n') + '\n';
  // The anchor statement, then the verbatim prologue (frame
  // management, MATCH_RECURSE, NEW_FRAME and its statements) up
  // to the main loop statement.
  out += emitRange(anchorNode.first, anchorNode.last) + '\n';
  out += emitSpan(T[anchorNode.last].end, T[topLoopStmt.first].start);
  out += '\nMATCH_LOOP:\n';
  // Loop header and loop-head statements verbatim (the Fop
  // assignment included), up to the original switch statement,
  // which the dispatch block replaces.
  out += emitRange(topLoopStmt.first, switchStmt.first - 1);
  out += `    int _act;
    if (ctx->entry_kind == ${ENTRY.RESUME})
      {
      ctx->entry_kind = ${ENTRY.OPCODE};
      _act = match_split_resume(ctx, ctx->resume_id);
      }
    else if (ctx->entry_kind == ${ENTRY.SEG})
      {
      ctx->entry_kind = ${ENTRY.OPCODE};
      _act = match_split_enter_seg(ctx, ctx->entry_seg);
      }
    else
      _act = match_split_dispatch(ctx);
    switch (_act)
      {
      case ${ACT.NEXT}: continue;
      case ${ACT.RETURN}: goto RETURN_SWITCH;
      case ${ACT.RECURSE}: goto MATCH_RECURSE;
      case ${ACT.FINAL}: return ctx->retval;
      case ${ACT.SEG}:
        ctx->entry_kind = ${ENTRY.SEG};
        continue;
      case ${ACT.REPEATTYPE}:
        _act = match_split_seg93(ctx, ${ENTRY.REPEATTYPE}, 0);
        if (_act == ${ACT.NEXT}) continue;
        if (_act == ${ACT.RETURN}) goto RETURN_SWITCH;
        if (_act == ${ACT.RECURSE}) goto MATCH_RECURSE;
        if (_act == ${ACT.FINAL}) return ctx->retval;
        if (_act == ${ACT.SEG}) { ctx->entry_kind = ${ENTRY.SEG}; continue; }
        return PCRE2_ERROR_INTERNAL;
      default: return PCRE2_ERROR_INTERNAL;
      }
    }
`;
  // Text between the loop and RETURN_SWITCH (the unreachable
  // marker and the LBL define) verbatim, then the RETURN_SWITCH
  // statements up to the LBL switch, which becomes: record the
  // resume target and re-enter the loop.
  out += emitSpan(T[topLoopStmt.last].end, T[rsStmt.first].start);
  out += emitRange(rsStmt.first, lblSwitchFirst - 1);
  out += `\n    ctx->entry_kind = ${ENTRY.RESUME};\n    ctx->resume_id = Freturn_id;\n    goto MATCH_LOOP;\n`;
  out += emitRange(lblSwitchLast + 1, fnClose - 1);
  out += '\n}\n';
  return out;
}

function emitDispatch() {
  // Opcode dispatch: case labels grouped by owner function.
  const byOwner = new Map();
  for (const s of segments) {
    if (s.idx === 154) continue;
    const eff = s.effective;
    const owner = eff === SEG93 ? FN93.disp : segGroup[eff].fn;
    if (!byOwner.has(owner)) byOwner.set(owner, []);
    for (const lb of s.labels) byOwner.get(owner).push({ stack: dirStackAt[s.first], text: lb, seg: s.idx });
  }
  let items = [];
  for (const [owner, lbs] of byOwner) {
    for (const lb of lbs) items.push({ stack: lb.stack, text: `    ${lb.text}:\n`, owner });
    // close the run for this owner with its call
    items.at(-1).text += `      return ${owner}(ctx, ${ENTRY.OPCODE}, 0);\n`;
  }
  let out = `static int\nmatch_split_dispatch(${CTX} *ctx)\n{\n  switch (Fop)\n    {\n`;
  out += emitGuarded(items);
  // default: the original default segment body, inline (from
  // just after `default:` to the end of the original switch).
  const dflt = segments[154];
  out += '    default:\n';
  out += emitToOffset(dflt.first + 2, T[switchStmt.body.close].start);
  out += '    }\n}\n\n';
  return out;
}

function emitResume() {
  const items = rmatchSites.map((r) => {
    const owner = r.seg === SEG93 ? FN93.disp : segGroup[r.seg].fn;
    return { stack: [], text: `    case ${r.value}: return ${owner}(ctx, ${ENTRY.RESUME}, ${r.value});\n` };
  });
  return `static int\nmatch_split_resume(${CTX} *ctx, int resume_id)\n{\n  switch (resume_id)\n    {\n${items.map((i) => i.text).join('')}    }\n  ctx->retval = PCRE2_ERROR_INTERNAL;\n  return ${ACT.FINAL};\n}\n\n`;
}

function emitEnterSeg() {
  const items = [...segEntryTargets.entries()].map(([idx, fn]) =>
    ({ stack: [], text: `    case ${idx}: return ${fn}(ctx, ${ENTRY.SEG}, ${idx});\n` }));
  return `static int\nmatch_split_enter_seg(${CTX} *ctx, int seg)\n{\n  switch (seg)\n    {\n${items.map((i) => i.text).join('')}    }\n  return PCRE2_ERROR_INTERNAL;\n}\n\n`;
}

/* ------------------------- assembly ------------------------- */

function buildReplacement() {
  let out = '';
  // Action/entry constants and the fall-into helper macro.
  out += `/* Split dispatch codes (see split-pcre2-match.mjs). */\n`;
  out += `#define MT_ACT_NEXT 1\n#define MT_ACT_RETURN 2\n#define MT_ACT_RECURSE 3\n#define MT_ACT_FINAL 4\n#define MT_ACT_SEG 5\n#define MT_ACT_REPEATTYPE 6\n#define MT_ACT_FALLTHROUGH 7\n`;
  out += `#define MT_ENTRY_OPCODE 0\n#define MT_ENTRY_RESUME 1\n#define MT_ENTRY_SEG 2\n#define MT_ENTRY_REPEATTYPE 3\n`;
  out += `#define MT_FALLINTO(segno) do { ctx->entry_seg = (segno); return MT_ACT_SEG; } while (0)\n\n`;
  // Context struct: match()'s parameters and locals, replaying
  // the declaration region's directive structure so conditional
  // fields stay conditional.
  out += `typedef struct match_split_ctx {\n`;
  for (const p of params) out += `  ${p.typeText} ${p.name};\n`;
  for (const it of declItems) {
    if (it.dir !== undefined) out += `${T[it.dir].text}\n`;
    else out += `  ${it.decl.typeText} ${it.decl.name};\n`;
  }
  for (const h of hoists) out += `  ${h.typeText} ${h.field};\n`;
  out += `  int entry_kind;\n  int entry_seg;\n  int resume_id;\n  int retval;\n} ${CTX};\n\n`;
  // Forward declarations.
  const handlerFns = [...GROUPS.map((g) => g.fn), FN93.disp, FN93.min, FN93.minrep, FN93.max,
    ...['min', 'minrep', 'max'].flatMap((p) => ['prop', 'extuni', 'utf', 'plain'].map((r) => FN93.sub(p, r)))];
  for (const f of handlerFns) out += `static int ${f}(${CTX} *ctx, int entry_kind, int entry_id);\n`;
  out += `static int match_split_dispatch(${CTX} *ctx);\nstatic int match_split_resume(${CTX} *ctx, int resume_id);\nstatic int match_split_enter_seg(${CTX} *ctx, int seg);\n\n`;
  // The core function first: the rename macros it defines (they
  // are preprocessor state, so they cover everything emitted
  // after them) must precede the handler functions.
  out += src.slice(T[fnDef].start, T[fnOpen].start) + '\n';
  out += emitCore();
  // Handler functions in original segment order.
  for (const g of GROUPS) {
    out += emitGroup(g);
    if (g.to === 92) out += emitSeg93();
  }
  out += emitDispatch();
  out += emitResume();
  out += emitEnterSeg();
  // The rename macros end here; nothing after this point in the
  // file may see them.
  out += macroRenamed.map((n) => `#undef ${n}`).join('\n') + '\n';
  out += `#undef MT_FALLINTO\n`;
  return out;
}

const replacement = buildReplacement();

// Splice: [file prefix up to the match() definition, with the
// three macro definitions rewritten] + replacement + [file
// suffix after match()'s closing brace]. The macro rewrites are
// textual substitutions inside the original definitions: the
// macros keep their exact original bodies except that the jump
// (or the one return) becomes an action return to the core loop.
// The expansions happen in handler functions, where `ctx` is the
// handler's context parameter and the renamed variables resolve
// through the core's rename macros.
let prefix = src.slice(0, T[fnDef].start);
const macroPatches = [
  { def: scheckDef, from: 'return PCRE2_ERROR_PARTIAL;',
    to: '{ ctx->retval = PCRE2_ERROR_PARTIAL; return MT_ACT_FINAL; }' },
  { def: rmatchDef, from: 'goto MATCH_RECURSE;', to: 'return MT_ACT_RECURSE;' },
  { def: rreturnDef, from: 'goto RETURN_SWITCH;', to: 'return MT_ACT_RETURN;' },
];
macroPatches.sort((a, b) => b.def - a.def);
for (const p of macroPatches) {
  const span = T[p.def].text;
  if (!span.includes(p.from)) fail(`macro definition does not contain '${p.from}'`);
  const at = prefix.indexOf(span);
  if (at < 0) fail('macro definition not found in prefix');
  prefix = prefix.slice(0, at) + span.replace(p.from, p.to) + prefix.slice(at + span.length);
}
const suffix = src.slice(T[fnClose].end);
const result = prefix + replacement + suffix;
fs.writeFileSync(file, result);
console.log(`split-pcre2-match: rewrote match() in ${file}`);
console.log(`  segments=${segments.length} groups=${GROUPS.length} rmatch=${rmatchSites.length} hoists=${hoists.length}`);
console.log(`  input ${src.length} bytes -> output ${result.length} bytes`);
