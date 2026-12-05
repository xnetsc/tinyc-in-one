/* wasm-link.c - TinyCC "linker" for wasm32 - SKELETON
 *
 * Two halves:
 *  1. The ELF-facing surface that tcc.h (xxx-link.c section, tcc.h:1606)
 *     and tccelf.c expect from every backend.  For wasm these are
 *     mostly stubs: there is no ELF relocation, no GOT/PLT.  Input
 *     object files are not supported (single-pass whole-program
 *     output only), so relocate() is a hard error.
 *  2. wasm_output_file(): the real output path, hooked into
 *     tcc_output_file() (tccelf.c) by the build patch.  It assembles
 *     one wasm module from the function bodies captured by
 *     wasm-gen.c plus the static data sections built by tccelf.c.
 *
 * Module layout:
 *   linear memory: [0,1024) reserved, then .rodata/.data/.bss bases,
 *   then a C stack growing down from $__stack_pointer init.  The
 *   stack size is 1 MiB by default and can be set at link time
 *   with -Wl,-stack=<bytes> or -Wl,-z,stack-size=<bytes>.
 *   funcref table covers every function (imports first, then defined)
 *   with table index == function index, ready for call_indirect.
 */

#define EM_TCC_TARGET 0x5741 /* private 'WA': wasm output never writes an
                                ELF header; this only feeds the input
                                object validator in tccelf.c, which the
                                wasm target rejects anyway */

/* Relocation constants that tccelf.c references for every target
   (mirrors riscv64-link.c:6-18).  Wasm has no ELF relocations; these
   private, mutually distinct values only satisfy the compiler - the
   code paths using them are bypassed by wasm_output_file. */
#define R_DATA_32  0x5700
#define R_DATA_PTR 0x5701
#define R_JMP_SLOT 0x5702
#define R_GLOB_DAT 0x5703
#define R_COPY     0x5704
#define R_RELATIVE 0x5705
#define R_NUM      0x5706
#define ELF_START_ADDR 0x00010000
#define ELF_PAGE_SIZE  0x1000
#define PCRELATIVE_DLLPLT 1
#define RELOCATE_DLLPLT 1

#if defined TARGET_DEFS_ONLY
/* nothing target-specific is defined here for tcc.h's defs pass */
#else

#define USING_GLOBALS
#include "tcc.h"
#include "wasm-int.h"
#include <unistd.h>

/* ---- ELF-facing stubs (tcc.h:1609-1628 interface) ------------------ */

ST_FUNC int code_reloc(int reloc_type)
{
    (void)reloc_type;
    return 0; /* no relocation is ever a code relocation for wasm */
}

ST_FUNC int gotplt_entry_type(int reloc_type)
{
    (void)reloc_type;
    return NO_GOTPLT_ENTRY; /* no GOT/PLT in a wasm module */
}

ST_FUNC unsigned create_plt_entry(TCCState *s1, unsigned got_offset,
                                  struct sym_attr *attr)
{
    (void)s1; (void)got_offset; (void)attr;
    tcc_error("wasm: PLT entries do not exist (ELF output path taken "
              "for a wasm target?)");
    return 0;
}

ST_FUNC void relocate_plt(TCCState *s1)
{
    (void)s1; /* nothing to do */
}

ST_FUNC void relocate(TCCState *s1, ElfW_Rel *rel, int type,
                      unsigned char *ptr, addr_t addr, addr_t val)
{
    (void)s1; (void)rel; (void)type; (void)ptr; (void)addr; (void)val;
    tcc_error("wasm: ELF relocation of input object files is not "
              "supported (single-pass whole-program output only)");
}

/* ---- module writer ------------------------------------------------- */

static void sec_begin(WBuf *out, int id, WBuf *payload)
{
    wb_putc(out, id);
    wb_uleb(out, payload->len);
    wb_write(out, payload->data, payload->len);
}

static void wb_name(WBuf *b, const char *s)
{
    int n = strlen(s);
    wb_uleb(b, n);
    wb_write(b, s, n);
}

static void wb_u32le(WBuf *b, uint32_t v)
{
    wb_putc(b, (int)(v & 0xff));
    wb_putc(b, (int)((v >> 8) & 0xff));
    wb_putc(b, (int)((v >> 16) & 0xff));
    wb_putc(b, (int)((v >> 24) & 0xff));
}

/* append a NUL-terminated string to a string-table buffer and
   return its offset (offset 0 is the empty string the buffer
   starts with) */
static uint32_t wb_str_add(WBuf *tab, const char *s)
{
    uint32_t off = (uint32_t)tab->len;
    wb_write(tab, s, (int)strlen(s) + 1);
    return off;
}

static const char *wasi_names[] = {
    "args_get", "args_sizes_get", "environ_get", "environ_sizes_get",
    "fd_close", "fd_fdstat_get", "fd_read", "fd_seek", "fd_write",
    "path_open", "proc_exit", "clock_time_get", "random_get",
    "sched_yield", "poll_oneoff", "sock_recv", "sock_send", NULL
};

static const char *wasm_import_module(const char *name)
{
    int i;
    for (i = 0; wasi_names[i]; i++)
        if (!strcmp(name, wasi_names[i]))
            return "wasi_snapshot_preview1";
    return "env";
}

/* linear-memory bases per ELF section index, filled by wasm_output_file */
static addr_t *wsec_base;

/* The guest C stack size in bytes: the value picked at link time
   (s->stack_size, set by -Wl,-stack= / -Wl,-z,stack-size=),
   or the 1 MiB default when the option was never given. */
static addr_t wasm_stack_size(const TCCState *s)
{
    return s->stack_size ? (addr_t)s->stack_size : 1048576;
}

/* Resolve a symbol by name at output time.  Sym objects are freed
   before output (tccgen_finish), but the ELF symtab section persists,
   so all output-stage lookups go through find_elf_sym. */
static int wasm_sym_addr(TCCState *s, const char *name, addr_t *out)
{
    int idx = find_elf_sym(symtab_section, name);
    ElfSym *es;
    Section *sec;
    if (idx <= 0) {
        /* find_elf_sym walks the symtab hash, which only holds
           global/weak symbols; fall back to a linear scan so local
           (static) symbols not captured at fixup creation - e.g. a
           static function called through an earlier prototype -
           resolve by name too.  First defined match wins. */
        int i, nb = symtab_section->data_offset / sizeof(ElfSym);
        idx = -1;
        for (i = 1; i < nb; i++) {
            ElfSym *cand = &((ElfSym *)symtab_section->data)[i];
            const char *cand_name;
            if (cand->st_shndx == SHN_UNDEF || !cand->st_name) continue;
            cand_name = (const char *)symtab_section->link->data + cand->st_name;
            if (!strcmp(cand_name, name)) { idx = i; break; }
        }
        if (idx < 0) return -1;
    }
    es = &((ElfSym *)symtab_section->data)[idx];
    if (es->st_shndx == SHN_UNDEF || es->st_shndx >= s->nb_sections)
        return -1;
    sec = s->sections[es->st_shndx];
    if (sec->name && !strcmp(sec->name, ".text")) {
        /* address of a function := its index in the funcref table,
           which equals its final function index */
        int i;
        for (i = 0; i < nb_wfuns; i++)
            if (!strcmp(wfuns[i].name, name)) { *out = wfuns[i].final_index; return 0; }
        return -1;
    }
    if (wsec_base[es->st_shndx] == (addr_t)-1) return -1;
    *out = wsec_base[es->st_shndx] + es->st_value;
    return 0;
}

/* ---- dylink output ---------------------------------------------------
 *
 * The loadable flavors (s->wasm_dylink_flavor: 1 = main, 2 = side).
 * The module imports its memory, table and bases and materialises
 * addresses base-relative (the generator emitted WFIX_DYGLOB /
 * WFIX_DYCONST pairs for them); it exports synthesized
 * __tinyc_dylink_init / __tinyc_dylink_fini functions.  The output
 * file is the dylink unit file: a JS envelope holding the metadata
 * object and the module bytes as base64 — the same form a
 * translated library takes; the module bytes carry no second copy
 * of the metadata.  The local layout (section bases, the stack
 * span) is the standalone layout; only the module's relation
 * to its environment differs. */

/* SHA-256 (FIPS 180-4), one-shot over an in-memory buffer: the
   unit file records the hash of the module bytes it carries. */
static void dy_sha256(const unsigned char *data, size_t len,
                      unsigned char out[32])
{
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b,
        0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
        0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7,
        0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
        0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152,
        0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
        0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
        0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
        0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
        0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
        0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
        0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
    };
    uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                      0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    uint64_t bits = (uint64_t)len * 8;
    size_t total = ((len + 9 + 63) / 64) * 64, off;
    for (off = 0; off < total; off += 64) {
        uint32_t w[64];
        int t;
        for (t = 0; t < 16; t++) {
            uint32_t v = 0;
            int j;
            for (j = 0; j < 4; j++) {
                size_t at = off + t * 4 + j;
                unsigned char c;
                if (at < len) c = data[at];
                else if (at == len) c = 0x80;
                else if (at >= total - 8)
                    c = (unsigned char)(bits >> (8 * (total - 1 - at)));
                else c = 0;
                v = (v << 8) | c;
            }
            w[t] = v;
        }
        for (t = 16; t < 64; t++) {
            uint32_t s0 = ((w[t-15] >> 7) | (w[t-15] << 25)) ^
                          ((w[t-15] >> 18) | (w[t-15] << 14)) ^ (w[t-15] >> 3);
            uint32_t s1 = ((w[t-2] >> 17) | (w[t-2] << 15)) ^
                          ((w[t-2] >> 19) | (w[t-2] << 13)) ^ (w[t-2] >> 10);
            w[t] = w[t-16] + s0 + w[t-7] + s1;
        }
        {
            uint32_t a=h[0], b=h[1], c=h[2], d=h[3],
                     e=h[4], f=h[5], g=h[6], hh=h[7];
            for (t = 0; t < 64; t++) {
                uint32_t s1 = ((e >> 6) | (e << 26)) ^
                              ((e >> 11) | (e << 21)) ^ ((e >> 25) | (e << 7));
                uint32_t ch = (e & f) ^ (~e & g);
                uint32_t t1 = hh + s1 + ch + k[t] + w[t];
                uint32_t s0 = ((a >> 2) | (a << 30)) ^
                              ((a >> 13) | (a << 19)) ^ ((a >> 22) | (a << 10));
                uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
                hh = g; g = f; f = e; e = d + t1;
                d = c; c = b; b = a; a = t1 + s0 + mj;
            }
            h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d;
            h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
        }
    }
    for (off = 0; off < 8; off++) {
        out[off*4]   = (unsigned char)(h[off] >> 24);
        out[off*4+1] = (unsigned char)(h[off] >> 16);
        out[off*4+2] = (unsigned char)(h[off] >> 8);
        out[off*4+3] = (unsigned char)(h[off]);
    }
}

static void dy_b64(WBuf *out, const unsigned char *data, size_t len)
{
    static const char tab[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i;
    for (i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)data[i] << 16;
        int rem = (int)(len - i);
        if (rem > 1) v |= (uint32_t)data[i+1] << 8;
        if (rem > 2) v |= data[i+2];
        wb_putc(out, tab[(v >> 18) & 63]);
        wb_putc(out, tab[(v >> 12) & 63]);
        wb_putc(out, rem > 1 ? tab[(v >> 6) & 63] : '=');
        wb_putc(out, rem > 2 ? tab[v & 63] : '=');
    }
}

/* a JSON string literal, quoted and escaped */
static void dy_json_str(WBuf *out, const char *s)
{
    wb_putc(out, '"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { wb_putc(out, '\\'); wb_putc(out, c); }
        else if (c < 0x20) {
            char tmp[8];
            snprintf(tmp, sizeof tmp, "\\u%04x", c);
            wb_write(out, tmp, (int)strlen(tmp));
        } else wb_putc(out, c);
    }
    wb_putc(out, '"');
}

static void dy_json_num(WBuf *out, unsigned long long v)
{
    char tmp[24];
    snprintf(tmp, sizeof tmp, "%llu", v);
    wb_write(out, tmp, (int)strlen(tmp));
}

#define DY_DEFDATA 1 /* defined data: __memory_base + local address */
#define DY_DEFFUNC 2 /* defined function: __table_base + defined order */
#define DY_GOTFUNC 3 /* undefined function: GOT.func global + addend */
#define DY_GOTMEM  4 /* undefined variable: GOT.mem global + addend */
#define DY_TLSDEF  5 /* defined __thread variable: __tls_base + offset
                        in the module's TLS span */
#define DY_GOTLS   6 /* undefined __thread variable: GOT.tls global
                        + addend */

/* per-section offset of a TLS section (.tdata/.tbss) within the
   module's TLS span, or (addr_t)-1 for non-TLS sections; filled by
   the dylink output's TLS layout pass */
static addr_t *wtls_base;

static int wasm_is_tls_name(const char *nm)
{
    return nm && (!strcmp(nm, ".tdata") || !strcmp(nm, ".tbss"));
}

typedef struct DyGot {
    const char *name; /* borrowed: owned by the fixup that named it */
    int kind;         /* DY_GOTFUNC or DY_GOTMEM */
    int gindex;       /* index of the imported GOT global */
} DyGot;

typedef struct DyVar {
    const char *name; /* borrowed: symtab string storage */
    addr_t value;     /* module-local address — or, for a TLS
                         variable, its offset in the TLS span */
    int is_tls;       /* the variable lives in the TLS span */
} DyVar;

static int wasm_find_wfunc(const char *name, int want_defined)
{
    int i;
    for (i = 0; i < nb_wfuns; i++)
        if (!strcmp(wfuns[i].name, name) &&
            (!want_defined || wfuns[i].defined))
            return i;
    return -1;
}

/* The registry entry an ELF symbol refers to.  A defined function's
   symbol carries the definition's text offset in its st_value, and
   the generator recorded the same offset on the entry, so the
   definition is identified exactly even when several translation
   units define statics of the same name.  Falls back to the first
   entry of the name when no offset matches (a function the
   generator did not define in this cycle). */
static int wasm_find_wfunc_sym(ElfSym *es, const char *name)
{
    int i;
    if (es->st_shndx != SHN_UNDEF) {
        for (i = 0; i < nb_wfuns; i++)
            if (wfuns[i].defined && wfuns[i].text_off >= 0 &&
                (addr_t)wfuns[i].text_off == es->st_value &&
                !strcmp(wfuns[i].name, name))
                return i;
    }
    return wasm_find_wfunc(name, 0);
}

/* index of a defined function among the module's defined functions */
static int wasm_defined_order(int wf)
{
    int i, n = 0;
    for (i = 0; i < wf; i++)
        if (wfuns[i].defined) n++;
    return n;
}

/* ---- data-section relocations ---------------------------------------
 *
 * Initialised pointers in the data sections (char *s = "hi",
 * int *p = &gv, function-pointer tables) are recorded by the
 * frontend as R_DATA_PTR entries in the section's reloc array, with
 * the addend stored in place and the slot itself holding only that
 * addend.  The ELF output path applies the entries in
 * relocate_sections(); the wasm path applies them here, against its
 * own layout, or the slots keep the bare addend (typically 0). */

typedef struct DyDataRel {
    addr_t slot;  /* module-local offset of the pointer slot */
    int is_func;  /* the slot holds a function address (a table
                     slot), not a memory address */
} DyDataRel;

/* A data slot whose initial value is the address of an undefined
   symbol (int (*fp)(int) = imported_fn; int *p = &imported_var;):
   the value only the process linker knows, delivered through the
   symbol's GOT global.  The synthesized init copies the GOT value
   (plus the in-place addend) into the slot at load time. */
typedef struct DyDataGot {
    addr_t slot;      /* module-local offset of the pointer slot */
    const char *name; /* borrowed: symtab string storage */
    int kind;         /* DY_GOTFUNC or DY_GOTMEM */
    int32_t addend;   /* the in-place addend the slot starts with */
} DyDataGot;

static void dy_data_got_add(DyDataGot **listp, int *np, int *capp,
                            addr_t slot, const char *name, int kind,
                            int32_t addend)
{
    DyDataGot *list = *listp;
    if (*np >= *capp) {
        *capp = *capp ? *capp * 2 : 8;
        list = tcc_realloc(list, *capp * sizeof(DyDataGot));
        *listp = list;
    }
    list[*np].slot = slot;
    list[*np].name = name;
    list[*np].kind = kind;
    list[*np].addend = addend;
    (*np)++;
}

/* The frontend's relocation types as they survive in a stored
   entry: ELF32 R_INFO keeps only the low byte of the type, so the
   backend's private R_DATA_PTR / R_DATA_32 constants (0x5701 /
   0x5700) read back as 1 / 0. */
#define DY_RDATA_PTR (R_DATA_PTR & 0xff)
#define DY_RDATA_32  (R_DATA_32 & 0xff)

/* Apply the data relocations of every placed section against the
   layout in wsec_base[], patching the section bytes in place: each
   slot becomes target + addend in module-local coordinates (the
   standalone layout is its own absolute layout, so the values are
   final there).  When list_out is non-NULL (dylink output), the
   applied slots are also recorded, so the synthesized init function
   can add the process base (__memory_base, or __table_base for
   function addresses) to each of them at load time.  Slots whose
   target is an undefined symbol cannot be patched at output time
   at all: in dylink output they are recorded in the glist_out list
   instead, for the init to fill from the target's GOT global. */
static void wasm_apply_data_relocs(TCCState *s,
                                   DyDataRel **list_out, int *n_out,
                                   DyDataGot **glist_out, int *ng_out)
{
    int i, n = 0, cap = 0, gn = 0, gcap = 0;
    DyDataRel *list = NULL;
    DyDataGot *glist = NULL;
    if (list_out) *list_out = NULL;
    if (n_out) *n_out = 0;
    if (glist_out) *glist_out = NULL;
    if (ng_out) *ng_out = 0;
    for (i = 1; i < s->nb_sections; i++) {
        Section *sec = s->sections[i];
        int nrel, k;
        if (!sec || !sec->reloc || !sec->data || sec->sh_type == SHT_NOBITS)
            continue;
        if (wsec_base[i] == (addr_t)-1) continue;
        nrel = sec->reloc->data_offset / sizeof(ElfW_Rel);
        for (k = 0; k < nrel; k++) {
            ElfW_Rel *rel = &((ElfW_Rel *)sec->reloc->data)[k];
            ElfSym *es;
            Section *tsec;
            int type = ELFW(R_TYPE)(rel->r_info);
            int sym_index = ELFW(R_SYM)(rel->r_info);
            addr_t value;
            int is_func = 0;
            if (type != DY_RDATA_PTR && type != DY_RDATA_32) continue;
            if (rel->r_offset + 4 > sec->data_offset) continue;
            if (sym_index <= 0 ||
                sym_index >= (int)(symtab_section->data_offset /
                                   sizeof(ElfSym)))
                continue;
            es = &((ElfSym *)symtab_section->data)[sym_index];
            if (es->st_shndx == SHN_UNDEF) {
                /* Undefined target: a cross-module reference whose
                   value only the process linker knows.  In dylink
                   output, record it for the synthesized init to
                   fill from the symbol's GOT global at load time
                   (the slot keeps its in-place addend, which the
                   init adds to the GOT value).  A weak undefined
                   reference keeps the historical behaviour — the
                   slot reads its addend, typically 0.  Standalone
                   output has no GOT, but a function target's value
                   is known there: its index in the module's
                   function table, imports first, and the indices
                   are final by the time relocations are applied —
                   patch the slot with it directly. */
                {
                    const char *name =
                        (const char *)symtab_section->link->data +
                        es->st_name;
                    int is_func =
                        ELFW(ST_TYPE)(es->st_info) == STT_FUNC;
                    int is_tls =
                        ELFW(ST_TYPE)(es->st_info) == STT_TLS;
                    int wf;
                    if (!is_func &&
                        (wf = wasm_find_wfunc(name, 0)) >= 0 &&
                        !wfuns[wf].defined)
                        is_func = 1;
                    if (glist_out &&
                        ELFW(ST_BIND)(es->st_info) != STB_WEAK) {
                        dy_data_got_add(&glist, &gn, &gcap,
                                        wsec_base[i] + rel->r_offset, name,
                                        is_tls ? DY_GOTLS :
                                        is_func ? DY_GOTFUNC : DY_GOTMEM,
                                        (int32_t)read32le(sec->data +
                                                          rel->r_offset));
                    } else if (!glist_out && is_func &&
                               ELFW(ST_BIND)(es->st_info) != STB_WEAK &&
                               (wf = wasm_find_wfunc(name, 0)) >= 0 &&
                               !wfuns[wf].defined) {
                        write32le(sec->data + rel->r_offset,
                                  wfuns[wf].final_index +
                                  read32le(sec->data + rel->r_offset));
                    }
                }
                continue;
            }
            if (es->st_shndx >= s->nb_sections)
                continue;
            tsec = s->sections[es->st_shndx];
            if (tsec->name && !strcmp(tsec->name, ".text")) {
                const char *name =
                    (const char *)symtab_section->link->data + es->st_name;
                int wf = wasm_find_wfunc_sym(es, name);
                if (wf < 0) continue;
                if (list_out) {
                    /* dylink: only this module's own functions have
                       a slot in its table window; an imported
                       function's address is a GOT.func value, which
                       the init copies into the slot at load time */
                    if (!wfuns[wf].defined) {
                        if (glist_out)
                            dy_data_got_add(&glist, &gn, &gcap,
                                            wsec_base[i] + rel->r_offset,
                                            name, DY_GOTFUNC,
                                            (int32_t)read32le(sec->data +
                                                              rel->r_offset));
                        continue;
                    }
                    value = wasm_defined_order(wf);
                } else
                    value = wfuns[wf].final_index;
                is_func = 1;
            } else if (glist_out && wasm_is_tls_name(tsec->name)) {
                /* A data slot initialised with the address of a
                   __thread variable: the value is per-thread, so
                   the slot is filled from the symbol's GOT.tls
                   global by the synthesized init, like an
                   undefined-symbol reference.  (Standalone output
                   passes no glist: its layout places the TLS
                   sections as ordinary data and the generic path
                   below resolves the slot.) */
                const char *name =
                    (const char *)symtab_section->link->data +
                    es->st_name;
                dy_data_got_add(&glist, &gn, &gcap,
                                wsec_base[i] + rel->r_offset, name,
                                DY_GOTLS,
                                (int32_t)read32le(sec->data +
                                                  rel->r_offset));
                continue;
            } else {
                if (wsec_base[es->st_shndx] == (addr_t)-1) continue;
                value = wsec_base[es->st_shndx] + es->st_value;
            }
            write32le(sec->data + rel->r_offset,
                      value + read32le(sec->data + rel->r_offset));
            if (list_out) {
                if (n >= cap) {
                    cap = cap ? cap * 2 : 16;
                    list = tcc_realloc(list, cap * sizeof(DyDataRel));
                }
                list[n].slot = wsec_base[i] + rel->r_offset;
                list[n].is_func = is_func;
                n++;
            }
        }
    }
    if (list_out) { *list_out = list; *n_out = n; }
    if (glist_out) { *glist_out = glist; *ng_out = gn; }
}

/* Symtab lookup by name: the hash hit when there is one, else a
   linear scan preferring a defined entry (local symbols are not in
   the hash).  Returns the symtab index or -1. */
static int wasm_symtab_find(const char *name)
{
    int idx = find_elf_sym(symtab_section, name);
    int i, nb, undef = -1;
    if (idx > 0) return idx;
    nb = symtab_section->data_offset / sizeof(ElfSym);
    for (i = 1; i < nb; i++) {
        ElfSym *cand = &((ElfSym *)symtab_section->data)[i];
        const char *cand_name;
        if (!cand->st_name) continue;
        cand_name = (const char *)symtab_section->link->data + cand->st_name;
        if (strcmp(cand_name, name)) continue;
        if (cand->st_shndx != SHN_UNDEF) return i;
        if (undef < 0) undef = i;
    }
    return undef;
}

/* Classify the symbol a WFIX_DYGLOB/WFIX_DYCONST pair refers to.
   Returns a DY_* kind and stores the module-local value (data
   address or defined-function order) in *local; 0 when the symbol
   cannot be resolved at output time. */
static int wasm_dy_classify(TCCState *s, WFix *x, addr_t *local)
{
    int idx, wf;
    ElfSym *es;
    if (x->func >= 0 && x->func < nb_wfuns) {
        /* the fixup names a specific registry entry (a function
           address materialised in code): the entry itself decides,
           so a static function resolves to its own unit's
           definition, not the first entry that shares its name.
           This precedes the data branches: a function that is
           only declared where its address is taken (a forward
           declaration, the definition later in the unit) has no
           ELF entry at fixup time and is marked dead_local, but
           its address is a table index, never a memory address. */
        if (wfuns[x->func].defined) {
            *local = wasm_defined_order(x->func);
            return DY_DEFFUNC;
        }
        return DY_GOTFUNC;
    }
    if (x->dead_local) {
        *local = 0;
        return DY_DEFDATA;
    }
    if (x->shndx >= 0) {
        if (x->shndx >= s->nb_sections)
            return 0;
        if (wtls_base && wtls_base[x->shndx] != (addr_t)-1) {
            *local = wtls_base[x->shndx] + x->value;
            return DY_TLSDEF;
        }
        if (wsec_base[x->shndx] == (addr_t)-1)
            return 0;
        *local = wsec_base[x->shndx] + x->value;
        return DY_DEFDATA;
    }
    idx = wasm_symtab_find(x->name);
    if (idx > 0) {
        es = &((ElfSym *)symtab_section->data)[idx];
        if (es->st_shndx != SHN_UNDEF && es->st_shndx < s->nb_sections) {
            Section *sec = s->sections[es->st_shndx];
            if (sec->name && !strcmp(sec->name, ".text")) {
                wf = wasm_find_wfunc(x->name, 1);
                if (wf < 0) return 0;
                *local = wasm_defined_order(wf);
                return DY_DEFFUNC;
            }
            if (wasm_is_tls_name(sec->name)) {
                if (!wtls_base || wtls_base[es->st_shndx] == (addr_t)-1)
                    return 0;
                *local = wtls_base[es->st_shndx] + es->st_value;
                return DY_TLSDEF;
            }
            if (wsec_base[es->st_shndx] != (addr_t)-1) {
                *local = wsec_base[es->st_shndx] + es->st_value;
                return DY_DEFDATA;
            }
            return 0; /* defined in a section the layout does not place */
        }
        /* undefined: the symbol's own type decides — the symtab
           attribute when an entry exists, the attribute the fixup
           captured from the C symbol otherwise */
        if (ELFW(ST_TYPE)(es->st_info) == STT_TLS || x->sym_tls)
            return DY_GOTLS;
        return (ELFW(ST_TYPE)(es->st_info) == STT_FUNC || x->sym_func)
            ? DY_GOTFUNC : DY_GOTMEM;
    }
    /* No symtab entry at all: a symbol referenced only from code
       address materialisations never reaches the ELF symtab (no
       relocation ever names it, and it is interned as a WFunc only
       when something calls it).  Classify by the type the fixup
       captured from the C symbol itself — the same attribute
       put_extern_sym2 would have written into the symtab — so a
       function goes through GOT.func whether or not anything ever
       called it directly, and a variable through GOT.mem. */
    if (x->sym_tls) return DY_GOTLS;
    return x->sym_func ? DY_GOTFUNC : DY_GOTMEM;
}

static int wasm_dy_got(DyGot *gots, int ngots, int kind, const char *name)
{
    int i;
    for (i = 0; i < ngots; i++)
        if (gots[i].kind == kind && !strcmp(gots[i].name, name))
            return gots[i].gindex;
    return -1;
}

/* The function names recorded in a section's relocation array
   (.init_array / .fini_array entries, in declaration order).
   Returns a tcc_malloc'd array of borrowed name pointers. */
static const char **wasm_array_entries(TCCState *s, const char *secname,
                                       int *out_n)
{
    Section *sec = NULL;
    const char **names;
    int i, n;
    *out_n = 0;
    for (i = 1; i < s->nb_sections; i++)
        if (s->sections[i] && s->sections[i]->name && !strcmp(s->sections[i]->name, secname)) {
            sec = s->sections[i];
            break;
        }
    if (!sec || !sec->reloc) return NULL;
    n = sec->reloc->data_offset / sizeof(ElfW_Rel);
    if (!n) return NULL;
    names = tcc_malloc(n * sizeof(char *));
    for (i = 0; i < n; i++) {
        ElfW_Rel *r = &((ElfW_Rel *)sec->reloc->data)[i];
        ElfSym *es = &((ElfSym *)symtab_section->data)[ELFW(R_SYM)(r->r_info)];
        names[i] = (const char *)symtab_section->link->data + es->st_name;
    }
    *out_n = n;
    return names;
}

/* Look a load hook up among the defined functions and check its
   signature.  Returns the wfuns index, -1 when absent, -2 when
   defined with the wrong signature. */
static int wasm_dy_hook(const char *name, int nparams, int ret)
{
    int wf = wasm_find_wfunc(name, 1), i;
    WSig *sig;
    if (wf < 0) return -1;
    sig = &wsigs[wfuns[wf].sig];
    if (sig->nparams != nparams || sig->ret != ret || sig->ret2 != -1) return -2;
    for (i = 0; i < nparams; i++)
        if (sig->params[i] != WT_I32) return -2;
    return wf;
}

/* Append a synthesized function to the registry, before index
   assignment, so it takes an ordinary function index. */
static int wasm_dy_add_synth(const char *name, int sig, int nparams,
                             int rettype)
{
    WFunc *fn;
    int i;
    /* A repeated output of one state reuses the previous output's
       synthesized entry: the body is rebuilt from scratch below,
       so the module is re-emitted as if for the first time. */
    for (i = 0; i < nb_wfuns; i++) {
        if (wfuns[i].synth && !strcmp(wfuns[i].name, name)) {
            fn = &wfuns[i];
            wb_free(&fn->final_body);
            wb_init(&fn->final_body);
            fn->sig = sig;
            fn->nparams = nparams;
            fn->rettype = rettype;
            fn->rettype2 = -1;
            fn->defined = 1;
            fn->is_import = 0;
            fn->final_index = -1;
            return i;
        }
    }
    if (nb_wfuns >= WASM_MAX_WFUNS) return -1;
    fn = &wfuns[nb_wfuns];
    memset(fn, 0, sizeof *fn);
    fn->tu = -1;
    fn->text_off = -1;
    fn->name = tcc_strdup(name);
    fn->sig = sig;
    fn->nparams = nparams;
    fn->rettype = rettype;
    fn->rettype2 = -1;
    fn->defined = 1;
    fn->synth = 1;
    fn->final_index = -1;
    wb_init(&fn->final_body);
    return nb_wfuns++;
}

static int wasm_output_dylink(TCCState *s, const char *filename)
{
    WBuf mod, pay;
    FILE *f;
    int i, j, nimports = 0, ndefined = 0, total;
    addr_t data_end = 1024, sp_init, mem_bytes, img_end = 0;
    addr_t bss_off = 0, bss_size = 0;
    int init_wf, fini_wf, swap_wf;
    int hook_init, hook_fini, hook_dll;
    addr_t tls_size = 0, tls_align = 1;
    WBuf tls_template;
    int need_tls_base = 0, tls_gindex = -1;
    const char **ctors = NULL, **dtors = NULL;
    int nctors = 0, ndtors = 0;
    DyGot *gots = NULL;
    int ngots = 0, gotcap = 0, sp_gindex;
    DyVar *vars = NULL;
    int nvars = 0, varcap = 0;
    DyDataRel *drels = NULL;
    int ndrels = 0;
    DyDataGot *dgots = NULL;
    int ndgots = 0;
    int rc = 0;

    wb_init(&tls_template);
    /* The three synthesized names are reserved for the output
       stage: a user function (or declaration) carrying one must
       be refused, but a previous output's own synthesized
       entries are reused, not refused. */
    for (i = 0; i < nb_wfuns; i++) {
        if (wfuns[i].synth)
            continue;
        if (!strcmp(wfuns[i].name, "__tinyc_dylink_init") ||
            !strcmp(wfuns[i].name, "__tinyc_dylink_fini") ||
            !strcmp(wfuns[i].name, "__tinyc_dylink_swap_sp"))
            return tcc_error_noabort("wasm: '__tinyc_dylink_init', "
                "'__tinyc_dylink_fini' and '__tinyc_dylink_swap_sp' are "
                "reserved in dylink mode");
    }
    {
        int p1[1] = { WT_I32 }, p2[2] = { WT_I32, WT_I32 };
        init_wf = wasm_dy_add_synth("__tinyc_dylink_init",
                                    wasm_intern_sig(1, p1, WT_I32), 1, WT_I32);
        fini_wf = wasm_dy_add_synth("__tinyc_dylink_fini",
                                    wasm_intern_sig(2, p2, -1), 2, -1);
        swap_wf = wasm_dy_add_synth("__tinyc_dylink_swap_sp",
                                    wasm_intern_sig(1, p1, WT_I32), 1, WT_I32);
    }
    if (init_wf < 0 || fini_wf < 0 || swap_wf < 0)
        return tcc_error_noabort("wasm: too many functions");

    /* ---- the dylink flavor is a code-generation-time property:
       the prologue/epilogue record $__stack_pointer operand
       positions (spfixs) only while the flavor is set, as the
       functions are generated.  A state compiled first and given
       a loadable output type only at output time carries
       standalone bodies (global.set 0, the standalone
       stack-pointer index) into a module whose global 0 is the
       immutable __memory_base import: the module would fail
       validation instead of compiling.  Refuse that combination
       loudly, naming the ordering, rather than emitting an
       invalid module.  The synthesized init/fini are built here
       at output time and carry no spfixs of their own, so they
       are excluded. */
    for (i = 0; i < nb_wfuns; i++) {
        if (!wfuns[i].defined || i == init_wf || i == fini_wf ||
            i == swap_wf) continue;
        if (wfuns[i].nspfixs == 0) {
            return tcc_error_noabort("wasm: the output type was set "
                "after compiling; set it before compiling (code "
                "generation already ran in standalone form)");
        }
    }

    /* ---- assign final function indices: imports first ------------- */
    for (i = 0; i < nb_wfuns; i++) {
        if (wfuns[i].defined) continue;
        wfuns[i].is_import = 1;
        wfuns[i].final_index = nimports++;
    }
    for (i = 0; i < nb_wfuns; i++) {
        if (!wfuns[i].defined) continue;
        wfuns[i].final_index = nimports + ndefined++;
    }
    total = nimports + ndefined;

    /* ---- lay out static data sections in linear memory ------------ */
    wsec_base = tcc_mallocz(s->nb_sections * sizeof(addr_t));
    for (i = 0; i < s->nb_sections; i++) wsec_base[i] = (addr_t)-1;
    for (i = 1; i < s->nb_sections; i++) {
        Section *sec = s->sections[i];
        const char *nm = sec ? sec->name : NULL;
        if (!nm) continue;
        if (!strcmp(nm, ".rodata") || !strncmp(nm, ".rodata.", 8) ||
            !strcmp(nm, ".data") || !strncmp(nm, ".data.", 6) ||
            !strcmp(nm, ".bss")) {
            data_end = (data_end + 15) & -16;
            wsec_base[i] = data_end;
            data_end += sec->data_offset;
            if (!strcmp(nm, ".bss")) {
                bss_off = wsec_base[i];
                bss_size = sec->data_offset;
            } else if (sec->sh_type != SHT_NOBITS &&
                       wsec_base[i] + sec->data_offset > img_end)
                img_end = wsec_base[i] + sec->data_offset;
        }
    }
    sp_init = ((data_end + 15) & -16) + wasm_stack_size(s);
    mem_bytes = (sp_init + 65535) & -65536;

    /* ---- lay out the TLS span (.tdata/.tbss): the sections are
       not placed in memory at all — the span is a template the
       loader instantiates once per (thread, module).  The span
       holds .tdata first (its bytes form the template), then
       .tbss; each section keeps its declared alignment. ---------- */
    wtls_base = tcc_mallocz(s->nb_sections * sizeof(addr_t));
    for (i = 0; i < s->nb_sections; i++) wtls_base[i] = (addr_t)-1;
    {
        addr_t tls_end = 0, tdata_end = 0;
        for (i = 1; i < s->nb_sections; i++) {
            Section *sec = s->sections[i];
            int al;
            if (!sec || !wasm_is_tls_name(sec->name)) continue;
            al = sec->sh_addralign > 0 ? sec->sh_addralign : 1;
            if ((addr_t)al > tls_align) tls_align = (addr_t)al;
            tls_end = (tls_end + (al - 1)) & ~(addr_t)(al - 1);
            wtls_base[i] = tls_end;
            tls_end += sec->data_offset;
            if (!strcmp(sec->name, ".tdata") &&
                sec->sh_type != SHT_NOBITS && tls_end > tdata_end)
                tdata_end = tls_end;
        }
        tls_size = tls_end;
        /* the template: the span's initialised prefix (the .tdata
           bytes, zero in the gaps); .tbss contributes no bytes */
        if (tdata_end) {
            while (tls_template.len < (int)tdata_end)
                wb_putc(&tls_template, 0);
            for (i = 1; i < s->nb_sections; i++) {
                Section *sec = s->sections[i];
                if (!sec || wtls_base[i] == (addr_t)-1 ||
                    strcmp(sec->name, ".tdata") ||
                    sec->sh_type == SHT_NOBITS || !sec->data_offset)
                    continue;
                memcpy(tls_template.data + wtls_base[i], sec->data,
                       sec->data_offset);
            }
        }
    }

    /* ---- data relocations: patch the slots to module-local values;
       the synthesized init adds the process base at load time.
       Slots referencing undefined symbols are collected as GOT
       references (dgots) for the init to fill from the GOT -------- */
    wasm_apply_data_relocs(s, &drels, &ndrels, &dgots, &ndgots);

    /* ---- load hooks ------------------------------------------------- */
    hook_init = wasm_dy_hook("_init", 0, -1);
    if (hook_init == -2) {
        rc = tcc_error_noabort("wasm: dylink load hook '_init' must "
                               "have signature 'void _init(void)'");
        goto out;
    }
    hook_fini = wasm_dy_hook("_fini", 0, -1);
    if (hook_fini == -2) {
        rc = tcc_error_noabort("wasm: dylink load hook '_fini' must "
                               "have signature 'void _fini(void)'");
        goto out;
    }
    hook_dll = wasm_dy_hook("DllMain", 3, WT_I32);
    if (hook_dll == -2) {
        rc = tcc_error_noabort("wasm: dylink load hook 'DllMain' must "
                               "have signature 'int DllMain(int, int, int)'");
        goto out;
    }
    ctors = wasm_array_entries(s, ".init_array", &nctors);
    dtors = wasm_array_entries(s, ".fini_array", &ndtors);
    for (i = 0; i < nctors; i++)
        if (wasm_find_wfunc(ctors[i], 1) < 0) {
            rc = tcc_error_noabort("wasm: constructor '%s' in .init_array "
                                   "is not a defined function", ctors[i]);
            goto out;
        }
    for (i = 0; i < ndtors; i++)
        if (wasm_find_wfunc(dtors[i], 1) < 0) {
            rc = tcc_error_noabort("wasm: destructor '%s' in .fini_array "
                                   "is not a defined function", dtors[i]);
            goto out;
        }

    /* ---- classify address materialisations, collect GOT globals ---- */
    for (i = 0; i < nb_wfuns; i++) {
        WFunc *fn = &wfuns[i];
        if (!fn->defined) continue;
        for (j = 0; j < fn->nfixs; j++) {
            WFix *x = &fn->fixs[j];
            addr_t local;
            int kind;
            if (x->kind == WFIX_CALL) continue;
            if (x->kind == WFIX_SIG) continue;
            if (x->kind != WFIX_DYGLOB || j + 1 >= fn->nfixs ||
                fn->fixs[j + 1].kind != WFIX_DYCONST) {
                rc = tcc_error_noabort("wasm: unpaired dylink address "
                                       "fixup in function '%s'", fn->name);
                goto out;
            }
            kind = wasm_dy_classify(s, x, &local);
            if (!kind) {
                rc = tcc_error_noabort("wasm: cannot resolve address "
                                       "of '%s'", x->name);
                goto out;
            }
            if (kind == DY_TLSDEF) need_tls_base = 1;
            if ((kind == DY_GOTFUNC || kind == DY_GOTMEM ||
                 kind == DY_GOTLS) &&
                wasm_dy_got(gots, ngots, kind, x->name) < 0) {
                if (ngots >= gotcap) {
                    gotcap = gotcap ? gotcap * 2 : 16;
                    gots = tcc_realloc(gots, gotcap * sizeof(DyGot));
                }
                gots[ngots].name = x->name;
                gots[ngots].kind = kind;
                gots[ngots].gindex = 2 + ngots;
                ngots++;
            }
            j++; /* the DYCONST half is classified with its DYGLOB */
        }
    }
    /* ---- register the GOT globals the data slots reference ------- */
    for (i = 0; i < ndgots; i++) {
        if (wasm_dy_got(gots, ngots, dgots[i].kind, dgots[i].name) < 0) {
            if (ngots >= gotcap) {
                gotcap = gotcap ? gotcap * 2 : 16;
                gots = tcc_realloc(gots, gotcap * sizeof(DyGot));
            }
            gots[ngots].name = dgots[i].name;
            gots[ngots].kind = dgots[i].kind;
            gots[ngots].gindex = 2 + ngots;
            ngots++;
        }
    }
    /* the __tls_base import sits after the GOT globals; the
       defined $__stack_pointer follows it */
    if (need_tls_base) tls_gindex = 2 + ngots;
    sp_gindex = 2 + ngots + (need_tls_base ? 1 : 0);

    /* ---- collect the exported variables for the metadata ---------- */
    {
        int nb_syms = symtab_section->data_offset / sizeof(ElfSym);
        for (i = 1; i < nb_syms; i++) {
            ElfSym *es = &((ElfSym *)symtab_section->data)[i];
            const char *nm;
            int bind, dup = 0, k, is_tls = 0;
            addr_t value;
            if (!es->st_name) continue;
            bind = ELFW(ST_BIND)(es->st_info);
            if (bind != STB_GLOBAL && bind != STB_WEAK) continue;
            if (es->st_shndx == SHN_UNDEF || es->st_shndx >= s->nb_sections)
                continue;
            if (wasm_is_tls_name(s->sections[es->st_shndx]->name)) {
                if (wtls_base[es->st_shndx] == (addr_t)-1) continue;
                is_tls = 1;
                value = wtls_base[es->st_shndx] + es->st_value;
            } else {
                if (wsec_base[es->st_shndx] == (addr_t)-1) continue;
                value = wsec_base[es->st_shndx] + es->st_value;
            }
            if (ELFW(ST_TYPE)(es->st_info) == STT_FUNC) continue;
            nm = (const char *)symtab_section->link->data + es->st_name;
            for (k = 0; k < nvars; k++)
                if (!strcmp(vars[k].name, nm)) { dup = 1; break; }
            if (dup) continue;
            if (nvars >= varcap) {
                varcap = varcap ? varcap * 2 : 16;
                vars = tcc_realloc(vars, varcap * sizeof(DyVar));
            }
            vars[nvars].name = nm;
            vars[nvars].value = value;
            vars[nvars].is_tls = is_tls;
            nvars++;
        }
    }

    /* ---- assemble the synthesized init/fini bodies ------------------ */
    {
        WBuf *b = &wfuns[init_wf].final_body;
        if (img_end > 1024) {
            /* the data segment is passive: land the image at
               __memory_base before anything else.  This runs once,
               in the main instance — per-worker copies are
               instantiated but never init'd, so the bytes are
               applied exactly once.  Only the part past the
               reserved span is copied: the image's first 1024
               bytes are zero by construction, and the span itself
               is the loader's (it holds, among other things, the
               process allocator's header words), so init must not
               rewrite it. */
            wb_putc(b, 0x23); wb_uleb(b, 0);     /* global.get __memory_base */
            wb_putc(b, 0x41); wb_sleb(b, 1024);
            wb_putc(b, 0x6a);                    /* i32.add */
            wb_putc(b, 0x41); wb_sleb(b, 1024);  /* source offset 1024 */
            wb_putc(b, 0x41); wb_sleb(b, (int32_t)(img_end - 1024));
            wb_putc(b, 0xfc); wb_putc(b, 0x08);  /* memory.init */
            wb_uleb(b, 0); wb_putc(b, 0x00);     /* segment 0, memory 0 */
            wb_putc(b, 0xfc); wb_putc(b, 0x09);  /* data.drop */
            wb_uleb(b, 0);
        }
        wb_putc(b, 0x23); wb_uleb(b, 0);         /* global.get __memory_base */
        wb_putc(b, 0x41); wb_sleb(b, (int32_t)sp_init);
        wb_putc(b, 0x6a);                        /* i32.add */
        wb_putc(b, 0x24); wb_uleb(b, sp_gindex); /* global.set $sp */
        if (bss_size) {
            wb_putc(b, 0x23); wb_uleb(b, 0);
            wb_putc(b, 0x41); wb_sleb(b, (int32_t)bss_off);
            wb_putc(b, 0x6a);
            wb_putc(b, 0x41); wb_putc(b, 0x00);  /* fill value 0 */
            wb_putc(b, 0x41); wb_sleb(b, (int32_t)bss_size);
            wb_putc(b, 0xfc); wb_putc(b, 0x0b); wb_putc(b, 0x00); /* memory.fill */
        }
        /* data relocations: the output stage left module-local
           values in the pointer slots; add the process base to each
           (__memory_base for memory addresses, __table_base for
           function addresses) before any hook or constructor runs.
           The slot itself always lives in memory: its address is
           __memory_base + slot regardless of what it holds. */
        for (i = 0; i < ndrels; i++) {
            int bg = drels[i].is_func ? 1 : 0;
            /* scratch local 0: nparams + NB_REGS + 1, inside the
               standard locals block every function body carries */
            int L = wfuns[init_wf].nparams + 19;
            wb_putc(b, 0x23); wb_putc(b, 0x00);           /* global.get __memory_base */
            wb_putc(b, 0x41); wb_sleb(b, (int32_t)drels[i].slot);
            wb_putc(b, 0x6a);                            /* i32.add */
            wb_putc(b, 0x21); wb_uleb(b, L);             /* local.set L */
            wb_putc(b, 0x20); wb_uleb(b, L);             /* local.get L (address) */
            wb_putc(b, 0x20); wb_uleb(b, L);             /* local.get L */
            wb_putc(b, 0x28); wb_putc(b, 0x00); wb_putc(b, 0x00); /* i32.load */
            wb_putc(b, 0x23); wb_uleb(b, bg);            /* global.get value base */
            wb_putc(b, 0x6a);                            /* i32.add */
            wb_putc(b, 0x36); wb_putc(b, 0x00); wb_putc(b, 0x00); /* i32.store */
        }
        /* data slots referencing undefined symbols: store the
           symbol's GOT value (plus the slot's in-place addend).
           The GOT global is the canonical per-process value — a
           function's table slot or a variable's absolute address —
           so the copied pointer is identical to what a runtime
           address materialisation or dlsym produces.  The loader
           binds the GOT.func entries named by these slots eagerly
           (metadata "data_got_func"): the value leaves the GOT
           here, so a later binding could never repair the copy. */
        for (i = 0; i < ndgots; i++) {
            int gindex = wasm_dy_got(gots, ngots, dgots[i].kind,
                                     dgots[i].name);
            wb_putc(b, 0x23); wb_putc(b, 0x00);           /* global.get __memory_base */
            wb_putc(b, 0x41); wb_sleb(b, (int32_t)dgots[i].slot);
            wb_putc(b, 0x6a);                            /* i32.add: slot address */
            wb_putc(b, 0x23); wb_uleb(b, gindex);        /* global.get GOT */
            if (dgots[i].addend) {
                wb_putc(b, 0x41); wb_sleb(b, dgots[i].addend);
                wb_putc(b, 0x6a);                        /* i32.add */
            }
            wb_putc(b, 0x36); wb_putc(b, 0x00); wb_putc(b, 0x00); /* i32.store */
        }
        if (hook_init >= 0) {
            wb_putc(b, 0x10); wb_uleb(b, wfuns[hook_init].final_index);
        }
        for (i = 0; i < nctors; i++) {
            int wf = wasm_find_wfunc(ctors[i], 1);
            wb_putc(b, 0x10); wb_uleb(b, wfuns[wf].final_index);
        }
        if (hook_dll >= 0) {
            wb_putc(b, 0x20); wb_uleb(b, 0);     /* local.get handle */
            wb_putc(b, 0x41); wb_putc(b, 0x01);  /* reason: process attach */
            wb_putc(b, 0x41); wb_putc(b, 0x00);  /* reserved */
            wb_putc(b, 0x10); wb_uleb(b, wfuns[hook_dll].final_index);
            wb_putc(b, 0x45);                    /* i32.eqz */
            wb_putc(b, 0x04); wb_putc(b, 0x40);  /* if */
            wb_putc(b, 0x41); wb_putc(b, 0x01);  /* i32.const 1 */
            wb_putc(b, 0x0f);                    /* return */
            wb_putc(b, 0x0b);                    /* end if */
        }
        wb_putc(b, 0x41); wb_putc(b, 0x00);      /* i32.const 0 */
        wb_putc(b, 0x0b);                        /* end function */
    }
    {
        WBuf *b = &wfuns[fini_wf].final_body;
        if (hook_dll >= 0) {
            wb_putc(b, 0x20); wb_uleb(b, 0);     /* local.get handle */
            wb_putc(b, 0x41); wb_putc(b, 0x00);  /* reason: process detach */
            wb_putc(b, 0x20); wb_uleb(b, 1);     /* local.get reserved */
            wb_putc(b, 0x10); wb_uleb(b, wfuns[hook_dll].final_index);
            wb_putc(b, 0x1a);                    /* drop */
        }
        for (i = ndtors - 1; i >= 0; i--) {
            int wf = wasm_find_wfunc(dtors[i], 1);
            wb_putc(b, 0x10); wb_uleb(b, wfuns[wf].final_index);
        }
        if (hook_fini >= 0) {
            wb_putc(b, 0x10); wb_uleb(b, wfuns[hook_fini].final_index);
        }
        wb_putc(b, 0x0b);                        /* end function */
    }
    {
        /* __tinyc_dylink_swap_sp(new_sp) -> old_sp: install the
           argument as the module instance's stack pointer and
           return the previous one.  The scheduler calls it on
           every context switch; the value is a plain memory
           address, so the same body serves the main instance and
           every per-worker copy. */
        WBuf *b = &wfuns[swap_wf].final_body;
        wb_putc(b, 0x23); wb_uleb(b, sp_gindex); /* global.get $sp */
        wb_putc(b, 0x20); wb_putc(b, 0x00);      /* local.get new_sp */
        wb_putc(b, 0x24); wb_uleb(b, sp_gindex); /* global.set $sp */
        wb_putc(b, 0x0b);                        /* end function */
    }

    /* ---- patch fixups in every defined function body ----------------- */
    for (i = 0; i < nb_wfuns; i++) {
        WFunc *fn = &wfuns[i];
        if (!fn->defined) continue;
        for (j = 0; j < fn->nfixs; j++) {
            WFix *x = &fn->fixs[j];
            if (x->kind == WFIX_SIG) {
                /* a call_indirect type operand: already the
                   final signature index (see the standalone
                   output's patch loop) */
                continue;
            }
            if (x->kind == WFIX_CALL) {
                WFunc *callee = NULL;
                int k;
                if (x->func >= 0 && x->func < nb_wfuns)
                    callee = &wfuns[x->func];
                else
                    for (k = 0; k < nb_wfuns; k++)
                        if (!strcmp(wfuns[k].name, x->name)) { callee = &wfuns[k]; break; }
                if (!callee) {
                    rc = tcc_error_noabort("wasm: call to unknown "
                                           "function '%s'", x->name);
                    goto out;
                }
                wb_patch_uleb5(&fn->final_body, x->pos, callee->final_index);
            } else if (x->kind == WFIX_DYGLOB) {
                WFix *y = &fn->fixs[j + 1];
                addr_t local = 0;
                int kind = wasm_dy_classify(s, x, &local);
                int gindex;
                if (kind == DY_DEFDATA) gindex = 0;
                else if (kind == DY_DEFFUNC) gindex = 1;
                else if (kind == DY_TLSDEF) gindex = tls_gindex;
                else gindex = wasm_dy_got(gots, ngots, kind, x->name);
                wb_patch_uleb5(&fn->final_body, x->pos, (uint32_t)gindex);
                wb_patch_sleb5(&fn->final_body, y->pos,
                               (int32_t)((kind == DY_GOTFUNC ||
                                          kind == DY_GOTMEM ||
                                          kind == DY_GOTLS)
                                         ? x->addend
                                         : local + x->addend));
                j++;
            } else {
                rc = tcc_error_noabort("wasm: unexpected fixup in dylink "
                                       "output for '%s'", x->name);
                goto out;
            }
        }
        for (j = 0; j < fn->nspfixs; j++)
            wb_patch_uleb5(&fn->final_body, fn->spfixs[j],
                           (uint32_t)sp_gindex);
    }

    wb_init(&mod);
    wb_write(&mod, "\0asm\x01\0\0\0", 8);

    /* ---- type section (1) ------------------------------------------- */
    wb_init(&pay);
    wb_uleb(&pay, nb_wsigs);
    for (i = 0; i < nb_wsigs; i++) {
        wb_putc(&pay, 0x60);
        wb_uleb(&pay, wsigs[i].nparams);
        for (j = 0; j < wsigs[i].nparams; j++) wb_putc(&pay, wsigs[i].params[j]);
        if (wsigs[i].ret < 0) wb_uleb(&pay, 0);
        else if (wsigs[i].ret2 < 0) { wb_uleb(&pay, 1); wb_putc(&pay, wsigs[i].ret); }
        else { wb_uleb(&pay, 2); wb_putc(&pay, wsigs[i].ret); wb_putc(&pay, wsigs[i].ret2); }
    }
    sec_begin(&mod, 1, &pay); wb_free(&pay);

    /* ---- import section (2) ------------------------------------------ */
    wb_init(&pay);
    wb_uleb(&pay, nimports + 4 + ngots + (need_tls_base ? 1 : 0));
    for (i = 0; i < nb_wfuns; i++) {
        if (wfuns[i].defined) continue;
        wb_name(&pay, wasm_import_module(wfuns[i].name));
        wb_name(&pay, wfuns[i].name);
        wb_putc(&pay, 0x00); /* func */
        wb_uleb(&pay, wfuns[i].sig);
    }
    wb_name(&pay, "env"); wb_name(&pay, "memory");
    wb_putc(&pay, 0x02); /* memory */
    wb_putc(&pay, 0x00); /* limits: min only */
    wb_uleb(&pay, mem_bytes / 65536);
    wb_name(&pay, "env"); wb_name(&pay, "__indirect_function_table");
    wb_putc(&pay, 0x01); /* table */
    wb_putc(&pay, 0x70); /* funcref */
    wb_putc(&pay, 0x00);
    wb_uleb(&pay, ndefined); /* the module's own window in the table */
    wb_name(&pay, "env"); wb_name(&pay, "__memory_base");
    wb_putc(&pay, 0x03); wb_putc(&pay, WT_I32); wb_putc(&pay, 0x00); /* immutable */
    wb_name(&pay, "env"); wb_name(&pay, "__table_base");
    wb_putc(&pay, 0x03); wb_putc(&pay, WT_I32); wb_putc(&pay, 0x00); /* immutable */
    for (i = 0; i < ngots; i++) {
        wb_name(&pay, gots[i].kind == DY_GOTFUNC ? "GOT.func" :
                      gots[i].kind == DY_GOTLS ? "GOT.tls" : "GOT.mem");
        wb_name(&pay, gots[i].name);
        wb_putc(&pay, 0x03); wb_putc(&pay, WT_I32);
        wb_putc(&pay, 0x01); /* mutable: one shared Global per symbol,
                                filled and updated by the linker */
    }
    if (need_tls_base) {
        wb_name(&pay, "env"); wb_name(&pay, "__tls_base");
        wb_putc(&pay, 0x03); wb_putc(&pay, WT_I32);
        wb_putc(&pay, 0x01); /* mutable: the loader installs the
                                running thread's TLS area base for
                                this module, per instance */
    }
    sec_begin(&mod, 2, &pay); wb_free(&pay);

    /* ---- function section (3) ---------------------------------------- */
    wb_init(&pay);
    wb_uleb(&pay, ndefined);
    for (i = 0; i < nb_wfuns; i++)
        if (wfuns[i].defined) wb_uleb(&pay, wfuns[i].sig);
    sec_begin(&mod, 3, &pay); wb_free(&pay);

    /* ---- global section (6): the defined $__stack_pointer ------------ */
    wb_init(&pay);
    wb_uleb(&pay, 1);
    wb_putc(&pay, WT_I32); wb_putc(&pay, 0x01); /* mutable */
    wb_putc(&pay, 0x41); wb_sleb(&pay, 0); wb_putc(&pay, 0x0b); /* placeholder */
    sec_begin(&mod, 6, &pay); wb_free(&pay);

    /* ---- export section (7): defined non-static functions ------------- */
    wb_init(&pay);
    {
        int nexp = 0;
        for (i = 0; i < nb_wfuns; i++)
            if (wfuns[i].defined && !wfuns[i].is_static) nexp++;
        wb_uleb(&pay, nexp);
        for (i = 0; i < nb_wfuns; i++) {
            if (!wfuns[i].defined || wfuns[i].is_static) continue;
            wb_name(&pay, wfuns[i].name);
            wb_putc(&pay, 0x00);
            wb_uleb(&pay, wfuns[i].final_index);
        }
    }
    sec_begin(&mod, 7, &pay); wb_free(&pay);

    /* ---- element section (9): one segment at __table_base ------------- */
    wb_init(&pay);
    wb_uleb(&pay, 1);
    wb_uleb(&pay, 0); /* active, table 0 */
    wb_putc(&pay, 0x23); wb_uleb(&pay, 1); wb_putc(&pay, 0x0b); /* global.get */
    wb_uleb(&pay, ndefined);
    for (i = 0; i < nb_wfuns; i++)
        if (wfuns[i].defined) wb_uleb(&pay, wfuns[i].final_index);
    sec_begin(&mod, 9, &pay); wb_free(&pay);

    /* ---- data count section (12): before the code section, as the
       format requires wherever memory.init / data.drop appear ----- */
    if (img_end > 0) {
        wb_init(&pay);
        wb_uleb(&pay, 1); /* one data segment */
        sec_begin(&mod, 12, &pay); wb_free(&pay);
    }

    /* ---- code section (10) -------------------------------------------- */
    wb_init(&pay);
    wb_uleb(&pay, ndefined);
    for (i = 0; i < nb_wfuns; i++) {
        WBuf *body;
        if (!wfuns[i].defined) continue;
        body = &wfuns[i].final_body;
        wb_uleb(&pay, body->len + 15);
        wb_uleb(&pay, 7);
        wb_uleb(&pay, 8);  wb_putc(&pay, WT_I32);
        wb_uleb(&pay, 8);  wb_putc(&pay, WT_F64);
        wb_uleb(&pay, 43); wb_putc(&pay, WT_I32);
        wb_uleb(&pay, 4);  wb_putc(&pay, 0x7b);
        wb_uleb(&pay, 2);  wb_putc(&pay, WT_I32);
        wb_uleb(&pay, 1);  wb_putc(&pay, WT_I64);
        wb_uleb(&pay, 40); wb_putc(&pay, WT_F64);
        wb_write(&pay, body->data, body->len);
    }
    sec_begin(&mod, 10, &pay); wb_free(&pay);

    /* ---- data section (11): one passive segment, landed by the
       synthesized init's memory.init at __memory_base.  Passive
       (rather than active at the imported __memory_base global)
       because the bytes must be applied exactly once, by the main
       instance's init — an active segment would be applied by
       every per-worker copy's instantiation as well. ------------- */
    if (img_end > 0) {
        static const unsigned char zeros[1024];
        WBuf img;
        wb_init(&img);
        while (img.len < (int)img_end) {
            int n = (int)img_end - img.len;
            if (n > 1024) n = 1024;
            wb_write(&img, zeros, n);
        }
        for (i = 1; i < s->nb_sections; i++) {
            Section *sec = s->sections[i];
            if (!sec || wsec_base[i] == (addr_t)-1 || sec->data_offset == 0 ||
                sec->sh_type == SHT_NOBITS) continue;
            memcpy(img.data + wsec_base[i], sec->data, sec->data_offset);
        }
        wb_init(&pay);
        wb_uleb(&pay, 1);
        wb_uleb(&pay, 1); /* passive */
        wb_uleb(&pay, img.len);
        wb_write(&pay, img.data, img.len);
        sec_begin(&mod, 11, &pay); wb_free(&pay);
        wb_free(&img);
    }

    /* ---- the unit file: the metadata object and the base64 body
       in the JS envelope, keyed by the output name.  The metadata
       exists only here; the module bytes in `mod` are the body. */
    {
        WBuf text;
        unsigned char digest[32];
        char hex[65];
        dy_sha256((const unsigned char *)mod.data, mod.len, digest);
        for (i = 0; i < 32; i++)
            snprintf(hex + 2 * i, 3, "%02x", digest[i]);
        wb_init(&text);
        wb_write(&text,
            "globalThis.__TINYC_DYLINK_REGISTRY__ ??= Object.create(null);\n",
            (int)strlen("globalThis.__TINYC_DYLINK_REGISTRY__ ??= Object.create(null);\n"));
        wb_write(&text, "globalThis.__TINYC_DYLINK_REGISTRY__[", (int)strlen("globalThis.__TINYC_DYLINK_REGISTRY__["));
        dy_json_str(&text, filename);
        wb_write(&text, "] = {", (int)strlen("] = {"));
        wb_write(&text, "\"version\":1,\"flavor\":", (int)strlen("\"version\":1,\"flavor\":"));
        dy_json_num(&text, s->wasm_dylink_flavor);
        /* The module's identity, decided at link time by the
           -rdynamic option (the upstream spelling, parsed into
           s->rdynamic): without it a main module is a pure
           executable and a side module a pure library; with it
           the module carries a dual identity — it may be entered
           as a program and loaded as a library alike, the way a
           native -rdynamic executable's symbols are loadable.
           The loader reads the bit as recorded; it is emitted
           only for a dual module, so a unit file written before
           this field existed reads as the pure identity its
           flavor names. */
        if (s->rdynamic) {
            wb_write(&text, ",\"dual\":1", (int)strlen(",\"dual\":1"));
        }
        wb_write(&text, ",\"mem_size\":", (int)strlen(",\"mem_size\":"));
        dy_json_num(&text, (uint32_t)sp_init);
        /* the stack span inside mem_size: every later thread's
           stack area for this module is this many bytes, and the
           field's presence marks the threaded module revision */
        wb_write(&text, ",\"stack_size\":", (int)strlen(",\"stack_size\":"));
        dy_json_num(&text, (uint32_t)wasm_stack_size(s));
        if (tls_size) {
            wb_write(&text, ",\"tls_size\":", (int)strlen(",\"tls_size\":"));
            dy_json_num(&text, (uint32_t)tls_size);
            wb_write(&text, ",\"tls_align\":", (int)strlen(",\"tls_align\":"));
            dy_json_num(&text, (uint32_t)tls_align);
            wb_write(&text, ",\"tls_template\":\"", (int)strlen(",\"tls_template\":\""));
            dy_b64(&text, (const unsigned char *)tls_template.data,
                   tls_template.len);
            wb_write(&text, "\"", 1);
        }
        wb_write(&text, ",\"mem_align\":16,\"bss_off\":", (int)strlen(",\"mem_align\":16,\"bss_off\":"));
        dy_json_num(&text, (uint32_t)bss_off);
        wb_write(&text, ",\"bss_size\":", (int)strlen(",\"bss_size\":"));
        dy_json_num(&text, (uint32_t)bss_size);
        wb_write(&text, ",\"table_size\":", (int)strlen(",\"table_size\":"));
        dy_json_num(&text, ndefined);
        wb_write(&text, ",\"needed\":[", (int)strlen(",\"needed\":["));
        for (i = 0; i < s->nb_wasm_dylink_needs; i++) {
            if (i) wb_putc(&text, ',');
            dy_json_str(&text, s->wasm_dylink_needs[i]);
        }
        /* The search directories for the needed names (the
           DT_RUNPATH analogue): an ordered list, sysroot-root
           relative, with $ORIGIN standing for this unit's own
           directory. The toolchain writes this default — the
           unit's own directory, the sysroot's lib directory,
           then the sysroot root (where units were placed before
           this field existed). The field travels with the unit:
           its owner may edit it in the manifest afterwards, no
           recompilation needed — the loader reads it as-is. */
        wb_write(&text, "],\"search_dirs\":[\"$ORIGIN\",\"lib\",\".\"",
            (int)strlen("],\"search_dirs\":[\"$ORIGIN\",\"lib\",\".\""));
        /* The GOT.func symbols static data references: the loader
           binds these eagerly (the init copies their values into
           data slots, where a later binding could not reach). */
        wb_write(&text, "],\"data_got_func\":[", (int)strlen("],\"data_got_func\":["));
        {
            int first = 1;
            for (i = 0; i < ndgots; i++) {
                int dup = 0, k;
                if (dgots[i].kind != DY_GOTFUNC) continue;
                for (k = 0; k < i; k++)
                    if (dgots[k].kind == DY_GOTFUNC &&
                        !strcmp(dgots[k].name, dgots[i].name)) {
                        dup = 1;
                        break;
                    }
                if (dup) continue;
                if (!first) wb_putc(&text, ',');
                first = 0;
                dy_json_str(&text, dgots[i].name);
            }
        }
        wb_write(&text, "],\"exports\":[", (int)strlen("],\"exports\":["));
        {
            int first = 1;
            for (i = 0; i < nb_wfuns; i++) {
                if (!wfuns[i].defined || wfuns[i].is_static ||
                    i == init_wf || i == fini_wf || i == swap_wf) continue;
                if (!first) wb_putc(&text, ',');
                first = 0;
                wb_write(&text, "{\"name\":", (int)strlen("{\"name\":"));
                dy_json_str(&text, wfuns[i].name);
                wb_write(&text, ",\"kind\":0,\"value\":", (int)strlen(",\"kind\":0,\"value\":"));
                dy_json_num(&text, wasm_defined_order(i));
                wb_putc(&text, '}');
            }
            for (i = 0; i < nvars; i++) {
                if (!first) wb_putc(&text, ',');
                first = 0;
                wb_write(&text, "{\"name\":", (int)strlen("{\"name\":"));
                dy_json_str(&text, vars[i].name);
                wb_write(&text, ",\"kind\":1,\"value\":", (int)strlen(",\"kind\":1,\"value\":"));
                dy_json_num(&text, (uint32_t)vars[i].value);
                if (vars[i].is_tls)
                    wb_write(&text, ",\"tls\":1", (int)strlen(",\"tls\":1"));
                wb_putc(&text, '}');
            }
        }
        wb_write(&text, "],\"hash\":\"", (int)strlen("],\"hash\":\""));
        wb_write(&text, hex, 64);
        wb_write(&text, "\",\"body\":\"", (int)strlen("\",\"body\":\""));
        dy_b64(&text, (const unsigned char *)mod.data, mod.len);
        wb_write(&text, "\"};\n", (int)strlen("\"};\n"));

        f = fopen(filename, "wb");
        if (!f) {
            wb_free(&text);
            wb_free(&mod);
            rc = tcc_error_noabort("wasm: could not write '%s'", filename);
            goto out;
        }
        fwrite(text.data, 1, text.len, f);
        fclose(f);
        wb_free(&text);
    }
    wb_free(&mod);
out:
    wb_free(&tls_template);
    tcc_free(gots);
    tcc_free(ctors);
    tcc_free(dtors);
    tcc_free(vars);
    tcc_free(drels);
    tcc_free(dgots);
    return rc;
}

/* ---- object files ---------------------------------------------------
 *
 * A wasm object file is an ordinary ELF32 relocatable, written by
 * the generic ELF writer: its data sections, symbol table and
 * data relocations are exactly what the generic object loader
 * merges on the native face.  What ELF cannot carry - the
 * function bodies the code generator captured, in final assembled
 * form, with their fixup lists - rides in one custom section,
 * .wasmfuncs, whose blob the generic loader offers to
 * wasm_load_object_hook after the merge; the hook internalises
 * the bodies into the loading state's function registry, and from
 * there the output stage treats them exactly like source-compiled
 * functions.
 *
 * Blob layout (all integers little-endian):
 *   header:  char magic[4] "WFN1", u32 nfuncs, u32 nsigs,
 *            u32 off_fixs, u32 off_sps, u32 off_bodies, u32 off_strs
 *            (the four offsets are the blob areas' start offsets)
 *   sigs:    nsigs x { u8 nparams, u8 ret, u8 ret2, u8 pad,
 *                      u8 params[16] }              (20 bytes each)
 *   funcs:   nfuncs x { u32 name_off, u8 defined, u8 is_static,
 *            u8 is_import, u8 sig_from_call, i32 sig (blob sig
 *            index), i32 text_off (the definition's st_value in
 *            this object's .text; -1 when undefined),
 *            u32 body_off, u32 body_len (area-relative),
 *            u32 nfixs, u32 fixs_off (area-relative record index
 *            times the record size), u32 nspfixs,
 *            u32 sps_off (area-relative) }          (40 bytes each)
 *   fixs:    per fixup { u32 pos, i32 addend, u32 name_off,
 *            i32 aux, u8 kind, u8 tclass, u8 sym_func, u8 sym_tls,
 *            u8 dead_local, u8 pad[3], u32 seg_off,
 *            i32 seg_value }                        (32 bytes each)
 *   sps:     u32 positions (the $__stack_pointer operands)
 *   bodies:  the functions' final_body bytes
 *   strs:    NUL-terminated strings (names, section names)
 *
 * A fixup's target class says how the loading side rebuilds the
 * registry identity the fixup carried at generation time:
 *   0 NAMEFN   a function resolved by name in the global namespace
 *              (an undefined reference, or a global function -
 *              defined here or elsewhere; the merged symbol table
 *              has already decided which definition wins)
 *   1 NAMEDATA a data symbol resolved by name; func stays -1
 *   2 SEG      a definition captured as section + offset (an
 *              anonymous or local data symbol): seg_off names the
 *              section, seg_value is the st_value within it, and
 *              the loader rebases both onto the merged section
 *   3 LOCALFN  a static function defined in this same object,
 *              matched by name (unique for a file-scope static
 *              within its translation unit); aux carries its
 *              text_off, which the frontend's stream offset
 *              does not make unique and the loader ignores
 *   4 SIG      a call_indirect type operand: aux is the
 *              object's own signature-table index; the loader
 *              rewrites the operand in the body to the loading
 *              state's index for the same signature and drops
 *              the record (the remaining positions shift with
 *              the operand's length change) */

#define WF_TCLASS_NAMEFN   0
#define WF_TCLASS_NAMEDATA 1
#define WF_TCLASS_SEG      2
#define WF_TCLASS_LOCALFN  3
#define WF_TCLASS_SIG      4

static void wasm_obj_write_fix(TCCState *s, WBuf *fixs, WBuf *strs,
                               WFix *x, const int *sigmap)
{
    int tclass, aux = 0;
    uint32_t name_off = wb_str_add(strs, x->name);
    uint32_t seg_off = 0;
    int32_t seg_value = 0;
    if (x->kind == WFIX_SIG) {
        tclass = WF_TCLASS_SIG;
        aux = sigmap[x->func]; /* the blob-local signature index */
    } else if (x->shndx >= 0) {
        tclass = WF_TCLASS_SEG;
        seg_off = wb_str_add(strs, s->sections[x->shndx]->name);
        seg_value = (int32_t)x->value;
    } else if (x->kind == WFIX_DYCONST) {
        /* the constant half of a dylink address pair: output
           resolves it through its DYGLOB partner's name alone */
        tclass = WF_TCLASS_NAMEDATA;
    } else if (x->func >= 0 && x->func < nb_wfuns) {
        WFunc *e = &wfuns[x->func];
        if (e->defined && e->is_static) {
            tclass = WF_TCLASS_LOCALFN;
            aux = e->text_off;
        } else
            tclass = WF_TCLASS_NAMEFN;
    } else if (x->sym_func) {
        tclass = WF_TCLASS_NAMEFN;
    } else {
        tclass = WF_TCLASS_NAMEDATA;
    }
    wb_u32le(fixs, (uint32_t)x->pos);
    wb_u32le(fixs, (uint32_t)x->addend);
    wb_u32le(fixs, name_off);
    wb_u32le(fixs, (uint32_t)aux);
    wb_putc(fixs, x->kind);
    wb_putc(fixs, tclass);
    wb_putc(fixs, x->sym_func);
    wb_putc(fixs, x->sym_tls);
    wb_putc(fixs, x->dead_local);
    wb_putc(fixs, 0); wb_putc(fixs, 0); wb_putc(fixs, 0);
    wb_u32le(fixs, seg_off);
    wb_u32le(fixs, (uint32_t)seg_value);
}

static int wasm_output_obj(TCCState *s, const char *filename)
{
    WBuf blob, frec, fixs, sps, bodies, strs;
    int i, j, nsig = 0, ret;
    int *sigmap, *sig_by_blob;
    Section *sec;
    long file_offset;

    /* map the signatures the registry uses onto a blob-local
       table (only the ones a serialized function references:
       its own signature, and the type operands of its
       indirect calls) */
    sigmap = tcc_mallocz(nb_wsigs * sizeof(int));
    for (i = 0; i < nb_wsigs; i++) sigmap[i] = -1;
    for (i = 0; i < nb_wfuns; i++) {
        if (sigmap[wfuns[i].sig] < 0)
            sigmap[wfuns[i].sig] = nsig++;
        if (wfuns[i].defined) {
            for (j = 0; j < wfuns[i].nfixs; j++)
                if (wfuns[i].fixs[j].kind == WFIX_SIG &&
                    sigmap[wfuns[i].fixs[j].func] < 0)
                    sigmap[wfuns[i].fixs[j].func] = nsig++;
        }
    }
    sig_by_blob = tcc_mallocz((nsig ? nsig : 1) * sizeof(int));
    for (i = 0; i < nb_wsigs; i++)
        if (sigmap[i] >= 0)
            sig_by_blob[sigmap[i]] = i;

    wb_init(&strs);
    wb_putc(&strs, 0); /* offset 0: the empty string */
    wb_init(&frec); wb_init(&fixs); wb_init(&sps); wb_init(&bodies);
    for (i = 0; i < nb_wfuns; i++) {
        WFunc *f = &wfuns[i];
        uint32_t name_off = wb_str_add(&strs, f->name);
        uint32_t body_off = 0, fx_off = (uint32_t)fixs.len;
        uint32_t sp_off = (uint32_t)sps.len;
        if (f->defined) {
            body_off = (uint32_t)bodies.len;
            /* a body's call_indirect operands name registry
               signatures; the blob carries its own compacted
               table, so rewrite the operands into blob indices
               (the operands are padded, the length never moves) */
            {
                int has_sig = 0;
                for (j = 0; j < f->nfixs; j++)
                    if (f->fixs[j].kind == WFIX_SIG)
                        has_sig = 1;
                if (has_sig) {
                    WBuf patched;
                    wb_init(&patched);
                    wb_write(&patched, f->final_body.data,
                             f->final_body.len);
                    for (j = 0; j < f->nfixs; j++)
                        if (f->fixs[j].kind == WFIX_SIG)
                            wb_patch_uleb5(&patched, f->fixs[j].pos,
                                           (uint32_t)sigmap[f->fixs[j].func]);
                    wb_write(&bodies, patched.data, patched.len);
                    wb_free(&patched);
                } else {
                    wb_write(&bodies, f->final_body.data,
                             f->final_body.len);
                }
            }
            for (j = 0; j < f->nfixs; j++)
                wasm_obj_write_fix(s, &fixs, &strs, &f->fixs[j], sigmap);
            for (j = 0; j < f->nspfixs; j++)
                wb_u32le(&sps, (uint32_t)f->spfixs[j]);
        }
        wb_u32le(&frec, name_off);
        wb_putc(&frec, f->defined);
        wb_putc(&frec, f->is_static);
        wb_putc(&frec, f->is_import);
        wb_putc(&frec, f->sig_from_call);
        wb_u32le(&frec, (uint32_t)sigmap[f->sig]);
        wb_u32le(&frec, (uint32_t)(f->defined ? f->text_off : -1));
        wb_u32le(&frec, body_off);
        wb_u32le(&frec, f->defined ? (uint32_t)f->final_body.len : 0);
        wb_u32le(&frec, f->defined ? (uint32_t)f->nfixs : 0);
        wb_u32le(&frec, fx_off);
        wb_u32le(&frec, f->defined ? (uint32_t)f->nspfixs : 0);
        wb_u32le(&frec, sp_off);
    }

    /* assemble the blob: header, sigs, funcs, then the areas */
    wb_init(&blob);
    wb_write(&blob, "WFN1", 4);
    wb_u32le(&blob, (uint32_t)nb_wfuns);
    wb_u32le(&blob, (uint32_t)nsig);
    {
        int hdr_fixs = blob.len; wb_u32le(&blob, 0);
        int hdr_sps = blob.len; wb_u32le(&blob, 0);
        int hdr_bodies = blob.len; wb_u32le(&blob, 0);
        int hdr_strs = blob.len; wb_u32le(&blob, 0);
        uint32_t at;
        for (i = 0; i < nsig; i++) {
            WSig *sg = &wsigs[sig_by_blob[i]];
            wb_putc(&blob, sg->nparams);
            wb_putc(&blob, sg->ret);
            wb_putc(&blob, sg->ret2);
            wb_putc(&blob, 0);
            for (j = 0; j < 16; j++)
                wb_putc(&blob, j < sg->nparams ? sg->params[j] : 0);
        }
        wb_write(&blob, frec.data, frec.len);
        at = (uint32_t)blob.len;
        memcpy(blob.data + hdr_fixs, &at, 4);
        wb_write(&blob, fixs.data, fixs.len);
        at = (uint32_t)blob.len;
        memcpy(blob.data + hdr_sps, &at, 4);
        wb_write(&blob, sps.data, sps.len);
        at = (uint32_t)blob.len;
        memcpy(blob.data + hdr_bodies, &at, 4);
        wb_write(&blob, bodies.data, bodies.len);
        at = (uint32_t)blob.len;
        memcpy(blob.data + hdr_strs, &at, 4);
        wb_write(&blob, strs.data, strs.len);
    }
    wb_free(&frec); wb_free(&fixs); wb_free(&sps);
    wb_free(&bodies); wb_free(&strs);
    tcc_free(sigmap); tcc_free(sig_by_blob);

    /* the blob rides in its own section; an object output rewrites
       the section wholesale (a state may output more than once) */
    sec = NULL;
    for (i = 1; i < s->nb_sections; i++)
        if (s->sections[i] &&
            !strcmp(s->sections[i]->name, ".wasmfuncs")) {
            sec = s->sections[i];
            break;
        }
    if (!sec)
        sec = new_section(s, ".wasmfuncs", SHT_PROGBITS, 0);
    sec->data_offset = 0;
    if (blob.len) {
        void *p = section_ptr_add(sec, blob.len);
        memcpy(p, blob.data, blob.len);
    }
    wb_free(&blob);

    /* write the ELF object through the generic writer, laying out
       section offsets the way elf_output_obj does */
    alloc_sec_names(s, 1);
    file_offset = (sizeof(ElfW(Ehdr)) + 3) & -4;
    file_offset += s->nb_sections * sizeof(ElfW(Shdr));
    for (i = 1; i < s->nb_sections; i++) {
        Section *sc = s->sections[i];
        file_offset = (file_offset + 15) & -16;
        sc->sh_offset = file_offset;
        if (sc->sh_type != SHT_NOBITS)
            file_offset += sc->sh_size;
    }
    ret = tcc_write_elf_file(s, filename, 0, NULL);
    return ret;
}

static int wasm_output_module(TCCState *s, const char *filename)
{
    WBuf mod, pay;
    FILE *f;
    int i, j, nimports = 0, ndefined = 0, total;
    addr_t data_end = 1024, sp_init, mem_bytes;

    if (s->output_type == TCC_OUTPUT_MEMORY)
        return tcc_error_noabort("wasm: -run / in-memory execution not "
                                 "supported for the wasm target");
    if (s->wasm_dylink_flavor)
        return wasm_output_dylink(s, filename);

    /* Standalone layout: TLS sections are ordinary data here,
       so classification must not see a previous dylink output's
       TLS bases (one process can produce both forms). */
    wtls_base = NULL;

    /* ---- assign final function indices: imports first ------------- */
    for (i = 0; i < nb_wfuns; i++) {
        if (wfuns[i].defined) continue;
        wfuns[i].is_import = 1;
        wfuns[i].final_index = nimports++;
    }
    for (i = 0; i < nb_wfuns; i++) {
        if (!wfuns[i].defined) continue;
        wfuns[i].final_index = nimports + ndefined++;
    }
    total = nimports + ndefined;
    if (total == 0)
        return tcc_error_noabort("wasm: no functions were compiled");

    /* ---- lay out static data sections in linear memory ------------ */
    wsec_base = tcc_mallocz(s->nb_sections * sizeof(addr_t));
    for (i = 0; i < s->nb_sections; i++) wsec_base[i] = (addr_t)-1;
    for (i = 1; i < s->nb_sections; i++) {
        Section *sec = s->sections[i];
        const char *nm = sec ? sec->name : NULL;
        if (!nm) continue;
        if (!strcmp(nm, ".rodata") || !strncmp(nm, ".rodata.", 8) ||
            !strcmp(nm, ".data") || !strncmp(nm, ".data.", 6) ||
            !strcmp(nm, ".bss") ||
            !strcmp(nm, ".tdata") || !strcmp(nm, ".tbss")) {
            /* a standalone module has exactly one thread, so its
               TLS sections are placed as ordinary data; the
               per-thread span machinery exists only in the dylink
               form (threads design §7) */
            data_end = (data_end + 15) & -16;
            wsec_base[i] = data_end;
            data_end += sec->data_offset;
        }
    }
    sp_init = ((data_end + 15) & -16) + wasm_stack_size(s);
    mem_bytes = (sp_init + 65535) & -65536;

    /* ---- apply the data-section relocations against the layout:
       the standalone layout is absolute (memory starts at 0), so
       the patched values are final ------------------------------- */
    wasm_apply_data_relocs(s, NULL, NULL, NULL, NULL);

    /* ---- patch fixups in every defined function body -------------- */
    for (i = 0; i < nb_wfuns; i++) {
        WFunc *fn = &wfuns[i];
        if (!fn->defined) continue;
        for (j = 0; j < fn->nfixs; j++) {
            WFix *x = &fn->fixs[j];
            if (x->kind == WFIX_SIG) {
                /* a call_indirect type operand: already the
                   final signature index (a session function's
                   table is the one this output writes; an
                   object function's operand was remapped when
                   the object was loaded and its record consumed
                   there, so none reaches this loop) */
                continue;
            }
            if (x->kind == WFIX_CALL) {
                WFunc *callee = NULL;
                int k;
                if (x->func >= 0 && x->func < nb_wfuns)
                    callee = &wfuns[x->func];
                else
                    for (k = 0; k < nb_wfuns; k++)
                        if (!strcmp(wfuns[k].name, x->name)) { callee = &wfuns[k]; break; }
                if (!callee)
                    return tcc_error_noabort("wasm: call to unknown function '%s'",
                                             x->name);
                wb_patch_uleb5(&fn->final_body, x->pos, callee->final_index);
            } else if (x->kind == WFIX_DYGLOB) {
                /* The dylink-shaped address materialisation:
                   global.get of a base, an i32.const, an add.
                   A standalone module's bases are all zero —
                   its data layout is absolute and its table
                   starts at 0 — so the pair resolves through
                   the module's own zero-valued base global
                   (index 1, after $__stack_pointer), with the
                   constant carrying the symbol's absolute
                   address (defined data) or its function-table
                   index (a defined or imported function), plus
                   the addend.  An imported variable has no
                   standalone provider: refuse it, the failure
                   unresolvable addresses always had here. */
                WFix *y;
                addr_t local = 0;
                int kind;
                if (j + 1 >= fn->nfixs ||
                    fn->fixs[j + 1].kind != WFIX_DYCONST)
                    return tcc_error_noabort("wasm: unpaired dylink "
                        "address fixup in function '%s'", fn->name);
                y = &fn->fixs[j + 1];
                kind = wasm_dy_classify(s, x, &local);
                if (!kind && wasm_sym_addr(s, x->name, &local) == 0)
                    kind = DY_DEFDATA; /* e.g. a TLS variable named
                                          from code: standalone lays
                                          TLS sections out as data */
                if (!kind)
                    return tcc_error_noabort("wasm: cannot resolve "
                                             "address of '%s'", x->name);
                if (kind == DY_DEFFUNC || kind == DY_GOTFUNC) {
                    int wf = x->func >= 0 ? x->func
                             : wasm_find_wfunc(x->name,
                                               kind == DY_DEFFUNC);
                    if (wf < 0)
                        return tcc_error_noabort("wasm: cannot resolve "
                                                 "address of '%s'",
                                                 x->name);
                    local = wfuns[wf].final_index;
                } else if (kind != DY_DEFDATA) {
                    return tcc_error_noabort("wasm: standalone module "
                        "cannot reference imported variable '%s'",
                        x->name);
                }
                wb_patch_uleb5(&fn->final_body, x->pos, 1);
                wb_patch_sleb5(&fn->final_body, y->pos,
                               (int32_t)(local + x->addend));
                j++;
            } else { /* WFIX_ADDR */
                addr_t a;
                if (x->func >= 0 && x->func < nb_wfuns) {
                    /* a function the fixup names directly: its
                       address is its function-table index */
                    a = wfuns[x->func].final_index;
                } else if (x->shndx >= 0) {
                    /* address from the section base assigned above
                       plus the offset captured when the fixup was
                       created (anonymous and local symbols) */
                    if (x->shndx >= s->nb_sections ||
                        wsec_base[x->shndx] == (addr_t)-1)
                        return tcc_error_noabort("wasm: cannot resolve "
                                                 "address of '%s'", x->name);
                    a = wsec_base[x->shndx] + x->value;
                } else if (x->dead_local) {
                    /* in compile-time-dead code (see WFix): the
                       symbol and its data were never emitted */
                    a = 0;
                } else if (wasm_sym_addr(s, x->name, &a) != 0) {
                    /* An undefined function symbol's address is
                       its index in the module's function table:
                       the table covers every function, imports
                       first, so an imported function's address is
                       its import index. */
                    int wf = wasm_find_wfunc(x->name, 0);
                    if (wf < 0 || wfuns[wf].defined)
                        return tcc_error_noabort("wasm: cannot resolve address of '%s'",
                                                 x->name);
                    a = wfuns[wf].final_index;
                }
                wb_patch_sleb5(&fn->final_body, x->pos, (int32_t)(a + x->addend));
            }
        }
        /* The stack-pointer operands the dylink code generation
           left as placeholders: $__stack_pointer is global 0
           here (no imported globals precede it). */
        for (j = 0; j < fn->nspfixs; j++)
            wb_patch_uleb5(&fn->final_body, fn->spfixs[j], 0);
    }

    wb_init(&mod);
    wb_write(&mod, "\0asm\x01\0\0\0", 8);

    /* ---- type section (1) ------------------------------------------ */
    wb_init(&pay);
    wb_uleb(&pay, nb_wsigs);
    for (i = 0; i < nb_wsigs; i++) {
        wb_putc(&pay, 0x60);
        wb_uleb(&pay, wsigs[i].nparams);
        for (j = 0; j < wsigs[i].nparams; j++) wb_putc(&pay, wsigs[i].params[j]);
        if (wsigs[i].ret < 0) wb_uleb(&pay, 0);
        else if (wsigs[i].ret2 < 0) { wb_uleb(&pay, 1); wb_putc(&pay, wsigs[i].ret); }
        else { wb_uleb(&pay, 2); wb_putc(&pay, wsigs[i].ret); wb_putc(&pay, wsigs[i].ret2); }
    }
    sec_begin(&mod, 1, &pay); wb_free(&pay);

    /* ---- import section (2) ---------------------------------------- */
    if (nimports) {
        wb_init(&pay);
        wb_uleb(&pay, nimports);
        for (i = 0; i < nb_wfuns; i++) {
            if (wfuns[i].defined) continue;
            wb_name(&pay, wasm_import_module(wfuns[i].name));
            wb_name(&pay, wfuns[i].name);
            wb_putc(&pay, 0x00); /* func */
            wb_uleb(&pay, wfuns[i].sig);
        }
        sec_begin(&mod, 2, &pay); wb_free(&pay);
    }

    /* ---- function section (3) -------------------------------------- */
    wb_init(&pay);
    wb_uleb(&pay, ndefined);
    for (i = 0; i < nb_wfuns; i++)
        if (wfuns[i].defined) wb_uleb(&pay, wfuns[i].sig);
    sec_begin(&mod, 3, &pay); wb_free(&pay);

    /* ---- table section (4): one funcref table, index == func index  */
    wb_init(&pay);
    wb_uleb(&pay, 1);
    wb_putc(&pay, 0x70); /* funcref */
    wb_putc(&pay, 0x00); /* limits: min only */
    wb_uleb(&pay, total);
    sec_begin(&mod, 4, &pay); wb_free(&pay);

    /* ---- memory section (5) ---------------------------------------- */
    wb_init(&pay);
    wb_uleb(&pay, 1);
    wb_putc(&pay, 0x00);
    wb_uleb(&pay, mem_bytes / 65536);
    sec_begin(&mod, 5, &pay); wb_free(&pay);

    /* ---- global section (6): $__stack_pointer (index 0), then
       the zero-valued base global (index 1) the dylink-shaped
       address materialisations resolve through ----------------- */
    wb_init(&pay);
    wb_uleb(&pay, 2);
    wb_putc(&pay, WT_I32); wb_putc(&pay, 0x01); /* mutable */
    wb_putc(&pay, 0x41); wb_sleb(&pay, (int32_t)sp_init); wb_putc(&pay, 0x0b);
    wb_putc(&pay, WT_I32); wb_putc(&pay, 0x00); /* immutable */
    wb_putc(&pay, 0x41); wb_sleb(&pay, 0); wb_putc(&pay, 0x0b);
    sec_begin(&mod, 6, &pay); wb_free(&pay);

    /* ---- export section (7) ----------------------------------------- */
    wb_init(&pay);
    {
        int nexp = 1; /* memory */
        for (i = 0; i < nb_wfuns; i++)
            if (wfuns[i].defined && !wfuns[i].is_static) nexp++;
        wb_uleb(&pay, nexp);
        wb_name(&pay, "memory"); wb_putc(&pay, 0x02); wb_uleb(&pay, 0);
        for (i = 0; i < nb_wfuns; i++) {
            if (!wfuns[i].defined || wfuns[i].is_static) continue;
            wb_name(&pay, wfuns[i].name);
            wb_putc(&pay, 0x00);
            wb_uleb(&pay, wfuns[i].final_index);
        }
    }
    sec_begin(&mod, 7, &pay); wb_free(&pay);

    /* ---- element section (9): fill the table with all functions ----- */
    wb_init(&pay);
    wb_uleb(&pay, 1);
    wb_uleb(&pay, 0); /* active, table 0 */
    wb_putc(&pay, 0x41); wb_sleb(&pay, 0); wb_putc(&pay, 0x0b); /* offset 0 */
    wb_uleb(&pay, total);
    for (i = 0; i < total; i++) wb_uleb(&pay, i);
    sec_begin(&mod, 9, &pay); wb_free(&pay);

    /* ---- code section (10) ------------------------------------------ */
    wb_init(&pay);
    wb_uleb(&pay, ndefined);
    for (i = 0; i < nb_wfuns; i++) {
        WBuf *body;
        if (!wfuns[i].defined) continue;
        body = &wfuns[i].final_body;
        /* entry size = locals vec (15 bytes: count + 7 groups) + body.
           Local index layout after the parameters (must match
           wasm-gen.c wloc_reg/wloc_fp/wloc_scratch/wloc_vec/
           wloc_pc/wloc_i64/wloc_fscratch): +0..7 i32 regs, +8..15
           f64 regs, +16..58 i32 (pseudo fp/sp slots, $fp, call
           scratch), +59..62 v128 slots, +63 i32 dispatch $pc,
           +64 i32 carry (llong add/sub), +65 i64 scratch,
           +66..105 f64 call-arg scratch */
        wb_uleb(&pay, body->len + 15);
        wb_uleb(&pay, 7);                    /* 7 local groups */
        wb_uleb(&pay, 8);  wb_putc(&pay, WT_I32); /* TCC int regs 0..7 */
        wb_uleb(&pay, 8);  wb_putc(&pay, WT_F64); /* TCC float regs 8..15 */
        wb_uleb(&pay, 43); wb_putc(&pay, WT_I32); /* pseudo fp/sp, $fp, scratch */
        wb_uleb(&pay, 4);  wb_putc(&pay, 0x7b);   /* v128 vector slots */
        wb_uleb(&pay, 2);  wb_putc(&pay, WT_I32); /* dispatch $pc, carry */
        wb_uleb(&pay, 1);  wb_putc(&pay, WT_I64); /* i64 scratch */
        wb_uleb(&pay, 40); wb_putc(&pay, WT_F64); /* f64 call-arg scratch */
        wb_write(&pay, body->data, body->len);
    }
    sec_begin(&mod, 10, &pay); wb_free(&pay);

    /* ---- data section (11) ------------------------------------------- */
    {
        int nseg = 0;
        for (i = 1; i < s->nb_sections; i++)
            if (s->sections[i] && wsec_base[i] != (addr_t)-1 && s->sections[i]->data_offset > 0 &&
                s->sections[i]->sh_type != SHT_NOBITS) nseg++;
        if (nseg) {
            wb_init(&pay);
            wb_uleb(&pay, nseg);
            for (i = 1; i < s->nb_sections; i++) {
                Section *sec = s->sections[i];
                if (!sec || wsec_base[i] == (addr_t)-1 || sec->data_offset == 0 ||
                    sec->sh_type == SHT_NOBITS) continue;
                wb_uleb(&pay, 0); /* active, memory 0 */
                wb_putc(&pay, 0x41); wb_sleb(&pay, (int32_t)wsec_base[i]);
                wb_putc(&pay, 0x0b);
                wb_uleb(&pay, sec->data_offset);
                wb_write(&pay, sec->data, sec->data_offset);
            }
            sec_begin(&mod, 11, &pay); wb_free(&pay);
        }
    }
    f = fopen(filename, "wb");
    if (!f) {
        wb_free(&mod);
        return tcc_error_noabort("wasm: could not write '%s'", filename);
    }
    fwrite(mod.data, 1, mod.len, f);
    fclose(f);
    wb_free(&mod);
    return 0;
}

/* Public entry (declared in tcc.h, called from tcc_output_file):
   enter the TCC state so the TCC_STATE_VAR macros used in this file
   (symtab_section and friends) resolve against the right state. */
/* ---- wasm import libraries ------------------------------------------
   An import library is a stub archive whose only member is a text
   table (first line "TINYC-IMPLIB-1") mapping symbols - functions
   and data alike - to the side unit that provides them:

       TINYC-IMPLIB-1
       unit libmbedtls
       sym mbedtls_aes_init
       ...

   tcc_load_archive offers every archive to wasm_implib_try_load
   first; a hit is consumed whole - the table is registered on the
   state, independent of link order and of when the symbols turn
   out undefined.  At output time, any still-undefined function
   found in the table pulls its unit into the module's needed list;
   standalone output, which has no loader, refuses such symbols
   by name.  A symbol listed by more than one import library
   keeps its first registration, in load order: the archive rule
   on the native face, where a later archive's definition of an
   already-defined symbol is not taken.  The needed list is
   emitted in that same load order, so the loader - which
   registers each unit's globals first-wins in needed order -
   serves a multiply-listed symbol from the same unit the
   link's table names. */

/* Register one symbol -> unit mapping.  A symbol listed by
   more than one source keeps its first registration, in load
   order (see the section comment above).  Shared by the import
   library parser below and the unit-manifest parser further
   down, so both spellings of a library build the same table. */
static void wasm_implib_register(TCCState *s1, const char *sym,
                                 const char *unit)
{
    int i;
    for (i = 0; i < s1->nb_wasm_implib; i++)
        if (!strcmp(s1->wasm_implib_syms[i], sym))
            return; /* already registered: the first one wins */
    s1->wasm_implib_syms = tcc_realloc(s1->wasm_implib_syms,
        (s1->nb_wasm_implib + 1) * sizeof(char *));
    s1->wasm_implib_units = tcc_realloc(s1->wasm_implib_units,
        (s1->nb_wasm_implib + 1) * sizeof(char *));
    s1->wasm_implib_syms[s1->nb_wasm_implib] = tcc_strdup(sym);
    s1->wasm_implib_units[s1->nb_wasm_implib] = tcc_strdup(unit);
    s1->nb_wasm_implib++;
}

static int wasm_implib_read_full(int fd, void *buf, long len)
{
    char *p = buf;
    while (len > 0) {
        long r = (long)read(fd, p, (size_t)len);
        if (r <= 0)
            return -1;
        p += r;
        len -= r;
    }
    return 0;
}

ST_FUNC int wasm_implib_try_load(TCCState *s1, int fd)
{
    unsigned char hdr[60];
    char sizebuf[11];
    char *buf, *p, *cur_unit = NULL;
    long size;
    int lineno;

    if (lseek(fd, 8, SEEK_SET) != 8)
        return 0;
    if (wasm_implib_read_full(fd, hdr, 60) < 0)
        return 0;
    if (memcmp(hdr + 58, "`\n", 2) != 0)
        return 0; /* not a standard archive member header */
    memcpy(sizebuf, hdr + 48, 10);
    sizebuf[10] = 0;
    size = strtol(sizebuf, NULL, 10);
    if (size < 15 || size > (1 << 24))
        return 0;
    buf = tcc_malloc(size + 1);
    if (wasm_implib_read_full(fd, buf, size) < 0) {
        tcc_free(buf);
        return 0;
    }
    buf[size] = 0;
    if (memcmp(buf, "TINYC-IMPLIB-1\n", 15) != 0) {
        tcc_free(buf);
        return 0; /* an ordinary archive: leave it to the normal path */
    }
    /* The parse below can report errors through tcc_error_noabort,
       which reads the entered state - and the archive-loading
       phase (tcc_add_file / tcc_add_library) runs outside any
       entered state, so enter it for the parse, as
       wasm_output_file does for the output phase. */
    tcc_enter_state(s1);
    p = buf + 15;
    lineno = 1;
    while (*p) {
        char *eol = strchr(p, '\n');
        char *line = p;
        int n;
        if (eol)
            *eol = 0;
        p = eol ? eol + 1 : p + strlen(p);
        lineno++;
        n = (int)strlen(line);
        while (n > 0 && (line[n - 1] == ' ' || line[n - 1] == '\t' ||
                         line[n - 1] == '\r'))
            line[--n] = 0;
        if (!*line)
            continue;
        if (!strncmp(line, "unit ", 5) && line[5]) {
            cur_unit = line + 5;
        } else if (!strncmp(line, "sym ", 4) && line[4]) {
            const char *sym = line + 4;
            if (!cur_unit) {
                tcc_error_noabort("wasm import library: 'sym %s' before "
                                  "any 'unit' line", sym);
                goto fail;
            }
            wasm_implib_register(s1, sym, cur_unit);
        } else {
            tcc_error_noabort("wasm import library: malformed line %d",
                              lineno);
            goto fail;
        }
    }
    tcc_free(buf);
    tcc_exit_state(s1);
    return 1;
fail:
    tcc_free(buf);
    tcc_exit_state(s1);
    return -1;
}

static const char *wasm_implib_lookup(TCCState *s, const char *sym)
{
    int i;
    for (i = 0; i < s->nb_wasm_implib; i++)
        if (!strcmp(s->wasm_implib_syms[i], sym))
            return s->wasm_implib_units[i];
    return NULL;
}

static int wasm_implib_note_symbol(TCCState *s, const char *name)
{
    const char *unit = wasm_implib_lookup(s, name);
    int j;
    if (!unit)
        return 0;
    if (!s->wasm_dylink_flavor) {
        tcc_error_noabort("wasm: '%s' is provided by the side unit "
            "'%s' (import library), which needs a loadable module - "
            "set the output type before compiling", name, unit);
        return -1;
    }
    for (j = 0; j < s->nb_wasm_dylink_needs; j++)
        if (!strcmp(s->wasm_dylink_needs[j], unit))
            return 0;
    s->wasm_dylink_needs = tcc_realloc(s->wasm_dylink_needs,
        (s->nb_wasm_dylink_needs + 1) * sizeof(char *));
    s->wasm_dylink_needs[s->nb_wasm_dylink_needs++] = tcc_strdup(unit);
    return 0;
}

/* The load-order rank of a unit: the index of its first entry
   in the import-library registration table.  Every needed unit
   came in through wasm_implib_note_symbol, so every one has a
   rank. */
static int wasm_implib_unit_rank(TCCState *s, const char *unit)
{
    int i;
    for (i = 0; i < s->nb_wasm_implib; i++)
        if (!strcmp(s->wasm_implib_units[i], unit))
            return i;
    return s->nb_wasm_implib;
}

static int wasm_implib_apply_needs(TCCState *s)
{
    int i, j;
    if (!s->nb_wasm_implib)
        return 0;
    /* The backend's undefined references live in three places,
       the same places the output stage itself reads them from:
       the function registry (called functions), the per-function
       fixup lists (address materialisations of functions and
       variables alike), and the ELF symtab (data-section
       relocations naming undefined symbols).  A guest may pull a
       unit in through any of them - a variable-only reference
       owes the need just the same. */
    for (i = 0; i < nb_wfuns; i++) {
        if (wfuns[i].defined)
            continue;
        if (wasm_implib_note_symbol(s, wfuns[i].name) < 0)
            return -1;
    }
    for (i = 0; i < nb_wfuns; i++) {
        WFunc *fn = &wfuns[i];
        if (!fn->defined)
            continue;
        for (j = 0; j < fn->nfixs; j++) {
            WFix *x = &fn->fixs[j];
            int idx, wf;
            if (x->kind == WFIX_SIG)
                continue; /* names no symbol */
            if (x->shndx >= 0 || x->dead_local)
                continue; /* captured a definition at creation */
            idx = wasm_symtab_find(x->name);
            if (idx > 0) {
                ElfSym *es = &((ElfSym *)symtab_section->data)[idx];
                if (es->st_shndx != SHN_UNDEF)
                    continue; /* defined in a section of this module */
            }
            wf = wasm_find_wfunc(x->name, 0);
            if (wf >= 0 && wfuns[wf].defined)
                continue;
            if (wasm_implib_note_symbol(s, x->name) < 0)
                return -1;
        }
    }
    if (symtab_section && symtab_section->data) {
        int nb = (int)(symtab_section->data_offset / sizeof(ElfSym));
        for (i = 0; i < nb; i++) {
            ElfSym *es = &((ElfSym *)symtab_section->data)[i];
            const char *name;
            if (es->st_shndx != SHN_UNDEF || !es->st_name)
                continue;
            name = (const char *)symtab_section->link->data + es->st_name;
            if (wasm_implib_note_symbol(s, name) < 0)
                return -1;
        }
    }
    /* The scans above note units in reference order; the needed
       list itself is in import-library load order (insertion
       sort by registration rank - the list is a handful of
       units).  The loader registers each unit's globals
       first-wins in needed order, so this ordering is what
       makes a symbol listed by two import libraries resolve to
       the first library's unit at run time as well as at link
       time. */
    for (i = 1; i < s->nb_wasm_dylink_needs; i++) {
        char *unit = s->wasm_dylink_needs[i];
        int rank = wasm_implib_unit_rank(s, unit);
        for (j = i - 1; j >= 0; j--) {
            if (wasm_implib_unit_rank(s, s->wasm_dylink_needs[j]) <= rank)
                break;
            s->wasm_dylink_needs[j + 1] = s->wasm_dylink_needs[j];
        }
        s->wasm_dylink_needs[j + 1] = unit;
    }
    return 0;
}

/* ---- side units as link inputs --------------------------------------
   A side unit named directly - as an explicit file argument or as
   a -l candidate (lib<name>.tinyc.js, tried before lib<name>.a in
   the same directory, as the .so form precedes the .a form on the
   native face) - is consumed through its manifest, the way a
   native shared library is consumed through its own symbol table:
   no import library has to be generated from the unit first.

   The manifest is a JSON object at the head of the envelope: the
   registry preamble, then the object, with its "exports" array
   ahead of the base64 body in every writer (the dylink writer in
   this file, gen-js-lib-units.mjs, the test suite's hybrid
   builder).  The scan below therefore reads the head of the file
   and stops at the end of the exports array; the body is never
   read, let alone decoded.  Each export of kind 0 (function) or
   1 (data) is registered through wasm_implib_register, so a unit
   named directly and the same unit named through its import
   library produce the same table, the same
   first-registration-wins rule and the same needed list.

   The registered unit name is the file's basename minus a
   trailing ".tinyc.js" - the name the import-library writer is
   given for the same unit (writeImportLibrary is called with
   'libhybrid' for libhybrid.tinyc.js) - which the loader
   resolves beside the product through its library-name forms.
   The envelope's own registry key is not used: a build may have
   named an output path there, while the name the loader must
   find is the file's. */

typedef struct WUnitScan {
    int fd;
    int pb; /* pushed-back byte, -1 when none */
    unsigned char buf[4096];
    long len, pos;
    int eof;
} WUnitScan;

static int wus_getc(WUnitScan *sc)
{
    if (sc->pb >= 0) {
        int c = sc->pb;
        sc->pb = -1;
        return c;
    }
    if (sc->pos >= sc->len) {
        if (sc->eof)
            return -1;
        sc->len = (long)read(sc->fd, sc->buf, sizeof sc->buf);
        sc->pos = 0;
        if (sc->len <= 0) {
            sc->len = 0;
            sc->eof = 1;
            return -1;
        }
    }
    return sc->buf[sc->pos++];
}

static void wus_ungetc(WUnitScan *sc, int c)
{
    sc->pb = c;
}

static int wus_next_nonws(WUnitScan *sc)
{
    int c;
    do {
        c = wus_getc(sc);
    } while (c == ' ' || c == '\t' || c == '\n' || c == '\r');
    return c;
}

/* Read a JSON string; the opening quote is already consumed.
   Returns a tcc_malloc'd decoded copy, or NULL on malformed
   input.  Escapes are decoded one level; a \uXXXX sequence
   collapses to '?' (export names are C or JS identifiers and
   never carry one, and the hex digits are consumed either way
   so the scan stays in sync). */
static char *wus_read_string(WUnitScan *sc)
{
    char *out = NULL;
    long n = 0, cap = 0;
    for (;;) {
        int c = wus_getc(sc);
        if (c < 0) {
            tcc_free(out);
            return NULL;
        }
        if (c == '"')
            break;
        if (c == '\\') {
            c = wus_getc(sc);
            if (c < 0) {
                tcc_free(out);
                return NULL;
            }
            switch (c) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'u': {
                int i;
                for (i = 0; i < 4; i++)
                    if (wus_getc(sc) < 0) {
                        tcc_free(out);
                        return NULL;
                    }
                c = '?';
                break;
            }
            default: break; /* \" \\ \/ keep the escaped char */
            }
        }
        if (n + 1 >= cap) {
            cap = cap ? cap * 2 : 64;
            out = tcc_realloc(out, (size_t)cap);
        }
        out[n++] = (char)c;
    }
    if (n + 1 >= cap)
        out = tcc_realloc(out, (size_t)(n + 1));
    out[n] = 0;
    return out;
}

/* Skip a JSON value whose first byte is c: strings whole,
   objects and arrays by depth (strings inside skipped whole),
   numbers and literals up to the next delimiter.
   0 ok, -1 malformed. */
static int wus_skip_value(WUnitScan *sc, int c)
{
    if (c == '"') {
        char *s = wus_read_string(sc);
        if (!s)
            return -1;
        tcc_free(s);
        return 0;
    }
    if (c == '{' || c == '[') {
        int depth = 1;
        while (depth > 0) {
            c = wus_getc(sc);
            if (c < 0)
                return -1;
            if (c == '"') {
                char *s = wus_read_string(sc);
                if (!s)
                    return -1;
                tcc_free(s);
            } else if (c == '{' || c == '[') {
                depth++;
            } else if (c == '}' || c == ']') {
                depth--;
            }
        }
        return 0;
    }
    while (c >= 0 && c != ',' && c != '}' && c != ']' &&
           c != ' ' && c != '\t' && c != '\n' && c != '\r')
        c = wus_getc(sc);
    if (c >= 0)
        wus_ungetc(sc, c);
    return c < 0 ? -1 : 0;
}

/* Read a scalar token (a number or literal) whose first byte is
   c into buf, NUL-terminated.  0 ok, -1 malformed. */
static int wus_read_scalar(WUnitScan *sc, int c, char *buf, int bufsize)
{
    int n = 0;
    while (c >= 0 && c != ',' && c != '}' && c != ']' &&
           c != ' ' && c != '\t' && c != '\n' && c != '\r') {
        if (n < bufsize - 1)
            buf[n++] = (char)c;
        c = wus_getc(sc);
    }
    if (c >= 0)
        wus_ungetc(sc, c);
    buf[n] = 0;
    return c < 0 ? -1 : 0;
}

/* Parse one export entry object (its '{' is consumed) and
   register it when it names a function (kind 0) or data
   (kind 1) export - the same subset the import-library writer
   carries.  0 ok, -1 malformed. */
static int wasm_unit_parse_entry(TCCState *s1, WUnitScan *sc,
                                 const char *unit)
{
    char *name = NULL;
    long kind = -1;
    for (;;) {
        int c = wus_next_nonws(sc);
        char *key;
        if (c == '}')
            break;
        if (c == ',')
            continue;
        if (c != '"')
            goto malformed;
        key = wus_read_string(sc);
        if (!key)
            goto malformed;
        c = wus_next_nonws(sc);
        if (c != ':') {
            tcc_free(key);
            goto malformed;
        }
        c = wus_next_nonws(sc);
        if (c < 0) {
            tcc_free(key);
            goto malformed;
        }
        if (!strcmp(key, "name") && c == '"') {
            tcc_free(name);
            name = wus_read_string(sc);
            if (!name) {
                tcc_free(key);
                goto malformed;
            }
        } else if (!strcmp(key, "kind")) {
            char tok[32];
            if (wus_read_scalar(sc, c, tok, sizeof tok) < 0) {
                tcc_free(key);
                goto malformed;
            }
            kind = strtol(tok, NULL, 10);
        } else if (wus_skip_value(sc, c) < 0) {
            tcc_free(key);
            goto malformed;
        }
        tcc_free(key);
    }
    if (name && (kind == 0 || kind == 1))
        wasm_implib_register(s1, name, unit);
    tcc_free(name);
    return 0;
malformed:
    tcc_free(name);
    return -1;
}

/* Parse the exports array (its '[' is consumed) up to and
   including the closing ']'.  0 ok, -1 malformed. */
static int wasm_unit_parse_exports(TCCState *s1, WUnitScan *sc,
                                   const char *unit)
{
    for (;;) {
        int c = wus_next_nonws(sc);
        if (c == ']')
            return 0;
        if (c == ',')
            continue;
        if (c != '{')
            return -1;
        if (wasm_unit_parse_entry(s1, sc, unit) < 0)
            return -1;
    }
}

/* Offer a link input to the unit loader (declared in tcc.h,
   called from tcc_add_binary under TCC_TARGET_WASM32):
   1 = the file was a side unit and its exports are registered;
   0 = not a unit - the fd is rewound and the file is left to
   the other loaders; -1 = a unit whose manifest is malformed
   or of an unsupported version (error already reported). */
ST_FUNC int wasm_unit_try_load(TCCState *s1, const char *filename, int fd)
{
    static const char preamble[] =
        "globalThis.__TINYC_DYLINK_REGISTRY__ ??= Object.create(null);\n"
        "globalThis.__TINYC_DYLINK_REGISTRY__[";
    WUnitScan sc;
    char unitbuf[1024];
    const char *base;
    size_t n;
    int i, c, ret = -1;

    /* The sniff: the envelope preamble, byte for byte.  Every
       unit writer emits it and nothing else in the link's input
       set begins with it, so a mismatch costs one short read. */
    if (lseek(fd, 0, SEEK_SET) != 0)
        return 0;
    memset(&sc, 0, sizeof sc);
    sc.fd = fd;
    sc.pb = -1;
    for (i = 0; preamble[i]; i++) {
        if (wus_getc(&sc) != (unsigned char)preamble[i]) {
            lseek(fd, 0, SEEK_SET);
            return 0; /* not a unit */
        }
    }
    /* From here the file is a unit; a broken one is an error,
       not a fall-through.  The parse can report errors through
       tcc_error_noabort, which reads the entered state, and the
       file-loading phase runs outside any entered state - enter
       it, as wasm_implib_try_load does. */
    tcc_enter_state(s1);
    /* The unit name: the file's basename minus a trailing
       ".tinyc.js" (see the section comment). */
    base = strrchr(filename, '/');
    base = base ? base + 1 : filename;
    n = strlen(base);
    if (n >= sizeof unitbuf)
        n = sizeof unitbuf - 1;
    memcpy(unitbuf, base, n);
    unitbuf[n] = 0;
    if (n > 9 && !strcmp(unitbuf + n - 9, ".tinyc.js"))
        unitbuf[n - 9] = 0;
    /* The registry key string: skipped.  The registered name
       comes from the file name, not from the key the unit was
       built under. */
    c = wus_next_nonws(&sc);
    if (c != '"')
        goto malformed;
    {
        char *key = wus_read_string(&sc);
        if (!key)
            goto malformed;
        tcc_free(key);
    }
    c = wus_next_nonws(&sc);
    if (c != ']')
        goto malformed;
    c = wus_next_nonws(&sc);
    if (c != '=')
        goto malformed;
    c = wus_next_nonws(&sc);
    if (c != '{')
        goto malformed;
    /* The manifest object: walk its members to "exports",
       checking a "version" member met on the way (every writer
       puts it first). */
    for (;;) {
        char *key;
        c = wus_next_nonws(&sc);
        if (c == '}')
            break; /* no exports member: not a loadable unit */
        if (c == ',')
            continue;
        if (c != '"')
            goto malformed;
        key = wus_read_string(&sc);
        if (!key)
            goto malformed;
        c = wus_next_nonws(&sc);
        if (c != ':') {
            tcc_free(key);
            goto malformed;
        }
        c = wus_next_nonws(&sc);
        if (c < 0) {
            tcc_free(key);
            goto malformed;
        }
        if (!strcmp(key, "exports") && c == '[') {
            tcc_free(key);
            if (wasm_unit_parse_exports(s1, &sc, unitbuf) < 0)
                goto malformed;
            ret = 1;
            goto out;
        }
        if (!strcmp(key, "version")) {
            char tok[32];
            long v;
            int bad = wus_read_scalar(&sc, c, tok, sizeof tok) < 0;
            v = bad ? -1 : strtol(tok, NULL, 10);
            tcc_free(key);
            if (bad)
                goto malformed;
            if (v != 1) {
                tcc_error_noabort("wasm: unit '%s': unsupported "
                    "manifest version %ld", filename, v);
                goto out;
            }
            continue;
        }
        if (wus_skip_value(&sc, c) < 0) {
            tcc_free(key);
            goto malformed;
        }
        tcc_free(key);
    }
    tcc_error_noabort("wasm: unit '%s': manifest carries no "
        "exports table", filename);
    goto out;
malformed:
    tcc_error_noabort("wasm: unit '%s': malformed manifest", filename);
out:
    tcc_exit_state(s1);
    return ret;
}

/* ---- object-file loading --------------------------------------------
 * The generic object loader merges a wasm object's ELF face
 * (sections, symbols, data relocations) and then offers the
 * merged .wasmfuncs blob to wasm_load_object_hook (patched into
 * tcc_load_object_file).  The blob's functions are internalised
 * into the registry under the identity rules the code generator
 * itself keeps: a definition the merged symbol table points at
 * (name + text offset) claims the global entry of its name, a
 * static gets a fresh translation-unit serial, an undefined
 * declaration adopts a prototype signature over a call-site one.
 * Fixups are rebuilt with the registry indices of those entries,
 * so the output stage cannot tell a loaded function from a
 * source-compiled one. */

typedef struct WBlobFunc {
    const char *name;
    int defined, is_static, is_import, sig_from_call;
    int sig;          /* registry signature index */
    int32_t text_off; /* the definition's offset in the object's
                         own .text; -1 when undefined */
    const unsigned char *body;
    uint32_t body_len;
    const unsigned char *fixs; /* first fixup record (32 bytes each) */
    uint32_t nfixs;
    const uint32_t *spfixs;
    uint32_t nspfixs;
    int reg;          /* registry index once internalised, else -1 */
} WBlobFunc;

static uint32_t wb_rd32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static WFunc *wasm_reg_new_entry(const char *name)
{
    WFunc *f;
    if (nb_wfuns >= WASM_MAX_WFUNS)
        return NULL;
    f = &wfuns[nb_wfuns++];
    memset(f, 0, sizeof *f);
    f->name = tcc_strdup(name);
    f->tu = -1;
    f->text_off = -1;
    f->final_index = -1;
    wb_init(&f->final_body);
    return f;
}

/* the global-namespace registry entry for a name, or -1 */
static int wasm_reg_find_global(const char *name)
{
    int i;
    for (i = 0; i < nb_wfuns; i++)
        if (wfuns[i].tu < 0 && !strcmp(wfuns[i].name, name))
            return i;
    return -1;
}

static void wasm_reg_fill_sig(WFunc *f, int sig)
{
    f->sig = sig;
    f->nparams = wsigs[sig].nparams;
    f->rettype = wsigs[sig].ret;
    f->rettype2 = wsigs[sig].ret2;
}

/* fetch a string from the blob's string area, bounds-checked */
static const char *wasm_blob_str(const unsigned char *blob,
                                 uint32_t blob_len, uint32_t strs_at,
                                 uint32_t off)
{
    const char *p;
    if (strs_at + off >= blob_len)
        return NULL;
    p = (const char *)blob + strs_at + off;
    if (!memchr(p, 0, blob_len - (strs_at + off)))
        return NULL;
    return p;
}

static int wasm_blob_internalise(TCCState *s, const unsigned char *blob,
                                 uint32_t blob_len, addr_t text_base,
                                 int nb_sec, ElfW(Shdr) *shdr,
                                 const char *shstrtab,
                                 const int *sec_shnum,
                                 const unsigned long *sec_offset)
{
    uint32_t nfuncs, nsigs, off_fixs, off_sps, off_bodies, off_strs;
    uint32_t sigs_at, funcs_at, i, k;
    int *sig_reg = NULL;
    WBlobFunc *funcs = NULL;
    int tu, rc = -1;

    if (blob_len < 28 || memcmp(blob, "WFN1", 4))
        goto malformed;
    nfuncs = wb_rd32(blob + 4);
    nsigs = wb_rd32(blob + 8);
    off_fixs = wb_rd32(blob + 12);
    off_sps = wb_rd32(blob + 16);
    off_bodies = wb_rd32(blob + 20);
    off_strs = wb_rd32(blob + 24);
    sigs_at = 28;
    funcs_at = sigs_at + nsigs * 20;
    if (funcs_at > blob_len || funcs_at + nfuncs * 40 > blob_len ||
        off_fixs > blob_len || off_sps > blob_len ||
        off_bodies > blob_len || off_strs > blob_len)
        goto malformed;

    sig_reg = tcc_mallocz((nsigs ? nsigs : 1) * sizeof(int));
    for (i = 0; i < nsigs; i++) {
        const unsigned char *sp = blob + sigs_at + i * 20;
        int params[16], np = sp[0], m;
        if (np > 16)
            goto malformed;
        for (m = 0; m < np; m++)
            params[m] = sp[4 + m];
        sig_reg[i] = wasm_intern_sig_full(np, params,
                                          (int8_t)sp[1], (int8_t)sp[2]);
    }

    funcs = tcc_mallocz((nfuncs ? nfuncs : 1) * sizeof(WBlobFunc));
    for (i = 0; i < nfuncs; i++) {
        const unsigned char *fr = blob + funcs_at + i * 40;
        WBlobFunc *bf = &funcs[i];
        uint32_t body_off, fx_off, sp_off;
        bf->name = wasm_blob_str(blob, blob_len, off_strs,
                                 wb_rd32(fr));
        if (!bf->name)
            goto malformed;
        bf->defined = fr[4];
        bf->is_static = fr[5];
        bf->is_import = fr[6];
        bf->sig_from_call = fr[7];
        if ((int32_t)wb_rd32(fr + 8) < 0 ||
            wb_rd32(fr + 8) >= nsigs)
            goto malformed;
        bf->sig = sig_reg[wb_rd32(fr + 8)];
        bf->text_off = (int32_t)wb_rd32(fr + 12);
        body_off = wb_rd32(fr + 16);
        bf->body_len = wb_rd32(fr + 20);
        bf->nfixs = wb_rd32(fr + 24);
        fx_off = wb_rd32(fr + 28);
        bf->nspfixs = wb_rd32(fr + 32);
        sp_off = wb_rd32(fr + 36);
        bf->reg = -1;
        if (!bf->defined)
            continue;
        if (off_bodies + body_off + bf->body_len > blob_len ||
            off_fixs + fx_off + bf->nfixs * 32 > blob_len ||
            off_sps + sp_off + bf->nspfixs * 4 > blob_len)
            goto malformed;
        bf->body = blob + off_bodies + body_off;
        bf->fixs = blob + off_fixs + fx_off;
        bf->spfixs = (const uint32_t *)(blob + off_sps + sp_off);
    }

    wasm_registry_prepare_load(s);
    tu = wasm_registry_fresh_tu();

    /* pass 1: definitions.  A global definition is internalised
       only when the merged symbol table points at this object's
       definition of the name (the generic merge has already
       applied the native rules - a strong definition over a
       weak one, an error on two strong ones); a static always
       belongs to this object alone. */
    for (i = 0; i < nfuncs; i++) {
        WBlobFunc *bf = &funcs[i];
        WFunc *f;
        int reg, fresh = 0;
        if (!bf->defined)
            continue;
        if (bf->is_static) {
            f = wasm_reg_new_entry(bf->name);
            if (!f)
                goto too_many;
            f->tu = tu;
            f->is_static = 1;
            reg = (int)(f - wfuns);
            fresh = 1;
        } else {
            int idx = wasm_symtab_find(bf->name);
            ElfSym *es;
            if (idx <= 0)
                goto malformed;
            es = &((ElfSym *)symtab_section->data)[idx];
            if (es->st_shndx == SHN_UNDEF ||
                es->st_value != text_base + (addr_t)bf->text_off)
                continue; /* another definition won the merge */
            reg = wasm_reg_find_global(bf->name);
            if (reg >= 0) {
                f = &wfuns[reg];
                if (f->defined)
                    continue; /* this definition, already in */
            } else {
                f = wasm_reg_new_entry(bf->name);
                if (!f)
                    goto too_many;
                reg = (int)(f - wfuns);
                fresh = 1;
            }
        }
        if (fresh) {
            wasm_reg_fill_sig(f, bf->sig);
            f->sig_from_call = bf->sig_from_call;
        } else if (f->sig_from_call && !bf->sig_from_call) {
            /* a prototype-grade signature supersedes the
               call-site one the entry was interned with */
            wasm_reg_fill_sig(f, bf->sig);
            f->sig_from_call = 0;
        }
        f->defined = 1;
        f->is_import = 0;
        f->text_off = (int)(text_base + (addr_t)bf->text_off);
        wb_write(&f->final_body, bf->body, (int)bf->body_len);
        if (bf->nspfixs) {
            f->spfixs = tcc_malloc(bf->nspfixs * sizeof(int));
            memcpy(f->spfixs, bf->spfixs,
                   bf->nspfixs * sizeof(int));
            f->nspfixs = f->spfixcap = (int)bf->nspfixs;
        }
        bf->reg = reg;
    }

    /* pass 2: undefined declarations - create the global entry a
       reference will bind to, or complete the one that exists */
    for (i = 0; i < nfuncs; i++) {
        WBlobFunc *bf = &funcs[i];
        WFunc *f;
        int reg;
        if (bf->defined)
            continue;
        reg = wasm_reg_find_global(bf->name);
        if (reg < 0) {
            f = wasm_reg_new_entry(bf->name);
            if (!f)
                goto too_many;
            reg = (int)(f - wfuns);
            wasm_reg_fill_sig(f, bf->sig);
            f->sig_from_call = bf->sig_from_call;
            f->is_import = bf->is_import;
        } else {
            f = &wfuns[reg];
            if (!f->defined) {
                if (f->sig_from_call && !bf->sig_from_call) {
                    wasm_reg_fill_sig(f, bf->sig);
                    f->sig_from_call = 0;
                }
                if (bf->is_import)
                    f->is_import = 1;
            }
        }
        bf->reg = reg;
    }

    /* pass 3: rebuild the fixup lists of the internalised
       definitions, with the registry identities resolved above.
       SIG records are consumed here instead: the call_indirect
       type operand they name is rewritten in the body from the
       object's signature index to the loading state's, and
       every later position (the other fixups, the stack
       operands) shifts by the operands' length change. */
    for (i = 0; i < nfuncs; i++) {
        WBlobFunc *bf = &funcs[i];
        WFunc *f;
        uint32_t nsigfx = 0, nkeep = 0, w;
        int32_t *sg_pos = NULL, *sg_old = NULL, *sg_new = NULL;
        if (!bf->defined || bf->reg < 0 || !bf->nfixs)
            continue;
        f = &wfuns[bf->reg];
        for (k = 0; k < bf->nfixs; k++) {
            const unsigned char *fx = bf->fixs + k * 32;
            if (fx[16] == WFIX_SIG && fx[17] == WF_TCLASS_SIG)
                nsigfx++;
            else
                nkeep++;
        }
        if (nsigfx) {
            uint32_t m;
            sg_pos = tcc_mallocz(nsigfx * sizeof(int32_t));
            sg_old = tcc_mallocz(nsigfx * sizeof(int32_t));
            sg_new = tcc_mallocz(nsigfx * sizeof(int32_t));
            m = 0;
            for (k = 0; k < bf->nfixs; k++) {
                const unsigned char *fx = bf->fixs + k * 32;
                int32_t aux;
                if (!(fx[16] == WFIX_SIG && fx[17] == WF_TCLASS_SIG))
                    continue;
                aux = (int32_t)wb_rd32(fx + 12);
                if (aux < 0 || (uint32_t)aux >= nsigs)
                    goto malformed;
                sg_pos[m] = (int32_t)wb_rd32(fx);
                sg_old[m] = aux;
                sg_new[m] = sig_reg[aux];
                m++;
            }
            /* the operands appear in body order; verify each
               one still decodes to the recorded index */
            for (k = 0; k < nsigfx; k++) {
                const unsigned char *bp = f->final_body.data + sg_pos[k];
                const unsigned char *end = f->final_body.data +
                                           f->final_body.len;
                uint32_t v = 0;
                int shift = 0;
                if (bp >= end)
                    goto malformed;
                for (;;) {
                    unsigned char c;
                    if (bp >= end)
                        goto malformed;
                    c = *bp++;
                    v |= (uint32_t)(c & 0x7f) << shift;
                    if (!(c & 0x80))
                        break;
                    shift += 7;
                    if (shift > 28)
                        goto malformed;
                }
                if ((int32_t)v != sg_old[k])
                    goto malformed;
                sg_old[k] = (int32_t)(bp - (f->final_body.data +
                                             sg_pos[k])); /* length */
            }
        }
        /* position of a body offset after the SIG rewrites */
        f->fixs = tcc_mallocz((nkeep ? nkeep : 1) * sizeof(WFix));
        f->nfixs = f->fixcap = (int)nkeep;
        w = 0;
        for (k = 0; k < bf->nfixs; k++) {
            const unsigned char *fx = bf->fixs + k * 32;
            WFix *x;
            const char *nm = wasm_blob_str(blob, blob_len, off_strs,
                                           wb_rd32(fx + 8));
            int32_t aux = (int32_t)wb_rd32(fx + 12);
            int tclass = fx[17];
            uint32_t m;
            if (fx[16] == WFIX_SIG && tclass == WF_TCLASS_SIG)
                continue;
            x = &f->fixs[w++];
            if (!nm)
                goto malformed;
            x->pos = (int)wb_rd32(fx);
            {
                /* the comparison uses the record's own position:
                   the running total would move the goalposts
                   for the later operands */
                int orig_pos = x->pos;
                for (m = 0; m < nsigfx; m++) {
                    int32_t nl = 1, v = sg_new[m];
                    while (v >= 0x80) { nl++; v >>= 7; }
                    if (sg_pos[m] + sg_old[m] <= orig_pos)
                        x->pos += nl - sg_old[m];
                }
            }
            x->addend = (int32_t)wb_rd32(fx + 4);
            x->name = tcc_strdup(nm);
            x->kind = fx[16];
            x->sym_func = fx[18];
            x->sym_tls = fx[19];
            x->dead_local = fx[20];
            x->func = -1;
            x->shndx = -1;
            x->value = 0;
            switch (tclass) {
            case WF_TCLASS_NAMEFN: {
                int reg = wasm_reg_find_global(x->name);
                if (reg < 0)
                    goto malformed;
                x->func = reg;
                break;
            }
            case WF_TCLASS_NAMEDATA:
                break;
            case WF_TCLASS_SEG: {
                const char *segname = wasm_blob_str(blob, blob_len,
                                            off_strs, wb_rd32(fx + 24));
                int si;
                if (!segname)
                    goto malformed;
                for (si = 1; si < nb_sec; si++) {
                    if (sec_shnum[si] < 0)
                        continue;
                    if (!strcmp(shstrtab + shdr[si].sh_name, segname))
                        break;
                }
                if (si >= nb_sec)
                    goto malformed;
                x->shndx = sec_shnum[si];
                x->value = (addr_t)sec_offset[si] +
                           (addr_t)(int32_t)wb_rd32(fx + 28);
                break;
            }
            case WF_TCLASS_LOCALFN: {
                /* a static function defined in this same object.
                   It is matched by name: a file-scope static's
                   name is unique within its translation unit.
                   The text offset the serialiser also carries
                   is not an identity - the frontend's stream
                   offset can coincide for two definitions. */
                uint32_t m;
                int reg = -1;
                (void)aux;
                for (m = 0; m < nfuncs; m++)
                    if (funcs[m].defined && funcs[m].is_static &&
                        !strcmp(funcs[m].name, x->name)) {
                        reg = funcs[m].reg;
                        break;
                    }
                if (reg < 0)
                    goto malformed;
                x->func = reg;
                break;
            }
            default:
                goto malformed;
            }
        }
        if (nsigfx) {
            /* rebuild the body with the remapped operands and
               shift the stack-operand positions the same way */
            WBuf nb;
            uint32_t src = 0, m;
            int j2;
            wb_init(&nb);
            for (m = 0; m < nsigfx; m++) {
                wb_write(&nb, f->final_body.data + src,
                         sg_pos[m] - (int32_t)src);
                wb_uleb(&nb, (uint32_t)sg_new[m]);
                src = (uint32_t)(sg_pos[m] + sg_old[m]);
            }
            wb_write(&nb, f->final_body.data + src,
                     f->final_body.len - (int)src);
            tcc_free(f->final_body.data);
            f->final_body = nb;
            for (j2 = 0; j2 < f->nspfixs; j2++) {
                int orig_p = f->spfixs[j2];
                int p = orig_p;
                for (m = 0; m < nsigfx; m++) {
                    int32_t nl = 1, v = sg_new[m];
                    while (v >= 0x80) { nl++; v >>= 7; }
                    if (sg_pos[m] + sg_old[m] <= orig_p)
                        p += nl - sg_old[m];
                }
                f->spfixs[j2] = p;
            }
            tcc_free(sg_pos);
            tcc_free(sg_old);
            tcc_free(sg_new);
        }
    }
    rc = 0;
    goto out;
malformed:
    rc = tcc_error_noabort("wasm: malformed .wasmfuncs section "
                           "in object file");
    goto out;
too_many:
    rc = tcc_error_noabort("wasm: too many functions");
out:
    tcc_free(sig_reg);
    tcc_free(funcs);
    return rc;
}

/* Called from tcc_load_object_file (patched in) after the generic
   merge of a wasm object: sec_shnum/sec_offset describe, per file
   section, the state section it merged into and the offset its
   content landed at.  An object without a .wasmfuncs section is
   an ordinary data-only object and is left alone. */
ST_FUNC int wasm_load_object_hook(TCCState *s1, int nb_sec,
                                  ElfW(Shdr) *shdr,
                                  const char *shstrtab,
                                  const int *sec_shnum,
                                  const unsigned long *sec_offset)
{
    int i, blob_sec = -1, rc;
    addr_t text_base = 0;
    Section *bsec;
    for (i = 1; i < nb_sec; i++) {
        const char *nm;
        if (sec_shnum[i] < 0 || shdr[i].sh_type != SHT_PROGBITS)
            continue;
        nm = shstrtab + shdr[i].sh_name;
        if (!strcmp(nm, ".wasmfuncs"))
            blob_sec = i;
        else if (!strcmp(nm, ".text"))
            text_base = (addr_t)sec_offset[i];
    }
    if (blob_sec < 0)
        return 0;
    bsec = s1->sections[sec_shnum[blob_sec]];
    /* the internalisation reports errors through tcc_error_noabort
       and reads the entered state's sections, like the output
       phase does */
    tcc_enter_state(s1);
    rc = wasm_blob_internalise(s1, bsec->data + sec_offset[blob_sec],
                               (uint32_t)shdr[blob_sec].sh_size,
                               text_base, nb_sec, shdr, shstrtab,
                               sec_shnum, sec_offset);
    tcc_exit_state(s1);
    return rc;
}

/* ---- archive dependency declarations --------------------------------
 * A static archive may carry a member named __.tinyc_deps whose
 * lines name sibling libraries its objects depend on (libpqc's
 * objects call libmbedcrypto's CTR-DRBG and entropy entry points,
 * libmbedtls's call libmbedx509's, and so on).  tcc_add_binary
 * offers every successfully loaded archive here; each declared
 * name goes through the state's library search, the same path a
 * -l flag takes, so the dependency closes inside the same link.
 * Each archive path is followed once per state, which also ends
 * dependency cycles.  An archive without the member is left
 * exactly as it was. */
ST_FUNC int wasm_archive_load_deps(TCCState *s1, const char *filename)
{
    int i, fd, ret = 0;
    long off;
    char magic[8];
    ArchiveHeader hdr;

    for (i = 0; i < s1->nb_wasm_deps_seen; i++)
        if (!strcmp(s1->wasm_deps_seen[i], filename))
            return 0;
    s1->wasm_deps_seen = tcc_realloc(s1->wasm_deps_seen,
        (s1->nb_wasm_deps_seen + 1) * sizeof(char *));
    s1->wasm_deps_seen[s1->nb_wasm_deps_seen++] = tcc_strdup(filename);

    fd = open(filename, O_RDONLY | O_BINARY);
    if (fd < 0)
        return 0; /* the archive itself already loaded */
    if (full_read(fd, magic, 8) != 8 || memcmp(magic, ARMAG, 8)) {
        close(fd);
        return 0; /* not an archive: no declarations to follow */
    }
    off = 8; /* the archive magic */
    for (;;) {
        int len = read_ar_header(fd, (int)off, &hdr);
        long size;
        if (len <= 0)
            break;
        size = strtol(hdr.ar_size, NULL, 10);
        if (!strcmp(hdr.ar_name, "__.tinyc_deps")) {
            char *buf = tcc_malloc(size + 1);
            char *p;
            lseek(fd, off + len, SEEK_SET);
            if (full_read(fd, buf, size) != (size_t)size) {
                tcc_free(buf);
                break;
            }
            buf[size] = 0;
            p = buf;
            while (*p) {
                char *eol = strchr(p, '\n');
                char *line = p;
                int n;
                if (eol)
                    *eol = 0;
                p = eol ? eol + 1 : p + strlen(p);
                n = (int)strlen(line);
                while (n > 0 && (line[n - 1] == ' ' ||
                                 line[n - 1] == '\t' ||
                                 line[n - 1] == '\r'))
                    line[--n] = 0;
                while (*line == ' ' || *line == '\t')
                    line++;
                if (!*line || *line == '#')
                    continue;
                if (tcc_add_library(s1, line) < 0) {
                    ret = -1;
                    break;
                }
            }
            tcc_free(buf);
            break;
        }
        off = (off + len + size + 1) & ~1;
    }
    close(fd);
    return ret;
}

/* The process-runtime entry points: the loader surface of
   the shipped dlfcn.h and the pthread surface of the shipped
   pthread.h and the semaphore surface of the shipped
   semaphore.h (the names the process's shim set supplies).
   Both exist only as the hosting process's runtime - a
   standalone module has no loader and no thread machinery -
   so an undefined reference to any of them makes the module
   a dylink main under the content derivation in
   wasm_output_file. */
static const char *const wasm_loader_api_names[] = {
    "dlopen", "dlsym", "dlclose", "dlerror",
    "pthread_attr_destroy", "pthread_attr_getdetachstate",
    "pthread_attr_init", "pthread_attr_setdetachstate",
    "pthread_barrier_destroy", "pthread_barrier_init",
    "pthread_barrier_wait", "pthread_barrierattr_destroy",
    "pthread_barrierattr_getpshared", "pthread_barrierattr_init",
    "pthread_barrierattr_setpshared",
    "pthread_cond_broadcast", "pthread_cond_destroy",
    "pthread_cond_init", "pthread_cond_signal",
    "pthread_cond_timedwait", "pthread_cond_wait",
    "pthread_condattr_destroy", "pthread_condattr_getclock",
    "pthread_condattr_init", "pthread_condattr_setclock",
    "pthread_create", "pthread_detach", "pthread_equal",
    "pthread_exit", "pthread_getspecific", "pthread_join",
    "pthread_key_create", "pthread_key_delete",
    "pthread_mutex_destroy", "pthread_mutex_init",
    "pthread_mutex_lock", "pthread_mutex_timedlock",
    "pthread_mutex_trylock", "pthread_mutex_unlock",
    "pthread_mutexattr_destroy", "pthread_mutexattr_gettype",
    "pthread_mutexattr_init", "pthread_mutexattr_settype",
    "pthread_once",
    "pthread_rwlock_destroy", "pthread_rwlock_init",
    "pthread_rwlock_rdlock", "pthread_rwlock_timedrdlock",
    "pthread_rwlock_timedwrlock", "pthread_rwlock_tryrdlock",
    "pthread_rwlock_trywrlock", "pthread_rwlock_unlock",
    "pthread_rwlock_wrlock", "pthread_rwlockattr_destroy",
    "pthread_rwlockattr_getpshared", "pthread_rwlockattr_init",
    "pthread_rwlockattr_setpshared",
    "pthread_self", "pthread_setspecific",
    "pthread_spin_destroy", "pthread_spin_init",
    "pthread_spin_lock", "pthread_spin_trylock",
    "pthread_spin_unlock",
    "sched_get_priority_max", "sched_get_priority_min",
    "sched_getaffinity", "sched_getparam", "sched_getscheduler",
    "sched_rr_get_interval", "sched_setaffinity",
    "sched_setparam", "sched_setscheduler",
    "sem_close", "sem_destroy", "sem_getvalue", "sem_init",
    "sem_open", "sem_post", "sem_timedwait", "sem_trywait",
    "sem_unlink", "sem_wait", NULL
};

static int wasm_is_loader_api(const char *name)
{
    int i;
    for (i = 0; wasm_loader_api_names[i]; i++)
        if (!strcmp(name, wasm_loader_api_names[i]))
            return 1;
    return 0;
}

/* Whether the link references a process-runtime entry point
   without defining it.  The three channels are the ones
   wasm_implib_apply_needs reads, with the same undefined
   test: a program that defines its own dlopen (a defined
   registry entry, a defined symtab entry) does not count as
   referencing the loader. */
static int wasm_refs_loader_api(TCCState *s)
{
    int i, j;
    for (i = 0; i < nb_wfuns; i++)
        if (!wfuns[i].defined && wasm_is_loader_api(wfuns[i].name))
            return 1;
    for (i = 0; i < nb_wfuns; i++) {
        WFunc *fn = &wfuns[i];
        if (!fn->defined)
            continue;
        for (j = 0; j < fn->nfixs; j++) {
            WFix *x = &fn->fixs[j];
            int idx, wf;
            if (!wasm_is_loader_api(x->name))
                continue;
            if (x->shndx >= 0 || x->dead_local)
                continue; /* captured a definition at creation */
            idx = wasm_symtab_find(x->name);
            if (idx > 0) {
                ElfSym *es = &((ElfSym *)symtab_section->data)[idx];
                if (es->st_shndx != SHN_UNDEF)
                    continue; /* defined in a section of this module */
            }
            wf = wasm_find_wfunc(x->name, 0);
            if (wf >= 0 && wfuns[wf].defined)
                continue;
            return 1;
        }
    }
    if (symtab_section && symtab_section->data) {
        int nb = (int)(symtab_section->data_offset / sizeof(ElfSym));
        for (i = 0; i < nb; i++) {
            ElfSym *es = &((ElfSym *)symtab_section->data)[i];
            const char *name;
            int idx;
            if (es->st_shndx != SHN_UNDEF || !es->st_name)
                continue;
            name = (const char *)symtab_section->link->data + es->st_name;
            if (!wasm_is_loader_api(name))
                continue;
            idx = wasm_symtab_find(name);
            if (idx > 0) {
                ElfSym *def = &((ElfSym *)symtab_section->data)[idx];
                if (def->st_shndx != SHN_UNDEF)
                    continue; /* a defined entry for the name wins */
            }
            if (wasm_find_wfunc(name, 1) >= 0)
                continue;
            return 1;
        }
    }
    return 0;
}

ST_FUNC int wasm_output_file(TCCState *s, const char *filename)
{
    int r;
    tcc_enter_state(s);
    if (s->output_type == TCC_OUTPUT_OBJ) {
        /* an object file: the generic ELF writer carries the
           data sections and symbol table, the .wasmfuncs section
           the function bodies.  Import libraries and the dylink
           flavor derivation are link-time notions; neither
           applies to a relocatable output. */
        r = wasm_output_obj(s, filename);
        if (r == 0)
            wasm_registry_note_output();
        tcc_exit_state(s);
        return r;
    }
    r = wasm_implib_apply_needs(s);
    if (r == 0 && s->output_type != TCC_OUTPUT_DLL) {
        /* The output form is derived from the link's content,
           never from a mode switch.  A side module is the DLL
           output type (-shared), decided when the output type
           was set and not revisited here.  An executable
           becomes a dylink main module when this link consumed
           an import library (wasm_implib_apply_needs recorded
           a needed unit — an import library that was loaded
           but never hit does not count) or references a
           process-runtime entry point (the loader and pthread
           surfaces, undefined references only), or when the
           link carries -rdynamic: a dual-identity executable
           is a dylink main module by form, so the identity the
           option records has a manifest to live in.  Anything
           else is a standalone module.  The
           flavor the compilation ran under (1 for executables)
           is the code generation form; the value decided here
           is the output form, and the standalone assembler
           consumes the dylink-shaped code as emitted. */
        s->wasm_dylink_flavor =
            (s->nb_wasm_dylink_needs > 0 || wasm_refs_loader_api(s) ||
             s->rdynamic) ? 1 : 0;
    }
    if (r == 0)
        r = wasm_output_module(s, filename);
    if (r == 0)
        wasm_registry_note_output();
    tcc_exit_state(s);
    return r;
}

/* tcc_run is explicitly NOT supported for the wasm target: the
   generated wasm code cannot execute inside the TCC process.
   Running the module is the host's job, with its own wasm engine
   (browser, Node, wasmtime, a JVM/embedded runtime, ...).
   Upstream tccrun.c only defines tcc_run under TCC_IS_NATIVE
   (tccrun.c:24), so a cross build would otherwise leave libtcc
   users with an undefined symbol instead of this clear error.
   The CLI path is covered too: libtcc.c's TCC_OPTION_run handling
   is patched by build (see patches/apply-patches.py) to return a
   wasm-specific message, and wasm_output_module rejects
   TCC_OUTPUT_MEMORY above. */
LIBTCCAPI int tcc_run(TCCState *s1, int argc, char **argv)
{
    int r;
    (void)argc; (void)argv;
    tcc_enter_state(s1);
    r = tcc_error_noabort(
        "wasm: tcc_run is not supported for the wasm target; "
        "instantiate the generated module with a host wasm engine");
    tcc_exit_state(s1);
    return r;
}

#endif /* !TARGET_DEFS_ONLY */

