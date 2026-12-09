/* tinycvirt common core: the page-table pool every stage-2 /
 * EPT builder in this layer draws from.
 *
 * The pool is a bump allocator over caller-supplied memory:
 * no hidden state, no other allocation anywhere in the layer.
 * Page tables are never freed individually (unmapping clears
 * entries, it does not return tables), which is what makes a
 * bump allocator sufficient; pool exhaustion is reported as
 * TINYCVIRT_E_NOMEM, never silently worked around.
 */

#include "tinycvirt.h"
#include "tinycvirt-internal.h"

/* The deployment marker (see tinycvirt-svc.h): the service
 * client TU defines it strongly; the virtualization surface
 * carries a weak definition of the same marker, so a program
 * that references this surface forms the same deployment unit
 * (program plus service image).  A program that references
 * both surfaces still links - the strong definition stands -
 * and the compiler's placement keys on the marker either way. */
__attribute__((weak)) const int __tinycsvc_required = 1;

void tinycvirt_pool_init(struct tinycvirt_pool *p, void *mem,
                         unsigned long size)
{
    p->base = (unsigned long)mem;
    p->size = size;
    p->used = 0;
}

void *tinycvirt_pool_alloc(struct tinycvirt_pool *p,
                           unsigned long size, unsigned long align)
{
    unsigned long off = (p->used + (align - 1)) & ~(align - 1);
    unsigned long addr;
    if (off > p->size || size > p->size - off)
        return 0;
    addr = p->base + off;
    p->used = off + size;
    /* tables are handed out zeroed */
    {
        unsigned long i;
        for (i = 0; i < size; i++)
            ((volatile unsigned char *)addr)[i] = 0;
    }
    return (void *)addr;
}

unsigned long tinycvirt_pool_used(const struct tinycvirt_pool *p)
{
    return p->used;
}
