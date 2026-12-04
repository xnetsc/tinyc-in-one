/* wasm-int.h - state shared by the wasm32 backend's code generator
 * (wasm-gen.c) and output stage (wasm-link.c).
 *
 * The two files are one backend: the generator fills the function
 * and signature registries and captures function bodies in WBuf
 * form; the output stage reads them back to assemble the module.
 * Include after tcc.h (the types below use Sym and addr_t).  The
 * definitions live in wasm-gen.c. */
#ifndef WASM_INT_H
#define WASM_INT_H

/* growable byte buffer */
typedef struct WBuf {
    unsigned char *data;
    int len, cap;
} WBuf;

void wb_init(WBuf *b);
void wb_free(WBuf *b);
void wb_putc(WBuf *b, int c);
void wb_write(WBuf *b, const void *p, int n);
void wb_uleb(WBuf *b, uint32_t v);
void wb_sleb(WBuf *b, int64_t v);
void wb_patch_uleb5(WBuf *b, int pos, uint32_t v);
void wb_patch_sleb5(WBuf *b, int pos, int32_t v);

/* wasm value types */
#define WT_I32 0x7f
#define WT_V128 0x7b
#define WT_I64 0x7e
#define WT_F32 0x7d
#define WT_F64 0x7c

typedef struct WSig {
    int nparams;
    int params[16];
    int ret; /* WT_* or -1 for void */
    int ret2; /* second result (a struct return of 5..8 bytes travels
                 as two i32 results) or -1 when there is none */
} WSig;

#define WFIX_CALL 1 /* uleb5 at pos := final function index of sym */
#define WFIX_ADDR 2 /* sleb5 at pos := linear-memory address of sym + addend */
#define WFIX_DYGLOB 3 /* dylink: uleb5 at pos := index of the global the
                         address materialises from (a process base or a
                         GOT global), decided at output time */
#define WFIX_DYCONST 4 /* dylink: sleb5 at pos := the constant paired with
                          WFIX_DYGLOB (base-relative offset, canonical
                          table slot offset, or the bare addend for a
                          GOT reference) */
#define WFIX_SIG 5 /* uleb at pos := a signature-table index (the type
                      operand of a call_indirect). Within one compile
                      session the operand is already the final index;
                      an object file's index names the compiling
                      unit's own table, so loading an object remaps
                      the operand through the object's signature
                      table and consumes the fixup. */

typedef struct WFix {
    int pos;      /* offset in the function's final body */
    char *name;   /* owned copy: Sym objects are freed by tccgen_finish
                     before output runs, so nothing may keep Sym* */
    int func;     /* registry index of the function this fixup names,
                     captured at creation when the fixup names one (a
                     call target, a function whose address is
                     materialised): the entry itself is the identity,
                     so same-named statics from different translation
                     units stay distinct.  -1 when the fixup names no
                     registry entry (a data symbol, the DYCONST half
                     of a pair) and output resolves it by name. */
    int kind;
    int addend;
    int shndx;    /* >= 0: resolve the address as wsec_base[shndx] +
                     value at output time, from the ELF section and
                     offset captured when the fixup was created;
                     -1 when the symbol is resolved by name */
    addr_t value; /* st_value captured at fixup creation when shndx >= 0 */
    int sym_func; /* the C symbol the fixup was created from is a
                     function: its type's base kind is VT_FUNC, the
                     attribute put_extern_sym2 maps to STT_FUNC.
                     Captured at creation because the symbol itself
                     is gone by output time, and a symbol referenced
                     only from address materialisations may never
                     reach the ELF symtab at all; the dylink output
                     classifies undefined symbols by this attribute */
    int sym_tls;  /* the C symbol carries VT_TLS (a __thread
                     variable): the dylink output classifies a
                     defined one into the module's TLS span and an
                     undefined one as a GOT.tls reference */
    int dead_local; /* the symbol is anonymous or static and had no
                     ELF entry when the fixup was created: its only
                     definition site was parsed with code generation
                     suppressed (a compile-time-dead branch), so the
                     frontend emitted neither the symbol nor its
                     data.  Output resolves the fixup to the
                     module's own data base instead of importing a
                     symbol no module can define */
} WFix;

typedef struct WFunc {
    Sym *sym;         /* valid only while that TU is being generated */
    char *name;       /* owned copy (see WFix note) */
    int is_static;    /* captured at prolog from the function type */
    int sig;          /* index into wsigs */
    int sig_from_call; /* sig was synthesized from a call site's actual
                          arguments (undeclared FUNC_OLD callee); a later
                          prototype replaces it */
    int is_import;
    int defined;
    int tu;           /* serial of the translation unit that claimed
                         this entry as a static function (the unit
                         whose intern first named it static, or whose
                         definition claimed it); -1 for an entry in
                         the global namespace.  A static function
                         belongs to exactly one unit, so the registry
                         key for one is (name, tu), not the name
                         alone. */
    int text_off;     /* for a defined function, the ELF text offset
                         of its definition - the st_value the frontend
                         records for it - which identifies this
                         definition among same-named ones when the
                         output stage resolves a data relocation
                         against its ELF symbol; -1 while undefined */
    int synth;        /* synthesized by the output stage itself
                         (__tinyc_dylink_init & friends): reused and
                         rebuilt on a repeated output of one state,
                         and exempt from the reserved-name check */
    int final_index;  /* assigned by wasm-link */
    int nparams;
    int rettype;      /* WT_* or -1 */
    int rettype2;     /* second result WT_* or -1 (two-i32 struct return) */
    WBuf final_body;  /* assembled at gfunc_epilog */
    WFix *fixs;
    int nfixs, fixcap;
    int *spfixs;      /* dylink: positions in final_body of the padded
                         $__stack_pointer operands the prologue/epilogue
                         emitted; the output stage patches them with
                         the mode's stack-pointer global index */
    int nspfixs, spfixcap;
} WFunc;

/* function and signature registries, filled by the generator and
 * read back by the output stage.  Their contents belong to one
 * output cycle of one TCCState; the generator drains them when a
 * new cycle begins (see wasm-gen.c). */
extern WSig wsigs[128];
extern int nb_wsigs;
/* The function registry's capacity: a module the size of the
 * bundled libcurl (its full translation-unit set in one link)
 * registers well over a thousand names — defined, imported and
 * call-site-only — so the registry holds 8192 entries. */
#define WASM_MAX_WFUNS 8192
extern WFunc wfuns[WASM_MAX_WFUNS];
extern int nb_wfuns;

/* called by the output stage after a module was written: marks the
 * current registry contents as the previous cycle */
void wasm_registry_note_output(void);

/* intern a signature built from raw wasm value types (WT_*; ret -1
 * for void) and return its wsigs index.  Used by the output stage
 * for the synthesized dylink init/fini functions. */
int wasm_intern_sig(int nparams, const int *params, int ret);

/* the same, with the second result type (ret2, WT_* or -1) the
 * two-i32 struct return convention uses */
int wasm_intern_sig_full(int nparams, const int *params, int ret,
                         int ret2);

/* Object loading (the .wasmfuncs section a wasm object file carries)
 * internalises function bodies into the registry from outside the
 * code generator.  wasm_registry_prepare_load applies the cycle
 * rules an intern would (a closed or foreign cycle is drained, the
 * loading state takes ownership); wasm_registry_fresh_tu hands out
 * a translation-unit serial no source unit of this cycle uses, so
 * the statics of one loaded object stay distinct from every other
 * unit's. */
void wasm_registry_prepare_load(TCCState *s);
int wasm_registry_fresh_tu(void);

#endif /* WASM_INT_H */
