#!/usr/bin/env python3
"""Apply the wasm32 target patches to a *copy* of the tinycc tree.

Each patch is an exact string replacement with an occurrence-count
assertion: if upstream drifts and a pattern no longer matches, the
build stops here instead of silently producing a wrong tree.
Usage: apply-patches.py <copied-tree-dir>
"""
import sys, pathlib

root = pathlib.Path(sys.argv[1])

PATCHES = [
    # 1. tcc.h: host-default target fallback must not fire when
    #    TCC_TARGET_WASM32 is given on the command line (tcc.h:163-165).
    ("tcc.h",
     "#if !defined(TCC_TARGET_I386) && !defined(TCC_TARGET_ARM) && \\\n"
     "    !defined(TCC_TARGET_ARM64) && !defined(TCC_TARGET_C67) && \\\n"
     "    !defined(TCC_TARGET_X86_64) && !defined(TCC_TARGET_RISCV64)",
     "#if !defined(TCC_TARGET_I386) && !defined(TCC_TARGET_ARM) && \\\n"
     "    !defined(TCC_TARGET_ARM64) && !defined(TCC_TARGET_C67) && \\\n"
     "    !defined(TCC_TARGET_X86_64) && !defined(TCC_TARGET_RISCV64) && \\\n"
     "    !defined(TCC_TARGET_WASM32)",
     1),
    # 2. tcc.h: TARGET_DEFS_ONLY include chain (tcc.h:386-390).
    ("tcc.h",
     "#elif defined(TCC_TARGET_RISCV64)\n"
     "# include \"riscv64-gen.c\"\n"
     "# include \"riscv64-link.c\"\n"
     "# include \"riscv64-asm.c\"",
     "#elif defined(TCC_TARGET_RISCV64)\n"
     "# include \"riscv64-gen.c\"\n"
     "# include \"riscv64-link.c\"\n"
     "# include \"riscv64-asm.c\"\n"
     "#elif defined(TCC_TARGET_WASM32)\n"
     "# include \"wasm-gen.c\"\n"
     "# include \"wasm-link.c\"",
     1),
    # 3. tcc.h: wasm backend declarations, inserted before the
    #    tcccoff.c section (mirrors the riscv64-gen.c section at
    #    tcc.h:1729-1737).
    ("tcc.h",
     "/* ------------ tcccoff.c ------------ */",
     "/* ------------ wasm-gen.c ------------ */\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "ST_FUNC void gen_va_start(void);\n"
     "ST_FUNC void gen_va_arg(CType *t);\n"
     "ST_FUNC void gen_clear_cache(void);\n"
     "ST_FUNC int wasm_output_file(TCCState *s1, const char *filename);\n"
     "ST_FUNC void wasm_registry_state_deleted(TCCState *s1);\n"
     "ST_FUNC void wasm_registry_begin_file(TCCState *s1);\n"
     "ST_FUNC void gen_opv(int op);\n"
     "ST_FUNC void gen_vec_gv(void);\n"
     "ST_FUNC void gen_vec_home(void);\n"
     "ST_FUNC void gen_vec_ret(void);\n"
     "ST_FUNC void gen_vec_neg(void);\n"
     "ST_FUNC void gen_vec_not(void);\n"
     "ST_FUNC void gen_vec_op1(int opc, CType *restype);\n"
     "ST_FUNC void gen_vec_op2(int opc, CType *restype);\n"
     "ST_FUNC void gen_vec_splat(int opc, CType *restype);\n"
     "ST_FUNC void gen_vec_extract(int opc, int lane, CType *restype);\n"
     "ST_FUNC void gen_vec_replace(int opc, int lane);\n"
     "ST_FUNC void gen_vec_shuffle(const int *lanes);\n"
     "#endif\n"
     "\n"
     "/* ------------ tcccoff.c ------------ */",
     1),
    # 10. tcctok.h: wasm vector builtin tokens (wasm builds only,
    #     same conditional-DEF pattern as __builtin_va_start).
    ("tcctok.h",
     "#elif defined TCC_TARGET_RISCV64\n"
     "     DEF(TOK_builtin_va_start, \"__builtin_va_start\")\n"
     "#endif",
     "#elif defined TCC_TARGET_RISCV64\n"
     "     DEF(TOK_builtin_va_start, \"__builtin_va_start\")\n"
     "#elif defined TCC_TARGET_WASM32\n"
     "     DEF(TOK_wasm_vop1, \"__builtin_wasm_vop1\")\n"
     "     DEF(TOK_wasm_vop2, \"__builtin_wasm_vop2\")\n"
     "     DEF(TOK_wasm_splat, \"__builtin_wasm_splat\")\n"
     "     DEF(TOK_wasm_extract, \"__builtin_wasm_extract\")\n"
     "     DEF(TOK_wasm_replace, \"__builtin_wasm_replace\")\n"
     "     DEF(TOK_wasm_shuffle, \"__builtin_wasm_shuffle\")\n"
     "#endif",
     1),
    # 14. tccgen.c: R_RET / R2_RET know about vector values.
    ("tccgen.c",
     "static int R_RET(int t)\n"
     "{\n"
     "#if defined TCC_TARGET_ARM64 || defined TCC_TARGET_X86_64\n"
     "    /* a vector returns in the first FP/SIMD register whatever its\n"
     "       element type (the AAPCS64 FP/SIMD class on arm64, the SSE\n"
     "       class on x86-64) */\n"
     "    if (t & VT_VECTOR)\n"
     "        return REG_FRET;\n"
     "#endif\n"
     "    if (!is_float(t))",
     "static int R_RET(int t)\n"
     "{\n"
     "#if defined TCC_TARGET_ARM64 || defined TCC_TARGET_X86_64\n"
     "    /* a vector returns in the first FP/SIMD register whatever its\n"
     "       element type (the AAPCS64 FP/SIMD class on arm64, the SSE\n"
     "       class on x86-64) */\n"
     "    if (t & VT_VECTOR)\n"
     "        return REG_FRET;\n"
     "#endif\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "    if (t & VT_VECTOR)\n"
     "        return WREG_VEC; /* vector values return in vector slot 0 */\n"
     "#endif\n"
     "    if (!is_float(t))",
     1),
    ("tccgen.c",
     "static int R2_RET(int t)\n"
     "{\n"
     "    t &= VT_BTYPE;",
     "static int R2_RET(int t)\n"
     "{\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "    if (t & VT_VECTOR)\n"
     "        return VT_CONST; /* a vector is a single v128 value, not a pair */\n"
     "#endif\n"
     "    t &= VT_BTYPE;",
     1),
    # 15. tccgen.c: save_reg_upstack must not try to spill v128 slots
    #     through the scalar store path (wasm locals survive calls;
    #     wasm-gen spills slot residents itself around calls).
    ("tccgen.c",
     "    if ((r &= VT_VALMASK) >= VT_CONST)\n"
     "        return;\n"
     "    if (nocode_wanted)\n"
     "        return;",
     "    if ((r &= VT_VALMASK) >= VT_CONST)\n"
     "        return;\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "    if (r >= WREG_VEC && r < WREG_VEC + 4)\n"
     "        return; /* v128 slots are wasm locals, not TCC registers */\n"
     "#endif\n"
     "    if (nocode_wanted)\n"
     "        return;",
     1),
    # 20. tccgen.c: the wasm vector builtins, parsed in unary_expr
    #     next to the other __builtin cases.
    ("tccgen.c",
     "    case TOK_builtin_expect:",
     "#ifdef TCC_TARGET_WASM32\n"
     "    case TOK_wasm_vop1: {\n"
     "        /* __builtin_wasm_vop1(opc, vec, restype) */\n"
     "        int opc;\n"
     "        CType rt;\n"
     "        next();\n"
     "        skip('(');\n"
     "        opc = expr_const();\n"
     "        skip(',');\n"
     "        expr_eq();\n"
     "        skip(',');\n"
     "        parse_type(&rt);\n"
     "        skip(')');\n"
     "        gen_vec_op1(opc, &rt);\n"
     "        break;\n"
     "    }\n"
     "    case TOK_wasm_vop2: {\n"
     "        /* __builtin_wasm_vop2(opc, vec, vec, restype) */\n"
     "        int opc;\n"
     "        CType rt;\n"
     "        next();\n"
     "        skip('(');\n"
     "        opc = expr_const();\n"
     "        skip(',');\n"
     "        expr_eq();\n"
     "        skip(',');\n"
     "        expr_eq();\n"
     "        skip(',');\n"
     "        parse_type(&rt);\n"
     "        skip(')');\n"
     "        gen_vec_op2(opc, &rt);\n"
     "        break;\n"
     "    }\n"
     "    case TOK_wasm_splat: {\n"
     "        /* __builtin_wasm_splat(opc, scalar, restype) */\n"
     "        int opc;\n"
     "        CType rt;\n"
     "        next();\n"
     "        skip('(');\n"
     "        opc = expr_const();\n"
     "        skip(',');\n"
     "        expr_eq();\n"
     "        skip(',');\n"
     "        parse_type(&rt);\n"
     "        skip(')');\n"
     "        if (!(rt.t & VT_VECTOR))\n"
     "            tcc_error(\"__builtin_wasm_splat result type is not a vector type\");\n"
     "        gen_assign_cast(&rt.ref->type);\n"
     "        gen_vec_splat(opc, &rt);\n"
     "        break;\n"
     "    }\n"
     "    case TOK_wasm_extract: {\n"
     "        /* __builtin_wasm_extract(opc, vec, lane, restype) */\n"
     "        int opc, lane;\n"
     "        CType rt;\n"
     "        next();\n"
     "        skip('(');\n"
     "        opc = expr_const();\n"
     "        skip(',');\n"
     "        expr_eq();\n"
     "        skip(',');\n"
     "        lane = expr_const();\n"
     "        skip(',');\n"
     "        parse_type(&rt);\n"
     "        skip(')');\n"
     "        gen_vec_extract(opc, lane, &rt);\n"
     "        break;\n"
     "    }\n"
     "    case TOK_wasm_replace: {\n"
     "        /* __builtin_wasm_replace(opc, vec, lane, scalar) */\n"
     "        int opc, lane;\n"
     "        CType vt;\n"
     "        next();\n"
     "        skip('(');\n"
     "        opc = expr_const();\n"
     "        skip(',');\n"
     "        expr_eq();\n"
     "        vt = vtop->type;\n"
     "        skip(',');\n"
     "        lane = expr_const();\n"
     "        skip(',');\n"
     "        expr_eq();\n"
     "        skip(')');\n"
     "        if (!(vt.t & VT_VECTOR))\n"
     "            tcc_error(\"__builtin_wasm_replace on a non-vector value\");\n"
     "        gen_assign_cast(&vt.ref->type);\n"
     "        gen_vec_replace(opc, lane);\n"
     "        break;\n"
     "    }\n"
     "    case TOK_wasm_shuffle: {\n"
     "        /* __builtin_wasm_shuffle(vec, vec, l0, ..., l15) */\n"
     "        int lanes[16], i;\n"
     "        next();\n"
     "        skip('(');\n"
     "        expr_eq();\n"
     "        skip(',');\n"
     "        expr_eq();\n"
     "        for (i = 0; i < 16; i++) {\n"
     "            skip(',');\n"
     "            lanes[i] = expr_const();\n"
     "        }\n"
     "        skip(')');\n"
     "        gen_vec_shuffle(lanes);\n"
     "        break;\n"
     "    }\n"
     "#endif\n"
     "    case TOK_builtin_expect:",
     1),
    # 4. libtcc.c: ONE_SOURCE include chain (libtcc.c:52-55).
    ("libtcc.c",
     "#elif defined(TCC_TARGET_RISCV64)\n"
     "#include \"riscv64-gen.c\"\n"
     "#include \"riscv64-link.c\"\n"
     "#include \"riscv64-asm.c\"",
     "#elif defined(TCC_TARGET_RISCV64)\n"
     "#include \"riscv64-gen.c\"\n"
     "#include \"riscv64-link.c\"\n"
     "#include \"riscv64-asm.c\"\n"
     "#elif defined(TCC_TARGET_WASM32)\n"
     "#include \"wasm-gen.c\"\n"
     "#include \"wasm-link.c\"",
     1),
    # 5. tccelf.c: dispatch tcc_output_file to the wasm writer
    #    (tccelf.c:3223).
    ("tccelf.c",
     "LIBTCCAPI int tcc_output_file(TCCState *s, const char *filename)\n"
     "{\n"
     "    s->nb_errors = 0;",
     "LIBTCCAPI int tcc_output_file(TCCState *s, const char *filename)\n"
     "{\n"
     "    s->nb_errors = 0;\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "    return wasm_output_file(s, filename);\n"
     "#endif",
     1),
    # 5b. libtcc.c: wasm-specific -run error in the cross-compiler
    #     branch of TCC_OPTION_run (upstream text is generic).
    ("libtcc.c",
     "            return tcc_error_noabort(\"-run is not available in a cross compiler\");",
     "#ifdef TCC_TARGET_WASM32\n"
     "            return tcc_error_noabort(\"wasm: -run is not supported for the wasm target; \"\n"
     "                \"instantiate the generated module with a host wasm engine\");\n"
     "#else\n"
     "            return tcc_error_noabort(\"-run is not available in a cross compiler\");\n"
     "#endif",
     1),
    # 5c. libtcc.c: tcc_delete tells the wasm backend when a state
    #     dies, so a registry cycle owned by that state is drained
    #     even when the state never output (its address may be reused
    #     by the next tcc_new, so the backend cannot rely on pointer
    #     identity alone to notice the takeover).
    ("libtcc.c",
     "LIBTCCAPI void tcc_delete(TCCState *s1)\n"
     "{\n"
     "    /* free sections */",
     "LIBTCCAPI void tcc_delete(TCCState *s1)\n"
     "{\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "    wasm_registry_state_deleted(s1);\n"
     "#endif\n"
     "    /* free sections */",
     1),
    # 5d. libtcc.c: tcc_compile tells the wasm backend when a new
    #     input file begins, next to the ELF backend's own per-file
    #     hook.  The backend's function registry is keyed by name
    #     across the whole link, so it needs the file boundary to
    #     tell one translation unit's statics from another's.
    ("libtcc.c",
     "            tccelf_begin_file(s1);\n"
     "            if (filetype & (AFF_TYPE_ASM | AFF_TYPE_ASMPP)) {",
     "            tccelf_begin_file(s1);\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "            wasm_registry_begin_file(s1);\n"
     "#endif\n"
     "            if (filetype & (AFF_TYPE_ASM | AFF_TYPE_ASMPP)) {",
     1),
    # 7. tcc.h: TCCState fields for the wasm dylink output flavor
    #    and the dependency list recorded by import libraries,
    #    wasm builds only.  (The guest C stack size picked with
    #    -Wl,-stack= / -Wl,-z,stack-size= lives in the generic
    #    stack_size field, parsed by tcc_set_linker for every
    #    target; wasm-link.c reads it from there.)
    ("tcc.h",
     "    /* output type, see TCC_OUTPUT_XXX */\n"
     "    int output_type;",
     "    /* output type, see TCC_OUTPUT_XXX */\n"
     "    int output_type;\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "    /* wasm dylink output flavor: 0 = standalone, 1 = main, 2 = side */\n"
     "    int wasm_dylink_flavor;\n"
     "    /* dependency names recorded by import libraries (file name only) */\n"
     "    char **wasm_dylink_needs;\n"
     "    int nb_wasm_dylink_needs;\n"
     "#endif",
     1),
    # 8. libtcc.c: the dylink flavor follows the output type.
    #    There is deliberately no command-line option for the
    #    flavor or the dependency list: -shared (the generic
    #    spelling) selects a DLL, i.e. a side module, every other
    #    loadable output is a main module, and dependencies are
    #    recorded by import libraries at link time.
    ("libtcc.c",
     "    s->output_type = output_type;\n"
     "\n"
     "    if (!s->nostdinc) {",
     "    s->output_type = output_type;\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "    /* the dylink flavor follows the output type: a DLL is a\n"
     "       side module, every other loadable output a main module */\n"
     "    s->wasm_dylink_flavor = output_type == TCC_OUTPUT_DLL ? 2 : 1;\n"
     "#endif\n"
     "\n"
     "    if (!s->nostdinc) {",
     1),
    # 6. Makefile: cross-compiler definitions (Makefile:119, 136-137,
    #    171-174, 219).
    ("Makefile",
     "DEF-riscv64        = -DTCC_TARGET_RISCV64",
     "DEF-riscv64        = -DTCC_TARGET_RISCV64\n"
     "DEF-wasm32         = -DTCC_TARGET_WASM32",
     1),
    ("Makefile",
     "TCC_X += riscv64 arm64-osx",
     "TCC_X += riscv64 arm64-osx\n"
     "TCC_X += wasm32",
     1),
    ("Makefile",
     "riscv64_FILES = $(CORE_FILES) riscv64-gen.c riscv64-link.c riscv64-asm.c",
     "riscv64_FILES = $(CORE_FILES) riscv64-gen.c riscv64-link.c riscv64-asm.c\n"
     "wasm32_FILES = $(CORE_FILES) wasm-gen.c wasm-link.c",
     1),
    # 28. tccgen.c: the wasm backend converts to/from unsigned
    #     long long natively (i64 scratch local), like ARM64/RISCV64;
    #     route gen_cvt_itof1/gen_cvt_ftoi1 straight to the backend
    #     hooks instead of the libtcc1 helper functions
    #     (__floatundidf/__fixunsdfdi do not exist for this target).
    ("tccgen.c",
     "#if defined TCC_TARGET_ARM64 || defined TCC_TARGET_RISCV64 || defined TCC_TARGET_ARM\n"
     "#define gen_cvt_itof1 gen_cvt_itof",
     "#if defined TCC_TARGET_ARM64 || defined TCC_TARGET_RISCV64 || defined TCC_TARGET_ARM || defined TCC_TARGET_WASM32\n"
     "#define gen_cvt_itof1 gen_cvt_itof",
     1),
    ("tccgen.c",
     "#if defined TCC_TARGET_ARM64 || defined TCC_TARGET_RISCV64\n"
     "#define gen_cvt_ftoi1 gen_cvt_ftoi",
     "#if defined TCC_TARGET_ARM64 || defined TCC_TARGET_RISCV64 || defined TCC_TARGET_WASM32\n"
     "#define gen_cvt_ftoi1 gen_cvt_ftoi",
     1),
    # 29. tccgen.c: __builtin_va_start / __builtin_va_arg cases for
    #     the wasm target (the builtin switch has per-target cases
    #     only).  va_start mirrors the riscv64 case (the backend's
    #     gen_va_start pushes the area pointer, vstore assigns it);
    #     va_arg mirrors the arm64 case except the result type is
    #     left to gen_va_arg, which reports the promoted type for
    #     a float argument.
    ("tccgen.c",
     "    case TOK_builtin_va_arg: {\n"
     "\tparse_builtin_params(0, \"et\");\n"
     "\ttype = vtop->type;\n"
     "\tvpop();\n"
     "        //xx check types\n"
     "        gen_va_arg(&type);\n"
     "        vtop->type = type;\n"
     "        break;\n"
     "    }\n"
     "#endif",
     "    case TOK_builtin_va_arg: {\n"
     "\tparse_builtin_params(0, \"et\");\n"
     "\ttype = vtop->type;\n"
     "\tvpop();\n"
     "        //xx check types\n"
     "        gen_va_arg(&type);\n"
     "        vtop->type = type;\n"
     "        break;\n"
     "    }\n"
     "#endif\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "    case TOK_builtin_va_start:\n"
     "        parse_builtin_params(0, \"ee\");\n"
     "        r = vtop->r & VT_VALMASK;\n"
     "        if (r == VT_LLOCAL)\n"
     "            r = VT_LOCAL;\n"
     "        if (r != VT_LOCAL)\n"
     "            tcc_error(\"__builtin_va_start expects a local variable\");\n"
     "        gen_va_start();\n"
     "        vstore();\n"
     "        break;\n"
     "    case TOK_builtin_va_arg: {\n"
     "        parse_builtin_params(0, \"et\");\n"
     "        type = vtop->type;\n"
     "        vpop();\n"
     "        gen_va_arg(&type);\n"
     "        break;\n"
     "    }\n"
     "#endif",
     1),
    # 30. tcctok.h: the va_start/va_arg builtin tokens are defined
    #     per target; add both to the existing wasm branch (which
    #     patch 10 added for the vector builtin tokens).
    ("tcctok.h",
     "#elif defined TCC_TARGET_WASM32\n"
     "     DEF(TOK_wasm_vop1, \"__builtin_wasm_vop1\")",
     "#elif defined TCC_TARGET_WASM32\n"
     "     DEF(TOK_builtin_va_start, \"__builtin_va_start\")\n"
     "     DEF(TOK_builtin_va_arg, \"__builtin_va_arg\")\n"
     "     DEF(TOK_wasm_vop1, \"__builtin_wasm_vop1\")",
     1),
    # 31. include/tccdefs.h: without a wasm branch the va_list
    #     predefs fall through to the i386 macros, which define
    #     __builtin_va_start/__builtin_va_arg as pointer arithmetic
    #     over the named-parameter area - a layout this backend
    #     does not have (parameters live in wasm locals, variadic
    #     arguments in a caller-materialised area).  Give the wasm
    #     target a plain pointer va_list and no macros, so the
    #     builtins reach gen_va_start/gen_va_arg; va_copy is a
    #     plain pointer copy under this layout.
    ("include/tccdefs.h",
     "#else /* __i386__ */\n"
     "    typedef char *__builtin_va_list;",
     "#elif defined __wasm32__\n"
     "    typedef char *__builtin_va_list;\n"
     "    #define __builtin_va_copy(dest, src) ((dest) = (src))\n"
     "#else /* __i386__ */\n"
     "    typedef char *__builtin_va_list;",
     1),
    # 32. conftest.c (the c2str tool): the platform-macro table
    #     has no __wasm32__ entry, so a column-1 `#elif defined
    #     __wasm32__' in tccdefs.h survives conversion unmapped
    #     and the host compiler drops the branch when embedding
    #     the predefs.  Map it to TCC_TARGET_WASM32 like the
    #     other targets.
    ("conftest.c",
     "    \"__riscv\",              \"TCC_TARGET_RISCV64\",\n",
     "    \"__riscv\",              \"TCC_TARGET_RISCV64\",\n"
     "    \"__wasm32__\",           \"TCC_TARGET_WASM32\",\n",
     1),
    # 33. libtcc.c: tcc_set_output_type calls tccelf_new on every
    #     invocation, and tccelf_new is not idempotent: a second
    #     call appends a second set of standard sections, with a
    #     NULL section-zero slot in the middle of s->sections.
    #     The browser glue calls set_output_type twice on one
    #     state (MEMORY default at the first compile, EXE at run
    #     or output time), so the second call left a NULL hole
    #     that the wasm output stage dereferenced (strcmp on a
    #     NULL section name) and silently dropped the exported
    #     variables (the symtab global then pointed at the empty
    #     second set).  Create the sections once per state: the
    #     rest of the call (output type, library paths) still
    #     runs.  A first call always finds nb_sections == 0
    #     (tccelf_delete resets it), so single-call callers —
    #     the CLI included — behave exactly as before.
    ("libtcc.c",
     "    /* add sections */\n"
     "    tccelf_new(s);",
     "    /* add sections, once per state: tccelf_new is not\n"
     "       idempotent, and a second call would append a second\n"
     "       set of standard sections with a NULL section-zero\n"
     "       slot in the middle of s->sections. */\n"
     "    if (s->nb_sections == 0)\n"
     "        tccelf_new(s);",
     1),
    # libtcc1's di3 helper section (the __divdi3 / __moddi3 /
    # __udivdi3 / __umoddi3 family and the variable-count 64-bit
    # shifts) is compiled only for __i386__, where the four
    # longlong.h primitives it is built from are inline asm.
    # wasm32 code generation emits calls to exactly these helpers
    # for long long division, remainder and variable shifts, and
    # the wasm sysroot carries no native libtcc1 archive a product
    # could link: enable the section for __wasm32__ too, with the
    # four primitives defined in plain C.  The wasm backend
    # performs 64-bit add/subtract/multiply and constant-count
    # shifts natively, and 32-bit shifts natively, so sub_ddmmss
    # and umul_ppmm reduce to native operations; udiv_qrnnd is a
    # binary long division because a 64-bit divide inside it
    # would recurse into __udivmoddi4 itself.
    ("lib/libtcc1.c",
     "/* XXX: we don't support several builtin supports for now */\n"
     "#if defined __i386__\n",
     "/* XXX: we don't support several builtin supports for now */\n"
     "#if defined __i386__ || defined __wasm32__\n",
     1),
    ("lib/libtcc1.c",
     "/* XXX: use gcc/tcc intrinsic ? */\n"
     "#define sub_ddmmss(sh, sl, ah, al, bh, bl) \\",
     "#if defined __wasm32__\n"
     "/* wasm32 has no inline asm: the four longlong.h primitives\n"
     "   the di3 routines below are built from, in plain C (see\n"
     "   the patch comment in apply-patches.py).  The argument\n"
     "   values are snapshotted before any result is stored: the\n"
     "   call sites pass slots that are also result targets. */\n"
     "#define sub_ddmmss(sh, sl, ah, al, bh, bl) \\\n"
     "  do { \\\n"
     "    UDWtype _a = ((UDWtype) (UWtype) (ah) << 32) | (UWtype) (al); \\\n"
     "    UDWtype _b = ((UDWtype) (UWtype) (bh) << 32) | (UWtype) (bl); \\\n"
     "    UDWtype _d = _a - _b; \\\n"
     "    (sh) = (UWtype) (_d >> 32); \\\n"
     "    (sl) = (UWtype) _d; \\\n"
     "  } while (0)\n"
     "#define umul_ppmm(w1, w0, u, v) \\\n"
     "  do { \\\n"
     "    UDWtype _p = (UDWtype) (UWtype) (u) * (UWtype) (v); \\\n"
     "    (w1) = (UWtype) (_p >> 32); \\\n"
     "    (w0) = (UWtype) _p; \\\n"
     "  } while (0)\n"
     "#define udiv_qrnnd(q, r, n1, n0, dv) \\\n"
     "  do { \\\n"
     "    UWtype _dv = (UWtype) (dv); \\\n"
     "    UDWtype _rem = (UWtype) (n1); \\\n"
     "    UWtype _n0 = (UWtype) (n0); \\\n"
     "    UWtype _q = 0; \\\n"
     "    int _i; \\\n"
     "    for (_i = 31; _i >= 0; _i--) { \\\n"
     "      _rem = (_rem << 1) | ((_n0 >> _i) & 1); \\\n"
     "      if (_rem >= _dv) { _rem -= _dv; _q |= (UWtype) 1 << _i; } \\\n"
     "    } \\\n"
     "    (q) = _q; \\\n"
     "    (r) = (UWtype) _rem; \\\n"
     "  } while (0)\n"
     "#define count_leading_zeros(count, x) \\\n"
     "  do { \\\n"
     "    UWtype _x = (UWtype) (x); \\\n"
     "    int _c = 0; \\\n"
     "    if (_x == 0) _c = 32; \\\n"
     "    else while ((_x & 0x80000000u) == 0) { _x <<= 1; _c++; } \\\n"
     "    (count) = _c; \\\n"
     "  } while (0)\n"
     "#else\n"
     "/* XXX: use gcc/tcc intrinsic ? */\n"
     "#define sub_ddmmss(sh, sl, ah, al, bh, bl) \\",
     1),
    ("lib/libtcc1.c",
     "/* most of this code is taken from libgcc2.c from gcc */",
     "#endif /* __wasm32__ */\n"
     "\n"
     "/* most of this code is taken from libgcc2.c from gcc */",
     1),
    # greloca hook: the wasm backend interns a function the
    # moment a data relocation names it (a function-pointer
    # initializer), so standalone output can give it an import
    # slot and a table index even when nothing calls it.  The
    # declaration and the call are wasm-target only.
    ("tcc.h",
     "ST_FUNC void greloca(Section *s, Sym *sym, unsigned long offset, int type, addr_t addend);\n",
     "ST_FUNC void greloca(Section *s, Sym *sym, unsigned long offset, int type, addr_t addend);\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "ST_FUNC void wasm_greloca_hook(Sym *sym);\n"
     "#endif\n",
     1),
    ("tccgen.c",
     "    /* now we can add ELF relocation info */\n"
     "    put_elf_reloca(symtab_section, s, offset, type, c, addend);\n"
     "}",
     "    /* now we can add ELF relocation info */\n"
     "    put_elf_reloca(symtab_section, s, offset, type, c, addend);\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "    if (type == R_DATA_PTR)\n"
     "        wasm_greloca_hook(sym);\n"
     "#endif\n"
     "}",
     1),
    # wasm import libraries: a stub archive whose only member is a
    # text table mapping function symbols to the side unit that
    # provides them.  TCCState carries the registered table; the
    # declaration lets tccelf.c offer every archive to the sniffer.
    ("tcc.h",
     "    char **wasm_dylink_needs;\n"
     "    int nb_wasm_dylink_needs;\n",
     "    char **wasm_dylink_needs;\n"
     "    int nb_wasm_dylink_needs;\n"
     "    /* symbol -> side-unit mappings from wasm import libraries */\n"
     "    char **wasm_implib_syms;\n"
     "    char **wasm_implib_units;\n"
     "    int nb_wasm_implib;\n",
     1),
    ("tcc.h",
     "ST_FUNC int wasm_output_file(TCCState *s1, const char *filename);\n",
     "ST_FUNC int wasm_output_file(TCCState *s1, const char *filename);\n"
     "ST_FUNC int wasm_implib_try_load(TCCState *s1, int fd);\n",
     1),
    ("tccelf.c",
     "    /* skip magic which was already checked */\n"
     "    /* full_read(fd, magic, sizeof(magic)); */\n"
     "    file_offset = sizeof ARMAG - 1;\n",
     "    /* skip magic which was already checked */\n"
     "    /* full_read(fd, magic, sizeof(magic)); */\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "    /* a wasm import library (stub archive) carries no code: it\n"
     "       is consumed whole, recording symbol -> side-unit mappings */\n"
     "    {\n"
     "        int r = wasm_implib_try_load(s1, fd);\n"
     "        if (r)\n"
     "            return r < 0 ? -1 : 0;\n"
     "    }\n"
     "#endif\n"
     "    file_offset = sizeof ARMAG - 1;\n",
     1),
    # 34. libtcc.c: the -g option refuses by name for the wasm32
    #     target.  The wasm writer has no debug section model: the
    #     DWARF addresses describe the compiler's internal text
    #     layout, not the emitted module, so debug info could not be
    #     carried into the product - accepting -g would silently
    #     drop it.  The check sits at the end of the TCC_OPTION_g
    #     case so every -g form (levels, dwarf/stabs suffixes) is
    #     covered, while -g0 (do_debug ends at 0) stays accepted
    #     and -b (which never passes through this case) is
    #     unaffected.  do_debug and the error count are restored so
    #     a refused set_options leaves the state exactly as if -g
    #     had not been given: the same state can compile right away.
    ("libtcc.c",
     "            } else if (isnum(*optarg)) {\n"
     "                x = *optarg++ - '0';\n"
     "                /* -g0 = no info, -g1 = lines/functions only, -g2 = full info */\n"
     "                s->do_debug = x > 2 ? 2 : x == 0 && s->do_backtrace ? 1 : x;\n"
     "                goto g_redo;\n"
     "#ifdef TCC_TARGET_PE\n"
     "            } else if (0 == strcmp(\".pdb\", optarg)) {\n"
     "                s->dwarf = 5, s->do_debug |= 16;\n"
     "#endif\n"
     "            }\n"
     "            break;\n",
     "            } else if (isnum(*optarg)) {\n"
     "                x = *optarg++ - '0';\n"
     "                /* -g0 = no info, -g1 = lines/functions only, -g2 = full info */\n"
     "                s->do_debug = x > 2 ? 2 : x == 0 && s->do_backtrace ? 1 : x;\n"
     "                goto g_redo;\n"
     "#ifdef TCC_TARGET_PE\n"
     "            } else if (0 == strcmp(\".pdb\", optarg)) {\n"
     "                s->dwarf = 5, s->do_debug |= 16;\n"
     "#endif\n"
     "            }\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "            if (s->do_debug) {\n"
     "                int nb_errors = s->nb_errors;\n"
     "                s->do_debug = 0;\n"
     "                tcc_error_noabort(\"wasm: debug information \"\n"
     "                    \"(-g) is not supported for the wasm32 target\");\n"
     "                /* the refusal is complete at option time: undo\n"
     "                   the error count so it cannot poison the\n"
     "                   return code of a later compilation */\n"
     "                s->nb_errors = nb_errors;\n"
     "                return -1;\n"
     "            }\n"
     "#endif\n"
     "            break;\n",
     1),
    # 35. Object files for the wasm target: the backend writes
    #     real ELF relocatables whose function bodies ride in a
    #     .wasmfuncs section, and the generic object loader hands
    #     the merged blob back to the backend.  TCCState carries
    #     the set of archives whose dependency declarations were
    #     already followed.
    ("tcc.h",
     "ST_FUNC int wasm_implib_try_load(TCCState *s1, int fd);\n",
     "ST_FUNC int wasm_implib_try_load(TCCState *s1, int fd);\n"
     "ST_FUNC int wasm_load_object_hook(TCCState *s1, int nb_sec, ElfW(Shdr) *shdr, const char *shstrtab, const int *sec_shnum, const unsigned long *sec_offset);\n"
     "ST_FUNC int wasm_archive_load_deps(TCCState *s1, const char *filename);\n",
     1),
    ("tcc.h",
     "    /* symbol -> side-unit mappings from wasm import libraries */\n"
     "    char **wasm_implib_syms;\n"
     "    char **wasm_implib_units;\n"
     "    int nb_wasm_implib;\n",
     "    /* symbol -> side-unit mappings from wasm import libraries */\n"
     "    char **wasm_implib_syms;\n"
     "    char **wasm_implib_units;\n"
     "    int nb_wasm_implib;\n"
     "    /* archive paths whose __.tinyc_deps member was followed */\n"
     "    char **wasm_deps_seen;\n"
     "    int nb_wasm_deps_seen;\n",
     1),
    ("tccelf.c",
     " done:\n"
     "    ret = !s1->nb_errors - 1; /* errors possibly from set_elf_sym() */",
     "#ifdef TCC_TARGET_WASM32\n"
     "    /* the wasm backend internalises the function bodies a wasm\n"
     "       object carries in its .wasmfuncs section, now that the\n"
     "       generic merge has placed the sections and decided, by\n"
     "       the native rules, which definition of each symbol\n"
     "       stands */\n"
     "    if (symtab) {\n"
     "        int w_i, w_ret;\n"
     "        int *w_shnum = tcc_mallocz(ehdr.e_shnum * sizeof(int));\n"
     "        unsigned long *w_off = tcc_mallocz(ehdr.e_shnum *\n"
     "                                           sizeof(unsigned long));\n"
     "        for (w_i = 0; w_i < ehdr.e_shnum; w_i++) {\n"
     "            w_shnum[w_i] = sm_table[w_i].s\n"
     "                           ? (int)sm_table[w_i].s->sh_num : -1;\n"
     "            w_off[w_i] = sm_table[w_i].offset;\n"
     "        }\n"
     "        w_ret = wasm_load_object_hook(s1, ehdr.e_shnum, shdr,\n"
     "                                      strsec, w_shnum, w_off);\n"
     "        tcc_free(w_shnum);\n"
     "        tcc_free(w_off);\n"
     "        if (w_ret < 0)\n"
     "            goto the_end;\n"
     "    }\n"
     "#endif\n"
     " done:\n"
     "    ret = !s1->nb_errors - 1; /* errors possibly from set_elf_sym() */",
     1),
    # 36. libtcc.c: after an archive loads, the wasm backend
    #     follows the dependency declarations the archive carries
    #     (its __.tinyc_deps member), through the same library
    #     search that found the archive itself.
    ("libtcc.c",
     "        ret = tcc_load_archive(s1, fd, !(flags & AFF_WHOLE_ARCHIVE));\n"
     "        break;",
     "        ret = tcc_load_archive(s1, fd, !(flags & AFF_WHOLE_ARCHIVE));\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "        /* a wasm static archive may declare sibling archives\n"
     "           it depends on (its __.tinyc_deps member): follow\n"
     "           them through the same library search */\n"
     "        if (ret == 0)\n"
     "            ret = wasm_archive_load_deps(s1, filename);\n"
     "#endif\n"
     "        break;",
     1),
    # 37. The wasm backend's object output and archive walk use
    #     three helpers that are file-local in tccelf.c (the
    #     archive member header reader, the section-name
    #     allocator and the ELF file writer).  Share them the way
    #     the other cross-file helpers are shared: the type and
    #     the prototypes live in tcc.h, the definitions become
    #     ST_FUNC.  Without this the backend only compiles in the
    #     unity (ONE_SOURCE) build; the per-file build the
    #     browser package uses cannot see them.
    ("tcc.h",
     "ST_FUNC int set_elf_sym(Section *s, addr_t value, unsigned long size, int info, int other, int shndx, const char *name);\n",
     "ST_FUNC int set_elf_sym(Section *s, addr_t value, unsigned long size, int info, int other, int shndx, const char *name);\n"
     "/* the archive member header, shared with the wasm backend;\n"
     "   tccelf.c keeps the definitions of the three helpers */\n"
     "typedef struct ArchiveHeader {\n"
     "    char ar_name[16];\n"
     "    char ar_date[12];\n"
     "    char ar_uid[6];\n"
     "    char ar_gid[6];\n"
     "    char ar_mode[8];\n"
     "    char ar_size[10];\n"
     "    char ar_fmag[2];\n"
     "} ArchiveHeader;\n"
     "ST_FUNC int read_ar_header(int fd, int offset, ArchiveHeader *hdr);\n"
     "ST_FUNC void alloc_sec_names(TCCState *s1, int is_obj);\n"
     "ST_FUNC int tcc_write_elf_file(TCCState *s1, const char *filename, int phnum, ElfW(Phdr) *phdr);\n",
     1),
    ("tccelf.c",
     "typedef struct ArchiveHeader {\n"
     "    char ar_name[16];           /* name of this member */\n"
     "    char ar_date[12];           /* file mtime */\n"
     "    char ar_uid[6];             /* owner uid; printed as decimal */\n"
     "    char ar_gid[6];             /* owner gid; printed as decimal */\n"
     "    char ar_mode[8];            /* file mode, printed as octal   */\n"
     "    char ar_size[10];           /* file size, printed as decimal */\n"
     "    char ar_fmag[2];            /* should contain ARFMAG */\n"
     "} ArchiveHeader;\n",
     "",
     1),
    ("tccelf.c",
     "static int tcc_write_elf_file(TCCState *s1, const char *filename, int phnum,\n"
     "                              ElfW(Phdr) *phdr)",
     "ST_FUNC int tcc_write_elf_file(TCCState *s1, const char *filename, int phnum,\n"
     "                              ElfW(Phdr) *phdr)",
     1),
    ("tccelf.c",
     "static void alloc_sec_names(TCCState *s1, int is_obj);",
     "ST_FUNC void alloc_sec_names(TCCState *s1, int is_obj);",
     1),
    ("tccelf.c",
     "static void alloc_sec_names(TCCState *s1, int is_obj)\n",
     "ST_FUNC void alloc_sec_names(TCCState *s1, int is_obj)\n",
     1),
    ("tccelf.c",
     "static int read_ar_header(int fd, int offset, ArchiveHeader *hdr)",
     "ST_FUNC int read_ar_header(int fd, int offset, ArchiveHeader *hdr)",
     1),
    # Side units as link inputs: a .tinyc.js envelope named
    # directly - as an explicit file or as a -l candidate - is
    # consumed through its manifest, the way a native shared
    # library is consumed directly.  tcc.h declares the loader;
    # tcc_add_binary offers it every input ahead of the type
    # sniff (explicit files and -l candidates both funnel through
    # there); the -l candidate table gains the unit form in the
    # .so slot, so within a directory a unit precedes the static
    # archive of the same name, as .so precedes .a natively,
    # while the search stays directory-major across directories.
    ("tcc.h",
     "ST_FUNC int wasm_implib_try_load(TCCState *s1, int fd);\n",
     "ST_FUNC int wasm_implib_try_load(TCCState *s1, int fd);\n"
     "ST_FUNC int wasm_unit_try_load(TCCState *s1, const char *filename, int fd);\n",
     1),
    ("libtcc.c",
     "    s1->current_filename = filename;\n"
     "    obj_type = tcc_object_type(fd, &ehdr);\n",
     "    s1->current_filename = filename;\n"
     "#ifdef TCC_TARGET_WASM32\n"
     "    /* a wasm side unit (.tinyc.js envelope) given as a link\n"
     "       input is consumed through its manifest: its exports\n"
     "       register like an import library's table, so the unit\n"
     "       file itself serves as the import library */\n"
     "    {\n"
     "        int r = wasm_unit_try_load(s1, filename, fd);\n"
     "        if (r) {\n"
     "            close(fd);\n"
     "            s1->current_filename = saved_filename;\n"
     "            return r < 0 ? -1 : 0;\n"
     "        }\n"
     "    }\n"
     "#endif\n"
     "    obj_type = tcc_object_type(fd, &ehdr);\n",
     1),
    ("libtcc.c",
     "#elif defined TARGETOS_OpenBSD\n"
     "        \"%s/lib%s.so.*\",\n"
     "#else\n"
     "        \"%s/lib%s.so\",\n"
     "#endif\n",
     "#elif defined TARGETOS_OpenBSD\n"
     "        \"%s/lib%s.so.*\",\n"
     "#elif defined TCC_TARGET_WASM32\n"
     "        /* the wasm form of a shared library: a side unit.\n"
     "           As the .so form does on the native face, it is\n"
     "           tried before the static archive of the same name\n"
     "           in the same directory. */\n"
     "        \"%s/lib%s.tinyc.js\",\n"
     "#else\n"
     "        \"%s/lib%s.so\",\n"
     "#endif\n",
     1),
]

for fname, old, new, count in PATCHES:
    p = root / fname
    text = p.read_text()
    n = text.count(old)
    if n != count:
        print(f"PATCH FAILED: {fname}: pattern found {n} times, expected {count}:\n{old[:120]}...")
        sys.exit(1)
    p.write_text(text.replace(old, new))
    print(f"patched {fname}: {old.splitlines()[0][:70]}")

print("all patches applied")
