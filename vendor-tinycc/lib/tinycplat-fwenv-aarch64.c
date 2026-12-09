/*
 * tinycplat-fwenv-aarch64.c - the aarch64 implementation
 * of the CCA firmware-environment construction face
 * (tinycplat-fwenv.h): place the caller-supplied TF-A and
 * RMM images, set the realm region aside, build the
 * BL2-to-BL31 parameter handoff and enter TF-A with it.
 *
 * The handoff block built here is the TF-A boot
 * protocol's own parameter list (bl_params_t and its
 * image nodes, layouts per TF-A's exported bl_common /
 * ep_info / param_header definitions), filled with the
 * same values the platform's BL2 descriptors carry for
 * the QEMU virt platform.  The entry is BL2's own entry:
 * an exception return to the TF-A image with the block
 * pointer in x0 (tinycplat-fwenv-aarch64-ops.s).
 *
 * Construction state is the caller-owned build state of
 * the header: the convenience entry point and the layer-1
 * calls all read and write that one object, so the two
 * layers can be interleaved and the convenience layer
 * holds no shadow state of its own.  (The one file-scope
 * array below is the fetch path's transfer scratch: it
 * lives only inside a single place call and carries no
 * construction state between calls.)
 */

#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>

#include "tinycplat.h"
#include "tinycplat-fwenv.h"

/* The deployment marker (see tinycvirt-svc.h): the service
 * client TU defines it strongly; this surface's core TU
 * carries a weak definition of the same marker, so a program
 * that references this surface forms the same deployment unit
 * (program plus service image).  A program that references
 * both surfaces still links - the strong definition stands -
 * and the compiler's placement keys on the marker either way. */
__attribute__((weak)) const int __tinycsvc_required = 1;


/* ------------------------------------------------------------------ */
/* The TF-A parameter-block layouts (exported ABI of the              */
/* firmware the caller passes in; sizes asserted below).              */
/* ------------------------------------------------------------------ */

struct fw_param_header {
    uint8_t  type;
    uint8_t  version;
    uint16_t size;
    uint32_t attr;
};

struct fw_image_info {
    struct fw_param_header h;
    uint64_t image_base;
    uint32_t image_size;
    uint32_t image_max_size;
};

struct fw_ep_info {
    struct fw_param_header h;
    uint64_t pc;
    uint32_t spsr;
    uint32_t reserved;
    uint64_t args[8];
};

struct fw_bl_params_node {
    uint32_t image_id;
    uint32_t reserved;
    struct fw_image_info *image_info;
    struct fw_ep_info    *ep_info;
    struct fw_bl_params_node *next_params_info;
};

struct fw_bl_params {
    struct fw_param_header h;
    struct fw_bl_params_node *head;
};

typedef char fw_check_img[(sizeof(struct fw_image_info) == 24) ? 1 : -1];
typedef char fw_check_ep [(sizeof(struct fw_ep_info) == 88) ? 1 : -1];
typedef char fw_check_nd [(sizeof(struct fw_bl_params_node) == 32) ? 1 : -1];
typedef char fw_check_bp [(sizeof(struct fw_bl_params) == 16) ? 1 : -1];

/* TF-A parameter constants (param_header_exp.h,
 * tbbr_img_def_exp.h, ep_info_exp.h, and the platform's
 * BL2 descriptors). */
#define FW_PARAM_EP        0x01u
#define FW_PARAM_BL_PARAMS 0x05u
#define FW_PARAM_VERSION_2 0x02u
#define FW_IMG_TFA         3u    /* BL31_IMAGE_ID */
#define FW_IMG_PAYLOAD     5u    /* BL33_IMAGE_ID */
#define FW_IMG_RMM         35u   /* RMM_IMAGE_ID  */
#define FW_EP_EXECUTABLE   0x08u
#define FW_EP_FIRST_EXE    0x10u
#define FW_EP_NON_SECURE   0x01u
#define FW_EP_REALM        0x21u
#define FW_IMG_PLAT_SETUP  0x04u /* IMAGE_ATTRIB_PLAT_SETUP */
/* SPSR_64 values per TF-A's macro: EL<<2 | SP_ELX | DAIF(all)<<6. */
#define FW_SPSR_EL3H 0x3cdu      /* MODE_EL3h = 0x9 | DAIF<<6 */
#define FW_SPSR_EL2H 0x3c9u      /* MODE_EL2h = 0x9 | DAIF<<6 */

/* Offsets of the pieces inside the one-page handoff
 * block. */
#define HB_PARAMS   0x000u
#define HB_NODE_TFA 0x040u
#define HB_NODE_RMM 0x080u
#define HB_NODE_PAY 0x0c0u
#define HB_EP_TFA   0x100u
#define HB_IMG_TFA  0x160u
#define HB_EP_RMM   0x1c0u
#define HB_IMG_RMM  0x220u
#define HB_EP_PAY   0x280u
#define HB_IMG_PAY  0x2e0u
#define HB_SPAN     0x300u

/* The entry primitive (tinycplat-fwenv-aarch64-ops.s):
 * BL2's own handoff - ELR/SPSR set from the TF-A entry
 * point, the parameter block in x0, eret. */
void tinycplat_fwenv_enter_asm(uint64_t entry, uint64_t params);

/* Placed bytes must be visible to the next stage's
 * instruction fetch and data reads alike: clean the
 * range to the point of coherency, then invalidate the
 * instruction cache (the platform library's own range
 * primitives). */
static void tinycplat_fwenv_cache_sync(uint64_t addr, uint64_t len)
{
    tinycplat_dcache_clean_range((unsigned long)addr,
                                 (unsigned long)len);
    tinycplat_icache_flush_all();
}

/* ------------------------------------------------------------------ */
/* Small local helpers (no libc surface in this TU).                  */
/* ------------------------------------------------------------------ */

static void fw_copy(void *dst, const void *src, uint64_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    uint64_t i;

    for (i = 0; i < n; i++)
        d[i] = s[i];
}

static void fw_zero(void *dst, uint64_t n)
{
    unsigned char *d = (unsigned char *)dst;
    uint64_t i;

    for (i = 0; i < n; i++)
        d[i] = 0;
}

static int fw_overlap(uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1)
{
    return a0 < b1 && b0 < a1;
}

/* --- failure recording -------------------------------------------- */
/* The record lands in the caller's build state; the info             */
/* query reports it verbatim.  The detail text speaks only            */
/* of the caller's firmware and this face's contract: what            */
/* was expected, what was delivered, and the fix.  Verbs:             */
/* %n the component's name, %x a hex value, %s a string.               */

static const char *fw_comp_name(int component)
{
    switch (component) {
    case TINYCPLAT_FWENV_COMP_TFA:     return "TF-A";
    case TINYCPLAT_FWENV_COMP_RMM:     return "RMM";
    case TINYCPLAT_FWENV_COMP_PAYLOAD: return "payload";
    default:                           return "component";
    }
}

static int fw_fail(struct tinycplat_fwenv_build *b, int code,
                   int component, uint64_t expected, uint64_t actual,
                   const char *fmt, ...)
{
    if (b) {
        char *p = b->fail_detail;
        size_t left = sizeof(b->fail_detail);
        va_list ap;

        b->fail_rc = code;
        b->fail_component = component;
        b->fail_expected = expected;
        b->fail_actual = actual;
        va_start(ap, fmt);
        while (*fmt && left > 1) {
            if (fmt[0] == '%' && fmt[1] == 'n') {
                const char *s = fw_comp_name(component);
                while (*s && left > 1) {
                    *p++ = *s++;
                    left--;
                }
                fmt += 2;
            } else if (fmt[0] == '%' && fmt[1] == 'x') {
                uint64_t v = va_arg(ap, uint64_t);
                char tmp[17];
                int i = 0;

                *p++ = '0';
                left--;
                if (left > 1) {
                    *p++ = 'x';
                    left--;
                }
                if (v == 0) {
                    if (left > 1) {
                        *p++ = '0';
                        left--;
                    }
                } else {
                    while (v) {
                        tmp[i++] = "0123456789abcdef"[v & 0xf];
                        v >>= 4;
                    }
                    while (i > 0 && left > 1) {
                        *p++ = tmp[--i];
                        left--;
                    }
                }
                fmt += 2;
            } else if (fmt[0] == '%' && fmt[1] == 's') {
                const char *s = va_arg(ap, const char *);
                while (*s && left > 1) {
                    *p++ = *s++;
                    left--;
                }
                fmt += 2;
            } else {
                *p++ = *fmt++;
                left--;
            }
        }
        *p = 0;
        va_end(ap);
    }
    return code;
}

static uint64_t fw_comp_addr(const struct tinycplat_fwenv_build *b,
                             int component)
{
    switch (component) {
    case TINYCPLAT_FWENV_COMP_TFA:     return b->tfa_addr;
    case TINYCPLAT_FWENV_COMP_RMM:     return b->realm_base;
    case TINYCPLAT_FWENV_COMP_PAYLOAD: return b->payload_addr;
    default:                           return 0;
    }
}

static uint64_t fw_comp_limit(const struct tinycplat_fwenv_build *b,
                              int component)
{
    switch (component) {
    case TINYCPLAT_FWENV_COMP_TFA:     return b->tfa_max;
    case TINYCPLAT_FWENV_COMP_RMM:     return b->rmm_max;
    case TINYCPLAT_FWENV_COMP_PAYLOAD: return b->payload_max;
    default:                           return 0;
    }
}

static void fw_refresh_ready(struct tinycplat_fwenv_build *b)
{
    b->ready = b->carved && b->handoff_built &&
        b->placed_size[TINYCPLAT_FWENV_COMP_TFA] != 0 &&
        b->placed_size[TINYCPLAT_FWENV_COMP_RMM] != 0 &&
        b->placed_size[TINYCPLAT_FWENV_COMP_PAYLOAD] != 0;
}

/* ------------------------------------------------------------------ */
/* Layer 1.                                                           */
/* ------------------------------------------------------------------ */

void tinycplat_fwenv_build_init(struct tinycplat_fwenv_build *b)
{
    int i;

    if (!b)
        return;
    for (i = 0; i < (int)sizeof(*b); i++)
        ((unsigned char *)b)[i] = 0;
    b->stage = TINYCPLAT_FWENV_EMPTY;
    b->fail_component = -1;
}

int tinycplat_fwenv_setup(struct tinycplat_fwenv_build *b,
                          const struct tinycplat_fwenv_options *o)
{
    int i;

    if (!b)
        return TINYCPLAT_FWENV_E_INVAL;
    if (!o)
        return fw_fail(b, TINYCPLAT_FWENV_E_INVAL, -1, 1, 0,
                       "no options struct was passed; expected a "
                       "pointer to struct tinycplat_fwenv_options - "
                       "pass one (every placement field may be "
                       "zero)");

    /* The source discipline: every source field belongs
     * to exactly one source, and a field set for a source
     * that was not selected is refused by name - never
     * silently ignored. */
    if (o->source != TINYCPLAT_FWENV_SRC_NONE &&
        o->source != TINYCPLAT_FWENV_SRC_MEMORY &&
        o->source != TINYCPLAT_FWENV_SRC_FETCH)
        return fw_fail(b, TINYCPLAT_FWENV_E_INVAL, -1,
                       TINYCPLAT_FWENV_SRC_FETCH, (uint64_t)o->source,
                       "options.source is not a "
                       "TINYCPLAT_FWENV_SRC_* value - set it to "
                       "SRC_MEMORY (the components are staged in "
                       "memory) or SRC_FETCH (a fetch callback "
                       "delivers them)");
    if (o->source != TINYCPLAT_FWENV_SRC_MEMORY) {
        for (i = 0; i < TINYCPLAT_FWENV_NCOMP; i++) {
            if (o->image[i].base != NULL || o->image[i].size != 0)
                return fw_fail(b, TINYCPLAT_FWENV_E_INVAL, i, 0,
                               o->image[i].size ?
                                   o->image[i].size :
                                   (uint64_t)o->image[i].base,
                               "options.image[%x] is set but "
                               "options.source is not SRC_MEMORY - "
                               "the staged images are only read "
                               "under SRC_MEMORY; clear image[] or "
                               "select SRC_MEMORY",
                               (uint64_t)i);
        }
    }
    if (o->source != TINYCPLAT_FWENV_SRC_FETCH) {
        if (o->fetch != NULL)
            return fw_fail(b, TINYCPLAT_FWENV_E_INVAL, -1, 0,
                           (uint64_t)o->fetch,
                           "options.fetch is set but "
                           "options.source is not SRC_FETCH - the "
                           "fetch callback is only called under "
                           "SRC_FETCH; clear fetch or select "
                           "SRC_FETCH");
        if (o->component_size != NULL)
            return fw_fail(b, TINYCPLAT_FWENV_E_INVAL, -1, 0,
                           (uint64_t)o->component_size,
                           "options.component_size is set but "
                           "options.source is not SRC_FETCH - the "
                           "size callback is only called under "
                           "SRC_FETCH; clear component_size or "
                           "select SRC_FETCH");
        if (o->source_ctx != NULL)
            return fw_fail(b, TINYCPLAT_FWENV_E_INVAL, -1, 0,
                           (uint64_t)o->source_ctx,
                           "options.source_ctx is set but "
                           "options.source is not SRC_FETCH - the "
                           "context is only handed to the fetch "
                           "callbacks; clear source_ctx or select "
                           "SRC_FETCH");
    }
    if (o->source == TINYCPLAT_FWENV_SRC_FETCH && o->fetch == NULL)
        return fw_fail(b, TINYCPLAT_FWENV_E_INVAL, -1, 1, 0,
                       "the source is SRC_FETCH but options.fetch "
                       "is NULL - set the fetch callback that "
                       "delivers the firmware bytes");

    /* Resolve: a zero placement field takes its platform
     * default; the source fields are recorded as given. */
    b->tfa_addr = o->tfa_addr ? o->tfa_addr
                              : TINYCPLAT_FWENV_DEF_TFA_ADDR;
    b->tfa_max = o->tfa_max ? o->tfa_max
                            : TINYCPLAT_FWENV_DEF_TFA_MAX;
    b->realm_base = o->realm_base ? o->realm_base
                                  : TINYCPLAT_FWENV_DEF_REALM_BASE;
    b->realm_size = o->realm_size ? o->realm_size
                                  : TINYCPLAT_FWENV_DEF_REALM_SIZE;
    b->rmm_max = o->rmm_max ? o->rmm_max
                            : TINYCPLAT_FWENV_DEF_RMM_MAX;
    b->payload_addr = o->payload_addr ? o->payload_addr
                                      : TINYCPLAT_FWENV_DEF_PAYLOAD_ADDR;
    b->payload_max = o->payload_max ? o->payload_max
                                    : TINYCPLAT_FWENV_DEF_PAYLOAD_MAX;
    b->handoff_addr = o->handoff_addr ? o->handoff_addr
                                      : TINYCPLAT_FWENV_DEF_HANDOFF_ADDR;
    b->source = o->source;
    /* Field by field, not a whole-struct copy: this file
     * must not grow a memmove dependency the platform's
     * freestanding programs do not already carry. */
    for (i = 0; i < TINYCPLAT_FWENV_NCOMP; i++) {
        b->image[i].base = o->image[i].base;
        b->image[i].size = o->image[i].size;
    }
    b->fetch = o->fetch;
    b->component_size = o->component_size;
    b->source_ctx = o->source_ctx;
    b->stage = TINYCPLAT_FWENV_SETUP;
    return TINYCPLAT_FWENV_OK;
}

int tinycplat_fwenv_carve(struct tinycplat_fwenv_build *b)
{
    if (!b)
        return TINYCPLAT_FWENV_E_INVAL;
    if (b->stage < TINYCPLAT_FWENV_SETUP)
        return fw_fail(b, TINYCPLAT_FWENV_E_STATE, -1,
                       TINYCPLAT_FWENV_SETUP, (uint64_t)b->stage,
                       "carve was called before setup resolved "
                       "the options - run tinycplat_fwenv_setup "
                       "first");
    if (b->placed_size[TINYCPLAT_FWENV_COMP_RMM] != 0)
        return fw_fail(b, TINYCPLAT_FWENV_E_STATE,
                       TINYCPLAT_FWENV_COMP_RMM, 0,
                       b->placed_size[TINYCPLAT_FWENV_COMP_RMM],
                       "the realm region cannot be set aside now: "
                       "the %n image is already placed in it - "
                       "carve before placing, or start over");
    if ((b->realm_base & 0xfff) || (b->realm_size & 0xfff) ||
        b->realm_size == 0)
        return fw_fail(b, TINYCPLAT_FWENV_E_INVAL,
                       TINYCPLAT_FWENV_COMP_RMM, 0x1000,
                       b->realm_size,
                       "the realm region must span a whole "
                       "number of 4 KiB pages; the realm size is "
                       "%x - round the region size up to a page "
                       "multiple", b->realm_size);
    if (b->rmm_max > b->realm_size)
        return fw_fail(b, TINYCPLAT_FWENV_E_INVAL,
                       TINYCPLAT_FWENV_COMP_RMM, b->realm_size,
                       b->rmm_max,
                       "the RMM limit (%x) is larger than the "
                       "realm region itself (%x) - lower rmm_max "
                       "or enlarge realm_size",
                       b->rmm_max, b->realm_size);
    if (fw_overlap(b->realm_base, b->realm_base + b->realm_size,
                   b->tfa_addr, b->tfa_addr + b->tfa_max) ||
        fw_overlap(b->realm_base, b->realm_base + b->realm_size,
                   b->payload_addr,
                   b->payload_addr + b->payload_max) ||
        fw_overlap(b->realm_base, b->realm_base + b->realm_size,
                   b->handoff_addr, b->handoff_addr + 0x1000))
        return fw_fail(b, TINYCPLAT_FWENV_E_INVAL,
                       TINYCPLAT_FWENV_COMP_RMM, 0, 1,
                       "the realm region overlaps another "
                       "component's region - move realm_base or "
                       "the other component so the regions are "
                       "disjoint");

    fw_zero((void *)b->realm_base, b->realm_size);
    fw_zero((void *)b->handoff_addr, 0x1000);
    tinycplat_fwenv_cache_sync(b->realm_base, b->realm_size);
    tinycplat_fwenv_cache_sync(b->handoff_addr, 0x1000);
    b->carved = 1;
    if (b->stage < TINYCPLAT_FWENV_CARVED)
        b->stage = TINYCPLAT_FWENV_CARVED;
    fw_refresh_ready(b);
    return TINYCPLAT_FWENV_OK;
}

/* Stream one component in from the fetch source into its
 * destination, enforcing the region limit as bytes land.
 * The chunk array is transfer scratch only: it lives for
 * this one call and holds no construction state. */
static int fw_place_fetch(struct tinycplat_fwenv_build *b,
                          int component, uint64_t dst, uint64_t limit)
{
    static unsigned char chunk[32 * 1024];
    uint64_t off = 0, known = 0;
    int have_known = 0;

    if (b->component_size &&
        b->component_size(b->source_ctx, component, &known) == 0)
        have_known = 1;
    if (have_known && known == 0)
        return fw_fail(b, TINYCPLAT_FWENV_E_EMPTY, component, 1, 0,
                       "the source reports the %n component is "
                       "empty; expected its firmware image - check "
                       "the file the source serves for this "
                       "component");
    if (have_known && known > limit)
        return fw_fail(b, TINYCPLAT_FWENV_E_TOOBIG, component,
                       limit, known,
                       "the %n image is %x bytes; the region the "
                       "platform reserves for it holds at most %x "
                       "- pass a smaller %n image, or enlarge the "
                       "region in the options",
                       known, limit);
    for (;;) {
        uint64_t got = 0;
        int rc = b->fetch(b->source_ctx, component, off,
                          chunk, sizeof(chunk), &got);
        if (rc != 0)
            return fw_fail(b, TINYCPLAT_FWENV_E_SOURCE, component,
                           have_known ? known : 0, off,
                           "the byte source failed while "
                           "delivering the %n image at offset %x - "
                           "check the source (the service Linux "
                           "file and the channel) and retry", off);
        if (got == 0)
            break;
        if (got > sizeof(chunk))
            return fw_fail(b, TINYCPLAT_FWENV_E_SOURCE, component,
                           (uint64_t)sizeof(chunk), got,
                           "the byte source delivered more bytes "
                           "than were requested for the %n image - "
                           "the fetch callback must report at most "
                           "the requested count");
        if (off + got > limit)
            return fw_fail(b, TINYCPLAT_FWENV_E_TOOBIG, component,
                           limit, off + got,
                           "the %n image exceeds %x bytes as it "
                           "streams in; the region the platform "
                           "reserves for it holds at most that - "
                           "pass a smaller %n image, or enlarge "
                           "the region in the options", limit);
        fw_copy((void *)(dst + off), chunk, got);
        off += got;
        if (have_known && off >= known)
            break;
    }
    if (off == 0)
        return fw_fail(b, TINYCPLAT_FWENV_E_EMPTY, component, 1, 0,
                       "the source delivered no bytes for the %n "
                       "component; expected its firmware image - "
                       "check the file the source serves for this "
                       "component");
    if (have_known && off != known)
        return fw_fail(b, TINYCPLAT_FWENV_E_SOURCE, component,
                       known, off,
                       "the byte source ended the %n stream "
                       "early: it announced %x bytes but "
                       "delivered %x - check the source and retry",
                       known, off);
    b->placed_size[component] = off;
    return TINYCPLAT_FWENV_OK;
}

int tinycplat_fwenv_place(struct tinycplat_fwenv_build *b,
                          int component)
{
    uint64_t dst, limit;

    if (!b)
        return TINYCPLAT_FWENV_E_INVAL;
    if (component < 0 || component >= TINYCPLAT_FWENV_NCOMP)
        return fw_fail(b, TINYCPLAT_FWENV_E_INVAL, component,
                       TINYCPLAT_FWENV_NCOMP - 1,
                       (uint64_t)component,
                       "unknown component id; expected one of "
                       "TINYCPLAT_FWENV_COMP_TFA / _RMM / _PAYLOAD");
    if (b->stage < TINYCPLAT_FWENV_SETUP)
        return fw_fail(b, TINYCPLAT_FWENV_E_STATE, component,
                       TINYCPLAT_FWENV_SETUP, (uint64_t)b->stage,
                       "place was called before setup resolved "
                       "the options - run tinycplat_fwenv_setup "
                       "first");
    dst = fw_comp_addr(b, component);
    limit = fw_comp_limit(b, component);

    if (b->source == TINYCPLAT_FWENV_SRC_MEMORY) {
        const struct tinycplat_fwenv_image *im = &b->image[component];
        uint64_t src = (uint64_t)im->base;

        if (im->size == 0)
            return fw_fail(b, TINYCPLAT_FWENV_E_EMPTY, component,
                           1, 0,
                           "the %n image passed in the options "
                           "is empty (size 0); expected the "
                           "component's firmware image - set "
                           "image[%x].base and .size to the staged "
                           "bytes", (uint64_t)component);
        if (im->size > limit)
            return fw_fail(b, TINYCPLAT_FWENV_E_TOOBIG, component,
                           limit, im->size,
                           "the %n image is %x bytes; the region "
                           "the platform reserves for it holds at "
                           "most %x - pass a smaller %n image, or "
                           "enlarge the region in the options",
                           im->size, limit);
        if (src != dst) {
            if (fw_overlap(src, src + im->size, dst, dst + im->size))
                return fw_fail(b, TINYCPLAT_FWENV_E_INVAL,
                               component, dst, src,
                               "the %n image partly overlaps its "
                               "load address (%x) - stage it "
                               "somewhere disjoint, or exactly at "
                               "the load address", dst);
            fw_copy((void *)dst, im->base, im->size);
        }
        b->placed_size[component] = im->size;
    } else if (b->source == TINYCPLAT_FWENV_SRC_FETCH) {
        int rc;

        if (!b->fetch)
            return fw_fail(b, TINYCPLAT_FWENV_E_INVAL, component,
                           1, 0,
                           "the source is SRC_FETCH but the "
                           "build's fetch callback is NULL - set "
                           "the fetch callback that delivers the "
                           "firmware bytes");
        rc = fw_place_fetch(b, component, dst, limit);
        if (rc != TINYCPLAT_FWENV_OK)
            return rc;
    } else {
        return fw_fail(b, TINYCPLAT_FWENV_E_INVAL, component,
                       TINYCPLAT_FWENV_SRC_FETCH,
                       (uint64_t)b->source,
                       "no usable byte source for the %n image: "
                       "the build's source is neither SRC_MEMORY "
                       "nor SRC_FETCH - firmware only ever "
                       "arrives through the caller's source; set "
                       "one");
    }

    if (*(const uint32_t *)dst == 0)
        return fw_fail(b, TINYCPLAT_FWENV_E_EMPTY, component, 1, 0,
                       "the placed %n bytes start with a zero "
                       "word; expected the component's firmware "
                       "image - check that the source serves the "
                       "right file for this component");
    tinycplat_fwenv_cache_sync(dst, b->placed_size[component]);
    if (b->placed_size[TINYCPLAT_FWENV_COMP_TFA] != 0 &&
        b->placed_size[TINYCPLAT_FWENV_COMP_RMM] != 0 &&
        b->placed_size[TINYCPLAT_FWENV_COMP_PAYLOAD] != 0 &&
        b->stage < TINYCPLAT_FWENV_PLACED)
        b->stage = TINYCPLAT_FWENV_PLACED;
    fw_refresh_ready(b);
    return TINYCPLAT_FWENV_OK;
}

static void fw_fill_ep(struct fw_ep_info *ep, uint32_t attr,
                       uint64_t pc, uint32_t spsr)
{
    int i;

    ep->h.type = FW_PARAM_EP;
    ep->h.version = FW_PARAM_VERSION_2;
    ep->h.size = (uint16_t)sizeof(*ep);
    ep->h.attr = attr;
    ep->pc = pc;
    ep->spsr = spsr;
    ep->reserved = 0;
    for (i = 0; i < 8; i++)
        ep->args[i] = 0;
}

static void fw_fill_img(struct fw_image_info *im, uint32_t attr,
                        uint64_t base, uint64_t size, uint64_t max)
{
    im->h.type = FW_PARAM_EP;
    im->h.version = FW_PARAM_VERSION_2;
    im->h.size = (uint16_t)sizeof(*im);
    im->h.attr = attr;
    im->image_base = base;
    im->image_size = (uint32_t)size;
    im->image_max_size = (uint32_t)max;
}

int tinycplat_fwenv_handoff(struct tinycplat_fwenv_build *b)
{
    unsigned char *hb;
    struct fw_bl_params *params;
    struct fw_bl_params_node *nt, *nr, *np;
    int need;

    if (!b)
        return TINYCPLAT_FWENV_E_INVAL;
    if (b->stage < TINYCPLAT_FWENV_SETUP)
        return fw_fail(b, TINYCPLAT_FWENV_E_STATE, -1,
                       TINYCPLAT_FWENV_SETUP, (uint64_t)b->stage,
                       "handoff was called before setup resolved "
                       "the options - run tinycplat_fwenv_setup "
                       "first");
    for (need = 0; need < TINYCPLAT_FWENV_NCOMP; need++) {
        if (b->placed_size[need] == 0)
            return fw_fail(b, TINYCPLAT_FWENV_E_STATE, need, 1, 0,
                           "the handoff cannot be built yet: "
                           "the %n component has not been placed "
                           "- place every component first (the "
                           "convenience call runs the steps in "
                           "order)");
    }

    hb = (unsigned char *)b->handoff_addr;
    fw_zero(hb, HB_SPAN);
    params = (struct fw_bl_params *)(hb + HB_PARAMS);
    nt = (struct fw_bl_params_node *)(hb + HB_NODE_TFA);
    nr = (struct fw_bl_params_node *)(hb + HB_NODE_RMM);
    np = (struct fw_bl_params_node *)(hb + HB_NODE_PAY);

    params->h.type = FW_PARAM_BL_PARAMS;
    params->h.version = FW_PARAM_VERSION_2;
    params->h.size = (uint16_t)sizeof(*params);
    params->h.attr = 0;
    params->head = nt;

    nt->image_id = FW_IMG_TFA;
    nt->image_info = (struct fw_image_info *)(hb + HB_IMG_TFA);
    nt->ep_info = (struct fw_ep_info *)(hb + HB_EP_TFA);
    nt->next_params_info = nr;
    fw_fill_ep(nt->ep_info, FW_EP_EXECUTABLE | FW_EP_FIRST_EXE,
               b->tfa_addr, FW_SPSR_EL3H);
    fw_fill_img(nt->image_info, FW_IMG_PLAT_SETUP, b->tfa_addr,
                b->placed_size[TINYCPLAT_FWENV_COMP_TFA],
                b->tfa_max);

    nr->image_id = FW_IMG_RMM;
    nr->image_info = (struct fw_image_info *)(hb + HB_IMG_RMM);
    nr->ep_info = (struct fw_ep_info *)(hb + HB_EP_RMM);
    nr->next_params_info = np;
    fw_fill_ep(nr->ep_info, FW_EP_REALM | FW_EP_EXECUTABLE,
               b->realm_base, 0);
    fw_fill_img(nr->image_info, 0, b->realm_base,
                b->placed_size[TINYCPLAT_FWENV_COMP_RMM],
                b->realm_size - 0x1000);

    np->image_id = FW_IMG_PAYLOAD;
    np->image_info = (struct fw_image_info *)(hb + HB_IMG_PAY);
    np->ep_info = (struct fw_ep_info *)(hb + HB_EP_PAY);
    np->next_params_info = 0;
    fw_fill_ep(np->ep_info, FW_EP_NON_SECURE | FW_EP_EXECUTABLE,
               b->payload_addr, FW_SPSR_EL2H);
    fw_fill_img(np->image_info, 0, b->payload_addr,
                b->placed_size[TINYCPLAT_FWENV_COMP_PAYLOAD],
                b->payload_max);

    tinycplat_fwenv_cache_sync(b->handoff_addr, HB_SPAN);
    b->handoff_built = 1;
    if (b->stage < TINYCPLAT_FWENV_READY)
        b->stage = TINYCPLAT_FWENV_READY;
    fw_refresh_ready(b);
    return TINYCPLAT_FWENV_OK;
}

int tinycplat_fwenv_enter(struct tinycplat_fwenv_build *b)
{
    if (!b)
        return TINYCPLAT_FWENV_E_INVAL;
    fw_refresh_ready(b);
    if (!b->ready)
        return fw_fail(b, TINYCPLAT_FWENV_E_STATE, -1, 1, 0,
                       "the firmware environment is not ready "
                       "to enter: construction is incomplete - "
                       "run the steps in order (setup, carve, "
                       "place, handoff) or use "
                       "tinycplat_fwenv_build()");
    tinycplat_fwenv_enter_asm(b->tfa_addr, b->handoff_addr);
    /* The exception return does not come back. */
    return fw_fail(b, TINYCPLAT_FWENV_E_STATE, -1, 0, 1,
                   "entering TF-A returned, which the boot "
                   "protocol does not do - the TF-A image did "
                   "not take over; check that the TF-A "
                   "component is the runtime image of an "
                   "ENABLE_RME=1 build");
}

void tinycplat_fwenv_info_get(const struct tinycplat_fwenv_build *b,
                              struct tinycplat_fwenv_info *info)
{
    int i;

    if (!info)
        return;
    for (i = 0; i < (int)sizeof(*info); i++)
        ((unsigned char *)info)[i] = 0;
    info->fail_component = -1;
    if (!b)
        return;
    info->stage = b->stage;
    for (i = 0; i < TINYCPLAT_FWENV_NCOMP; i++)
        info->placed_size[i] = b->placed_size[i];
    info->realm_base = b->realm_base;
    info->realm_size = b->realm_size;
    info->carved = b->carved;
    info->handoff_built = b->handoff_built;
    info->ready = b->ready;
    info->fail_rc = b->fail_rc;
    info->fail_component = b->fail_component;
    info->fail_expected = b->fail_expected;
    info->fail_actual = b->fail_actual;
    for (i = 0; i < (int)sizeof(info->fail_detail); i++)
        info->fail_detail[i] = b->fail_detail[i];
}

/* ------------------------------------------------------------------ */
/* Convenience: the layer-1 calls in the protocol's order.            */
/* ------------------------------------------------------------------ */

int tinycplat_fwenv_build(const struct tinycplat_fwenv_options *opts,
                          struct tinycplat_fwenv_info *info)
{
    struct tinycplat_fwenv_build b;
    int rc, c;

    tinycplat_fwenv_build_init(&b);
    if (!opts) {
        rc = fw_fail(&b, TINYCPLAT_FWENV_E_INVAL, -1, 1, 0,
                     "no options struct was passed; expected a "
                     "pointer to struct tinycplat_fwenv_options "
                     "naming the firmware source (every "
                     "placement field may be zero)");
        if (info)
            tinycplat_fwenv_info_get(&b, info);
        return rc;
    }
    rc = tinycplat_fwenv_setup(&b, opts);
    if (rc == TINYCPLAT_FWENV_OK)
        rc = tinycplat_fwenv_carve(&b);
    if (rc == TINYCPLAT_FWENV_OK)
        for (c = 0; c < TINYCPLAT_FWENV_NCOMP; c++) {
            rc = tinycplat_fwenv_place(&b, c);
            if (rc != TINYCPLAT_FWENV_OK)
                break;
        }
    if (rc == TINYCPLAT_FWENV_OK)
        rc = tinycplat_fwenv_handoff(&b);
    if (rc == TINYCPLAT_FWENV_OK)
        rc = tinycplat_fwenv_enter(&b);
    /* Reached only on failure: enter does not return on
     * success. */
    if (info)
        tinycplat_fwenv_info_get(&b, info);
    return rc;
}
