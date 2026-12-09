/* tinycvirt internal hooks: the interface between the
 * per-architecture virtualization translation units and their
 * assembly glue.  Not part of the user-facing surface in
 * tinycvirt.h.
 *
 * The shape is the same on all three architectures: a C run
 * loop calls __tinycvirt_<arch>_enter(vcpu), an assembly
 * helper that saves the host context into the vCPU object,
 * loads the guest registers out of it and transfers control
 * to the guest (vmlaunch/vmresume, eret, sret).  The exit
 * glue reverses it: guest registers land back in the vCPU
 * object, the raw exit fields are filled, the saved host
 * context is restored and enter() returns to the run loop,
 * which decodes the exit and calls the user's callback.
 */
#ifndef TINYCVIRT_INTERNAL_H
#define TINYCVIRT_INTERNAL_H

#include "tinycvirt.h"

/* The freestanding header set has no <string.h>, and the
 * -none targets' runtime archive provides no memory
 * functions; the layer zeroes and copies with its own
 * loops. */
static void __tinycvirt_zero(void *dst, unsigned long n)
{
    unsigned char *p = (unsigned char *)dst;
    while (n--)
        *p++ = 0;
}

static void __tinycvirt_copy(void *dst, const void *src,
                             unsigned long n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (n--)
        *d++ = *s++;
}

#if defined(TINYCPLAT_ARCH_X86_64)

/* enter: 0 = a VM-exit was captured in vcpu->exit (raw fields
 * still to be read from the VMCS by the run loop); nonzero =
 * vmlaunch/vmresume failed, the VMX instruction status
 * (1 VMfailValid, 2 VMfailInvalid). */
int __tinycvirt_x86_enter(struct tinycvirt_vcpu *vcpu);
/* host-state pieces the C side cannot read with plain C */
uint16_t __tinycvirt_x86_read_cs(void);
uint16_t __tinycvirt_x86_read_ss(void);
uint16_t __tinycvirt_x86_read_ds(void);
uint16_t __tinycvirt_x86_read_es(void);
uint16_t __tinycvirt_x86_read_fs(void);
uint16_t __tinycvirt_x86_read_gs(void);
uint16_t __tinycvirt_x86_read_tr(void);
uint16_t __tinycvirt_x86_read_ldtr(void);
void __tinycvirt_x86_reload_segments(uint16_t code_sel,
                                     uint16_t data_sel,
                                     uint16_t tr_sel);
unsigned long __tinycvirt_x86_exit_glue_addr(void);
/* the basic-exit-reason decode: a pure function of the raw
 * VMCS field, exported on the internal surface so the
 * data-level tests can drive the real table without VMX
 * operation (the run loop calls it on the value it read) */
enum tinycvirt_exit_reason __tinycvirt_x86_decode_reason(
    uint32_t basic);

/* The AMD SVM backend of the unified x86 face
 * (tinycvirt-svm-x86_64.c): the dispatch points the VMX TU's
 * public functions route to when the VM's backend is SVM,
 * plus the backend's own pieces the chain and the tests
 * address.  enter: runs the guest until the next #VMEXIT,
 * which the VMCB then describes; VMRUN has no instruction
 * status, an invalid VMCB state arrives as exit code
 * TINYCVIRT_SVM_EXIT_INVALID and the run loop folds it into
 * the entry-failure path. */
int __tinycvirt_x86_svm_enter(struct tinycvirt_vcpu *vcpu);
int __tinycvirt_x86_svm_vm_create(struct tinycvirt_vm *vm,
                                  void *host_save_page,
                                  void *pool_mem,
                                  unsigned long pool_size);
void __tinycvirt_x86_svm_vm_destroy(struct tinycvirt_vm *vm);
int __tinycvirt_x86_svm_vm_map(struct tinycvirt_vm *vm,
                               unsigned long gpa, unsigned long hpa,
                               unsigned flags);
int __tinycvirt_x86_svm_vm_unmap(struct tinycvirt_vm *vm,
                                 unsigned long gpa);
int __tinycvirt_x86_svm_vcpu_create(struct tinycvirt_vm *vm,
                                    struct tinycvirt_vcpu *vcpu,
                                    void *vmcb_page,
                                    unsigned long guest_cr3);
void __tinycvirt_x86_svm_vcpu_destroy(struct tinycvirt_vcpu *vcpu);
void __tinycvirt_x86_svm_vcpu_reset(struct tinycvirt_vcpu *vcpu,
                                    unsigned long entry,
                                    unsigned long stack_top);
int __tinycvirt_x86_svm_vcpu_run(struct tinycvirt_vcpu *vcpu,
                                 tinycvirt_exit_handler fn,
                                 void *ctx);
uint64_t __tinycvirt_x86_svm_get_reg(struct tinycvirt_vcpu *vcpu,
                                     int reg);
void __tinycvirt_x86_svm_set_reg(struct tinycvirt_vcpu *vcpu,
                                 int reg, uint64_t value);
int __tinycvirt_x86_svm_disposition(struct tinycvirt_vcpu *vcpu);
enum tinycvirt_exit_reason tinycvirt_x86_svm_decode_reason(
    uint32_t exit_code);
uint32_t __tinycvirt_x86_svm_eventinj(uint32_t inject_info);
/* physical address of the SVM TU's host extra-state VMCB
 * page, exchanged by the glue around VMRUN (0 until the
 * first SVM vm_create parks it) */
extern uint64_t __tinycvirt_x86_svm_host_vmcb_pa;

#elif defined(TINYCPLAT_ARCH_AARCH64)

/* enter: always returns after one guest exit, with the raw
 * fields of vcpu->exit filled by the vector glue. */
int __tinycvirt_a64_enter(struct tinycvirt_vcpu *vcpu);
/* the vector table the glue lives in */
extern char __tinycvirt_a64_vectors[];

#elif defined(TINYCPLAT_ARCH_RISCV64)

int __tinycvirt_rv_enter(struct tinycvirt_vcpu *vcpu);
extern char __tinycvirt_rv_trap[];

#endif

#endif /* TINYCVIRT_INTERNAL_H */
