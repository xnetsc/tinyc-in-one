/* test-static-inline.h - a static inline helper defined in a
 * header, included by several translation units of one link.
 * The body is multi-statement, so calls are not template-expanded:
 * each unit emits its own out-of-line copy.  SI_ADJ is defined by
 * the including unit before the include, so the copies' bodies
 * differ per unit while the source is shared. */
#ifndef SI_ADJ
#define SI_ADJ 0
#endif
extern int si_base(int);
static inline int hdr_helper(int x)
{
    int r = si_base(x);
    r += SI_ADJ;
    return r;
}
