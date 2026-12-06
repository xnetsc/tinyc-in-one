/* Shared declarations between the carrier proper (carrier.c, kernel
 * context, full kernel headers) and the payload translation unit
 * (guest.c, freestanding headers only). Addresses cross this
 * boundary as plain integers; the two sides never share a pointer
 * type they could disagree on. */
#ifndef ROUTEA_CARRIER_H
#define ROUTEA_CARRIER_H

struct routea_result {
    int probe_rc;          /* layer vmx_probe return code        */
    int probe_supported;   /* caps.supported after the probe     */
    int stage;             /* failing stage, 0 = all stages ok   */
    int rc;                /* layer return code at the failure   */
    unsigned long exits;   /* VM exits the layer counted         */
    unsigned long mbox[16];/* mailbox image after the run        */
    unsigned long test_word; /* first word of the EPT test page  */
};

/* Everything the payload needs from the kernel side, prepared by
 * carrier.c before the session starts.
 *
 * The arena fields are physical addresses, passed as integers on
 * purpose: the layer addresses its own buffers (VMXON region,
 * VMCS page, EPT pool, the VM object's bitmaps/GDT/TSS) by their
 * pointer value taken as a physical address - the flat
 * environment's identity addressing, which the layer's source
 * assumes throughout. The carrier keeps that assumption true by
 * lending the CPU a page table for the session that identity-maps
 * the arena pages (see carrier.c), so guest.c forms the layer's
 * pointers from these physical addresses directly. */
struct routea_env {
    unsigned long guest_cr3;    /* PA of the guest PML4 page      */
    unsigned long span_va;      /* first module VA the guest runs */
    unsigned long span_pas;     /* host VA of a u64 array: the PA
                                   of each module page, in VA order */
    unsigned long span_pages;   /* entries in that array          */
    unsigned long mbox_host_va; /* host VA of the mailbox page    */
    unsigned long mbox_pa;      /* PA of the mailbox page         */
    unsigned long stack_pa;     /* PA of the guest stack page     */
    unsigned long test_host_va; /* host VA of the EPT test page   */
    unsigned long test_pa;      /* PA of the EPT test page        */
    unsigned long arena_vm;     /* PA of the VM object page block */
    unsigned long arena_vcpu;   /* PA of the vCPU object page     */
    unsigned long arena_vmxon;  /* PA of the VMXON region page    */
    unsigned long arena_vmcs;   /* PA of the VMCS page            */
    unsigned long arena_pool;   /* PA of the EPT pool block       */
    unsigned long arena_pool_size; /* EPT pool size in bytes      */
};

/* Runs the payload session against the layer on the current CPU.
 * The caller (carrier.c) owns the interrupt-off window, the
 * carrier IDT, the lent page table and the host-state
 * save/restore around this call; this function restores the
 * FS/GS base MSRs the layer's segment reload drops, immediately
 * after vm_create returns. Returns 0 when every payload stage
 * checked out. */
int routea_run_payload(struct routea_result *res,
                       const struct routea_env *env);

/* Stage-1 environment check: the layer's probe only, no VMX
 * session. Used by the carrier build that validates module
 * loading on a new kernel before the session is enabled. */
int routea_probe_only(struct routea_result *res);

#endif /* ROUTEA_CARRIER_H */
