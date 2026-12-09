/* tinycvirt-sgx.h - presenting SGX to a guest on the x86_64
 * virtualization face of the platform library (tinycvirt.h).
 *
 * The service Linux is the framework's SGX driver: enclave
 * applications run inside it, under its mainline SGX driver,
 * and the security model does not care who drives - an
 * enclave does not trust its driver.  This surface is the one
 * native piece that arrangement leaves behind: when the
 * service machine is itself a guest of this library's VMM,
 * the VMM must present SGX to it - the CPUID leaves, the EPC
 * sections, and the ENCLS exits the guest's driver issues.
 * That is all this header is: the presentation shape, in the
 * same two layers and the same exit-callback model as the
 * rest of tinycvirt.h.  No enclave is built, loaded or
 * measured here; that is the guest driver's work, exactly as
 * on bare metal.
 *
 * Evidence level, stated plainly: this surface is build- and
 * encoding-level only.  x86 VT-x itself has no true-run
 * environment yet (no /dev/kvm on the development machine,
 * CI runners do not expose VMX), and SGX presentation
 * inherits exactly that level: the probe below performs the
 * real CPUID reads and reports what the machine actually
 * has - on a machine without SGX (or without VMX) it
 * returns TINYCVIRT_E_NODEV, which is an environment fact,
 * not an implementation gap.
 *
 * Vendor discipline: SGX is an Intel facility on a target
 * shared with AMD (whose facility is SEV).  The target and
 * the archive are not split by vendor; which vendor's
 * facilities exist is decided at runtime by
 * tinycvirt_plat_query (tinycvirt-plat.h).  Every entry
 * point below refuses by name, never silently: on a
 * non-Intel machine it returns TINYCVIRT_E_VENDOR, on an
 * Intel machine without SGX it returns TINYCVIRT_E_NODEV.
 * The two refusals are distinct because the remedies are
 * distinct - the wrong machine entirely, or the right
 * machine without the feature.
 */
#ifndef TINYCVIRT_SGX_H
#define TINYCVIRT_SGX_H

#include "tinycvirt.h"
#include "tinycvirt-plat.h"

/* ---------------------------------------------------------- */
/* CPUID shape (Intel SDM, leaf 7 and leaf 0x12)               */
/* ---------------------------------------------------------- */

/* leaf 7, subleaf 0 */
#define TINYCVIRT_SGX_CPUID7_EBX_SGX      (1u << 2)
#define TINYCVIRT_SGX_CPUID7_ECX_SGX_LC   (1u << 30)
/* leaf 0x12, subleaf 0, EAX feature bits */
#define TINYCVIRT_SGX1                    (1u << 0)
#define TINYCVIRT_SGX2                    (1u << 1)
#define TINYCVIRT_SGX_EXINFO_PT           (1u << 8)
#define TINYCVIRT_SGX_EXINFO_PAGE         (1u << 9)
#define TINYCVIRT_SGX_EINITTOKEN          (1u << 10)
/* leaf 0x12, subleaf >= 2: EAX[3:0] == 1 marks an EPC
 * section leaf; base = EBX[19:0]<<32 | EAX[31:12]<<12,
 * size = EDX[19:0]<<32 | ECX[31:12]<<12 */
#define TINYCVIRT_SGX_EPC_LEAF_TYPE       1u
#define TINYCVIRT_SGX_MAX_EPC_SECTIONS    8

struct tinycvirt_sgx_epc_section {
    unsigned long base;   /* host physical base of the section */
    unsigned long size;   /* bytes; 0 marks an empty slot      */
};

struct tinycvirt_sgx_caps {
    int sgx_present;      /* CPUID.7.0:EBX[2]                    */
    int sgx_lc;           /* launch control present (CPUID.7.0:ECX[30]) */
    unsigned features;    /* leaf 0x12.0 EAX                     */
    unsigned long attrs_lo, attrs_hi; /* leaf 0x12.1 EAX:EBX, ECX:EDX */
    unsigned misc_lo;     /* leaf 0x12.0 EBX (MISCSELECT)        */
    int n_sections;
    struct tinycvirt_sgx_epc_section
        sections[TINYCVIRT_SGX_MAX_EPC_SECTIONS];
};

/* Layer 1: probe the host.  Performs the CPUID reads itself;
 * returns 0 and fills *caps when SGX is present,
 * TINYCVIRT_E_VENDOR on a non-Intel machine,
 * TINYCVIRT_E_NODEV when an Intel CPU (or the hypervisor
 * below us) does not expose SGX. */
int tinycvirt_x86_sgx_probe(struct tinycvirt_sgx_caps *caps);

/* Layer 1, encoding level: decode one leaf-0x12 subleaf >= 2
 * register set into a section (returns 0, or
 * TINYCVIRT_E_INVAL when the leaf is not an EPC section).
 * Pure: it operates on caller-supplied values, so the
 * decoding is testable on any machine. */
int tinycvirt_x86_sgx_decode_epc_leaf(unsigned eax, unsigned ebx,
                                      unsigned ecx, unsigned edx,
                                      struct tinycvirt_sgx_epc_section *out);

/* ---------------------------------------------------------- */
/* ENCLS leaves (the guest driver's supervisor calls)          */
/* ---------------------------------------------------------- */

enum tinycvirt_sgx_encls_leaf {
    TINYCVIRT_ENCLS_ECREATE = 0,
    TINYCVIRT_ENCLS_EADD    = 1,
    TINYCVIRT_ENCLS_EINIT   = 2,
    TINYCVIRT_ENCLS_EREMOVE = 3,
    TINYCVIRT_ENCLS_EDGBRD  = 4,
    TINYCVIRT_ENCLS_EDGBWR  = 5,
    TINYCVIRT_ENCLS_EEXTEND = 6,
    TINYCVIRT_ENCLS_ELDU    = 7,
    TINYCVIRT_ENCLS_EBLOCK  = 8,
    TINYCVIRT_ENCLS_EPA     = 9,
    TINYCVIRT_ENCLS_EWB     = 10,
    TINYCVIRT_ENCLS_ETRACK  = 11,
    TINYCVIRT_ENCLS_EAUG    = 12,
    TINYCVIRT_ENCLS_EMODPR  = 13,
    TINYCVIRT_ENCLS_EMODT   = 14
};

/* VMX basic exit reason for an ENCLS interception, and the
 * secondary processor-based control that arms it. */
#define TINYCVIRT_EXIT_REASON_ENCLS   67
#define TINYCVIRT_PROCBASED2_ENCLS_EXITING (1ull << 31)

/* ---------------------------------------------------------- */
/* Presentation to a guest (layer 1, then layer 2)             */
/* ---------------------------------------------------------- */

struct tinycvirt_sgx_vm;

/* Layer 1: carve a virtual EPC out of a probed host section
 * and bind it to a VM created on the tinycvirt x86 face.
 * The carve is a plain subrange of one host section; the
 * guest sees it as its EPC section 0 through CPUID leaf
 * 0x12, and its pages are mapped in the VM's EPT as the
 * guest driver ECREATEs/EADDs them - an ENCLS exit reaches
 * the VM's exit callback as reason TINYCVIRT_EXIT_REASON_ENCLS
 * with the leaf in the exit struct's qualification, under
 * the usual three-way decision (handle, forward to the
 * library's ENCLS emulation, terminate).  Presentation
 * requires the host caps to say SGX is present; the
 * refusals are TINYCVIRT_E_VENDOR on a non-Intel machine
 * and TINYCVIRT_E_NODEV on an Intel machine without SGX. */
int tinycvirt_x86_sgx_vm_bind(struct tinycvirt_vm *vm,
                              const struct tinycvirt_sgx_caps *caps,
                              int host_section,
                              unsigned long guest_base,
                              unsigned long size,
                              struct tinycvirt_sgx_vm **out);
int tinycvirt_x86_sgx_vm_unbind(struct tinycvirt_sgx_vm *sgx_vm);

/* Layer 1: the library's own ENCLS disposition - the backend
 * a callback forwards to.  Executes the leaf against the
 * bound virtual EPC (or faults it into the guest, as the
 * architecture requires) and leaves the result in the exit
 * struct, like every other forward on this face. */
enum tinycvirt_exit_decision
tinycvirt_x86_sgx_encls_forward(struct tinycvirt_vm *vm,
                                struct tinycvirt_exit *exit);

/* Layer 2: present SGX to a VM in one call - probe, take the
 * largest host section, carve `size` bytes (0 = the whole
 * section) at guest physical `guest_base`, bind, and arm
 * ENCLS exiting.  Only the composition of the layer-1 calls
 * above; the bound object is the same one they produce, and
 * the caller may interleave layer-1 calls on it. */
struct tinycvirt_sgx_options {
    unsigned long guest_base;  /* 0 = 0x0 (section at guest 0 is
                                  not usable; see the CHECK)   */
    unsigned long size;        /* 0 = whole largest section     */
};
int tinycvirt_x86_sgx_present(struct tinycvirt_vm *vm,
                              const struct tinycvirt_sgx_options *opts,
                              struct tinycvirt_sgx_vm **out);

#endif /* TINYCVIRT_SGX_H */
