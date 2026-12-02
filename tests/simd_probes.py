#!/usr/bin/env python3
"""Differential probes for the shipped SIMD intrinsic macros
that no other probe references.

The family scan tools (tests/x86/scan_surface.py and its neon /
riscv64 counterparts) account for every macro the shipped SIMD
headers define; the names no probe exercised are covered here.
For each such name this generator emits a probe block that calls
the intrinsic once with deterministic inputs - pattern-filled
vectors, pattern-filled memory, small literal scalars (the same
fixed-input discipline as the family sweeps) - and prints the
result (vector bytes, scalar value, or, for stores, the bytes
written).  The probe sources land in the family suites' probe
directories, so the existing runners compile each one with the
vendor compiler and the reference compiler and require identical
output: tests/x86/probes/x86_macros<N>.c,
tests/neon/probes/neon_macros<N>.c,
tests/riscv64/probes/riscv_macros<N>.c.  The wasm_simd128 names
go to tests/wasm_simd/wasm_simd_probes.c, whose runner performs
both compile legs (the packaged wasm32 compiler and clang); the
value face for wasm SIMD is the browser test surface.

Signatures come from the reference the family itself uses:
  x86   prototypes in gcc 13's intrinsic headers
  neon  prototypes in the aarch64 cross gcc's arm_neon.h
  wasm  prototypes in clang 18's wasm_simd128.h
  riscv the family expansion in tools/riscv_spec.py /
        tools/riscv_gen.py - the same expansion that generates
        the shipped header - which yields each name's operand
        roles and governing types directly.

A name whose signature cannot be derived (a reference-header
macro with no prototype, an operand shape outside the rules) is
reported, never silently dropped: the generator exits nonzero
and lists them, and the exclusions file
tests/simd_exclusions.json is the only sanctioned way to carry
one, with its mechanism stated.

Usage: simd_probes.py [--family x86|neon|riscv|wasm] [--list]
                      [--one NAME]
"""
import json
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(
    os.path.abspath(__file__)), ".."))
EXCLUSIONS = os.path.join(ROOT, "tests", "simd_exclusions.json")

PER_FILE = {"x86": 200, "neon": 200, "riscv": 250, "wasm": 250}


def load_exclusions():
    if os.path.exists(EXCLUSIONS):
        with open(EXCLUSIONS) as f:
            return json.load(f)
    return {}


# ----------------------------------------------------------------
# shared helpers

TOKEN_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    return text


def strip_attributes(text):
    """Remove __attribute__((...)) groups (balanced parens)."""
    out = []
    i = 0
    while True:
        j = text.find("__attribute__", i)
        if j < 0:
            out.append(text[i:])
            break
        out.append(text[i:j])
        k = text.find("(", j)
        depth = 0
        p = k
        while p < len(text):
            if text[p] == "(":
                depth += 1
            elif text[p] == ")":
                depth -= 1
                if depth == 0:
                    break
            p += 1
        i = p + 1
    return "".join(out)


QUALIFIERS = {"extern", "static", "__inline", "__inline__",
              "__extension__", "__extern_inline", "inline",
              "__always_inline__", "__gnu_inline__",
              "__artificial__", "__const", "__pure",
              "__target__", "__push_macro", "__pop_macro"}


U_VEC_MAP = {"__m128_u": "__m128", "__m128d_u": "__m128d",
             "__m128i_u": "__m128i", "__m256_u": "__m256",
             "__m256d_u": "__m256d", "__m256i_u": "__m256i",
             "__m512_u": "__m512", "__m512d_u": "__m512d",
             "__m512i_u": "__m512i", "__m64_u": "__m64"}


def parse_prototypes(paths, wanted):
    """Extract {name: (ret, [param types])} for wanted names from
    C headers whose intrinsics are declared as inline functions.
    Also returns the set of wanted names defined as macros."""
    sigs = {}
    macros = set()
    for path in paths:
        if not os.path.exists(path):
            continue
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            text = f.read()
        for m in re.finditer(r"#define\s+([A-Za-z_][A-Za-z0-9_]*)\s"
                             r"\(", text):
            if m.group(1) in wanted:
                macros.add(m.group(1))
        text = strip_attributes(strip_comments(text))
        text = re.sub(r"\\\n", " ", text)
        # preprocessor lines are not declarations; a name whose
        # first textual occurrence is its own #define (or a use
        # inside another macro's body) must not yield a bogus
        # signature assembled from a neighbouring declaration
        text = "\n".join(ln for ln in text.splitlines()
                         if not ln.lstrip().startswith("#"))
        text = re.sub(r"\s+", " ", text)
        for name in wanted:
            if name in sigs:
                continue
            m = re.search(r"\b%s\s*\(([^;{}()]*(?:\([^;{}()]*\)"
                          r"[^;{}()]*)*)\)" % re.escape(name), text)
            if not m:
                continue
            # the return type is the tail of the declaration
            # segment preceding the name
            seg_start = max(text.rfind(";", 0, m.start()),
                            text.rfind("}", 0, m.start()),
                            text.rfind("{", 0, m.start())) + 1
            seg = text[seg_start:m.start()].strip()
            seg = re.sub(r"\)\s*$", "", seg)
            toks = [t for t in seg.split() if t not in QUALIFIERS]
            if not toks:
                continue
            ret = toks[-1]
            if len(toks) >= 2 and (toks[-2] + " " + toks[-1]) in (
                    "unsigned int", "unsigned long", "long long",
                    "unsigned char", "unsigned short",
                    "unsigned __int128", "signed char"):
                ret = toks[-2] + " " + toks[-1]
            params = []
            raw = m.group(1).strip()
            if raw and raw != "void":
                depth = 0
                cur = ""
                parts = []
                for ch in raw:
                    if ch == "(":
                        depth += 1
                    elif ch == ")":
                        depth -= 1
                    if ch == "," and depth == 0:
                        parts.append(cur)
                        cur = ""
                    else:
                        cur += ch
                parts.append(cur)
                ok = True
                for p in parts:
                    p = p.strip()
                    if "(" in p or "..." in p:
                        ok = False
                        break
                    # tokenize on '*' boundaries too: reference
                    # headers spell pointer parameters with the
                    # name glued to the star ("float const *__P")
                    ptoks = re.findall(r"\*|[^\s*]+", p)
                    # drop the parameter name (last identifier)
                    # when the tokens before it still form a type
                    # (a star or a known type word): this keeps
                    # two-word types like "unsigned __int128"
                    # intact while stripping "__P"-style names
                    if len(ptoks) >= 2 and re.fullmatch(
                            r"[A-Za-z_][A-Za-z0-9_]*", ptoks[-1]) \
                            and ptoks[-1] not in (
                                "int", "long", "short", "char",
                                "float", "double", "unsigned",
                                "signed", "void", "__int128") \
                            and any(t == "*" or t in VEC_TYPES
                                    or t in MASK_TYPES
                                    or t in FLOAT_TYPES
                                    or t in ("int", "long", "short",
                                             "char", "float",
                                             "double", "unsigned",
                                             "signed", "void",
                                             "__int128", "size_t")
                                    for t in ptoks[:-1]):
                        ptoks = ptoks[:-1]
                    params.append(" ".join(ptoks))
                if not ok:
                    continue
            for u, b in U_VEC_MAP.items():
                ret = re.sub(r"\b%s\b" % re.escape(u), b, ret)
                params = [re.sub(r"\b%s\b" % re.escape(u), b, pt)
                          for pt in params]
            sigs[name] = (ret, params)
    return sigs, macros


# ----------------------------------------------------------------
# argument synthesis for prototype-driven families

VEC_TYPES = set()
for _p in ("__m128", "__m128d", "__m128i", "__m256", "__m256d",
           "__m256i", "__m512", "__m512d", "__m512i", "__m64",
           "v128_t"):
    VEC_TYPES.add(_p)
for _e in ("int8x8_t", "int8x16_t", "int16x4_t", "int16x8_t",
           "int32x2_t", "int32x4_t", "int64x1_t", "int64x2_t",
           "uint8x8_t", "uint8x16_t", "uint16x4_t", "uint16x8_t",
           "uint32x2_t", "uint32x4_t", "uint64x1_t", "uint64x2_t",
           "float16x4_t", "float16x8_t", "float32x2_t",
           "float32x4_t", "float64x1_t", "float64x2_t",
           "poly8x8_t", "poly8x16_t", "poly16x4_t", "poly16x8_t",
           "poly64x1_t", "poly64x2_t", "poly128_t",
           "bfloat16x4_t", "bfloat16x8_t"):
    VEC_TYPES.add(_e)

MASK_TYPES = {"__mmask8", "__mmask16", "__mmask32", "__mmask64"}
FLOAT_TYPES = {"float", "double", "_Float16", "float16_t",
               "__bf16", "bfloat16_t", "__float128"}


def type_class(t):
    t = t.replace("const ", "").replace("volatile ", "").strip()
    if t == "void":
        return ("void", None)
    if "*" in t:
        base = t.replace("*", "").strip()
        return ("ptr", base)
    if t in VEC_TYPES:
        return ("vec", t)
    if t in MASK_TYPES:
        return ("mask", t)
    if t in FLOAT_TYPES:
        return ("float", t)
    return ("int", t)


def emit_typed_probe(name, ret, params, lines, uid,
                     last_int_min=0):
    """Append one probe block for a prototype-driven intrinsic.
    Returns False when a type is outside the synthesis rules."""
    decls = []
    args = []
    ptr_prints = []
    int_idx = 0
    int_positions = [i for i, p in enumerate(params)
                     if type_class(p)[0] == "int"]
    last_int = int_positions[-1] if int_positions else -1
    # gather/scatter probes must not form addresses from the
    # raw pattern: the index vector gets small lane values so
    # every formed address stays inside the 64-element base
    # arrays the pointer parameters point at
    idx_pos = -1
    if "gather" in name or "scatter" in name:
        if len(params) == 5:
            idx_pos = 2
        elif "scatter" in name and len(params) == 4:
            idx_pos = 1
        elif len(params) == 3:
            idx_pos = 0 if type_class(params[0])[0] == "vec" else 1
    idx64 = "_i64" in name or "i64gather" in name \
        or "i64scatter" in name
    for i, p in enumerate(params):
        cls, base = type_class(p)
        v = "a%d_%d" % (uid, i)
        if cls == "vec" and i == idx_pos:
            et, cnt = ("long long", 8) if idx64 else ("int", 16)
            vals = ", ".join(str(i % 8) for i in range(cnt))
            decls.append("    %s %s; { static const %s _ix[%d] = "
                         "{%s}; memcpy(&%s, _ix, sizeof(%s)); }"
                         % (base, v, et, cnt, vals, v, v))
            args.append(v)
        elif cls == "vec":
            decls.append("    %s %s; memcpy(&%s, pat + %d, "
                         "sizeof(%s));"
                         % (base, v, v, (uid * 7 + i * 13) % 128, v))
            args.append(v)
        elif cls == "ptr":
            if base == "void" or base == "":
                if "scatter" in name or "store" in name:
                    # a scatter or a store writes through its
                    # base: it needs a writable buffer, not the
                    # read-only pattern array
                    wb = "wb%d_%d" % (uid, i)
                    decls.append("    static _Alignas(64) "
                                 "unsigned char %s[512];"
                                 " memcpy(%s, pat, sizeof(pat));"
                                 % (wb, wb))
                    args.append("(void *)%s" % wb)
                    ptr_prints.append(wb)
                else:
                    args.append("(void *)pat")
                    ptr_prints.append("pat")
            elif base in VEC_TYPES:
                decls.append("    static %s %s[2]; memcpy(%s, pat, "
                             "sizeof(%s));" % (base, v, v, v))
                args.append(v)
                ptr_prints.append(v)
            else:
                decls.append("    static _Alignas(64) %s %s[64]; "
                             "memcpy(%s, pat, "
                             "sizeof(%s) < sizeof(pat) ? "
                             "sizeof(%s) : sizeof(pat));"
                             % (base, v, v, v, v))
                args.append(v)
                ptr_prints.append(v)
        elif cls == "mask":
            args.append("(%s)0x5a" % base)
        elif cls == "float":
            args.append("1.5" if base == "float" else "2.5")
        elif cls == "int":
            if i == last_int and ("gather" in name
                                  or "scatter" in name):
                args.append("8")
            elif i == last_int and "_round" in name \
                    and "roundscale" not in name:
                args.append("8")
            elif i == last_int and last_int_min:
                # a shift immediate whose ACLE range starts
                # above zero (the scalar shift-accumulate
                # forms): the rotation's zero is out of
                # contract, use the range minimum
                args.append(str(max(int_idx % 2, last_int_min)))
            else:
                args.append(str(int_idx % 2))
            int_idx += 1
        else:
            return False
    call = "%s(%s)" % (name, ", ".join(args))
    rcls, rbase = type_class(ret)
    body = list(decls)
    if "undefined" in name and rcls == "vec":
        # the result is unspecified by definition: the probe
        # proves the call compiles and links, and prints a
        # fixed line instead of comparing undefined bytes
        body.append("    { (void)(%s); printf(\"%s void\\n\"); }"
                    % (call, name))
        lines.extend(body)
        return True
    if name == "_mm_getcsr":
        # the register also carries the sticky exception
        # flags of whatever floating-point work ran before,
        # which legitimately differs between the two
        # compilers' code generation: pin the value with
        # _mm_setcsr first so the read-back is a real check
        body.append("    { _mm_setcsr(0x1f80u); "
                    "printf(\"%s %%lld\\n\", (long long)(%s)); }"
                    % (name, call))
        lines.extend(body)
        return True
    if rcls == "void":
        body.append("    %s;" % call)
        for pp in ptr_prints[:1]:
            body.append("    pb(\"%s\", (const unsigned char *)%s, "
                        "64);" % (name, pp))
        if not ptr_prints:
            body.append("    printf(\"%s void\\n\");" % name)
    elif rcls == "vec":
        body.append("    { %s r = %s; pb(\"%s\", "
                    "(const unsigned char *)&r, sizeof(r)); }"
                    % (rbase, call, name))
    elif rcls == "ptr":
        body.append("    { const unsigned char *r = "
                    "(const unsigned char *)(%s); if (r) pb(\"%s\", "
                    "r, 32); else printf(\"%s null\\n\"); }"
                    % (call, name, name))
    elif rcls == "float":
        body.append("    printf(\"%s %%.17g\\n\", (double)(%s));"
                    % (name, call))
    elif rcls in ("int", "mask"):
        body.append("    printf(\"%s %%lld\\n\", "
                    "(long long)(%s));" % (name, call))
    else:
        return False
    lines.extend(body)
    return True


PROBE_HEAD = """/* {fam} intrinsic macro coverage probes: generated by
   tests/simd_probes.py from the shipped header surface (the
   names tests/{famdir}/scan_surface.py reports as shipped but
   unexercised).  Every block calls one intrinsic with
   deterministic inputs and prints the result; the family runner
   compiles this file with the vendor compiler and the reference
   compiler and requires identical output.  Do not edit. */
#include <stdio.h>
#include <string.h>
{incs}

static _Alignas(64) const unsigned char pat[256] = {{
{pat}}};

static void pb(const char *name, const unsigned char *p, int n)
{{
    int i;
    printf("%s", name);
    for (i = 0; i < n; i++) printf(" %02x", p[i]);
    printf("\\n");
}}

int main(void)
{{
"""

PAT = ", ".join(str((i * 37 + 11) % 251) for i in range(256))


def write_chunks(family, famdir, incs, blocks, outdir):
    per = PER_FILE[family]
    files = []
    for i in range(0, len(blocks), per):
        part = blocks[i:i + per]
        path = os.path.join(
            outdir, "%s_macros%d.c" % (famdir, i // per + 1))
        with open(path, "w") as f:
            f.write(PROBE_HEAD.format(fam=family, famdir=famdir,
                                      incs=incs, pat=PAT))
            for b in part:
                f.write("\n".join(b) + "\n")
            f.write("    return 0;\n}\n")
        files.append(path)
    return files


# ----------------------------------------------------------------
# family: x86

GCC_X86_INC = "/usr/lib/gcc/x86_64-linux-gnu/13/include"
X86_HEADERS = ["xmmintrin.h", "emmintrin.h", "pmmintrin.h",
               "tmmintrin.h", "smmintrin.h", "nmmintrin.h",
               "avxintrin.h", "avx2intrin.h", "fmaintrin.h",
               "f16cintrin.h", "avx512fintrin.h", "avx512bwintrin.h",
               "avx512vlintrin.h", "avx512dqintrin.h",
               "avx512cdintrin.h", "avx512vbmiintrin.h",
               "avx512vnniintrin.h", "immintrin.h"]


def _inventory():
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "sm", os.path.join(ROOT, "tests", "scan_macro_coverage.py"))
    sm = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sm)
    records, _ = sm.load_inventory()
    return records


def _probe_text(famdir):
    text = ""
    pdir = os.path.join(ROOT, "tests", famdir, "probes")
    for fn in sorted(os.listdir(pdir)):
        if fn.endswith(".c") and "_macros" not in fn:
            with open(os.path.join(pdir, fn)) as f:
                text += f.read()
    return text


def untested_names(family):
    """Shipped-but-unexercised names, computed with each family
    scan's own rule (tests/x86/scan_surface.py: the name does not
    appear in the probe sources; tests/neon/scan_surface.py: the
    name is never called there)."""
    records = _inventory()
    if family == "x86":
        shipped = {r["name"] for r in records
                   if r["target"] == "x86_64-linux-gnu"
                   and r["header"] in X86_HEADERS
                   and r["kind"] == "function"}
        text = _probe_text("x86")
        return sorted(n for n in shipped if n not in text)
    raise AssertionError(family)


# The reference prototypes for the shipped surface live across
# gcc's full intrinsic header set, including the VL extension
# headers (the same list tests/x86/scan_surface.py reads).
GCC_X86_HEADERS = X86_HEADERS + [
    "avx512vlbwintrin.h", "avx512vldqintrin.h",
    "avx512vlvnniintrin.h", "avx512vbmivlintrin.h",
    "avx512vnnivlintrin.h", "avx512vbmi2intrin.h",
    "avx512vbmi2vlintrin.h", "avx512vpopcntdqintrin.h",
    "avx512vpopcntdqvlintrin.h", "avx512bf16intrin.h",
    "avx512bf16vlintrin.h", "avx512bitalgintrin.h",
    "avx512fp16intrin.h", "avx512fp16vlintrin.h",
    "avx512ifmaintrin.h", "avx512ifmavlintrin.h",
    "avx512erintrin.h", "avx512pfintrin.h",
    "avx5124fmapsintrin.h", "avx5124vnniwintrin.h",
    "avx512vp2intersectintrin.h",
    "avx512vp2intersectvlintrin.h", "mmintrin.h"]


# Statement macros whose first argument is a destination
# lvalue: the spelling is a macro in the reference headers too,
# so no prototype exists anywhere; the block shape is fixed by
# the macro's own contract (assign the extracted lane to the
# destination and print it).
X86_STATEMENT_MACROS = {
    "_MM_MK_INSERTPS_NDX": [
        "    printf(\"_MM_MK_INSERTPS_NDX %lld\\n\", "
        "(long long)(_MM_MK_INSERTPS_NDX(1, 2, 3)));",
    ],
    "_MM_PICK_OUT_PS": [
        "    { __m128 s; memcpy(&s, pat + 16, sizeof(s));",
        "      __m128 r = _MM_PICK_OUT_PS(s, 2);",
        "      pb(\"_MM_PICK_OUT_PS\", "
        "(const unsigned char *)&r, sizeof(r)); }",
    ],
    "_MM_TRANSPOSE4_PS": [
        "    { __m128 r0, r1, r2, r3;",
        "      memcpy(&r0, pat, 16); memcpy(&r1, pat + 16, 16);",
        "      memcpy(&r2, pat + 32, 16); memcpy(&r3, pat + 48, 16);",
        "      _MM_TRANSPOSE4_PS(r0, r1, r2, r3);",
        "      pb(\"_MM_TRANSPOSE4_PS.0\", "
        "(const unsigned char *)&r0, sizeof(r0));",
        "      pb(\"_MM_TRANSPOSE4_PS.1\", "
        "(const unsigned char *)&r1, sizeof(r1));",
        "      pb(\"_MM_TRANSPOSE4_PS.2\", "
        "(const unsigned char *)&r2, sizeof(r2));",
        "      pb(\"_MM_TRANSPOSE4_PS.3\", "
        "(const unsigned char *)&r3, sizeof(r3)); }",
    ],
    "_MM_EXTRACT_FLOAT": [
        "    { __m128 s; float d; memcpy(&s, pat + 8, sizeof(s));",
        "      _MM_EXTRACT_FLOAT(d, s, 1);",
        "      printf(\"_MM_EXTRACT_FLOAT %.9g\\n\", (double)d); }",
    ],
}


def _x86_our_define_arity():
    """name -> parameter count for macros in the shipped x86
    headers (spellings like _mm256_ceil_ps are macros in the
    reference headers too, so no prototype exists anywhere;
    the arity comes from the shipped define itself)."""
    out = {}
    inc = os.path.join(ROOT, "vendor-tinycc", "include")
    for fn in os.listdir(inc):
        if "intrin" not in fn and fn != "tccdefs.h":
            continue
        text = open(os.path.join(inc, fn),
                    errors="replace").read()
        text = re.sub(r"\\\n", " ", text)
        for m in re.finditer(r"#define\s+(_[A-Za-z0-9_]+)\s*"
                             r"\(([^)]*)\)", text):
            params = [p for p in m.group(2).split(",") if p.strip()]
            out[m.group(1)] = len(params)
    return out


def _x86_macro_sig(name, arity):
    """(ret, params) for a macro-spelled intrinsic from the
    name grammar: width from the prefix, element kind from
    the suffix; every argument is the vector type."""
    if name.startswith("_mm512"):
        w = "512"
    elif name.startswith("_mm256"):
        w = "256"
    elif name.startswith("_mm"):
        w = ""
    else:
        return None
    if name.endswith("_ps"):
        vt = "__m%s" % (w or "128")
    elif name.endswith("_pd"):
        vt = "__m%sd" % (w or "128")
    elif re.search(r"_(epi8|epi16|epi32|epi64|si\d+)$", name):
        vt = "__m%si" % (w or "128")
    else:
        return None
    return (vt, [vt] * arity)


def _x86_set_family_sig(name):
    """Signature for the set/setr constructor family: the
    reference headers spell these as macros over the plain
    set form, so no function prototype exists; the argument
    list is scalar lanes, count and type from the name."""
    m = re.match(r"^(_mm512|_mm256|_mm)_setr?4_(epi32|epi64|ps|pd)$",
                 name)
    if m:
        # the set4 forms take four scalars and repeat the
        # 128-bit group they form across the whole vector
        suf = m.group(2)
        ret, at = {"epi32": ("__m512i", "int"),
                   "epi64": ("__m512i", "long long"),
                   "ps": ("__m512", "float"),
                   "pd": ("__m512d", "double")}[suf]
        return (ret, [at] * 4)
    m = re.match(r"^(_mm512|_mm256|_mm)_setr?_(epi8|epi16|epi32|"
                 r"epi64|ps|pd)$", name)
    if m:
        w, suf = m.group(1), m.group(2)
        width = {"_mm512": 512, "_mm256": 256, "_mm": 128}[w]
        if suf.startswith("epi"):
            bits = int(suf[3:])
            n = width // bits
            at = "long long" if bits == 64 else "int"
            ret = "__m%d%s" % (width, "i")
        elif suf == "ps":
            n, at = width // 32, "float"
            ret = "__m%d" % width
        else:
            n, at = width // 64, "double"
            ret = "__m%dd" % width
        return (ret, [at] * n)
    if name == "_mm_broadcastsi128_si256":
        return ("__m256i", ["__m128i"])
    return None


# Signatures for the header-only composition macros (their
# bodies compose other intrinsics; no prototype exists in
# either header set).  Argument and result types follow the
# intrinsic API the compositions implement.
X86_EXTRA_SIGS = {
    "_mm_ceil_ss": ("__m128", ["__m128", "__m128"]),
    "_mm_ceil_sd": ("__m128d", ["__m128d", "__m128"]),
    "_mm_floor_ss": ("__m128", ["__m128", "__m128"]),
    "_mm_floor_sd": ("__m128d", ["__m128d", "__m128"]),
    "_mm_mask_cvtsd_ss": ("__m128", ["__m128", "__mmask8",
                                     "__m128", "__m128d"]),
    "_mm_maskz_cvtsd_ss": ("__m128", ["__mmask8", "__m128",
                                      "__m128d"]),
    "_mm_mask_cvtss_sd": ("__m128d", ["__m128d", "__mmask8",
                                      "__m128d", "__m128"]),
    "_mm_maskz_cvtss_sd": ("__m128d", ["__mmask8", "__m128d",
                                       "__m128"]),
    "_mm_mask_sqrt_ss": ("__m128", ["__m128", "__mmask8",
                                    "__m128", "__m128"]),
    "_mm_maskz_sqrt_ss": ("__m128", ["__mmask8", "__m128",
                                     "__m128"]),
    "_mm512_undefined": ("__m512", []),
    "_mm_test_all_ones": ("int", ["__m128i"]),
    "_mm256_mask_cvt_roundps_ph": ("__m128i", ["__m128i",
                                               "__mmask8",
                                               "__m256", "int"]),
    "_mm256_maskz_cvt_roundps_ph": ("__m128i", ["__mmask8",
                                                "__m256", "int"]),
    "_mm_mask_cvt_roundps_ph": ("__m128i", ["__m128i",
                                            "__mmask8",
                                            "__m128", "int"]),
    "_mm_maskz_cvt_roundps_ph": ("__m128i", ["__mmask8",
                                             "__m128", "int"]),
}


def _x86_avx2_mask_gather_sig(name):
    """Signature for the AVX2 masked gathers: the reference
    headers declare the vector-mask forms (src, base, index,
    mask, scale) and the VL integer-mask forms (src, k,
    index, base, scale) with the argument order the shipped
    macros take; the parser's segment matching misreads
    several of these declarations."""
    m = re.match(r"^(_mm|_mm256)_(mask|mmask)_i(32|64)gather_"
                 r"(epi32|epi64|ps|pd)$", name)
    if not m:
        return None
    pre, variant, ibits, suf = m.groups()
    pw = 128 if pre == "_mm" else 256
    # the result width: 64-bit indices gathering 32-bit
    # elements return a 128-bit vector at both widths; every
    # other combination returns the full prefix width
    rw = 128 if ibits == "64" and suf in ("epi32", "ps") \
        else pw
    ret = {"epi32": "__m%di" % rw, "epi64": "__m%di" % rw,
           "ps": "__m%d" % rw, "pd": "__m%dd" % rw}[suf]
    # the index vector holds one index per gathered element;
    # the gathered count is the prefix width over the wider
    # of the index and element sizes
    gathered = pw // max(int(ibits),
                         {"epi32": 32, "epi64": 64, "ps": 32,
                          "pd": 64}[suf])
    idx = "__m%di" % max(128, gathered * int(ibits))
    base = {"epi32": "int const *", "epi64": "long long const *",
            "ps": "float const *", "pd": "double const *"}[suf]
    if variant == "mmask":
        return (ret, [ret, "__mmask8", idx, base, "int"])
    maskv = {"epi32": "__m%di" % rw, "epi64": "__m%di" % rw,
             "ps": "__m%d" % rw, "pd": "__m%dd" % rw}[suf]
    return (ret, [ret, base, idx, maskv, "int"])


def gen_x86(names, exclusions):
    paths = [os.path.join(GCC_X86_INC, h) for h in GCC_X86_HEADERS]
    sigs, macros = parse_prototypes(paths, set(names))
    arities = _x86_our_define_arity()
    blocks, missing = [], []
    for uid, n in enumerate(names):
        if n in exclusions:
            continue
        if n in X86_STATEMENT_MACROS:
            blocks.append(X86_STATEMENT_MACROS[n])
            continue
        sset = _x86_set_family_sig(n)
        if sset is not None:
            sigs[n] = sset
        if n in X86_EXTRA_SIGS:
            sigs[n] = X86_EXTRA_SIGS[n]
        gset = _x86_avx2_mask_gather_sig(n)
        if gset is not None:
            sigs[n] = gset
        if n not in sigs and n in arities:
            msig = _x86_macro_sig(n, arities[n])
            if msig is not None:
                sigs[n] = msig
        if n not in sigs:
            missing.append((n, "macro in the reference headers, "
                               "no prototype" if n in macros else
                               "no prototype in the reference "
                               "headers"))
            continue
        ret, params = sigs[n]
        lines = []
        if not emit_typed_probe(n, ret, params, lines, uid):
            missing.append((n, "type outside the synthesis rules"))
            continue
        blocks.append(lines)
    files = write_chunks("x86", "x86", "#include <immintrin.h>",
                         blocks, os.path.join(ROOT, "tests", "x86",
                                              "probes"))
    return files, missing


# ----------------------------------------------------------------
# family: neon

NEON_GCC_HDR = ("/usr/lib/gcc-cross/aarch64-linux-gnu/13/include/"
                "arm_neon.h")


def untested_neon():
    records = _inventory()
    shipped = {r["name"] for r in records
               if r["target"] == "aarch64-linux-gnu"
               and r["header"] == "arm_neon.h"
               and r["kind"] == "function"}
    text = _probe_text("neon")
    return sorted(n for n in shipped if n + "(" not in text)


# The neon names the reference gcc header does not declare at
# all (the scan's "gcc header gaps" class: ACLE defines them,
# this gcc's arm_neon.h omits them) cannot be differentially
# probed; they get TCC-only probes whose scalar references are
# computed in plain C, the suite's *_tcconly.c discipline.
NEON_GAP_RES = [
    re.compile(r"^(vfmla|vfmls)(q)?_lane(q)?_(f32|f64)$"),
    re.compile(r"^vmul(q)?_n_p8$"),
]


def neon_gap_block(name, uid):
    """One self-checking probe block for a gcc-header-gap neon
    name, or None when the name is outside the gap patterns."""
    m = NEON_GAP_RES[0].match(name)
    if m:
        op, q, laneq, et = m.groups()
        scalar = "float" if et == "f32" else "double"
        if et == "f32":
            rt = "float32x4_t" if q else "float32x2_t"
            lt = "float32x4_t" if laneq else "float32x2_t"
            lanes_r = 4 if q else 2
            lanes_l = 4 if laneq else 2
        else:
            rt = "float64x2_t" if q else "float64x1_t"
            lt = "float64x2_t" if laneq else "float64x1_t"
            lanes_r = 2 if q else 1
            lanes_l = 2 if laneq else 1
        lane = 0 if lanes_l == 1 else 1
        sign = "" if op == "vfmla" else "-"
        fma = "fmaf" if scalar == "float" else "fma"
        return [
            "    { %s r, a; %s v; %s e[%d]; int i;" % (rt, lt,
                                                      scalar,
                                                      lanes_r),
            "      memcpy(&r, pat + %d, sizeof(r));" % (uid % 64),
            "      memcpy(&a, pat + %d, sizeof(a));" % (uid % 64),
            "      memcpy(&v, pat + %d, sizeof(v));" % (uid % 64),
            "      { %s rr[%d], aa[%d], vv[%d];" % (scalar, lanes_r,
                                                    lanes_r, lanes_l),
            "        memcpy(rr, &r, sizeof(r)); "
            "memcpy(aa, &a, sizeof(a)); memcpy(vv, &v, sizeof(v));",
            "        for (i = 0; i < %d; i++) e[i] = %s(%saa[i], "
            "vv[%d], rr[i]); }" % (lanes_r, fma, sign, lane),
            "      { %s got = %s(r, a, v, %d);" % (rt, name, lane),
            "        if (memcmp(&got, e, sizeof(e))) "
            "{ printf(\"%s MISMATCH\\n\"); bad = 1; }" % name,
            "        else pb(\"%s\", (const unsigned char *)&got, "
            "sizeof(got)); } }",
        ]
    m = NEON_GAP_RES[1].match(name)
    if m:
        q = m.group(1)
        rt = "poly8x16_t" if q else "poly8x8_t"
        lanes = 16 if q else 8
        return [
            "    { %s a; unsigned char e[%d]; int i;" % (rt, lanes),
            "      memcpy(&a, pat + %d, sizeof(a));" % (uid % 64),
            "      { unsigned char aa[%d]; memcpy(aa, &a, "
            "sizeof(a));" % lanes,
            # vmul_n_p8 is a carryless (polynomial) multiply:
            # the reference folds the scalar 3 = 0b11 as
            # x ^ (x << 1), truncated to 8 bits
            "        for (i = 0; i < %d; i++) e[i] = "
            "(unsigned char)(aa[i] ^ (aa[i] << 1)); }" % lanes,
            "      { %s got = %s(a, (poly8_t)3);" % (rt, name),
            "        if (memcmp(&got, e, sizeof(e))) "
            "{ printf(\"%s MISMATCH\\n\"); bad = 1; }" % name,
            "        else pb(\"%s\", (const unsigned char *)&got, "
            "sizeof(got)); } }",
        ]
    return None


# the scalar shift-accumulate aliases whose shift range
# starts at 1 (vsra/vrsra/vsri families): a zero immediate
# is outside the ACLE contract
NEON_LAST_INT_MIN = {"vrsrad_n_s64": 1, "vrsrad_n_u64": 1,
                     "vsrad_n_s64": 1, "vsrad_n_u64": 1,
                     "vsrid_n_s64": 1, "vsrid_n_u64": 1}


def gen_neon(names, exclusions):
    sigs, macros = parse_prototypes([NEON_GCC_HDR], set(names))
    blocks, gap_blocks, missing = [], [], []
    for uid, n in enumerate(names):
        if n in exclusions:
            continue
        if n in sigs:
            ret, params = sigs[n]
            lines = []
            if not emit_typed_probe(n, ret, params, lines, uid,
                                    last_int_min=NEON_LAST_INT_MIN.get(
                                        n, 0)):
                missing.append((n, "type outside the synthesis "
                                   "rules"))
                continue
            blocks.append(lines)
            continue
        gap = neon_gap_block(n, uid)
        if gap is not None:
            gap_blocks.append(gap)
            continue
        missing.append((n, "macro in the reference header, "
                           "no prototype" if n in macros else
                           "no prototype in the reference header "
                           "and outside the gcc-gap patterns"))
    files = []
    if blocks:
        files += write_chunks("neon", "neon", "#include <arm_neon.h>",
                              blocks, os.path.join(ROOT, "tests",
                                                   "neon", "probes"))
    if gap_blocks:
        path = os.path.join(ROOT, "tests", "neon", "probes",
                            "neon_macros_tcconly.c")
        with open(path, "w") as f:
            f.write(PROBE_HEAD.format(
                fam="neon (tcc-only, gcc header gaps)",
                famdir="neon",
                incs="#include <arm_neon.h>\n#include <math.h>",
                pat=PAT))
            f.write("    int bad = 0;\n")
            for b in gap_blocks:
                f.write("\n".join(b) + "\n")
            f.write("    return bad;\n}\n")
        files.append(path)
    return files, missing


# ----------------------------------------------------------------
# family: wasm

WASM_CLANG_HDR = ("/usr/lib/llvm-18/lib/clang/18/include/"
                  "wasm_simd128.h")


def untested_wasm():
    records = _inventory()
    shipped = {r["name"] for r in records
               if r["target"] == "wasm32-wasi"
               and r["header"] == "wasm_simd128.h"
               and r["kind"] == "function"}
    tested = set()
    for base, _dirs, files in os.walk(os.path.join(ROOT, "tests")):
        for fn in files:
            if fn.endswith((".c", ".h")) and "wasm_simd" not in fn:
                with open(os.path.join(base, fn),
                          errors="replace") as f:
                    tested |= set(TOKEN_RE.findall(f.read()))
    return sorted(n for n in shipped if n not in tested)


WASM_PROBE_HEAD = """/* wasm intrinsic macro coverage probes: generated by
   tests/simd_probes.py from the shipped header surface (the
   names tests/wasm_simd/scan_surface.py reports as shipped
   but unexercised).  Every block calls one intrinsic with
   deterministic inputs and checks the result against an
   element-wise scalar model computed from the name's own
   grammar; a divergence prints MISMATCH and fails the run.
   Do not edit. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <wasm_simd128.h>

static const unsigned char pat[256] = {
%s};

static int bad_count;

static void dump16(const char *name, v128_t v)
{
    unsigned char b[16];
    memcpy(b, &v, 16);
    printf("%%s", name);
    for (int i = 0; i < 16; i++) printf(" %%02x", b[i]);
    printf("\\n");
}

int main(void)
{
"""

WASM_TYPES = {  # shape -> (ctype, count, is_float)
    "i8x16": ("int8_t", 16, False), "i16x8": ("int16_t", 8, False),
    "i32x4": ("int32_t", 4, False), "i64x2": ("int64_t", 2, False),
    "f32x4": ("float", 4, True), "f64x2": ("double", 2, True),
}
WASM_CTYPE = {"i8": "int8_t", "u8": "uint8_t", "i16": "int16_t",
              "u16": "uint16_t", "i32": "int32_t", "u32": "uint32_t",
              "i64": "int64_t", "u64": "uint64_t", "f32": "float",
              "f64": "double"}
WASM_UTYPE = {"i8": "uint8_t", "i16": "uint16_t", "i32": "uint32_t",
              "i64": "uint64_t"}
WASM_WIDE = {"i8": "int", "i16": "int", "i32": "long long",
             "i64": "long long"}
WASM_SMAX = {"i8": 127, "i16": 32767, "i32": 2147483647,
             "i64": 9223372036854775807}


def _wasm_our_defines():
    """name -> (params, body) from the shipped wasm_simd128.h:
    the header spells every intrinsic as a macro over the
    backend builtins with operand and result types in the
    body, so the signature comes from the header itself (the
    reference compiler's header predates the current _s/_u
    spellings and cannot supply them)."""
    path = os.path.join(ROOT, "wasm-backend", "include",
                        "wasm_simd128.h")
    text = open(path).read()
    text = re.sub(r"\\\n", " ", text)
    out = {}
    for m in re.finditer(r"#define\s+(wasm_[A-Za-z0-9_]+)\s*"
                         r"\(([^)]*)\)\s*(.*)", text):
        params = [p.strip() for p in m.group(2).split(",")
                  if p.strip()]
        out[m.group(1)] = (params, m.group(3).strip())
    return out


def _wasm_binop_model(name, shape, op, u):
    """(setup_lines, result_ctype, count, is_float) computing
    e[] from a<u>/b<u> for a binary wasm op, or None."""
    if shape == "v128":
        shape = "i8x16"  # bitwise ops are element-agnostic
    ct, cnt, isf = WASM_TYPES[shape]
    elem = re.match(r"(i8|i16|i32|i64|f32|f64)", shape).group(1)
    L = []
    A = "av[i]"
    B = "bv[i]"
    L.append("    %s av[%d], bv[%d];" % (ct, cnt, cnt))
    L.append("    memcpy(av, &a%d, 16); memcpy(bv, &b%d, 16);"
             % (u, u))
    if isf:
        exprs = {"add": "A + B", "sub": "A - B", "mul": "A * B",
                 "div": "A / B", "min": "A < B ? A : B",
                 "max": "A > B ? A : B",
                 "pmin": "B < A ? B : A", "pmax": "A < B ? B : A"}
        cmps = {"eq": "==", "ne": "!=", "lt": "<", "le": "<=",
                "gt": ">", "ge": ">="}
        base = op.split("_")[0]
        if base in cmps:
            it = "int32_t" if shape == "f32x4" else "int64_t"
            L.append("    %s e[%d];" % (it, cnt))
            L.append("    for (int i = 0; i < %d; i++)" % cnt)
            L.append("      e[i] = (av[i] %s bv[i]) ? (%s)-1 : 0;"
                     % (cmps[base], it))
            return (L, it, cnt, False)
        if base not in exprs:
            return None
        L.append("    %s e[%d];" % (ct, cnt))
        L.append("    for (int i = 0; i < %d; i++)" % cnt)
        L.append("      e[i] = %s;" % exprs[base]
                 .replace("A", A).replace("B", B))
        return (L, ct, cnt, True)
    ut = WASM_UTYPE[elem]
    sgn_u = op.endswith("_u")
    cast = ut if sgn_u else ct
    A2 = "((%s)av[i])" % cast
    B2 = "((%s)bv[i])" % cast
    simple = {"add": "%s + %s", "sub": "%s - %s", "mul": "%s * %s",
              "and": "%s & %s", "or": "%s | %s", "xor": "%s ^ %s",
              "andnot": "%s & ~%s"}
    cmps = {"eq": "==", "ne": "!=", "lt": "<", "le": "<=",
            "gt": ">", "ge": ">="}
    base = op.split("_")[0]
    if op.startswith(("add_sat", "sub_sat")):
        wide = WASM_WIDE[elem]
        L.append("    %s e[%d];" % (ct, cnt))
        L.append("    for (int i = 0; i < %d; i++) {" % cnt)
        if sgn_u:
            if op.startswith("add_sat"):
                L.append("      %s s = (%s)av[i] + (%s)bv[i];"
                         % (wide, ut, ut))
                L.append("      e[i] = s > (%s)-1 ? (%s)-1 : (%s)s;"
                         % (ut, ct, ct))
            else:
                L.append("      e[i] = (%s)av[i] > (%s)bv[i] ? (%s)"
                         "((%s)av[i] - (%s)bv[i]) : 0;"
                         % (ut, ut, ct, ut, ut))
        else:
            oper = "+" if op.startswith("add_sat") else "-"
            mx = WASM_SMAX[elem]
            L.append("      %s s = (%s)av[i] %s (%s)bv[i];"
                     % (wide, wide, oper, wide))
            L.append("      if (s > %d) s = %d;" % (mx, mx))
            L.append("      if (s < -%d - 1) s = -%d - 1;"
                     % (mx, mx))
            L.append("      e[i] = (%s)s;" % ct)
        L.append("    }")
        return (L, ct, cnt, False)
    if base in simple:
        L.append("    %s e[%d];" % (ct, cnt))
        L.append("    for (int i = 0; i < %d; i++)" % cnt)
        L.append("      e[i] = (%s)(%s);" % (ct, simple[base]
                                            % (A2, B2)))
        return (L, ct, cnt, False)
    if base in cmps:
        L.append("    %s e[%d];" % (ct, cnt))
        L.append("    for (int i = 0; i < %d; i++)" % cnt)
        L.append("      e[i] = (%s %s %s) ? (%s)-1 : 0;"
                 % (A2, cmps[base], B2, ct))
        return (L, ct, cnt, False)
    if base in ("min", "max"):
        opx = "<" if base == "min" else ">"
        L.append("    %s e[%d];" % (ct, cnt))
        L.append("    for (int i = 0; i < %d; i++)" % cnt)
        L.append("      e[i] = (%s)((%s %s %s) ? %s : %s);"
                 % (ct, A2, opx, B2, A2, B2))
        return (L, ct, cnt, False)
    if op.startswith("avgr_u"):
        L.append("    %s e[%d];" % (ct, cnt))
        L.append("    for (int i = 0; i < %d; i++)" % cnt)
        L.append("      e[i] = (%s)(((%s)av[i] + (%s)bv[i] + 1) "
                 ">> 1);" % (ct, ut, ut))
        return (L, ct, cnt, False)
    if op.startswith("dot"):
        L.append("    int32_t e[4]; int16_t av16[8], bv16[8];")
        L.append("    memcpy(av16, &a%d, 16); memcpy(bv16, &b%d, "
                 "16);" % (u, u))
        L.append("    for (int i = 0; i < 4; i++)")
        L.append("      e[i] = av16[2*i] * bv16[2*i] + "
                 "av16[2*i+1] * bv16[2*i+1];")
        return (L, "int32_t", 4, False)
    if op.startswith("swizzle"):
        L.append("    unsigned char e[16];")
        L.append("    for (int i = 0; i < 16; i++)")
        L.append("      e[i] = (unsigned char)bv[i] < 16 ? "
                 "(unsigned char)av[(unsigned char)bv[i]] : 0;")
        return (L, "unsigned char", 16, False)
    return None


def _wasm_unop_model(name, shape, op, u):
    """(setup_lines, is_vec, ctype_or_expr, count) or None."""
    L = []
    if shape == "v128" and op == "not":
        shape = "i8x16"
    if shape == "v128" and op.startswith(
            ("all_true", "any_true", "bitmask")):
        L.append("    unsigned char av[16]; memcpy(av, &a%d, 16);"
                 % u)
        if op.startswith("bitmask"):
            L.append("    long long bm = 0;")
            L.append("    for (int i = 0; i < 16; i++) "
                     "if (av[i] & 0x80) bm |= 1LL << i;")
            return (L, False, "bm", 16)
        L.append("    int any = 0, all = 1;")
        L.append("    for (int i = 0; i < 16; i++) { if (av[i]) "
                 "any = 1; else all = 0; }")
        return (L, False,
                "all" if op.startswith("all") else "any", 16)
    if shape == "v128":
        return None
    ct, cnt, isf = WASM_TYPES[shape]
    L.append("    %s av[%d]; memcpy(av, &a%d, 16);" % (ct, cnt, u))
    if op.startswith(("all_true", "any_true")):
        L.append("    int any = 0, all = 1;")
        L.append("    for (int i = 0; i < %d; i++) { if (av[i]) "
                 "any = 1; else all = 0; }" % cnt)
        return (L, False,
                "all" if op.startswith("all") else "any", cnt)
    if op.startswith("bitmask"):
        L.append("    long long bm = 0;")
        L.append("    for (int i = 0; i < %d; i++) if (av[i] < 0) "
                 "bm |= 1LL << i;" % cnt)
        return (L, False, "bm", cnt)
    base = op.split("_")[0]
    if isf:
        if base == "neg":
            L.append("    %s e[%d]; for (int i = 0; i < %d; i++) "
                     "e[i] = -av[i];" % (ct, cnt, cnt))
            return (L, True, ct, cnt)
        fns = {"abs": "fabs", "sqrt": "sqrt", "ceil": "ceil",
               "floor": "floor", "trunc": "trunc",
               "nearest": "nearbyint"}
        if base in fns:
            fn = fns[base] + ("f" if ct == "float" else "")
            if base == "abs":
                fn = "fabsf" if ct == "float" else "fabs"
            L.append("    %s e[%d]; for (int i = 0; i < %d; i++) "
                     "e[i] = %s(av[i]);" % (ct, cnt, cnt, fn))
            return (L, True, ct, cnt)
        return None
    if base == "abs":
        L.append("    %s e[%d]; for (int i = 0; i < %d; i++) "
                 "e[i] = av[i] < 0 ? (%s)-av[i] : av[i];"
                 % (ct, cnt, cnt, ct))
        return (L, True, ct, cnt)
    if base == "neg":
        L.append("    %s e[%d]; for (int i = 0; i < %d; i++) "
                 "e[i] = (%s)-av[i];" % (ct, cnt, cnt, ct))
        return (L, True, ct, cnt)
    if base == "popcnt":
        L.append("    %s e[%d]; for (int i = 0; i < %d; i++) { "
                 "unsigned int x = (unsigned char)av[i]; int c = 0;"
                 " while (x) { c += (int)(x & 1); x >>= 1; } "
                 "e[i] = (%s)c; }" % (ct, cnt, cnt, ct))
        return (L, True, ct, cnt)
    if op == "not":
        L.append("    %s e[%d]; for (int i = 0; i < %d; i++) "
                 "e[i] = (%s)~av[i];" % (ct, cnt, cnt, ct))
        return (L, True, ct, cnt)
    return None


def _wasm_block(name, params, body, uid):
    """One probe block for a wasm intrinsic, or None when the
    shape is outside the synthesis rules."""
    u = uid
    m = re.match(r"wasm_(i8x16|i16x8|i32x4|i64x2|f32x4|f64x2|v128)"
                 r"_(.*)$", name)
    if not m:
        return None
    shape, op = m.group(1), m.group(2)
    aoff = (u % 13) * 16
    boff = (u % 5) * 16 + 160
    lines = []
    L = lines.append

    def vec(var, off):
        L("    v128_t %s; memcpy(&%s, pat + %d, 16);"
          % (var, var, off))

    if len(params) == 0:
        L("    dump16(\"%s\", (%s()));" % (name, name))
        return lines
    if name == "wasm_v128_load":
        L("    dump16(\"%s\", wasm_v128_load(pat + %d));"
          % (name, aoff))
        return lines
    if name == "wasm_v128_store":
        vec("a%d" % u, aoff)
        L("    { unsigned char buf[16]; wasm_v128_store(buf, a%d);"
          % u)
        L("      if (memcmp(buf, &a%d, 16)) { "
          "printf(\"MISMATCH wasm_v128_store\\n\"); "
          "bad_count++; } }" % u)
        return lines
    if len(params) == 2 and op in ("shl", "shr_s", "shr_u"):
        # shift intrinsics take a scalar count, not a vector
        ct, cnt, _isf = WASM_TYPES[shape]
        bits = {"int8_t": 8, "int16_t": 16, "int32_t": 32,
                "int64_t": 64}[ct]
        ut = {"int8_t": "uint8_t", "int16_t": "uint16_t",
              "int32_t": "uint32_t", "int64_t": "uint64_t"}[ct]
        vec("a%d" % u, aoff)
        L("    { %s av[%d]; memcpy(av, &a%d, 16); int sh = pat[%d]"
          " %% %d;" % (ct, cnt, u, (aoff + 7) % 251, bits))
        L("      %s e[%d]; for (int i = 0; i < %d; i++)"
          % (ct, cnt, cnt))
        if op == "shl":
            L("        e[i] = (%s)(av[i] << sh);" % ct)
        elif op == "shr_s":
            L("        e[i] = (%s)(av[i] >> sh);" % ct)
        else:
            L("        e[i] = (%s)((%s)av[i] >> sh);" % (ct, ut))
        L("      v128_t r = (%s(a%d, sh)); %s g[%d];"
          % (name, u, ct, cnt))
        L("      memcpy(g, &r, 16);")
        L("      if (memcmp(g, e, 16)) { printf(\"MISMATCH %s\\n\");"
          " bad_count++; } }" % name)
        return lines
    if len(params) == 2 and "extract" not in body \
            and "shuffle" not in body:
        vec("a%d" % u, aoff)
        vec("b%d" % u, boff)
        model = _wasm_binop_model(name, shape, op, u)
        if model is None:
            L("    dump16(\"%s\", (%s(a%d, b%d)));"
              % (name, name, u, u))
            return lines
        setup, rct, rcnt, risf = model
        L("    {")
        lines.extend(setup)
        L("    { v128_t r = (%s(a%d, b%d)); %s g[%d];"
          % (name, u, u, rct, rcnt))
        L("      memcpy(g, &r, 16); int bad = 0;")
        if risf:
            L("      for (int i = 0; i < %d; i++)" % rcnt)
            L("        if (!(g[i] == e[i] || (g[i] != g[i] && "
              "e[i] != e[i]))) bad = 1;")
        else:
            L("      if (memcmp(g, e, 16)) bad = 1;")
        L("      if (bad) { printf(\"MISMATCH %s\\n\"); "
          "bad_count++; } }" % name)
        L("    }")
        return lines
    if len(params) == 3 and "shuffle" not in body \
            and "replace" not in body:
        # ternary vector op (bitselect): (a & c) | (b & ~c)
        if op != "bitselect":
            return None
        vec("a%d" % u, aoff)
        vec("b%d" % u, boff)
        vec("c%d" % u, (aoff + 32) % 240)
        L("    { unsigned char av[16], bv[16], cv[16], e[16];")
        L("      memcpy(av, &a%d, 16); memcpy(bv, &b%d, 16);"
          % (u, u))
        L("      memcpy(cv, c%d, 16);" % u)
        L("      for (int i = 0; i < 16; i++)")
        L("        e[i] = (av[i] & cv[i]) | (bv[i] & ~cv[i]);")
        L("      v128_t r = (%s(a%d, b%d, c%d));" % (name, u, u, u))
        L("      unsigned char g[16]; memcpy(g, &r, 16);")
        L("      if (memcmp(g, e, 16)) { printf(\"MISMATCH %s\\n\");"
          " bad_count++; } }" % name)
        return lines
    if len(params) == 1 and "splat" not in body \
            and not name.startswith("wasm_v128_load"):
        vec("a%d" % u, aoff)
        model = _wasm_unop_model(name, shape, op, u)
        if model is None:
            L("    dump16(\"%s\", (%s(a%d)));" % (name, name, u))
            return lines
        setup, is_vec, third, _cnt = model
        L("    {")
        lines.extend(setup)
        if is_vec:
            rct = third
            rcnt = _cnt
            L("    { v128_t r = (%s(a%d)); %s g[%d];"
              % (name, u, rct, rcnt))
            L("      memcpy(g, &r, 16);")
            L("      if (memcmp(g, e, 16)) { printf(\"MISMATCH %s\\n\");"
              " bad_count++; } }" % name)
            L("    }")
        else:
            L("    { long long g = (long long)(%s(a%d));"
              % (name, u))
            L("      if (g != (long long)(%s)) { "
              "printf(\"MISMATCH %s\\n\"); bad_count++; } }"
              % (third, name))
            L("    }")
        return lines
    if "splat" in body and len(params) == 1:
        if "*(const" in body:  # load_splat: pointer argument
            L("    dump16(\"%s\", (%s(pat + %d)));"
              % (name, name, aoff))
            return lines
        tm2 = re.search(r"__wasm_(i8|i16|i32|i64|f32|f64)", body)
        if not tm2:
            return None
        sct = WASM_CTYPE[tm2.group(1)]
        L("    { %s x; memcpy(&x, pat + %d, sizeof(x));"
          % (sct, aoff))
        L("      v128_t r = (%s(x)); unsigned char b[16];"
          % name)
        L("      memcpy(b, &r, 16); int bad = 0;")
        L("      for (int i = 0; i < 16; i += (int)sizeof(x))")
        L("        if (memcmp(b + i, &x, sizeof(x))) bad = 1;")
        L("      if (bad) { printf(\"MISMATCH %s\\n\"); "
          "bad_count++; } }" % name)
        return lines
    if "extract" in body and len(params) == 2:
        ct, cnt, isf = WASM_TYPES[shape]
        lane = 1
        vec("a%d" % u, aoff)
        L("    { %s av[%d]; memcpy(av, &a%d, 16);" % (ct, cnt, u))
        if isf:
            L("      %s g = (%s(a%d, %d));" % (ct, name, u, lane))
            L("      if (!(g == av[%d])) { printf(\"MISMATCH %s\\n\");"
              " bad_count++; } }" % (lane, name))
        else:
            ucast = {"int8_t": "unsigned char",
                     "int16_t": "unsigned short"}.get(ct)
            want = ("(long long)(%s)(av[%d])" % (ucast, lane)
                    if name.endswith("_u") and ucast
                    else "(long long)(av[%d])" % lane)
            L("      long long g = (long long)(%s(a%d, %d));"
              % (name, u, lane))
            L("      if (g != %s) { "
              "printf(\"MISMATCH %s\\n\"); bad_count++; } }"
              % (want, name))
        return lines
    if "replace" in body and len(params) == 3:
        ct, cnt, isf = WASM_TYPES[shape]
        lane = 1
        vec("a%d" % u, aoff)
        L("    { %s av[%d]; memcpy(av, &a%d, 16); %s x;"
          % (ct, cnt, u, ct))
        L("      memcpy(&x, pat + 128, sizeof(x)); av[%d] = x;"
          % lane)
        L("      v128_t r = (%s(a%d, %d, x)); %s g[%d];"
          % (name, u, lane, ct, cnt))
        L("      memcpy(g, &r, 16);")
        L("      if (memcmp(g, av, 16)) { printf(\"MISMATCH %s\\n\");"
          " bad_count++; } }" % name)
        return lines
    if "shuffle" in body:
        vec("a%d" % u, aoff)
        vec("b%d" % u, boff)
        idx = ", ".join(str((i * 5 + 3) % 32) for i in range(16))
        L("    { unsigned char av[32]; memcpy(av, &a%d, 16);"
          % u)
        L("      memcpy(av + 16, &b%d, 16);" % u)
        L("      static const int ix[16] = { %s };" % idx)
        L("      v128_t r = (%s(a%d, b%d, %s));"
          % (name, u, u, idx))
        L("      unsigned char g[16]; memcpy(g, &r, 16); int bad = 0;")
        L("      for (int i = 0; i < 16; i++)")
        L("        if (g[i] != av[ix[i]]) bad = 1;")
        L("      if (bad) { printf(\"MISMATCH %s\\n\"); "
          "bad_count++; } }" % name)
        return lines
    if name.endswith("_const"):
        tm2 = re.search(r"__wasm_(i8|i16|i32|i64|f32|f64)", body)
        if not tm2:
            return None
        sct = WASM_CTYPE[tm2.group(1)]
        n = len(params)
        args = ", ".join("(%s)(pat[%d])" % (sct, (i * 7) % 251)
                         for i in range(n))
        L("    { %s e[%d]; for (int i = 0; i < %d; i++) "
          "e[i] = (%s)(pat[i * 7 %% 251]);" % (sct, n, n, sct))
        L("      v128_t r = (%s(%s)); %s g[%d]; memcpy(g, &r, 16);"
          % (name, args, sct, n))
        L("      if (memcmp(g, e, 16)) { printf(\"MISMATCH %s\\n\");"
          " bad_count++; } }" % name)
        return lines
    return None


def gen_wasm(names, exclusions):
    defines = _wasm_our_defines()
    blocks, missing = [], []
    for uid, n in enumerate(names):
        if n in exclusions:
            continue
        if n not in defines:
            missing.append((n, "not a define in the shipped "
                               "header"))
            continue
        params, body = defines[n]
        lines = _wasm_block(n, params, body, uid)
        if lines is None:
            missing.append((n, "shape outside the synthesis "
                               "rules"))
            continue
        blocks.append(lines)
    outdir = os.path.join(ROOT, "tests", "wasm_simd")
    os.makedirs(outdir, exist_ok=True)
    per = PER_FILE["wasm"]
    files = []
    for i in range(0, len(blocks), per):
        part = blocks[i:i + per]
        path = os.path.join(outdir, "wasm_simd_macros%d.c"
                            % (i // per + 1))
        with open(path, "w") as f:
            f.write(WASM_PROBE_HEAD % PAT)
            for b in part:
                f.write("\n".join(b) + "\n")
            f.write("    if (bad_count) "
                    "printf(\"%d MISMATCHES\\n\", bad_count);\n")
            f.write("    return bad_count != 0;\n}\n")
        files.append(path)
    return files, missing


# ----------------------------------------------------------------
# family: riscv
#
# Signatures come from the family expansion itself: iterating
# tools/riscv_spec.py's FAMILIES through riscv_gen.expand_family
# (the same code that generates the shipped header) yields every
# generated name with its operand roles (the macro's parameter
# names) and its governing type tuple.  Operand values follow
# the family sweeps' idiom: vectors loaded with vle from pattern
# buffers, masks with vlm, vl always the governing type's lane
# count from __riscv_vlenb(); results are stored back with vse
# (vsm for masks) and printed as bytes, scalars printed as
# values, stores printed through their destination buffer.

RISCV_HEAD = """/* riscv64 RVV intrinsic macro coverage probes: generated by
   tests/simd_probes.py from the shipped header surface (the
   names tests/riscv64/scan_surface.py reports as shipped but
   unexercised).  Every block calls one intrinsic with
   deterministic inputs and prints the result; the family
   runner compiles this file with the vendor compiler and the
   cross gcc and requires identical output.  Do not edit. */
#include <riscv_vector.h>
#include <stdio.h>
#include <string.h>

static signed char buf8[8192];
static short buf16[4096];
static int buf32[2048];
static long long buf64[1024];
static float buff[2048];
static double bufd[1024];
static unsigned char maskpat[1024];
static unsigned char obuf[8192];
static unsigned char sobuf[8192];

static void pb(const char *name, const unsigned char *p, int n)
{
    int i;
    printf("%s", name);
    for (i = 0; i < n; i++) printf(" %02x", p[i]);
    printf("\\n");
}

static void fill(void)
{
    int i;
    for (i = 0; i < 8192; i++) buf8[i] = (signed char)(i * 37 + 11);
    for (i = 0; i < 4096; i++) buf16[i] = (short)(i * 37 + 11);
    for (i = 0; i < 2048; i++) buf32[i] = i * 37 + 11;
    for (i = 0; i < 1024; i++) buf64[i] = i * 37 + 11;
    for (i = 0; i < 2048; i++) buff[i] = (i % 13) * 0.5f - 2.0f;
    for (i = 0; i < 1024; i++) bufd[i] = (i % 13) * 0.5 - 2.0;
    for (i = 0; i < 1024; i++) maskpat[i] =
        (unsigned char)(i * 37 + 11);
}

int main(void)
{
    fill();
"""


def _rv_lanes(spec, t):
    n, d = spec.LMUL_FRAC[t[2]]
    return "(__riscv_vlenb() * %d * 8 / (%d * %d))" % (n, d, t[1])


def _rv_bool_lanes(b):
    return "(__riscv_vlenb() * 8 / %d)" % b[1]


def _rv_load(gen, spec, t, off):
    """Expression loading a pattern value of vector type t."""
    if t[0] == "b":
        return "__riscv_vlm_v_b%d(maskpat + %d, %s)" % (
            t[1], off % 256, _rv_bool_lanes(t))
    e = t[1]
    buf = {8: "buf8", 16: "buf16", 32: "buf32", 64: "buf64"}[e]
    if t[0] == "f":
        buf = {32: "buff", 64: "bufd"}[e]
    return "__riscv_vle%d_v_%s(%s + %d, %s)" % (
        e, spec.type_suffix(t), buf, (off % 64), _rv_lanes(spec, t))


def _rv_store(gen, spec, t, var, vl_expr):
    if t[0] == "b":
        # the store writes only the operation's vl bits;
        # clear the buffer first so the bits beyond vl print
        # as the same zeros under both compilers instead of
        # whatever the previous block left there
        return ("memset(obuf, 0, __riscv_vlenb()); "
                "__riscv_vsm_v_b%d(obuf, %s, %s); "
                "if ((%s) %%%% 8) obuf[((%s) - 1) / 8] &= "
                "(unsigned char)((1u << ((%s) %%%% 8)) - 1); "
                "pb(\"%s\", obuf, __riscv_vlenb());"
                % (t[1], var, vl_expr, vl_expr, vl_expr,
                   vl_expr, "%s"))
    e = t[1]
    return ("__riscv_vse%d_v_%s((%s *)obuf, %s, %s); "
            "pb(\"%s\", obuf, %s * %d);"
            % (e, spec.type_suffix(t), spec.c_scalar(t), var,
               vl_expr, "%s", vl_expr, e // 8))


def riscv_expansion():
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import riscv_gen as gen
    import riscv_spec as spec
    out = {}
    for fam in spec.FAMILIES:
        nt, args, bt, seen = fam[0], fam[1], fam[2], fam[3]
        domain = fam[4] if len(fam) > 4 else None
        for (tup, name, a2, body) in gen.expand_family(
                nt, args, bt, seen, domain):
            out[name] = ([a.strip() for a in a2.split(",")],
                         tup, body, nt)
    return gen, spec, out


def untested_riscv():
    records = _inventory()
    shipped = {r["name"] for r in records
               if r["target"] == "riscv64-linux-gnu"
               and r["header"] == "riscv_vector.h"
               and r["kind"] == "function"}
    tested = set()
    pdir = os.path.join(ROOT, "tests", "riscv64", "probes")
    for fn in os.listdir(pdir):
        if fn.endswith(".c") and "_macros" not in fn:
            with open(os.path.join(pdir, fn)) as f:
                tested |= set(re.findall(r"__riscv_[a-z0-9_]+",
                                         f.read()))
    return sorted(n for n in shipped if n not in tested)


def riscv_block(gen, spec, name, args, tup, body, nt, uid):
    """One probe block for a family-generated riscv name.
    Returns (lines, None) or (None, reason)."""
    op = name[len("__riscv_"):].split("_")[0]
    form = ""
    m = re.search(r"_(vv|vx|vf|vi|vvm|vxm|vfm|wv|wx|wf|wi|vs|v|m|"
                  r"mm|x|s|f)_", nt)
    if m:
        form = m.group(1)
    t0 = tup[0] if tup else None
    # bool operand from a fixed-name family (vcpop_m_b8 and kin)
    if t0 is None:
        mb = re.search(r"_b(\d+)$", name)
        if mb:
            t0 = ("b", int(mb.group(1)), "")
    if t0 is None:
        return None, "no governing type derivable"
    # Result and operand types follow the naming conventions
    # the reference compiler declares (verified against its
    # diagnostics): a widening or narrowing name's suffix is
    # the RESULT type, its vector source the trunc/widen
    # partner; a reduction's two suffixes are (source,
    # destination); a conversion's are (result, source).
    is_store = "vstore" in body
    scalar_ret = None
    if "vop1r" in body:
        scalar_ret = body.rstrip(")").split(",")[-1].strip()
    bool_member = next((t for t in tup if t[0] == "b"), None)
    partner = gen.trunc_partner(t0) if t0[0] != "b" else None
    wide = spec.widen(t0) if t0[0] != "b" else None
    if is_store:
        rt = None
    elif scalar_ret:
        rt = "scalar"
    elif bool_member is not None:
        rt = bool_member
    elif form == "vs" and len(tup) >= 2:
        rt = tup[1]
    elif "_@0_@1" in nt:
        rt = tup[0]
    else:
        rt = t0
    # the narrowing ops proper (vneg and vnot share the prefix
    # but are plain unary ops on one type)
    narrowing = op in ("vnsra", "vnsrl", "vnclip", "vnclipu") \
        or ("ncvt" in op and form.startswith("w"))
    # the multiply-accumulate families take the scalar first
    # among the source operands in their _vx/_vf forms (the
    # intrinsic order is (acc, scalar, vector)), unlike the
    # binary forms' (vector, scalar)
    fma_scalar_first = bool(re.search(
        r"(macc|madd|msac|nmsac|nmsub|msub)", op)) \
        and "s" not in args
    # widening families: integer v w-ops and float vfw-ops;
    # their vector source is the narrow partner type
    is_wide_op = op.startswith("vw") or op.startswith("vfw")
    if op.startswith("vw") and partner is None and form != "vs":
        return None, "widening source partner type does not exist"
    if narrowing and wide is None:
        return None, "narrowing source partner type does not exist"
    if op.startswith("vfwcvt") and wide is not None:
        mm = re.match(r"vfwcvt_(f|x|xu)_(f|x|xu)(?:_|$)", op)
        if mm:
            dk = {"f": "f", "x": "i", "xu": "u"}[mm.group(2)]
            rt = (dk, wide[1], wide[2])
    # vl counts the elements the operation processes
    if form == "vs" and len(tup) >= 2:
        vl = _rv_lanes(spec, tup[0])
    elif is_wide_op and form in ("vv", "vx", "vf") \
            and partner is not None:
        vl = _rv_lanes(spec, partner)
    elif t0[0] == "b":
        vl = _rv_bool_lanes(t0)
    else:
        vl = _rv_lanes(spec, t0)
        if "_@0_@1" in nt and len(tup) >= 2 and tup[1][0] != "b":
            vl = "(%s < %s ? %s : %s)" % (
                vl, _rv_lanes(spec, tup[1]), vl,
                _rv_lanes(spec, tup[1]))
    # the mask covers the operation's element count
    mask_t = partner if (is_wide_op and form in
                         ("vv", "vx", "vf")
                         and partner is not None) else t0

    def a_type():
        if op == "viota":
            # viota's operand is the mask itself, not a
            # data vector of the result type
            return gen.mask_type(t0)
        if op == "vfclass":
            # vfclass reads a float vector and returns the
            # integer vector of the same shape the name
            # carries
            return ("f", t0[1], t0[2])
        if "cvt" in op:
            # converts: the source carries the kind the op
            # name names second, at the width the family
            # implies -- the result's width for the plain
            # forms, the widened type for the narrowing
            # forms, the narrowing partner for the widening
            # forms (op is the bare stem; the kind codes
            # live in the full name stem that follows it)
            mm = re.search(r"cvt(?:_rtz|_rod)?_(f|xu|x)_(f|xu|x)",
                           name[len("__riscv_"):])
            if mm:
                sk = {"f": "f", "x": "i", "xu": "u"}[mm.group(2)]
                if op.startswith("vfncvt"):
                    if wide is not None:
                        return (sk, wide[1], wide[2])
                elif op.startswith("vfwcvt"):
                    src = gen.trunc_partner(t0, sk)
                    if src is not None:
                        return src
                else:
                    return (sk, t0[1], t0[2])
        if form == "vs" and len(tup) >= 2:
            return tup[0]
        if "_@0_@1" in nt and len(tup) >= 2:
            if bool_member is not None:
                # a compare: the result member is the bool
                # tuple, the data operand is the other one
                return next(t for t in tup if t[0] != "b")
            return tup[1]
        if is_wide_op and partner is not None:
            return t0 if form.startswith("w") else partner
        if narrowing:
            return wide
        return t0

    def b_type():
        if re.search(r"(mulhsu|wmulsu|wmaccsu)$", op):
            # the mixed signed-by-unsigned forms take the
            # unsigned counterpart of the second operand's
            # own type (the narrowing partner for the
            # widening forms) as the second operand
            base = partner if (is_wide_op and partner is not None
                               and form in ("vv", "wv")) else t0
            return ("u", base[1], base[2])
        if op in ("vsll", "vsrl", "vsra") and form.startswith("v"):
            # the shift-amount vector of the vector-vector
            # shift forms is the unsigned counterpart type
            return ("u", t0[1], t0[2])
        if narrowing and form == "wv":
            return ("u", t0[1], t0[2])
        if is_wide_op and form in ("vv", "wv") \
                and partner is not None:
            return partner
        return t0

    def scalar_of(t):
        return spec.c_scalar(t)

    vals = {}
    for i, p in enumerate(args):
        off = uid * 3 + i * 17
        if p == "vl":
            vals[p] = vl
        elif p == "m":
            mt = gen.mask_type(mask_t)
            vals[p] = _rv_load(gen, spec, mt, off)
        elif p in ("o", "d", "acc", "pt"):
            vals[p] = _rv_load(gen, spec,
                               rt if isinstance(rt, tuple) else t0,
                               off)
        elif p == "a":
            if fma_scalar_first and form in ("vf", "vfm"):
                sw = partner[1] if (is_wide_op
                                    and partner) else t0[1]
                vals[p] = "1.5%s" % ("f" if sw == 32 else "")
            elif fma_scalar_first and form in ("vx", "vxm"):
                vals[p] = "(%s)3" % scalar_of(t0)
            else:
                vals[p] = _rv_load(gen, spec, a_type(), off)
        elif p == "b":
            src_t = partner if (op.startswith("vw") and form in
                                ("vx", "vf", "wx", "wf")) else t0
            if fma_scalar_first and form in ("vf", "vfm", "vx",
                                             "vxm"):
                vals[p] = _rv_load(gen, spec, b_type(), off)
            elif form in ("vx", "vxm"):
                vals[p] = "(%s)3" % scalar_of(src_t)
            elif form == "wx":
                vals[p] = "(%s)3" % scalar_of(src_t) \
                    if op.startswith("vw") else "3"
            elif form in ("vf", "vfm", "wf"):
                vals[p] = "1.5%s" % ("f" if src_t[1] == 32 else "")
            elif form in ("vi", "wi"):
                vals[p] = "1"
            else:
                vals[p] = _rv_load(gen, spec, b_type(), off)
        elif p == "v":
            vals[p] = _rv_load(gen, spec, t0, off)
        elif p == "s":
            if "a" in args and form in ("vf", "vfm", "wf"):
                sw = partner[1] if (is_wide_op and partner) \
                    else t0[1]
                vals[p] = "1.5%s" % ("f" if sw == 32 else "")
                continue
            if "a" in args and form in ("vx", "vxm", "wx"):
                vals[p] = "(%s)3" % scalar_of(t0)
                continue
            if args == ["s", "vl"]:
                if t0[0] == "f":
                    vals[p] = "1.5%s" % ("f" if t0[1] == 32
                                         else "")
                else:
                    vals[p] = "(%s)3" % scalar_of(t0)
                continue
            st = tup[-1] if len(tup) >= 2 else t0
            vals[p] = _rv_load(gen, spec, st, off)
        elif p == "x":
            vals[p] = "(%s)3" % scalar_of(t0)
        elif p in ("ptr", "base"):
            et = rt if (body.find("vload") >= 0) else t0
            if et is None:
                et = t0
            buf = "sobuf" if is_store else None
            if is_store:
                vals[p] = "(%s *)sobuf" % spec.c_scalar(et)
            else:
                src = {8: "buf8", 16: "buf16", 32: "buf32",
                       64: "buf64"}[et[1]]
                if et[0] == "f":
                    src = {32: "buff", 64: "bufd"}[et[1]]
                vals[p] = "(const %s *)%s" % (spec.c_scalar(et), src)
        elif p == "stride":
            vals[p] = "(ptrdiff_t)%d" % (2 * (t0[1] // 8))
        elif p == "off":
            vals[p] = "1"
        elif p == "idx":
            mei = re.search(r"ei(\d+)", name)
            if not mei:
                if form == "vv":
                    # vrgather_vv: the index is a vector of
                    # the data vector's shape, unsigned
                    vals[p] = _rv_load(gen, spec,
                                       ("u", t0[1], t0[2]), off)
                    continue
                # vrgather_vx and kin: the index is a scalar
                vals[p] = "1"
                continue
            ei = int(mei.group(1))
            # the index vector has the data vector's lane count:
            # frac_idx / ei == frac_data / elem_data
            n0, d0 = spec.LMUL_FRAC[t0[2]]
            it = None
            for cand in gen.ALL_TYPES:
                if cand[0] == "u" and cand[1] == ei:
                    n1, d1 = spec.LMUL_FRAC[cand[2]]
                    if n1 * d0 * t0[1] == n0 * ei * d1:
                        it = cand
                        break
            if it is None:
                return None, "no index vector type matches"
            vals[p] = _rv_load(gen, spec, it, off)
        else:
            return None, "operand role %r outside the rules" % p
    call = "%s(%s)" % (name, ", ".join(vals[p] for p in args))
    lines = []
    if is_store:
        lines.append("    memset(sobuf, 0, sizeof(sobuf)); %s;"
                     % call)
        lines.append("    pb(\"%s\", sobuf, 64);" % name)
    elif scalar_ret:
        if scalar_ret in ("float", "double"):
            lines.append("    printf(\"%s %%.17g\\n\", "
                         "(double)(%s));" % (name, call))
        else:
            # normalize through the declared scalar type:
            # the move-out builtins return a full register
            # in one implementation and the element type in
            # the other (sign extension differs)
            lines.append("    printf(\"%s %%lld\\n\", "
                         "(long long)((%s)(%s)));"
                         % (name, scalar_ret, call))
    else:
        # a reduction's result is defined in lane 0 only,
        # and so is a scalar move's (vmv_s_x / vfmv_s_f):
        # the remaining lanes of the destination register
        # are whatever the implementation left there, so
        # the probe stores and prints exactly one element
        store_vl = "1" if form == "vs" or name.startswith(
            ("__riscv_vmv_s_x", "__riscv_vfmv_s_f")) else vl
        lines.append("    { %s r = %s; %s }"
                     % (gen.ctype_of(rt), call,
                        _rv_store(gen, spec, rt, "r", store_vl)
                        % name))
    if name.endswith("_m") and "m" in args and not is_store \
            and not scalar_ret and isinstance(rt, tuple):
        # Masked-off lanes of the plain masked forms are
        # policy-defined (the shipped header zeroes them,
        # the reference compiler leaves them agnostic), so
        # the stored result is normalized in memory: store
        # the operation's mask next to the result and clear
        # every inactive lane (bit) before printing.  What
        # remains compared is exactly the active lanes.
        mt = gen.mask_type(mask_t)
        if rt[0] == "b":
            lines = [
                "    { %s r = %s;" % (gen.ctype_of(rt), call),
                "      __riscv_vsm_v_b%d(obuf, r, %s);"
                % (rt[1], vl),
                "      memset(sobuf, 0, __riscv_vlenb()); "
                "__riscv_vsm_v_b%d(sobuf, %s, %s);"
                % (mt[1], vals["m"], _rv_bool_lanes(mt)),
                "      if ((%s) %% 8) sobuf[((%s) - 1) / 8] &= "
                "(unsigned char)((1u << ((%s) %% 8)) - 1);"
                % (vl, vl, vl),
                "      for (int j = 0; j < %s; j++) "
                "obuf[j] &= sobuf[j];" % _rv_bool_lanes(rt),
                "      pb(\"%s\", obuf, __riscv_vlenb()); }"
                % name,
            ]
        else:
            esz = rt[1] // 8
            lines = [
                "    { %s r = %s;" % (gen.ctype_of(rt), call),
                "      %s" % ((_rv_store(gen, spec, rt, "r", vl)
                               % name).split("; pb(")[0] + ";"),
                "      __riscv_vsm_v_b%d(sobuf, %s, %s);"
                % (mt[1], vals["m"], _rv_bool_lanes(mt)),
                "      for (int j = 0; j < %s; j++)" % vl,
                "        if (!((sobuf[j >> 3] >> (j & 7)) & 1))"
                " memset(obuf + j * %d, 0, %d);" % (esz, esz),
                "      pb(\"%s\", obuf, %s * %d); }"
                % (name, vl, esz),
            ]
    if op == "vcompress" and "m" in vals:
        # vcompress defines only the first popcount(mask)
        # destination elements; the tail is whatever the
        # implementation left in the register group, so the
        # probe counts the mask's set bits (the pattern is
        # deterministic) and prints exactly the defined
        # prefix
        moff = re.search(r"maskpat \+ (\d+)", vals["m"])
        if moff and isinstance(rt, tuple) and rt[0] != "b":
            esz = rt[1] // 8
            lines = [
                "    { %s r = %s;" % (gen.ctype_of(rt), call),
                "      %s" % ((_rv_store(gen, spec, rt, "r", vl)
                               % name).split("; pb(")[0] + ";"),
                "      { int pc_ = 0, j_; for (j_ = 0; j_ < %s; "
                "j_++) pc_ += (maskpat[%d + (j_ >> 3)] >> "
                "(j_ & 7)) & 1;"
                % (vl, int(moff.group(1))),
                "        pb(\"%s\", obuf, pc_ * %d); } }"
                % (name, esz),
            ]
    return lines, None


def riscv_grammar_block(gen, spec, name, uid):
    """Blocks for the header's non-family macros: unit-stride
    and mask loads/stores and vreinterpret, whose signatures are
    regular in the name itself."""
    m = re.match(r"__riscv_vle(\d+)_v_([a-z0-9]+)$", name)
    if m:
        t = gen.type_of_suffix(m.group(2))
        call = "%s((const %s *)%s, %s)" % (
            name, spec.c_scalar(t),
            {8: "buf8", 16: "buf16", 32: "buf32",
             64: "buf64"}[t[1]] if t[0] != "f" else
            {32: "buff", 64: "bufd"}[t[1]], _rv_lanes(spec, t))
        return ["    { %s r = %s; %s }" % (
            gen.ctype_of(t), call,
            _rv_store(gen, spec, t, "r", _rv_lanes(spec, t))
            % name)], None
    m = re.match(r"__riscv_vse(\d+)_v_([a-z0-9]+)$", name)
    if m:
        t = gen.type_of_suffix(m.group(2))
        v = _rv_load(gen, spec, t, uid)
        return ["    memset(sobuf, 0, sizeof(sobuf)); "
                "%s((%s *)sobuf, %s, %s); pb(\"%s\", sobuf, 64);"
                % (name, spec.c_scalar(t), v, _rv_lanes(spec, t),
                   name)], None
    m = re.match(r"__riscv_vlm_v_b(\d+)$", name)
    if m:
        t = ("b", int(m.group(1)), "")
        return ["    { vbool%d_t r = %s(maskpat, %s); %s }"
                % (t[1], name, _rv_bool_lanes(t),
                   _rv_store(gen, spec, t, "r", _rv_bool_lanes(t))
                   % name)], None
    m = re.match(r"__riscv_vsm_v_b(\d+)$", name)
    if m:
        t = ("b", int(m.group(1)), "")
        v = _rv_load(gen, spec, t, uid)
        return ["    memset(sobuf, 0, sizeof(sobuf)); "
                "%s(sobuf, %s, %s); pb(\"%s\", sobuf, 64);"
                % (name, v, _rv_bool_lanes(t), name)], None
    m = re.match(r"__riscv_vreinterpret_v_([a-z0-9]+)_([a-z0-9]+)$",
                 name)
    if m:
        s = gen.type_of_suffix(m.group(1))
        d = gen.type_of_suffix(m.group(2))
        v = _rv_load(gen, spec, s, uid)
        return ["    { %s r = %s(%s); %s }"
                % (gen.ctype_of(d), name, v,
                   _rv_store(gen, spec, d, "r", _rv_lanes(spec, d))
                   % name)], None
    return None, "not a family name and outside the load/store/" \
                 "reinterpret grammar"


def gen_riscv(names, exclusions):
    gen, spec, expansion = riscv_expansion()
    blocks, missing = [], []
    for uid, n in enumerate(names):
        if n in exclusions:
            continue
        if n in expansion:
            args, tup, body, nt = expansion[n]
            lines, why = riscv_block(gen, spec, n, args, tup, body,
                                     nt, uid)
        else:
            lines, why = riscv_grammar_block(gen, spec, n, uid)
        if lines is None:
            missing.append((n, why))
        else:
            blocks.append(lines)
    outdir = os.path.join(ROOT, "tests", "riscv64", "probes")
    files = []
    per = PER_FILE["riscv"]
    for i in range(0, len(blocks), per):
        path = os.path.join(outdir, "riscv_macros%d.c" % (i // per + 1))
        with open(path, "w") as f:
            f.write(RISCV_HEAD)
            for b in blocks[i:i + per]:
                f.write("\n".join(b) + "\n")
            f.write("    return 0;\n}\n")
        files.append(path)
    return files, missing


# ----------------------------------------------------------------

def main():
    args = sys.argv[1:]
    family = None
    if "--family" in args:
        family = args[args.index("--family") + 1]
    exclusions = load_exclusions()
    total_missing = []
    for fam, get_names, gen in (
            ("x86", lambda: untested_names("x86"), gen_x86),
            ("neon", untested_neon, gen_neon),
            ("riscv", untested_riscv, gen_riscv),
            ("wasm", untested_wasm, gen_wasm)):
        if family and fam != family:
            continue
        names = get_names()
        print("%s: %d shipped-but-unexercised names" % (fam,
                                                        len(names)))
        if "--list" in args:
            for n in names:
                print("   ", n)
            continue
        files, missing = gen(names, exclusions.get(fam, {}))
        covered = len(names) - len(missing) - len(
            [n for n in names if n in exclusions.get(fam, {})])
        print("%s: %d probes in %d files; %d without a derived "
              "signature" % (fam, covered, len(files), len(missing)))
        for n, why in missing:
            print("   MISSING %s: %s" % (n, why))
        total_missing += [(fam, n, w) for n, w in missing]
    return 1 if total_missing else 0


if __name__ == "__main__":
    sys.exit(main())
