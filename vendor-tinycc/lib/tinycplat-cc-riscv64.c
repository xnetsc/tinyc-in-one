/* tinycplat-cc-riscv64.c - the riscv64 implementation of
 * the confidential-computing convenience face
 * (tinycplat-cc.h).  The interface is the same one as on
 * every other CPU; the conclusion here is the honest one
 * for this build: no confidential manager stack (no TSM)
 * is in position, so detection names that, and loading
 * answers the same way. */


#include "tinycplat-cc.h"

/* The deployment marker (see tinycvirt-svc.h): the service
 * client TU defines it strongly; this surface's core TU
 * carries a weak definition of the same marker, so a program
 * that references this surface forms the same deployment unit
 * (program plus service image).  A program that references
 * both surfaces still links - the strong definition stands -
 * and the compiler's placement keys on the marker either way. */
__attribute__((weak)) const int __tinycsvc_required = 1;


/* The library's translation units carry no libc; the two
 * memory primitives this face needs are its own. */
static void cc_memset(void *dst, int c, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    unsigned long i;

    for (i = 0; i < n; i++)
        d[i] = (unsigned char)c;
}

static void cc_memcpy(void *dst, const void *src, unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    unsigned long i;

    for (i = 0; i < n; i++)
        d[i] = s[i];
}


int tinycplat_cc_detect(struct tinycplat_cc_status *st)
{
    if (!st)
        return TINYCPLAT_CC_E_INVAL;
    cc_memset(st, 0, sizeof(*st));
    st->tech = TINYCPLAT_CC_NONE;
    st->can_run = 0;
    st->can_measure = 0;
    st->host_events = 0;
    st->boundary_intercept = 0;
    st->exec_form = TINYCPLAT_CC_EXEC_LOCAL;
    st->stack = TINYCPLAT_CC_STACK_ABSENT;
    st->reason = TINYCPLAT_CC_REASON_NO_STACK;
    st->reason_text =
        "no confidential-computing manager stack is in "
        "position on this machine in this build";
    st->evidence = 0;
    return 0;
}

int tinycplat_cc_load(const struct tinycplat_cc_image *img,
                      const struct tinycplat_cc_options *opts,
                      struct tinycplat_cc *cc)
{
    if (!img || !cc)
        return TINYCPLAT_CC_E_INVAL;
    if (cc->loaded)
        return TINYCPLAT_CC_E_STATE;
    cc_memset(&cc->opts, 0, sizeof cc->opts);
    if (opts)
        cc_memcpy(&cc->opts, opts, sizeof cc->opts);
    if (cc->opts.flags != 0)
        return TINYCPLAT_CC_E_INVAL;
    (void)tinycplat_cc_detect(&cc->status);
    cc->last_error = TINYCPLAT_CC_E_NOSTACK;
    return TINYCPLAT_CC_E_NOSTACK;
}

int tinycplat_cc_run(struct tinycplat_cc *cc)
{
    if (!cc)
        return TINYCPLAT_CC_E_INVAL;
    return TINYCPLAT_CC_E_STATE;
}

int tinycplat_cc_destroy(struct tinycplat_cc *cc)
{
    if (!cc)
        return TINYCPLAT_CC_E_INVAL;
    cc->loaded = 0;
    return 0;
}
