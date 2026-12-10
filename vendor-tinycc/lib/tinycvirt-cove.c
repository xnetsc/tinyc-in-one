/* tinycvirt-cove.c - CoVE operation layer (riscv64), round 173.
 *
 * Layer 2 over the generic SBI transport: every call below is
 * built from tinycvirt_rv_sbi_call, and the transport remains
 * fully usable alongside (the two layers share the TVM state
 * recorded in struct tinycvirt_cove_tvm only in the sense that
 * this layer maintains it; raw transport users keep their own
 * bookkeeping, exactly as before).
 *
 * What this file absorbs, per the header's boundary rule:
 *  - the fence sequence a conversion needs before the pages
 *    may be handed over (tinycvirt_cove_convert_pages);
 *  - the withdrawal sequence a populated page needs before
 *    its share may complete (inside the run loop);
 *  - exit classification cause-first, with the guest reset
 *    recognised as the normal end of a run;
 *  - the channel discipline: data crosses as page content,
 *    ids are the library's, unregistered ranges are answered
 *    by the standard disposition unless the handler registers
 *    a channel for them;
 *  - the image tail: the footprint beyond the file bytes is
 *    zero-filled on first touch from inside the run loop.
 * What it never does: invent a caller input.  Caller-input
 * failures fill the diagnostic with expected / given /
 * difference / fix, in the caller's own terms.
 */

#include "tinycvirt-cove.h"
#include "tinycvirt-internal.h"

/* The deployment marker (see tinycvirt-svc.h): the service
 * client TU defines it strongly; this surface's core TU
 * carries a weak definition of the same marker, so a program
 * that references this surface forms the same deployment unit
 * (program plus service image).  A program that references
 * both surfaces still links - the strong definition stands -
 * and the compiler's placement keys on the marker either way. */
__attribute__((weak)) const int __tinycsvc_required = 1;


/* stval of the caller's own trap frame (in the host payload,
 * VS mode: the value the TSM left for the last TVM exit). */
unsigned long tinycvirt_cove_stval_read(void);

/* Entry records written by the library entry stub
 * (tinycvirt-cove-entry.s).  The boot registers are plain
 * .bss globals here: for a TVM guest they sit in the image's
 * zero-filled tail, which is exactly what they should be -
 * the stub's stores to them are demand-zero-filled like any
 * other tail access.  tinycvirt_cove_exec_base is written
 * by the stub before any other code may run - before its
 * .bss clearing - so its definition must be .data, which
 * the initializer here secures; it lives in this file,
 * beside the boot registers, because the stub is a start
 * object (staged as a payload's flatstart.o), not an
 * archive member: a definition in the stub would make
 * every archive consumer of this file's machinery resolve
 * the stub's entry symbol a second time. */
unsigned long tinycvirt_cove_boot_a0;
unsigned long tinycvirt_cove_boot_a1;
unsigned long tinycvirt_cove_exec_base = 0;

/* ---------------------------------------------------------------- */
/* diagnostic formatting (no libc: the freestanding set has none)   */

static void diag_puts(struct tinycvirt_cove_diag *d, const char *s)
{
    unsigned long n = 0, i;

    if (!d)
        return;
    while (d->text[n])
        n++;
    for (i = 0; s[i] && n < sizeof(d->text) - 1; i++)
        d->text[n++] = s[i];
    d->text[n] = 0;
}

static void diag_putdec(struct tinycvirt_cove_diag *d, unsigned long v)
{
    char buf[24];
    int i = 24;

    if (!d)
        return;
    if (!v) {
        diag_puts(d, "0");
        return;
    }
    buf[--i] = 0;
    while (v) {
        buf[--i] = (char)('0' + (int)(v % 10));
        v /= 10;
    }
    diag_puts(d, &buf[i]);
}

static void diag_puthex(struct tinycvirt_cove_diag *d, unsigned long v)
{
    char buf[19];
    int i;

    if (!d)
        return;
    buf[0] = '0';
    buf[1] = 'x';
    for (i = 0; i < 16; i++) {
        int dig = (int)((v >> (60 - 4 * i)) & 0xF);
        buf[2 + i] = (char)(dig < 10 ? '0' + dig : 'a' + dig - 10);
    }
    buf[18] = 0;
    diag_puts(d, buf);
}

static int diag_fail(struct tinycvirt_cove_diag *d, int code)
{
    if (d)
        d->code = code;
    return code;
}

void tinycvirt_cove_diag_clear(struct tinycvirt_cove_diag *d)
{
    if (!d)
        return;
    d->code = TINYCVIRT_OK;
    d->text[0] = 0;
}

/* A TSM refusal of a well-formed request: not a caller-input
 * problem, so the diagnostic stays short and names no
 * internals beyond the SBI error number the firmware itself
 * returned. */
static int sbi_fail(struct tinycvirt_cove_diag *d, long err)
{
    tinycvirt_cove_diag_clear(d);
    diag_puts(d, "the TSM refused a CoVE request (SBI error ");
    diag_putdec(d, (unsigned long)-err);
    diag_puts(d, "); the request itself was well-formed - check "
                 "that the TVM is in the state your sequence "
                 "expects at this point");
    return diag_fail(d, TINYCVIRT_E_STATE);
}

/* ---------------------------------------------------------------- */
/* raw host-extension call                                          */

static struct tinycvirt_rv_sbi_ret covh(unsigned long fid,
                                        unsigned long a0, unsigned long a1,
                                        unsigned long a2, unsigned long a3,
                                        unsigned long a4, unsigned long a5)
{
    return tinycvirt_rv_sbi_call(TINYCVIRT_COVE_EID_HOST, fid,
                                 a0, a1, a2, a3, a4, a5);
}

long tinycvirt_cove_probe(void)
{
    return tinycvirt_rv_sbi_probe_extension(TINYCVIRT_COVE_EID_HOST);
}

/* Wire layout of TsmInfo / TvmCreateParams (sbi-rs cove_host). */
struct cove_tsm_info_wire {
    unsigned int  state;
    unsigned int  version;
    unsigned long tvm_state_pages;
    unsigned long tvm_max_vcpus;
    unsigned long tvm_vcpu_state_pages;
};
struct cove_create_params_wire {
    unsigned long page_directory_addr;
    unsigned long state_addr;
};

int tinycvirt_cove_tsm_info(struct tinycvirt_cove_tsm_info *info,
                            struct tinycvirt_cove_diag *diag)
{
    struct cove_tsm_info_wire w;
    struct tinycvirt_rv_sbi_ret r;

    tinycvirt_cove_diag_clear(diag);
    __tinycvirt_zero(&w, sizeof(w));
    r = covh(TINYCVIRT_COVE_FID_TSM_GET_INFO, (unsigned long)&w,
             sizeof(w), 0, 0, 0, 0);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    if (r.value != (long)sizeof(w)) {
        diag_puts(diag, "the TSM answered TsmGetInfo with ");
        diag_putdec(diag, (unsigned long)r.value);
        diag_puts(diag, " bytes of information; this library "
                        "expects ");
        diag_putdec(diag, sizeof(w));
        diag_puts(diag, " - the TSM in place speaks a different "
                        "CoVE version than this library was "
                        "built for");
        return diag_fail(diag, TINYCVIRT_E_NODEV);
    }
    info->state = w.state;
    info->version = w.version;
    info->tvm_state_pages = w.tvm_state_pages;
    info->tvm_max_vcpus = w.tvm_max_vcpus;
    info->tvm_vcpu_state_pages = w.tvm_vcpu_state_pages;
    if (w.state != TINYCVIRT_COVE_TSM_READY) {
        diag_puts(diag, "the TSM is not ready: it reports state ");
        diag_putdec(diag, w.state);
        diag_puts(diag, ", and TVMs can only be created once it "
                        "reports state ");
        diag_putdec(diag, TINYCVIRT_COVE_TSM_READY);
        diag_puts(diag, " (Ready) - the TSM must finish its own "
                        "initialisation before this call is "
                        "retried");
        return diag_fail(diag, TINYCVIRT_E_STATE);
    }
    return TINYCVIRT_OK;
}

/* ---------------------------------------------------------------- */
/* page donation: conversion plus the fence it needs, as one        */
/* operation.  The fence pair is the mechanism; callers never see   */
/* it.                                                              */

int tinycvirt_cove_convert_pages(unsigned long base, unsigned long pages,
                                 struct tinycvirt_cove_diag *diag)
{
    struct tinycvirt_rv_sbi_ret r;

    tinycvirt_cove_diag_clear(diag);
    if (!pages || (base & (TINYCVIRT_COVE_PAGE - 1))) {
        diag_puts(diag, "page donation needs a page-aligned base "
                        "and at least one page: got base ");
        diag_puthex(diag, base);
        diag_puts(diag, " and ");
        diag_putdec(diag, pages);
        diag_puts(diag, " pages - align the base up to a 4096 "
                        "boundary and pass a nonzero page count");
        return diag_fail(diag, TINYCVIRT_E_INVAL);
    }
    r = covh(TINYCVIRT_COVE_FID_TSM_CONVERT_PAGES, base, pages,
             0, 0, 0, 0);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    r = covh(TINYCVIRT_COVE_FID_TSM_INITIATE_FENCE, 0, 0, 0, 0, 0, 0);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    r = covh(TINYCVIRT_COVE_FID_TSM_LOCAL_FENCE, 0, 0, 0, 0, 0, 0);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    return TINYCVIRT_OK;
}

int tinycvirt_cove_reclaim_pages(unsigned long base, unsigned long pages,
                                 struct tinycvirt_cove_diag *diag)
{
    struct tinycvirt_rv_sbi_ret r;

    tinycvirt_cove_diag_clear(diag);
    r = covh(TINYCVIRT_COVE_FID_TSM_RECLAIM_PAGES, base, pages,
             0, 0, 0, 0);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    return TINYCVIRT_OK;
}

/* ---------------------------------------------------------------- */
/* TVM lifecycle                                                    */

static unsigned long alloc_or_fail(const struct tinycvirt_cove_alloc *a,
                                   unsigned long pages,
                                   const char *what,
                                   struct tinycvirt_cove_diag *diag)
{
    unsigned long r = a->alloc_pages(a->ctx, pages);

    if (r)
        return r;
    tinycvirt_cove_diag_clear(diag);
    diag_puts(diag, "your page allocator returned no memory for ");
    diag_puts(diag, what);
    diag_puts(diag, ": this step needs ");
    diag_putdec(diag, pages);
    diag_puts(diag, " contiguous pages - enlarge the memory you "
                    "hand to your allocator callback, or move "
                    "its start above your payload's own image");
    diag_fail(diag, TINYCVIRT_E_NOMEM);
    return 0;
}

int tinycvirt_cove_tvm_create(struct tinycvirt_cove_tvm *tvm,
                              const struct tinycvirt_cove_alloc *alloc,
                              struct tinycvirt_cove_diag *diag)
{
    struct cove_create_params_wire p;
    struct tinycvirt_rv_sbi_ret r;
    unsigned long pages, base;
    int rc, i;

    tinycvirt_cove_diag_clear(diag);
    if (tvm->created)
        return diag_fail(diag, TINYCVIRT_E_STATE);
    rc = tinycvirt_cove_tsm_info(&tvm->info, diag);
    if (rc != TINYCVIRT_OK)
        return rc;
    pages = 4 + tvm->info.tvm_state_pages;
    /* the page directory heads the block, and the CoVE ABI
     * requires it 16 KiB aligned (the guest stage-2 root
     * spans four pages); a caller's allocator only promises
     * page alignment, so the block is over-allocated and
     * aligned up inside - the padding pages ahead of the
     * block are simply never converted */
    base = alloc_or_fail(alloc, pages + 3, "the TVM create block",
                         diag);
    if (!base)
        return TINYCVIRT_E_NOMEM;
    base = (base + 0x3FFFul) & ~0x3FFFul;
    rc = tinycvirt_cove_convert_pages(base, pages, diag);
    if (rc != TINYCVIRT_OK)
        return rc;
    p.page_directory_addr = base;
    p.state_addr = base + 4 * TINYCVIRT_COVE_PAGE;
    r = covh(TINYCVIRT_COVE_FID_TVM_CREATE, (unsigned long)&p,
             sizeof(p), 0, 0, 0, 0);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    tvm->id = (unsigned long)r.value;
    tvm->created = 1;
    tvm->finalized = 0;
    tvm->shmem = 0;
    tvm->region_base = 0;
    tvm->region_pages = 0;
    tvm->file_pages = 0;
    tvm->footprint_pages = 0;
    tvm->load_active = 0;
    tvm->load_fed = 0;
    tvm->load_entry = 0;
    tvm->load_entry_arg = 0;
    tvm->nchannels = 0;
    for (i = 0; i < TINYCVIRT_COVE_MAX_CHANNELS; i++) {
        tvm->channels[i].gpa = 0;
        tvm->channels[i].len = 0;
        tvm->channels[i].populated = 0;
        tvm->channels[i].established = 0;
        tvm->channels[i].backing = 0;
    }
    return TINYCVIRT_OK;
}

/* the NACL shared area is the host's own, not any one
 * TVM's: the TSM registers it once for the host, and a
 * second registration is refused - so the first attach
 * registers it and every later attach (a second TVM, a
 * second session) points at the same area */
static unsigned long cove_shmem_base;

int tinycvirt_cove_tvm_attach_shmem(struct tinycvirt_cove_tvm *tvm,
                                    const struct tinycvirt_cove_alloc *alloc,
                                    struct tinycvirt_cove_diag *diag)
{
    struct tinycvirt_rv_sbi_ret r;
    unsigned long base;

    tinycvirt_cove_diag_clear(diag);
    if (!tvm->created)
        return diag_fail(diag, TINYCVIRT_E_STATE);
    if (cove_shmem_base) {
        tvm->shmem = (unsigned long *)cove_shmem_base;
        return TINYCVIRT_OK;
    }
    base = alloc_or_fail(alloc, 3, "the shared-memory area", diag);
    if (!base)
        return TINYCVIRT_E_NOMEM;
    __tinycvirt_zero((void *)base, 3 * TINYCVIRT_COVE_PAGE);
    r = tinycvirt_rv_sbi_call(TINYCVIRT_COVE_EID_NACL, 1, base,
                              0, 0, 0, 0, 0);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    cove_shmem_base = base;
    tvm->shmem = (unsigned long *)base;
    return TINYCVIRT_OK;
}

int tinycvirt_cove_tvm_add_pt_pages(struct tinycvirt_cove_tvm *tvm,
                                    const struct tinycvirt_cove_alloc *alloc,
                                    unsigned long pages,
                                    struct tinycvirt_cove_diag *diag)
{
    struct tinycvirt_rv_sbi_ret r;
    unsigned long base;
    int rc;

    tinycvirt_cove_diag_clear(diag);
    if (!tvm->created)
        return diag_fail(diag, TINYCVIRT_E_STATE);
    base = alloc_or_fail(alloc, pages, "the TVM page tables", diag);
    if (!base)
        return TINYCVIRT_E_NOMEM;
    rc = tinycvirt_cove_convert_pages(base, pages, diag);
    if (rc != TINYCVIRT_OK)
        return rc;
    r = covh(TINYCVIRT_COVE_FID_TVM_ADD_PT_PAGES, tvm->id, base,
             pages, 0, 0, 0);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    return TINYCVIRT_OK;
}

int tinycvirt_cove_tvm_destroy(struct tinycvirt_cove_tvm *tvm,
                               struct tinycvirt_cove_diag *diag)
{
    struct tinycvirt_rv_sbi_ret r;

    tinycvirt_cove_diag_clear(diag);
    if (!tvm->created)
        return diag_fail(diag, TINYCVIRT_E_STATE);
    r = covh(TINYCVIRT_COVE_FID_TVM_DESTROY, tvm->id, 0, 0, 0, 0, 0);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    tvm->created = 0;
    tvm->finalized = 0;
    tvm->load_active = 0;
    return TINYCVIRT_OK;
}

/* ---------------------------------------------------------------- */
/* channels                                                         */

int tinycvirt_cove_channel_create(struct tinycvirt_cove_tvm *tvm,
                                  unsigned long gpa, unsigned long len,
                                  int populated,
                                  struct tinycvirt_cove_diag *diag)
{
    struct tinycvirt_cove_channel *ch;
    int i;

    tinycvirt_cove_diag_clear(diag);
    if (!len || (gpa & (TINYCVIRT_COVE_PAGE - 1)) ||
        (len & (TINYCVIRT_COVE_PAGE - 1))) {
        diag_puts(diag, "a channel range must be page-aligned and "
                        "a whole number of pages: got address ");
        diag_puthex(diag, gpa);
        diag_puts(diag, " and length ");
        diag_putdec(diag, len);
        diag_puts(diag, " - round the address down and the length "
                        "up to 4096-byte boundaries");
        return diag_fail(diag, TINYCVIRT_E_INVAL);
    }
    for (i = 0; i < tvm->nchannels; i++)
        if (tvm->channels[i].gpa == gpa)
            return diag_fail(diag, TINYCVIRT_E_STATE);
    if (tvm->nchannels >= TINYCVIRT_COVE_MAX_CHANNELS) {
        diag_puts(diag, "this TVM already has the maximum of ");
        diag_putdec(diag, TINYCVIRT_COVE_MAX_CHANNELS);
        diag_puts(diag, " channels - combine ranges or raise "
                        "TINYCVIRT_COVE_MAX_CHANNELS");
        return diag_fail(diag, TINYCVIRT_E_NOMEM);
    }
    ch = &tvm->channels[tvm->nchannels++];
    ch->gpa = gpa;
    ch->len = len;
    ch->populated = populated ? 1 : 0;
    ch->established = 0;
    ch->backing = 0;
    ch->content = 0;
    return TINYCVIRT_OK;
}

void tinycvirt_cove_channel_supply(struct tinycvirt_cove_channel *ch,
                                   const unsigned char *bytes)
{
    ch->content = bytes;
}


unsigned long *tinycvirt_cove_channel_data(struct tinycvirt_cove_channel *ch)
{
    return ch->backing ? (unsigned long *)ch->backing : 0;
}

static struct tinycvirt_cove_channel *channel_find(
    struct tinycvirt_cove_tvm *tvm, unsigned long gpa, unsigned long len)
{
    int i;

    for (i = 0; i < tvm->nchannels; i++)
        if (tvm->channels[i].gpa == gpa && tvm->channels[i].len == len)
            return &tvm->channels[i];
    return 0;
}

long tinycvirt_cove_guest_probe(void)
{
    return tinycvirt_rv_sbi_probe_extension(TINYCVIRT_COVE_EID_GUEST);
}

struct tinycvirt_rv_sbi_ret tinycvirt_cove_guest_share_memory(
    unsigned long gpa, unsigned long len)
{
    return tinycvirt_rv_sbi_call(TINYCVIRT_COVE_EID_GUEST,
                                 TINYCVIRT_COVE_GFID_SHARE_MEMORY,
                                 gpa, len, 0, 0, 0, 0);
}

/* ---------------------------------------------------------------- */
/* image loading                                                    */

int tinycvirt_cove_load_validate(const struct tinycvirt_cove_load_options *o,
                                 struct tinycvirt_cove_diag *diag)
{
    tinycvirt_cove_diag_clear(diag);
    if (!o->file_len) {
        diag_puts(diag, "the guest image is empty: expected the "
                        "bytes of your linked guest binary, got ");
        diag_putdec(diag, o->file_len);
        diag_puts(diag, " bytes - pass the image bytes and their "
                        "true length");
        return diag_fail(diag, TINYCVIRT_E_INVAL);
    }
    if (o->footprint_len < o->file_len) {
        diag_puts(diag, "the guest image does not fit the memory "
                        "footprint you declared: the image file "
                        "needs ");
        diag_putdec(diag, o->file_len);
        diag_puts(diag, " bytes but the footprint is ");
        diag_putdec(diag, o->footprint_len);
        diag_puts(diag, " bytes, short by ");
        diag_putdec(diag, o->file_len - o->footprint_len);
        diag_puts(diag, " bytes. The footprint must cover the "
                        "whole memory image, including the "
                        "zero-filled space your linker reserves "
                        "after the file data: take it as (_end - "
                        "load base) of the guest link, rounded up "
                        "to a whole page, and pass that value");
        return diag_fail(diag, TINYCVIRT_E_INVAL);
    }
    if (o->footprint_len & (TINYCVIRT_COVE_PAGE - 1)) {
        diag_puts(diag, "the guest footprint must be a whole "
                        "number of pages: got ");
        diag_putdec(diag, o->footprint_len);
        diag_puts(diag, " bytes, which is ");
        diag_putdec(diag, o->footprint_len & (TINYCVIRT_COVE_PAGE - 1));
        diag_puts(diag, " bytes past a page boundary - round it "
                        "up to the next multiple of 4096");
        return diag_fail(diag, TINYCVIRT_E_INVAL);
    }
    if (o->guest_base & (TINYCVIRT_COVE_PAGE - 1)) {
        diag_puts(diag, "the guest load base must be "
                        "page-aligned: got ");
        diag_puthex(diag, o->guest_base);
        diag_puts(diag, " - link the guest at a 4096-aligned "
                        "address and pass that same address here");
        return diag_fail(diag, TINYCVIRT_E_INVAL);
    }
    if (o->entry) {
        unsigned long end = o->guest_base + o->footprint_len;

        if (o->entry < o->guest_base || o->entry >= end) {
            diag_puts(diag, "the guest entry address ");
            diag_puthex(diag, o->entry);
            diag_puts(diag, " lies outside the image footprint ");
            diag_puthex(diag, o->guest_base);
            diag_puts(diag, "..");
            diag_puthex(diag, end);
            diag_puts(diag, " - pass the entry address your "
                            "guest was linked at (its start "
                            "address), or 0 to use the load base");
            return diag_fail(diag, TINYCVIRT_E_INVAL);
        }
    }
    return TINYCVIRT_OK;
}

int tinycvirt_cove_tvm_begin_load(struct tinycvirt_cove_tvm *tvm,
                                  const struct tinycvirt_cove_load_options *o,
                                  struct tinycvirt_cove_diag *diag)
{
    struct tinycvirt_rv_sbi_ret r;
    unsigned long region;
    int rc;

    rc = tinycvirt_cove_load_validate(o, diag);
    if (rc != TINYCVIRT_OK)
        return rc;
    if (!tvm->created || tvm->finalized || tvm->load_active)
        return diag_fail(diag, TINYCVIRT_E_STATE);
    region = o->region_pages ? o->region_pages
                             : o->footprint_len / TINYCVIRT_COVE_PAGE;
    if (region * TINYCVIRT_COVE_PAGE < o->footprint_len) {
        diag_puts(diag, "the guest region you asked for (");
        diag_putdec(diag, region);
        diag_puts(diag, " pages) is smaller than the image "
                        "footprint (");
        diag_putdec(diag, o->footprint_len / TINYCVIRT_COVE_PAGE);
        diag_puts(diag, " pages) - widen the region to at least "
                        "the footprint, or pass 0 to size it from "
                        "the footprint");
        return diag_fail(diag, TINYCVIRT_E_INVAL);
    }
    r = covh(TINYCVIRT_COVE_FID_TVM_ADD_REGION, tvm->id, o->guest_base,
             region * TINYCVIRT_COVE_PAGE, 0, 0, 0);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    tvm->region_base = o->guest_base;
    tvm->region_pages = region;
    tvm->file_pages = (o->file_len + TINYCVIRT_COVE_PAGE - 1) /
                      TINYCVIRT_COVE_PAGE;
    tvm->footprint_pages = o->footprint_len / TINYCVIRT_COVE_PAGE;
    tvm->load_entry = o->entry ? o->entry : o->guest_base;
    tvm->load_entry_arg = o->entry_arg;
    tvm->load_fed = 0;
    tvm->load_active = 1;
    return TINYCVIRT_OK;
}

int tinycvirt_cove_tvm_feed(struct tinycvirt_cove_tvm *tvm,
                            const struct tinycvirt_cove_alloc *alloc,
                            const void *src_bytes,
                            unsigned long n_bytes,
                            struct tinycvirt_cove_diag *diag)
{
    struct tinycvirt_rv_sbi_ret r;
    unsigned long pages, base, src;
    int rc;

    tinycvirt_cove_diag_clear(diag);
    if (!tvm->created || tvm->finalized || !tvm->load_active)
        return diag_fail(diag, TINYCVIRT_E_STATE);
    if (!src_bytes || !n_bytes)
        return diag_fail(diag, TINYCVIRT_E_INVAL);
    pages = (n_bytes + TINYCVIRT_COVE_PAGE - 1) /
            TINYCVIRT_COVE_PAGE;
    if (tvm->load_fed + pages > tvm->file_pages) {
        diag_puts(diag, "the feed runs past the image's file "
                        "pages: the image has ");
        diag_putdec(diag, tvm->file_pages);
        diag_puts(diag, " pages, ");
        diag_putdec(diag, tvm->load_fed);
        diag_puts(diag, " are already in and this feed carries ");
        diag_putdec(diag, pages);
        diag_puts(diag, " more - feed exactly the image's "
                        "bytes, in order, no page twice");
        return diag_fail(diag, TINYCVIRT_E_INVAL);
    }
    base = alloc_or_fail(alloc, pages, "the guest image pages",
                         diag);
    if (!base)
        return TINYCVIRT_E_NOMEM;
    rc = tinycvirt_cove_convert_pages(base, pages, diag);
    if (rc != TINYCVIRT_OK)
        return rc;
    src = alloc_or_fail(alloc, pages, "the guest image copy",
                        diag);
    if (!src)
        return TINYCVIRT_E_NOMEM;
    __tinycvirt_copy((void *)src, src_bytes, n_bytes);
    if (n_bytes < pages * TINYCVIRT_COVE_PAGE)
        __tinycvirt_zero((void *)(src + n_bytes),
                         pages * TINYCVIRT_COVE_PAGE - n_bytes);
    r = covh(TINYCVIRT_COVE_FID_TVM_ADD_MEASURED, tvm->id, src, base,
             0, pages,
             tvm->region_base + tvm->load_fed * TINYCVIRT_COVE_PAGE);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    tvm->load_fed += pages;
    return TINYCVIRT_OK;
}

int tinycvirt_cove_tvm_finalize(struct tinycvirt_cove_tvm *tvm,
                                struct tinycvirt_cove_diag *diag)
{
    struct tinycvirt_rv_sbi_ret r;

    tinycvirt_cove_diag_clear(diag);
    if (!tvm->created || tvm->finalized || !tvm->load_active)
        return diag_fail(diag, TINYCVIRT_E_STATE);
    if (tvm->load_fed < tvm->file_pages) {
        diag_puts(diag, "the TVM cannot be finalized yet: the "
                        "image has ");
        diag_putdec(diag, tvm->file_pages);
        diag_puts(diag, " file pages and only ");
        diag_putdec(diag, tvm->load_fed);
        diag_puts(diag, " have been fed - feed the remaining ");
        diag_putdec(diag, tvm->file_pages - tvm->load_fed);
        diag_puts(diag, " pages first");
        return diag_fail(diag, TINYCVIRT_E_STATE);
    }
    r = covh(TINYCVIRT_COVE_FID_TVM_FINALIZE, tvm->id,
             tvm->load_entry, tvm->load_entry_arg, 0, 0, 0);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    tvm->finalized = 1;
    tvm->load_active = 0;
    return TINYCVIRT_OK;
}

int tinycvirt_cove_tvm_load_image(struct tinycvirt_cove_tvm *tvm,
                                  const struct tinycvirt_cove_alloc *alloc,
                                  const struct tinycvirt_cove_load_options *o,
                                  struct tinycvirt_cove_diag *diag)
{
    int rc;

    /* the one-shot form feeds from the caller's own bytes,
     * so it - alone of the load forms - requires them; the
     * split form (begin/feed) takes its bytes per feed */
    if (!o->image) {
        tinycvirt_cove_diag_clear(diag);
        diag_puts(diag, "the guest image is empty: expected the "
                        "bytes of your linked guest binary, got ");
        diag_putdec(diag, o->file_len);
        diag_puts(diag, " bytes - pass the image bytes and their "
                        "true length");
        return diag_fail(diag, TINYCVIRT_E_INVAL);
    }
    rc = tinycvirt_cove_tvm_begin_load(tvm, o, diag);
    if (rc != TINYCVIRT_OK)
        return rc;
    rc = tinycvirt_cove_tvm_feed(tvm, alloc, o->image, o->file_len,
                                 diag);
    if (rc != TINYCVIRT_OK)
        return rc;
    return tinycvirt_cove_tvm_finalize(tvm, diag);
}

/* ---------------------------------------------------------------- */
/* vCPU and the run loop                                            */

int tinycvirt_cove_vcpu_create(struct tinycvirt_cove_tvm *tvm,
                               struct tinycvirt_cove_vcpu *vcpu,
                               const struct tinycvirt_cove_alloc *alloc,
                               unsigned long index,
                               struct tinycvirt_cove_diag *diag)
{
    struct tinycvirt_rv_sbi_ret r;
    unsigned long base;
    int rc;

    tinycvirt_cove_diag_clear(diag);
    if (!tvm->created)
        return diag_fail(diag, TINYCVIRT_E_STATE);
    base = alloc_or_fail(alloc, tvm->info.tvm_vcpu_state_pages,
                         "the vCPU state pages", diag);
    if (!base)
        return TINYCVIRT_E_NOMEM;
    rc = tinycvirt_cove_convert_pages(base,
                                      tvm->info.tvm_vcpu_state_pages,
                                      diag);
    if (rc != TINYCVIRT_OK)
        return rc;
    r = covh(TINYCVIRT_COVE_FID_TVM_CPU_CREATE, tvm->id, index, base,
             0, 0, 0);
    if (r.error != 0)
        return sbi_fail(diag, r.error);
    __tinycvirt_zero(vcpu, sizeof(*vcpu));
    vcpu->tvm = tvm;
    vcpu->index = index;
    vcpu->created = 1;
    return TINYCVIRT_OK;
}

void tinycvirt_cove_vcpu_terminate(struct tinycvirt_cove_vcpu *vcpu)
{
    vcpu->terminate = 1;
}

/* pause is expressed through terminate + a caller flag: the
 * run loop has no distinct paused state of its own to keep -
 * the caller re-enters tinycvirt_cove_vcpu_run to resume.
 * (Kept as its own entry point for shape parity with the
 * other faces.) */
static int cove_pause_flag;
void tinycvirt_cove_vcpu_pause(struct tinycvirt_cove_vcpu *vcpu)
{
    vcpu->terminate = 1;
    cove_pause_flag = 1;
}

/* NACL scratch access: guest GPRs sit at x-number indices. */
static unsigned long scratch_gpr(struct tinycvirt_cove_tvm *tvm, int x)
{
    return tvm->shmem[x];
}
static void scratch_set_gpr(struct tinycvirt_cove_tvm *tvm, int x,
                            unsigned long v)
{
    tvm->shmem[x] = v;
}

#define CSR_IDX_HTVAL_COVE 0x143

/* Perform the share for the vCPU's pending ShareMemory exit:
 * the complete sequence for the page's state, then consent.
 * The next TvmCpuRun entry completes the guest's call. */
static int share_perform(struct tinycvirt_cove_vcpu *vcpu,
                         struct tinycvirt_cove_channel *ch,
                         struct tinycvirt_cove_diag *diag)
{
    struct tinycvirt_cove_tvm *tvm = vcpu->tvm;
    struct tinycvirt_rv_sbi_ret r;

    if (ch->populated) {
        /* A page that already holds guest data must be
         * withdrawn from the guest's map before the share
         * may complete: block it, fence the withdrawal
         * through, remove it.  One correct order; the
         * library walks it, the caller never sees it. */
        r = covh(TINYCVIRT_COVE_FID_TVM_BLOCK_PAGES, tvm->id,
                 ch->gpa, ch->len, 0, 0, 0);
        if (r.error != 0)
            return sbi_fail(diag, r.error);
        r = covh(TINYCVIRT_COVE_FID_TVM_INITIATE_FENCE, tvm->id,
                 0, 0, 0, 0, 0);
        if (r.error != 0)
            return sbi_fail(diag, r.error);
        r = covh(TINYCVIRT_COVE_FID_TVM_REMOVE_PAGES, tvm->id,
                 ch->gpa, ch->len, 0, 0, 0);
        if (r.error != 0)
            return sbi_fail(diag, r.error);
    }
    scratch_set_gpr(tvm, 10, 0);   /* consent: A0 = 0 */
    ch->established = 1;
    return TINYCVIRT_OK;
}

int tinycvirt_cove_share_accept(struct tinycvirt_cove_vcpu *vcpu)
{
    struct tinycvirt_cove_exit *e = &vcpu->exit;
    struct tinycvirt_cove_channel *ch;
    struct tinycvirt_cove_diag d;

    if (e->cls != TINYCVIRT_COVE_EXIT_SHARE)
        return TINYCVIRT_E_STATE;
    ch = channel_find(vcpu->tvm, e->args[0], e->args[1]);
    if (!ch)
        return TINYCVIRT_E_INVAL;
    return share_perform(vcpu, ch, &d);
}

int tinycvirt_cove_share_reject(struct tinycvirt_cove_vcpu *vcpu)
{
    struct tinycvirt_cove_tvm *tvm = vcpu->tvm;

    if (vcpu->exit.cls != TINYCVIRT_COVE_EXIT_SHARE)
        return TINYCVIRT_E_STATE;
    /* SBI_ERR_NOT_SUPPORTED (-2) in the guest's A0. */
    scratch_set_gpr(tvm, 10, (unsigned long)-2);
    return TINYCVIRT_OK;
}

int tinycvirt_cove_vcpu_run(struct tinycvirt_cove_vcpu *vcpu,
                            const struct tinycvirt_cove_alloc *alloc,
                            tinycvirt_cove_exit_handler fn, void *ctx,
                            struct tinycvirt_cove_diag *diag)
{
    struct tinycvirt_cove_tvm *tvm = vcpu->tvm;
    int runs;

    tinycvirt_cove_diag_clear(diag);
    cove_pause_flag = 0;
    if (!vcpu->created || !tvm->finalized || !tvm->shmem)
        return diag_fail(diag, TINYCVIRT_E_STATE);
    for (runs = 0; runs < 4096 && !vcpu->terminate; runs++) {
        struct tinycvirt_rv_sbi_ret r;
        struct tinycvirt_cove_exit *e = &vcpu->exit;
        unsigned long cause;

        r = covh(TINYCVIRT_COVE_FID_TVM_CPU_RUN, tvm->id,
                 vcpu->index, 0, 0, 0, 0);
        if (r.error != 0)
            return sbi_fail(diag, r.error);
        vcpu->exits++;
        __tinycvirt_zero(e, sizeof(*e));
        e->cause = (unsigned long)tinycvirt_rv_scause_read();
        e->run_value = r.value;
        cause = e->cause;

        /* Classification first, message second: the cause
         * decides what the exit is; only an ecall exit has a
         * message to decode at all. */
        if (cause == 10) {          /* ecall from VS */
            int i;

            e->eid = scratch_gpr(tvm, 17);
            e->fid = scratch_gpr(tvm, 16);
            for (i = 0; i < 6; i++)
                e->args[i] = scratch_gpr(tvm, 10 + i);
            if (e->eid == TINYCVIRT_RV_SBI_SRST) {
                enum tinycvirt_exit_decision d =
                    TINYCVIRT_EXIT_TERMINATE;

                e->cls = TINYCVIRT_COVE_EXIT_RESET;
                e->reason = TINYCVIRT_EXIT_SHUTDOWN;
                if (fn)
                    d = fn(vcpu, e, ctx);
                (void)d;   /* a reset ends the run either way */
                return TINYCVIRT_RUN_TERMINATED;
            }
            if (e->eid == TINYCVIRT_COVE_EID_GUEST &&
                e->fid == TINYCVIRT_COVE_GFID_SHARE_MEMORY) {
                struct tinycvirt_cove_channel *ch =
                    channel_find(tvm, e->args[0], e->args[1]);
                int rc;

                e->cls = TINYCVIRT_COVE_EXIT_SHARE;
                e->reason = TINYCVIRT_EXIT_HYPERCALL;
                if (!ch && fn) {
                    /* The caller may register the channel
                     * now (its address can itself arrive
                     * through an earlier channel) and ask
                     * for the share to proceed. */
                    enum tinycvirt_exit_decision d =
                        fn(vcpu, e, ctx);

                    if (d == TINYCVIRT_EXIT_TERMINATE)
                        return TINYCVIRT_RUN_TERMINATED;
                    if (d == TINYCVIRT_EXIT_FORWARD) {
                        tinycvirt_cove_share_reject(vcpu);
                        continue;
                    }
                    ch = channel_find(tvm, e->args[0], e->args[1]);
                }
                if (ch) {
                    rc = share_perform(vcpu, ch, diag);
                    if (rc != TINYCVIRT_OK)
                        return rc;
                    continue;
                }
                tinycvirt_cove_share_reject(vcpu);
                continue;
            }
            /* Any other forwarded ecall: the caller's exit,
             * decoded.  Standard disposition: not-supported
             * back to the guest, run continues. */
            e->cls = TINYCVIRT_COVE_EXIT_ECALL;
            e->reason = TINYCVIRT_EXIT_HYPERCALL;
            if (fn) {
                enum tinycvirt_exit_decision d = fn(vcpu, e, ctx);

                if (d == TINYCVIRT_EXIT_TERMINATE)
                    return TINYCVIRT_RUN_TERMINATED;
                if (d == TINYCVIRT_EXIT_FORWARD)
                    scratch_set_gpr(tvm, 10, (unsigned long)-2);
            } else {
                scratch_set_gpr(tvm, 10, (unsigned long)-2);
            }
            continue;
        }
        if (cause == 20 || cause == 21 || cause == 23) {
            unsigned long htval = tvm->shmem[512 + CSR_IDX_HTVAL_COVE];
            unsigned long gpa = (htval << 2) |
                                (tinycvirt_cove_stval_read() & 3);
            unsigned long page = gpa & ~(TINYCVIRT_COVE_PAGE - 1);
            struct tinycvirt_cove_channel *ch = 0;
            struct tinycvirt_rv_sbi_ret rr;
            int i;

            e->fault_gpa = gpa;
            /* Channel backing: the guest's first touch of an
             * established channel page. */
            for (i = 0; i < tvm->nchannels; i++)
                if (tvm->channels[i].established &&
                    page >= tvm->channels[i].gpa &&
                    page < tvm->channels[i].gpa +
                           tvm->channels[i].len &&
                    !tvm->channels[i].backing)
                    ch = &tvm->channels[i];
            if (ch) {
                unsigned long spa = alloc_or_fail(
                    alloc, ch->len / TINYCVIRT_COVE_PAGE,
                    "a channel backing page", diag);

                if (!spa)
                    return TINYCVIRT_E_NOMEM;
                /* The backing is filled - with the caller's
                 * supplied content when the channel has one,
                 * zeros otherwise - and mapped whole at the
                 * channel's base: the first touch may land on
                 * any page of the range, and mapping the whole
                 * range at that page would overrun its end. */
                if (ch->content)
                    __tinycvirt_copy((void *)spa, ch->content,
                                     ch->len);
                else
                    __tinycvirt_zero((void *)spa, ch->len);
                rr = covh(TINYCVIRT_COVE_FID_TVM_ADD_SHARED,
                          tvm->id, spa, 0,
                          ch->len / TINYCVIRT_COVE_PAGE, ch->gpa, 0);

                if (rr.error != 0)
                    return sbi_fail(diag, rr.error);
                ch->backing = spa;
                vcpu->shared_pages_backed++;
                continue;
            }
            /* Image tail: a not-yet-populated page inside the
             * declared region is zero-filled on demand.  The
             * region - not the file image - is the bound: the
             * caller's footprint statement sizes the default
             * region, and a widened region's extra pages are
             * the caller's to use the same way (channel pages
             * are claimed by the channel check above first). */
            if (page >= tvm->region_base +
                        tvm->file_pages * TINYCVIRT_COVE_PAGE &&
                page < tvm->region_base +
                       tvm->region_pages * TINYCVIRT_COVE_PAGE) {
                unsigned long zend = alloc_or_fail(
                    alloc, 1, "an image-tail zero page", diag);
                int rc;

                if (!zend)
                    return TINYCVIRT_E_NOMEM;
                rc = tinycvirt_cove_convert_pages(zend, 1, diag);
                if (rc != TINYCVIRT_OK)
                    return rc;
                rr = covh(TINYCVIRT_COVE_FID_TVM_ADD_ZERO,
                          tvm->id, zend, 0, 1, page, 0);
                if (rr.error != 0)
                    return sbi_fail(diag, rr.error);
                vcpu->zero_pages_filled++;
                continue;
            }
            /* A fault the library cannot place: the caller's
             * exit, decoded.  Standard disposition ends the
             * run - the address is outside everything the
             * caller declared. */
            e->cls = TINYCVIRT_COVE_EXIT_PAGE_FAULT;
            e->reason = TINYCVIRT_EXIT_MMIO;
            if (fn) {
                enum tinycvirt_exit_decision d = fn(vcpu, e, ctx);

                if (d == TINYCVIRT_EXIT_RESUME)
                    continue;
            }
            return TINYCVIRT_RUN_TERMINATED;
        }
        if (r.value != 0) {
            e->cls = TINYCVIRT_COVE_EXIT_TERMINATED;
            e->reason = TINYCVIRT_EXIT_ENTRY_FAIL;
            if (fn)
                (void)fn(vcpu, e, ctx);
            return TINYCVIRT_RUN_TERMINATED;
        }
        e->cls = TINYCVIRT_COVE_EXIT_UNKNOWN;
        e->reason = TINYCVIRT_EXIT_UNKNOWN;
        if (fn) {
            enum tinycvirt_exit_decision d = fn(vcpu, e, ctx);

            if (d == TINYCVIRT_EXIT_RESUME)
                continue;
        }
        return TINYCVIRT_RUN_TERMINATED;
    }
    if (cove_pause_flag)
        return TINYCVIRT_RUN_PAUSED;
    return TINYCVIRT_RUN_TERMINATED;
}

/* ---------------------------------------------------------------- */
/* host placement contract                                          */

unsigned long tinycvirt_cove_host_exec_base(unsigned long ram_base)
{
    return ram_base + TINYCVIRT_COVE_KERNEL_OFFSET;
}

int tinycvirt_cove_host_placement_check(unsigned long linked_base,
                                        unsigned long ram_base,
                                        struct tinycvirt_cove_diag *diag)
{
    unsigned long exec = tinycvirt_cove_host_exec_base(ram_base);

    tinycvirt_cove_diag_clear(diag);
    if (linked_base == exec)
        return TINYCVIRT_OK;
    diag_puts(diag, "the host payload is linked at the wrong "
                    "address: it executes at ");
    diag_puthex(diag, exec);
    diag_puts(diag, " (the machine RAM base ");
    diag_puthex(diag, ram_base);
    diag_puts(diag, " plus the fixed entry offset) but it was "
                    "linked at ");
    diag_puthex(diag, linked_base);
    diag_puts(diag, ", a difference of ");
    diag_putdec(diag, linked_base > exec ? linked_base - exec
                                         : exec - linked_base);
    diag_puts(diag, " bytes. Every absolute reference in the "
                    "payload is off by that difference. Fix: "
                    "relink the host payload at the execution "
                    "address, e.g. -Wl,-Ttext=");
    diag_puthex(diag, exec);
    diag_puts(diag, ", and pass that same address as the link "
                    "base here");
    return diag_fail(diag, TINYCVIRT_E_INVAL);
}

/* The stub's linked address, taken from the C side: the
 * address the linker assigned the entry symbol.  In the flat
 * link this is the link-time value, while
 * tinycvirt_cove_exec_base holds where execution really
 * began; agreement is exactly the contract. */
extern char __tinyc_flat_entry[];

int tinycvirt_cove_host_check_placement(unsigned long ram_base,
                                        struct tinycvirt_cove_diag *diag)
{
    unsigned long linked = (unsigned long)__tinyc_flat_entry;
    int rc = tinycvirt_cove_host_placement_check(linked, ram_base,
                                                 diag);

    if (rc == TINYCVIRT_OK &&
        tinycvirt_cove_exec_base != linked) {
        /* The link address agrees with the contract but the
         * stub recorded a different start: the image was
         * placed somewhere else entirely. */
        tinycvirt_cove_diag_clear(diag);
        diag_puts(diag, "the host payload was linked at ");
        diag_puthex(diag, linked);
        diag_puts(diag, " but execution actually began at ");
        diag_puthex(diag, tinycvirt_cove_exec_base);
        diag_puts(diag, " - the image reached the machine at an "
                        "unexpected place; check the address "
                        "the loader was told to place it at "
                        "against the machine RAM base ");
        diag_puthex(diag, ram_base);
        return diag_fail(diag, TINYCVIRT_E_INVAL);
    }
    return rc;
}
