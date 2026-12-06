/* Enlightened VMCS replacements for the four VMCS accessors
 * whose plain-instruction form is the wrong tool when the VMCS
 * lives in a Hyper-V enlightened VMCS (eVMCS) page.
 *
 * The layer (vendor-tinycc/lib/tinycvirt-x86_64.c, staged into
 * the build byte-identical) calls tinycvirt_x86_vmread /
 * vmwrite / vmptrld / vmptrst and the entry glue
 * __tinycvirt_x86_enter. In eVMCS mode, following exactly the
 * model KVM uses on Hyper-V (arch/x86/kvm/vmx/evmcs.c and
 * vmx_ops.h in the Linux kernel):
 *
 *   - VMREAD / VMWRITE are memory operations on the eVMCS page,
 *     through the field table in evmcs_table.h; a write clears
 *     the clean-field group bits of the field it touched.
 *   - VMPTRLD executes no instruction: it restamps the page
 *     header with the eVMCS version (1) and arms the current
 *     CPU's VP assist page (current_nested_vmcs = page PA,
 *     enlighten_vmentry = 1). The following VMLAUNCH/VMRESUME
 *     is then performed by Hyper-V against this page.
 *   - VMPTRLD's counterpart state (the "current" page) is kept
 *     across VMCLEAR, as in KVM; VMCLEAR itself stays the real
 *     instruction (evmcs_glue.S, the vendor glue).
 *   - The VMXON region keeps the physical CPU's revision id:
 *     only the VMCS page is restamped (KVM does the same; the
 *     layer writes the VMXON region itself, untouched here).
 *   - After every exit capture, the page is authoritative
 *     again (Hyper-V synced it), so hv_clean_fields is marked
 *     all-clean and hv_vp_id is stamped, exactly as KVM does in
 *     vmx_vcpu_run's exit path.
 *
 * Everything else the layer calls - VMXON/VMXOFF/VMCLEAR,
 * INVEPT/INVVPID, the segment readers and the entry/exit glue -
 * stays the vendor instruction-level code in evmcs_glue.S,
 * which is the vendor ops file with only the four wrappers
 * above removed and the entry glue renamed (the build script
 * re-derives it and diffs, so the provenance is mechanical).
 *
 * This file is carrier code, not layer code: it is the seam
 * where the carrier presents the layer's VMCS as an eVMCS.
 */
#include <stdint.h>
#include <stddef.h>

/* memcpy is __builtin_memcpy below: this TU is freestanding
 * like the layer's, and <string.h> is not among the headers
 * the kernel build's include set provides here. */

#include "evmcs_tlfs.h"
#include "evmcs_table.h"
#include "carrier.h"

/* KVM_EVMCS_VERSION: the only eVMCS version there is. */
#define EVMCS_REVISION_ID 1u

static void *evmcs_current_va;
static unsigned long evmcs_current_pa;

static const struct evmcs_field_rec *find_field(unsigned long enc)
{
    unsigned int i;

    for (i = 0; i < EVMCS_NFIELDS; i++)
        if (evmcs_fields[i].enc == (uint16_t)enc)
            return &evmcs_fields[i];
    return NULL;
}

/* Field width from the encoding's type bits (14:13), as the
 * architecture defines them; natural width is 64-bit here. */
static unsigned int field_size(unsigned long enc)
{
    switch ((enc >> 13) & 3) {
    case 0: return 2;   /* 16-bit        */
    case 1: return 8;   /* 64-bit        */
    case 2: return 4;   /* 32-bit        */
    default: return 8;  /* natural width */
    }
}

uint64_t tinycvirt_x86_vmread(unsigned long field, int *status)
{
    const struct evmcs_field_rec *r;
    uint64_t v = 0;

    if (status)
        *status = 0;
    r = find_field(field);
    if (!r || !evmcs_current_va) {
        /* No such field in the eVMCS v1 table, or no page
         * armed: the VMfailInvalid analog. */
        if (status)
            *status = 2;
        return 0;
    }
    __builtin_memcpy(&v, (const char *)evmcs_current_va + r->off,
           field_size(field));
    return v;
}

int tinycvirt_x86_vmwrite(unsigned long field, uint64_t value)
{
    const struct evmcs_field_rec *r;
    struct hv_enlightened_vmcs *e;

    r = find_field(field);
    if (!r || !evmcs_current_va)
        return 2;   /* VMfailInvalid analog */
    e = evmcs_current_va;
    __builtin_memcpy((char *)e + r->off, &value, field_size(field));
    /* The write dirties the field's clean-field group(s);
     * masks of 0 (e.g. GUEST_RIP, which has no group) and of
     * ALL (fields with no group of their own) both fall out
     * of the table as-is. */
    e->hv_clean_fields &= ~(uint32_t)r->clean;
    return 0;
}

int tinycvirt_x86_vmptrld(unsigned long vmcs_pa)
{
    struct hv_enlightened_vmcs *e;
    struct hv_vp_assist_page *ap = evmcs_assist_va;

    if (!ap)
        return 2;   /* carrier did not arm the assist page */
    /* Inside the session the arena is mapped VA == PA, so the
     * page's host VA is its PA. */
    e = (struct hv_enlightened_vmcs *)(uintptr_t)vmcs_pa;
    e->revision_id = EVMCS_REVISION_ID;
    e->abort = 0;
    evmcs_current_va = e;
    evmcs_current_pa = vmcs_pa;
    ap->current_nested_vmcs = vmcs_pa;
    ap->enlighten_vmentry = 1;
    return 0;
}

uint64_t tinycvirt_x86_vmptrst(void)
{
    return evmcs_current_pa;
}

/* The vendor entry glue, renamed in evmcs_glue.S. */
extern int evmcs_asm_enter(void *vcpu);

/* The layer-facing entry point keeps the vendor name; it is
 * the vendor glue plus KVM's post-exit eVMCS bookkeeping. */
int __tinycvirt_x86_enter(void *vcpu)
{
    int st = evmcs_asm_enter(vcpu);
    struct hv_enlightened_vmcs *e = evmcs_current_va;

    if (e) {
        /* The exit synced the page: every group is clean
         * again, and the page carries this VP's index. */
        e->hv_clean_fields |= 0xFFFFu;
        e->hv_vp_id = evmcs_vp_index_val;
    }
    return st;
}
