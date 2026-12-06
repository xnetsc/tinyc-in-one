/* tinycvirt-sev.h - the AMD side of the bundled platform
 * library's virtualization face: SVM substrate plus the
 * SEV-SNP control plane.
 *
 * This is a library bundled with the package for programs
 * written against it; it is not part of the compiler.  Its
 * shape follows the Intel face in tinycvirt.h (two layers,
 * the same error codes, the same exit-interception chain) so
 * one program can drive either vendor's hardware through the
 * vendor face it probed at runtime - see tinycvirt-plat.h
 * for the probe.  Calling an AMD entry point on a non-AMD
 * machine fails with TINYCVIRT_E_VENDOR; on an AMD machine
 * without the named capability it fails with
 * TINYCVIRT_E_NODEV.  Neither case degrades silently.
 *
 * Where the control plane lives is a design decision of this
 * face, stated once here: everything that commands the
 * hardware is in this library - PSP command issue, ASID
 * allocation, RMP management, guest lifecycle, and the
 * forwarding of guest attestation/derivation requests.  The
 * service system that accompanies a deployment handles files
 * and certificate chains; it issues no PSP commands.  The
 * one actor that is not the library is the PSP firmware
 * itself: the library composes commands and carries them to
 * the mailbox, the firmware executes them.
 *
 * SEV generation: this face implements SEV-SNP.  The first
 * SEV generation is not implemented - it has no memory
 * integrity protection, and a measured-launch face built on
 * it would promise what the hardware does not provide.
 *
 * Layer 1 (substrate): SVM capability probe, the SVM
 * instruction wrappers, the VMCB layout, a nested page table
 * builder, ASID bookkeeping, RMP geometry and update
 * descriptors, PSP command encodings behind a registered
 * transport, and the GHCB protocol constants a VMM needs to
 * serve a guest.
 *
 * Layer 2 (convenience, built only on layer 1): measured
 * launch of a boot item (tinycsnp-ld.h defines the page
 * layout; the launch digest is computed by the shared code
 * there, so the value returned here is the value the shipped
 * ramfs tool prints for the same item), and typed forwarding
 * of guest messages (report and derived-key requests) to the
 * firmware.
 */
#ifndef TINYCVIRT_SEV_H
#define TINYCVIRT_SEV_H

#include <stddef.h>
#include <stdint.h>

#include "tinycvirt.h"      /* error codes, regs, pool, backend */
#include "tinycvirt-plat.h" /* vendor probe, E_VENDOR           */
#include "tinycsnp-ld.h"    /* launch digest + page layout      */

/* Error vocabulary extends tinycvirt.h's where this face
 * needs outcomes the shared set does not name: a firmware
 * or transport failure (the firmware status itself is kept
 * with the call, see last_fw_error), and a hardware refusal
 * that a retry may clear (the RMPUPDATE / PVALIDATE carry
 * outcomes). */
#define TINYCVIRT_E_IO      (-5)  /* firmware/transport failed   */
#define TINYCVIRT_E_AGAIN   (-6)  /* refused for now; retryable  */

/* ========================================================== */
/* Layer 1: SVM capability probe                               */
/* ========================================================== */

/* CPUID Fn8000_000A EDX feature bits (the ones named here). */
#define TINYCVIRT_AMD_SVM_F_NP            (1u << 0)
#define TINYCVIRT_AMD_SVM_F_LBRVIRT       (1u << 1)
#define TINYCVIRT_AMD_SVM_F_SVML          (1u << 2)
#define TINYCVIRT_AMD_SVM_F_NRIPS         (1u << 3)
#define TINYCVIRT_AMD_SVM_F_TSCRATEMSR    (1u << 4)
#define TINYCVIRT_AMD_SVM_F_VMCBCLEAN     (1u << 5)
#define TINYCVIRT_AMD_SVM_F_FLUSHBYASID   (1u << 6)
#define TINYCVIRT_AMD_SVM_F_DECODEASSISTS (1u << 7)
#define TINYCVIRT_AMD_SVM_F_PAUSEFILTER   (1u << 10)
#define TINYCVIRT_AMD_SVM_F_PFTHRESHOLD   (1u << 12)
#define TINYCVIRT_AMD_SVM_F_AVIC          (1u << 13)
#define TINYCVIRT_AMD_SVM_F_VVMSAVEVMLOAD (1u << 15)
#define TINYCVIRT_AMD_SVM_F_VGIF          (1u << 25)

struct tinycvirt_amd_svm_caps {
    uint32_t revision;   /* CPUID Fn8000_000A EAX [7:0]        */
    uint32_t nr_asids;   /* CPUID Fn8000_000A EBX: ASIDs 0..n-1 */
    uint32_t features;   /* CPUID Fn8000_000A EDX, bits above   */
};

/* Pure decode of the SVM capability leaves, split out so the
 * bit handling is testable without the hardware. */
void tinycvirt_amd_svm_caps_decode(uint32_t eax_a, uint32_t ebx,
                                   uint32_t edx,
                                   struct tinycvirt_amd_svm_caps *caps);

/* Probe this CPU.  0 on success; TINYCVIRT_E_VENDOR on a
 * non-AMD CPU; TINYCVIRT_E_NODEV on an AMD CPU without SVM
 * (disabled in firmware reads the same way). */
int tinycvirt_amd_svm_probe(struct tinycvirt_amd_svm_caps *caps);

/* ========================================================== */
/* Layer 1: SVM instruction wrappers (raw register level)      */
/* ========================================================== */

/* Each wrapper is the named instruction with the VMCB address
 * in RAX, nothing more: what the instruction does with the
 * state around it is the caller's program, as with the Intel
 * face's vmread/vmwrite.  These exist only in the x86_64
 * build of the library. */
void tinycvirt_amd_vmrun(uint64_t vmcb_pa);
void tinycvirt_amd_vmload(uint64_t vmcb_pa);
void tinycvirt_amd_vmsave(uint64_t vmcb_pa);
void tinycvirt_amd_stgi(void);
void tinycvirt_amd_clgi(void);
void tinycvirt_amd_vmmcall(void);

/* RMPUPDATE over the descriptor at desc_pa (see the RMP
 * section below).  Returns 0 when the entry was updated, the
 * instruction's nonzero result code when the firmware-level
 * update was refused, or TINYCVIRT_E_AGAIN when the carry
 * flag reports the update was not performed. */
int tinycvirt_amd_rmpupdate(uint64_t desc_pa);

/* PVALIDATE for one page: gpa is the guest physical address,
 * rmp_psize selects 4 KiB (0) or 2 MiB (1), validate sets (1)
 * or clears (0) the validated bit.  Returns 0 on success,
 * the instruction's nonzero result code otherwise, or
 * TINYCVIRT_E_AGAIN when no update happened and the change
 * must go through the GHCB page-state-change path instead.
 * A guest runs this for its own pages; a VMM runs it for
 * none - host pages are managed with RMPUPDATE. */
int tinycvirt_amd_pvalidate(uint64_t gpa, int rmp_psize, int validate);

/* ========================================================== */
/* Layer 1: VMCB layout                                        */
/* ========================================================== */

struct tinycvirt_amd_seg {
    uint16_t selector;
    uint16_t attrib;
    uint32_t limit;
    uint64_t base;
};

/* The intercept vector (control-area words 3 and 4 as one
 * u64): bit positions of the instruction/event intercepts
 * this face names, in the architecture's numbering (AMD APM
 * vol. 2, VMCB control area; the same numbering the kernel's
 * INTERCEPT_* enum uses, word 3 starting at bit 0 here).
 * CR/DR/exception intercepts live in their own control
 * words, below. */
#define TINYCVIRT_AMD_ICPT_INTR          0
#define TINYCVIRT_AMD_ICPT_NMI           1
#define TINYCVIRT_AMD_ICPT_SMI           2
#define TINYCVIRT_AMD_ICPT_INIT          3
#define TINYCVIRT_AMD_ICPT_VINTR         4
#define TINYCVIRT_AMD_ICPT_CR0_SEL_WRITE 5
#define TINYCVIRT_AMD_ICPT_IDTR_READ     6
#define TINYCVIRT_AMD_ICPT_GDTR_READ     7
#define TINYCVIRT_AMD_ICPT_LDTR_READ     8
#define TINYCVIRT_AMD_ICPT_TR_READ       9
#define TINYCVIRT_AMD_ICPT_IDTR_WRITE    10
#define TINYCVIRT_AMD_ICPT_GDTR_WRITE    11
#define TINYCVIRT_AMD_ICPT_LDTR_WRITE    12
#define TINYCVIRT_AMD_ICPT_TR_WRITE      13
#define TINYCVIRT_AMD_ICPT_RDTSC         14
#define TINYCVIRT_AMD_ICPT_RDPMC         15
#define TINYCVIRT_AMD_ICPT_PUSHF         16
#define TINYCVIRT_AMD_ICPT_POPF          17
#define TINYCVIRT_AMD_ICPT_CPUID         18
#define TINYCVIRT_AMD_ICPT_RSM           19
#define TINYCVIRT_AMD_ICPT_IRET          20
#define TINYCVIRT_AMD_ICPT_INTN          21
#define TINYCVIRT_AMD_ICPT_INVD          22
#define TINYCVIRT_AMD_ICPT_PAUSE         23
#define TINYCVIRT_AMD_ICPT_HLT           24
#define TINYCVIRT_AMD_ICPT_INVLPG        25
#define TINYCVIRT_AMD_ICPT_INVLPGA       26
#define TINYCVIRT_AMD_ICPT_IOIO          27
#define TINYCVIRT_AMD_ICPT_MSR           28
#define TINYCVIRT_AMD_ICPT_TASK_SWITCH   29
#define TINYCVIRT_AMD_ICPT_FERR_FREEZE   30
#define TINYCVIRT_AMD_ICPT_SHUTDOWN      31
#define TINYCVIRT_AMD_ICPT_VMRUN         32
#define TINYCVIRT_AMD_ICPT_VMMCALL       33
#define TINYCVIRT_AMD_ICPT_VMLOAD        34
#define TINYCVIRT_AMD_ICPT_VMSAVE        35
#define TINYCVIRT_AMD_ICPT_STGI          36
#define TINYCVIRT_AMD_ICPT_CLGI          37
#define TINYCVIRT_AMD_ICPT_SKINIT        38
#define TINYCVIRT_AMD_ICPT_RDTSCP        39
#define TINYCVIRT_AMD_ICPT_ICEBP         40
#define TINYCVIRT_AMD_ICPT_WBINVD        41
#define TINYCVIRT_AMD_ICPT_MONITOR       42
#define TINYCVIRT_AMD_ICPT_MWAIT         43
#define TINYCVIRT_AMD_ICPT_MWAIT_COND    44
#define TINYCVIRT_AMD_ICPT_XSETBV        45
#define TINYCVIRT_AMD_ICPT_RDPRU         46

/* int_ctl fields (control area, offset 0x60). */
#define TINYCVIRT_AMD_V_TPR_MASK        0x0fu
#define TINYCVIRT_AMD_V_IRQ             (1u << 8)
#define TINYCVIRT_AMD_V_GIF             (1u << 9)
#define TINYCVIRT_AMD_V_NMI_PENDING     (1u << 11)
#define TINYCVIRT_AMD_V_NMI_BLOCKING    (1u << 12)
#define TINYCVIRT_AMD_V_INTR_PRIO_SHIFT 16
#define TINYCVIRT_AMD_V_IGN_TPR         (1u << 20)
#define TINYCVIRT_AMD_V_INTR_MASKING    (1u << 24)

/* nested_ctl fields (control area, offset 0x90). */
#define TINYCVIRT_AMD_NESTED_NP       (1ull << 0)
#define TINYCVIRT_AMD_NESTED_SEV      (1ull << 1)
#define TINYCVIRT_AMD_NESTED_SEV_ES   (1ull << 2)
#define TINYCVIRT_AMD_NESTED_SNP      (1ull << 4)

/* event_inj encoding (control area, offset 0xA8):
 * vector [7:0], type [10:8], error-code-valid [11],
 * valid [31].  Types: */
#define TINYCVIRT_AMD_EVTTYPE_INTR     0
#define TINYCVIRT_AMD_EVTTYPE_NMI      2
#define TINYCVIRT_AMD_EVTTYPE_EXCP     3
#define TINYCVIRT_AMD_EVTTYPE_SWINT    4

struct __attribute__((__packed__)) tinycvirt_amd_vmcb_control {
    uint16_t intercept_cr_read;
    uint16_t intercept_cr_write;
    uint16_t intercept_dr_read;
    uint16_t intercept_dr_write;
    uint32_t intercept_exceptions;
    uint64_t intercept;
    uint8_t  reserved_14[0x3C - 0x14];
    uint16_t pause_filter_thresh;
    uint16_t pause_filter_count;
    uint64_t iopm_base_pa;
    uint64_t msrpm_base_pa;
    uint64_t tsc_offset;
    uint32_t guest_asid;
    uint8_t  tlb_control;
    uint8_t  reserved_5d[3];
    uint32_t int_ctl;
    uint32_t int_vector;
    uint32_t int_state;
    uint8_t  reserved_6c[4];
    uint32_t exit_code;
    uint32_t exit_code_hi;
    uint64_t exit_info_1;
    uint64_t exit_info_2;
    uint32_t exit_int_info;
    uint32_t exit_int_info_err;
    uint64_t nested_ctl;
    uint64_t avic_vapic_bar;
    uint64_t ghcb_gpa;
    uint32_t event_inj;
    uint32_t event_inj_err;
    uint64_t nested_cr3;
    uint64_t virt_ext;
    uint32_t clean;
    uint32_t reserved_c4;
    uint64_t next_rip;
    uint8_t  insn_len;
    uint8_t  insn_bytes[15];
    uint64_t avic_backing_page;
    uint8_t  reserved_e8[8];
    uint64_t avic_logical_id;
    uint64_t avic_physical_id;
    uint8_t  reserved_100[8];
    uint64_t vmsa_pa;
    uint8_t  reserved_110[0x400 - 0x110];
};

/* The save area: identical layout in the VMCB (offset 0x400)
 * and, for the fields a guest shares, in the GHCB and the
 * measured VMSA.  tinycsnp-ld.c builds VMSA pages against
 * these offsets. */
struct tinycvirt_amd_vmcb_save {
    struct tinycvirt_amd_seg es;
    struct tinycvirt_amd_seg cs;
    struct tinycvirt_amd_seg ss;
    struct tinycvirt_amd_seg ds;
    struct tinycvirt_amd_seg fs;
    struct tinycvirt_amd_seg gs;
    struct tinycvirt_amd_seg gdtr;
    struct tinycvirt_amd_seg ldtr;
    struct tinycvirt_amd_seg idtr;
    struct tinycvirt_amd_seg tr;
    uint8_t  reserved_a0[42];
    uint8_t  vmpl;
    uint8_t  cpl;
    uint8_t  reserved_cc[4];
    uint64_t efer;
    uint8_t  reserved_d8[112];
    uint64_t cr4;
    uint64_t cr3;
    uint64_t cr0;
    uint64_t dr7;
    uint64_t dr6;
    uint64_t rflags;
    uint64_t rip;
    uint8_t  reserved_180[88];
    uint64_t rsp;
    uint64_t s_cet;
    uint64_t ssp;
    uint64_t isst_addr;
    uint64_t rax;
    uint64_t star;
    uint64_t lstar;
    uint64_t cstar;
    uint64_t sfmask;
    uint64_t kernel_gs_base;
    uint64_t sysenter_cs;
    uint64_t sysenter_esp;
    uint64_t sysenter_eip;
    uint64_t cr2;
    uint8_t  reserved_248[32];
    uint64_t g_pat;
    uint64_t dbgctl;
    uint64_t br_from;
    uint64_t br_to;
    uint64_t last_excp_from;
    uint64_t last_excp_to;
    uint8_t  reserved_298[744 - 0x298];
};

struct tinycvirt_amd_vmcb {
    struct tinycvirt_amd_vmcb_control control;   /* 0x000-0x3FF */
    struct tinycvirt_amd_vmcb_save save;         /* 0x400-      */
    uint8_t reserved_save[0xC00 - sizeof(struct tinycvirt_amd_vmcb_save)];
};

/* ========================================================== */
/* Layer 1: nested page tables                                 */
/* ========================================================== */

/* Mapping flags, same spelling as the Intel EPT flags:
 * R/W/X describe the guest's access; USER marks a page the
 * guest may treat as its own (versus a page the VMM keeps for
 * itself, e.g. shared communication pages); LARGE asks for a
 * 2 MiB leaf where alignment allows. */
#define TINYCVIRT_AMD_MEM_R     (1ull << 0)
#define TINYCVIRT_AMD_MEM_W     (1ull << 1)
#define TINYCVIRT_AMD_MEM_X     (1ull << 2)
#define TINYCVIRT_AMD_MEM_USER  (1ull << 3)
#define TINYCVIRT_AMD_MEM_LARGE (1ull << 62)

/* Same construction as the Intel EPT builder: the pool is
 * embedded, table addresses are the pool's own addresses
 * (this library's environments map them identically), and
 * the root is the value the VMCB's nested CR3 takes. */
struct tinycvirt_amd_npt {
    uint64_t *root;             /* PML4, 4 KiB aligned */
    struct tinycvirt_pool pool;
};

int tinycvirt_amd_npt_init(struct tinycvirt_amd_npt *npt,
                           void *pool_mem, unsigned long pool_size);
int tinycvirt_amd_npt_map(struct tinycvirt_amd_npt *npt, uint64_t gpa,
                          uint64_t hpa, uint64_t flags);
int tinycvirt_amd_npt_unmap(struct tinycvirt_amd_npt *npt, uint64_t gpa);
int tinycvirt_amd_npt_lookup(struct tinycvirt_amd_npt *npt, uint64_t gpa,
                             uint64_t *hpa, uint64_t *flags);

/* ========================================================== */
/* Layer 1: ASID bookkeeping (pure)                            */
/* ========================================================== */

/* ASID 0 is the host's; guests take 1..nr_asids-1.  The
 * allocator is a bitmap over caller-provided storage:
 * words = ceil(nr_asids / 64). */
struct tinycvirt_amd_asids {
    uint64_t *bits;
    uint32_t nr;
};

void tinycvirt_amd_asids_init(struct tinycvirt_amd_asids *a,
                              uint64_t *storage, uint32_t nr_asids);
/* Returns the allocated ASID (>0), or TINYCVIRT_E_NODEV when
 * the space is exhausted. */
int tinycvirt_amd_asid_alloc(struct tinycvirt_amd_asids *a);
int tinycvirt_amd_asid_free(struct tinycvirt_amd_asids *a, uint32_t asid);

/* ========================================================== */
/* Layer 1: RMP geometry and update descriptors                */
/* ========================================================== */

/* The Reverse Map table has one 16-byte entry per 4 KiB of
 * covered system RAM, preceded by a 16 KiB reserved region.
 * Pure arithmetic, split out for testing. */
uint64_t tinycvirt_amd_rmp_size(uint64_t covered_bytes);

/* The descriptor RMPUPDATE consumes (addressed by RAX):
 * the target page's system physical address and the new
 * 128-bit RMP entry.  Entry word 0, per the firmware ABI's
 * RMP entry format:
 *   bit 0       Assigned
 *   bit 1       Page size (1 = 2 MiB entry, 0 = 4 KiB)
 *   bit 2       Immutable
 *   bits 11:3   reserved
 *   bits 51:12  Guest physical address (page aligned)
 *   bits 61:52  ASID of the owning guest
 *   bit 62      VMSA page
 *   bit 63      Validated
 * Entry word 1 carries the per-VMPL permission bytes, which
 * the builder leaves at zero (VMPL0-only access, the launch
 * configuration); a caller composing finer permissions
 * writes the word after building.  The builder composes;
 * the field placement is the ABI's, the composition is
 * testable without hardware. */
struct tinycvirt_amd_rmpupdate_desc {
    uint64_t spa;
    uint64_t entry_lo;
    uint64_t entry_hi;
    uint64_t reserved;
};

#define TINYCVIRT_AMD_RMP_ASSIGNED  (1ull << 0)
#define TINYCVIRT_AMD_RMP_PSIZE_2M  (1ull << 1)
#define TINYCVIRT_AMD_RMP_IMMUTABLE (1ull << 2)
#define TINYCVIRT_AMD_RMP_VMSA      (1ull << 62)
#define TINYCVIRT_AMD_RMP_VALIDATED (1ull << 63)

void tinycvirt_amd_rmp_desc_build(struct tinycvirt_amd_rmpupdate_desc *d,
                                  uint64_t spa, uint64_t gpa,
                                  uint32_t asid, int assigned,
                                  int validated, int is_vmsa,
                                  int immutable, int page_size_2m);

/* ========================================================== */
/* Layer 1: PSP commands behind a registered transport         */
/* ========================================================== */

/* Command identifiers, following the AMD firmware ABI.
 * Legacy SEV commands are defined because the platform
 * status and certificate commands live in that numbering;
 * the launch path in this face uses only the SNP set. */
#define TINYCVIRT_PSP_CMD_SEV_PLATFORM_STATUS  0x004
#define TINYCVIRT_PSP_CMD_SEV_PDH_CERT_EXPORT  0x008
#define TINYCVIRT_PSP_CMD_SNP_INIT             0x080
#define TINYCVIRT_PSP_CMD_SNP_SHUTDOWN         0x081
#define TINYCVIRT_PSP_CMD_SNP_PLATFORM_STATUS  0x082
#define TINYCVIRT_PSP_CMD_SNP_DF_FLUSH         0x083
#define TINYCVIRT_PSP_CMD_SNP_INIT_EX          0x084
#define TINYCVIRT_PSP_CMD_SNP_DECOMMISSION     0x085
#define TINYCVIRT_PSP_CMD_SNP_ACTIVATE         0x086
#define TINYCVIRT_PSP_CMD_SNP_GUEST_STATUS     0x087
#define TINYCVIRT_PSP_CMD_SNP_GCTX_CREATE      0x088
#define TINYCVIRT_PSP_CMD_SNP_LAUNCH_START     0x090
#define TINYCVIRT_PSP_CMD_SNP_LAUNCH_UPDATE    0x091
#define TINYCVIRT_PSP_CMD_SNP_LAUNCH_FINISH    0x092
#define TINYCVIRT_PSP_CMD_SNP_ID_REQ           0x093
#define TINYCVIRT_PSP_CMD_SNP_GUEST_REQUEST    0x096
#define TINYCVIRT_PSP_CMD_SNP_EXT_GUEST_REQ    0x097

/* Firmware status codes the face names (the response word of
 * every command carries one; unlisted codes pass through
 * numerically in the caller's fw_error field). */
#define TINYCVIRT_PSP_FW_SUCCESS        0x00
#define TINYCVIRT_PSP_FW_INVALID_PARAM  0x01
#define TINYCVIRT_PSP_FW_INVALID_STATE  0x02
#define TINYCVIRT_PSP_FW_BUFFER_TOO_SMALL 0x06
#define TINYCVIRT_PSP_FW_INVALID_GUEST  0x0A
#define TINYCVIRT_PSP_FW_INVALID_PAGE_SIZE 0x0B
#define TINYCVIRT_PSP_FW_INVALID_PAGE_STATE 0x0C
#define TINYCVIRT_PSP_FW_INVALID_MDATA_ENTRY 0x0D
#define TINYCVIRT_PSP_FW_INVALID_PAGE_OWNER 0x0E
#define TINYCVIRT_PSP_FW_AEAD_ERROR     0x0F
#define TINYCVIRT_PSP_FW_INVALID_CMD    0x11

/* The mailbox transport.  The library composes commands;
 * carrying one to the PSP belongs to the platform layer that
 * owns the mailbox device (in this package's own boot
 * environment, the VMM core that registered it at startup).
 * The callback receives the command identifier and the system
 * physical address of the command buffer, waits for the
 * firmware, and returns 0 with *fw_error set to the
 * firmware's status word, or a TINYCVIRT_E_* code when the
 * command could not be carried at all.  With no transport
 * registered, every PSP entry point fails with
 * TINYCVIRT_E_NODEV: the library does not pretend a mailbox
 * exists. */
typedef int (*tinycvirt_amd_psp_fn)(void *ctx, uint32_t cmd,
                                    uint64_t buf_pa,
                                    uint32_t *fw_error);
void tinycvirt_amd_psp_register(tinycvirt_amd_psp_fn fn, void *ctx);
int tinycvirt_amd_psp_issue(uint32_t cmd, uint64_t buf_pa,
                            uint32_t *fw_error);

/* Command buffers.  Each builder zeroes the buffer and fills
 * the fields its command defines; the buffer's address is
 * what the transport carries.  Layouts follow the firmware
 * ABI's command data structures. */
struct tinycvirt_psp_snp_platform_status {
    uint8_t  api_major;
    uint8_t  api_minor;
    uint8_t  state;
    uint8_t  is_rmp_init;
    uint32_t build_id;
    uint32_t policy;
    uint32_t guest_count;
    uint64_t platform_tcb_version;
    uint64_t reported_tcb_version;
    uint8_t  reserved[0x40 - 32];
};

struct tinycvirt_psp_snp_gctx_create {
    uint64_t gctx_paddr;
};

struct tinycvirt_psp_snp_launch_start {
    uint64_t gctx_paddr;
    uint64_t ma_gctx_paddr;   /* migration agent context, 0 = none */
    uint64_t policy;
    uint8_t  gosvw[16];
};

/* Guest policy word (launch start): ABI version in the low
 * bytes, capability bits above. */
#define TINYCVIRT_SNP_POLICY_ABI(major, minor) \
    (((uint64_t)(minor) & 0xff) | (((uint64_t)(major) & 0xff) << 8))
#define TINYCVIRT_SNP_POLICY_SMT          (1ull << 16)
#define TINYCVIRT_SNP_POLICY_MIGRATE_MA   (1ull << 18)
#define TINYCVIRT_SNP_POLICY_DEBUG        (1ull << 19)
#define TINYCVIRT_SNP_POLICY_SINGLE_SOCKET (1ull << 20)

/* Page types for SNP_LAUNCH_UPDATE.  Not the launch-digest
 * page types in tinycsnp-ld.h - the firmware numbers the two
 * lists differently (digest NORMAL is 1, update NORMAL is
 * 0), and this header keeps both spellings distinct so they
 * cannot be substituted silently.  The launch code maps
 * between them explicitly. */
#define TINYCVIRT_SNP_UPD_PAGE_NORMAL   0x00
#define TINYCVIRT_SNP_UPD_PAGE_RESERVED 0x01
#define TINYCVIRT_SNP_UPD_PAGE_VMSA     0x02
#define TINYCVIRT_SNP_UPD_PAGE_ZERO     0x03
#define TINYCVIRT_SNP_UPD_PAGE_UNMEASURED 0x04
#define TINYCVIRT_SNP_UPD_PAGE_SECRETS  0x05
#define TINYCVIRT_SNP_UPD_PAGE_CPUID    0x06

struct tinycvirt_psp_snp_launch_update {
    uint64_t gctx_paddr;
    uint64_t gpa;
    uint8_t  imi_page;
    uint8_t  page_type;
    uint16_t page_size;       /* 0 = 4 KiB, 1 = 2 MiB */
    uint32_t reserved;
    uint64_t contents_pa;     /* system physical address of the page */
};

struct tinycvirt_psp_snp_launch_finish {
    uint64_t gctx_paddr;
    uint64_t id_block_paddr;  /* 0 = no ID block */
    uint64_t id_auth_paddr;
    uint8_t  id_block_en;
    uint8_t  auth_key_en;
    uint8_t  vcek_dis;
    uint8_t  reserved[5];
};

struct tinycvirt_psp_snp_guest_request {
    uint64_t gctx_paddr;
    uint64_t req_paddr;
    uint64_t res_paddr;
};

/* The extended guest request additionally names the page
 * the firmware fills with the certificate chain. */
struct tinycvirt_psp_snp_ext_guest_request {
    uint64_t gctx_paddr;
    uint64_t req_paddr;
    uint64_t res_paddr;
    uint64_t certs_paddr;
};

struct tinycvirt_psp_snp_activate {
    uint64_t gctx_paddr;
    uint32_t asid;
    uint32_t reserved;
};

struct tinycvirt_psp_snp_decommission {
    uint64_t gctx_paddr;
};

/* ========================================================== */
/* Layer 1: GHCB protocol (what a VMM serves)                  */
/* ========================================================== */

/* MSR-protocol information codes (GHCB specification, MSR
 * protocol): the low 12 bits of the GHCB MSR. */
#define TINYCVIRT_GHCB_MSR_SEV_INFO_RESP  0x001
#define TINYCVIRT_GHCB_MSR_SEV_INFO_REQ   0x002
#define TINYCVIRT_GHCB_MSR_CPUID_REQ      0x004
#define TINYCVIRT_GHCB_MSR_CPUID_RESP     0x005
#define TINYCVIRT_GHCB_MSR_AP_RESET_HOLD_REQ  0x006
#define TINYCVIRT_GHCB_MSR_AP_RESET_HOLD_RESP 0x007
#define TINYCVIRT_GHCB_MSR_REG_GPA_REQ    0x012
#define TINYCVIRT_GHCB_MSR_REG_GPA_RESP   0x013
#define TINYCVIRT_GHCB_MSR_PSC_REQ        0x014
#define TINYCVIRT_GHCB_MSR_PSC_RESP       0x015
#define TINYCVIRT_GHCB_MSR_HV_FT_REQ      0x080
#define TINYCVIRT_GHCB_MSR_HV_FT_RESP     0x081
#define TINYCVIRT_GHCB_MSR_TERM_REQ       0x100

/* VMGEXIT codes: a guest that exits with SVM exit code 0x403
 * (VMGEXIT) names the event in the GHCB's SW_EXITCODE. */
#define TINYCVIRT_SVM_EXIT_VMGEXIT        0x403
#define TINYCVIRT_VMGEXIT_MMIO_READ       0x80000001ull
#define TINYCVIRT_VMGEXIT_MMIO_WRITE      0x80000002ull
#define TINYCVIRT_VMGEXIT_NMI_COMPLETE    0x80000003ull
#define TINYCVIRT_VMGEXIT_AP_HLT_LOOP     0x80000004ull
#define TINYCVIRT_VMGEXIT_AP_JUMP_TABLE   0x80000005ull
#define TINYCVIRT_VMGEXIT_PSC             0x80000010ull
#define TINYCVIRT_VMGEXIT_GUEST_REQUEST   0x80000011ull
#define TINYCVIRT_VMGEXIT_EXT_GUEST_REQUEST 0x80000012ull
#define TINYCVIRT_VMGEXIT_AP_CREATION     0x80000013ull
#define TINYCVIRT_VMGEXIT_HV_FEATURES     0x8000fffdull
#define TINYCVIRT_VMGEXIT_TERM_REQUEST    0x8000fffeull
#define TINYCVIRT_VMGEXIT_UNSUPPORTED     0x8000ffffull

/* Plain SVM exit codes this face names (the full list is the
 * architecture's; unlisted codes reach the handler as
 * TINYCVIRT_AMD_EXIT_UNKNOWN with the raw code preserved). */
#define TINYCVIRT_SVM_EXIT_INTR      0x060
#define TINYCVIRT_SVM_EXIT_NMI       0x061
#define TINYCVIRT_SVM_EXIT_CPUID     0x072
#define TINYCVIRT_SVM_EXIT_HLT       0x078
#define TINYCVIRT_SVM_EXIT_IOIO      0x07B
#define TINYCVIRT_SVM_EXIT_MSR       0x07C
#define TINYCVIRT_SVM_EXIT_SHUTDOWN  0x07F
#define TINYCVIRT_SVM_EXIT_VMRUN     0x080
#define TINYCVIRT_SVM_EXIT_VMMCALL   0x081
#define TINYCVIRT_SVM_EXIT_NPF       0x400
/* VMRUN with an invalid VMCB state exits with this code:
 * the launch itself failed, no guest instruction ran. */
#define TINYCVIRT_SVM_EXIT_INVALID   0xFFFFFFFFu

/* The GHCB page.  Its save area is NOT the VMCB save area:
 * the GHCB carries only the fields the guest shares with the
 * VMM (no segments, no control registers beyond dr7), at the
 * offsets below, which are the GHCB specification's.  The
 * shared buffer and the protocol trailer follow at 0x800 and
 * 0xFFA. */
struct tinycvirt_amd_ghcb_save {
    uint8_t  reserved_000[0xCB];
    uint8_t  cpl;
    uint8_t  reserved_0cc[0x140 - 0xCC];
    uint64_t xss;
    uint8_t  reserved_148[0x160 - 0x148];
    uint64_t dr7;
    uint8_t  reserved_168[0x178 - 0x168];
    uint64_t rip;
    uint8_t  reserved_180[0x1D8 - 0x180];
    uint64_t rsp;
    uint8_t  reserved_1e0[0x1F8 - 0x1E0];
    uint64_t rax;
    uint8_t  reserved_200[0x308 - 0x200];
    uint64_t rcx;
    uint64_t rdx;
    uint64_t rbx;
    uint8_t  reserved_320[8];
    uint64_t rbp;
    uint64_t rsi;
    uint64_t rdi;
    uint64_t r8;
    uint64_t r9;
    uint64_t r10;
    uint64_t r11;
    uint64_t r12;
    uint64_t r13;
    uint64_t r14;
    uint64_t r15;
    uint8_t  reserved_380[0x390 - 0x380];
    uint64_t sw_exitcode;
    uint64_t sw_exitinfo1;
    uint64_t sw_exitinfo2;
    uint64_t sw_scratch;
    uint8_t  reserved_3b0[0x3E8 - 0x3B0];
    uint64_t xcr0;
    uint8_t  valid_bitmap[16];
    uint64_t x87_state_gpa;
};

struct tinycvirt_amd_ghcb {
    struct tinycvirt_amd_ghcb_save save;         /* 0x000-0x407 */
    uint8_t  reserved_408[0x800 - 0x408];
    uint8_t  shared_buffer[0x7F0];               /* 0x800-0xFEF */
    uint8_t  reserved_ff0[10];
    uint16_t protocol_version;                   /* 0xFFA */
    uint32_t ghcb_usage;                         /* 0xFFC */
};

#define TINYCVIRT_GHCB_USAGE_DEFAULT 0

/* Validity: valid_bitmap holds one bit per 8-byte field of
 * the save area, indexed by (field offset / 8).  The helpers
 * take the field's byte offset; the constants name the
 * fields this face marks. */
void tinycvirt_amd_ghcb_set_valid(struct tinycvirt_amd_ghcb *g,
                                  unsigned byte_off);
int tinycvirt_amd_ghcb_is_valid(const struct tinycvirt_amd_ghcb *g,
                                unsigned byte_off);
#define TINYCVIRT_GHCB_VALID_RIP   0x178
#define TINYCVIRT_GHCB_VALID_RSP   0x1D8
#define TINYCVIRT_GHCB_VALID_RAX   0x1F8
#define TINYCVIRT_GHCB_VALID_RCX   0x308
#define TINYCVIRT_GHCB_VALID_RDX   0x310
#define TINYCVIRT_GHCB_VALID_RBX   0x318
#define TINYCVIRT_GHCB_VALID_SW_EXITCODE   0x390
#define TINYCVIRT_GHCB_VALID_SW_EXITINFO1  0x398
#define TINYCVIRT_GHCB_VALID_SW_EXITINFO2  0x3A0
#define TINYCVIRT_GHCB_VALID_SW_SCRATCH    0x3A8

/* ========================================================== */
/* Guest messages (the payloads forwarding carries)            */
/* ========================================================== */

/* An SNP guest message: header, then the type's payload.
 * The guest encrypts request and response with its VMPCK;
 * the VMM carries the ciphertext pages to the firmware and
 * cannot read, alter or derive anything from them - which is
 * why the forwarding functions below take page addresses and
 * lengths, never plaintext.  The structures here are the
 * plaintext shapes the GUEST side composes (and the shapes a
 * test uses to check encodings); on the VMM path they appear
 * only inside the encrypted pages. */
struct tinycvirt_snp_msg_hdr {
    uint8_t  authtag[32];
    uint16_t msg_sz;
    uint8_t  hdr_version;
    uint8_t  hdr_type;        /* 0 = normal, 1 = response context */
    uint8_t  msg_version;
    uint8_t  msg_type;
    uint8_t  reserved[26];
};

#define TINYCVIRT_SNP_MSG_CPUID_REQ   1
#define TINYCVIRT_SNP_MSG_KEY_REQ     2
#define TINYCVIRT_SNP_MSG_REPORT_REQ  3
#define TINYCVIRT_SNP_MSG_KEY_RSP     34
#define TINYCVIRT_SNP_MSG_REPORT_RSP  35

/* KEY_REQ payload (GET_DERIVED_KEY): which root key, and
 * which guest fields the derivation binds.  Field-select
 * bits: */
#define TINYCVIRT_SNP_KEYSEL_GUEST_POLICY (1ull << 0)
#define TINYCVIRT_SNP_KEYSEL_IMAGE_ID     (1ull << 1)
#define TINYCVIRT_SNP_KEYSEL_FAMILY_ID    (1ull << 2)
#define TINYCVIRT_SNP_KEYSEL_MEASUREMENT  (1ull << 3)
#define TINYCVIRT_SNP_KEYSEL_GUEST_SVN    (1ull << 4)
#define TINYCVIRT_SNP_KEYSEL_TCB_VERSION  (1ull << 5)

#define TINYCVIRT_SNP_ROOT_KEY_VCEK 0   /* chip-bound root key */
#define TINYCVIRT_SNP_ROOT_KEY_VMRK 1   /* caller-injected root key */

struct tinycvirt_snp_key_req {
    uint32_t root_key_select;
    uint32_t reserved;
    uint64_t guest_field_select;
    uint32_t vmpl;
    uint32_t guest_svn;
    uint64_t tcb_version;
};

/* KEY_RSP payload: status word, reserved word, then the
 * 32-byte derived key. */
struct tinycvirt_snp_key_rsp {
    uint32_t status;
    uint32_t reserved;
    uint8_t  derived_key[32];
};

/* REPORT_REQ payload: 64 bytes of caller data bound into the
 * report, and the VMPL to report at. */
struct tinycvirt_snp_report_req {
    uint8_t  user_data[64];
    uint32_t vmpl;
    uint8_t  reserved[28];
};

/* Compose a guest message into a caller page: header fields
 * set, payload copied, message size filled.  The encryption
 * step is the guest's (its VMPCK never leaves the guest);
 * this builder exists so the composition has one tested
 * implementation.  Returns 0 or TINYCVIRT_E_INVAL. */
int tinycvirt_snp_msg_build(uint8_t *page, uint8_t msg_type,
                            const void *payload, uint16_t payload_len);

/* ========================================================== */
/* Guests: lifecycle, exits, and the interception chain        */
/* ========================================================== */

enum tinycvirt_amd_vm_state {
    TINYCVIRT_AMD_VM_CREATED = 0,   /* bookkeeping only        */
    TINYCVIRT_AMD_VM_LAUNCHED,      /* firmware holds a context */
    TINYCVIRT_AMD_VM_RUNNING,
    TINYCVIRT_AMD_VM_TERMINATED
};

struct tinycvirt_amd_vm;
struct tinycvirt_amd_vcpu {
    struct tinycvirt_x86_regs regs; /* glue-visible GPR state  */
    struct tinycvirt_amd_vm *vm;
    struct tinycvirt_amd_vmcb *vmcb; /* caller page, 4 KiB     */
    uint64_t vmcb_pa;
    uint8_t *vmsa;                  /* measured VMSA page      */
    uint64_t vmsa_pa;
    struct tinycvirt_amd_ghcb *ghcb; /* caller page, 4 KiB     */
    uint64_t ghcb_pa;
    int created;
    int id;
};

enum tinycvirt_amd_exit_reason {
    TINYCVIRT_AMD_EXIT_UNKNOWN = 0,
    TINYCVIRT_AMD_EXIT_INTERRUPT,
    TINYCVIRT_AMD_EXIT_NMI,
    TINYCVIRT_AMD_EXIT_EXCEPTION,
    TINYCVIRT_AMD_EXIT_CPUID,
    TINYCVIRT_AMD_EXIT_HLT,
    TINYCVIRT_AMD_EXIT_IO,
    TINYCVIRT_AMD_EXIT_MSR,
    TINYCVIRT_AMD_EXIT_VMMCALL,
    TINYCVIRT_AMD_EXIT_NPF,
    TINYCVIRT_AMD_EXIT_VMGEXIT,
    TINYCVIRT_AMD_EXIT_SHUTDOWN
};

struct tinycvirt_amd_exit {
    uint64_t code;          /* raw VMCB exit code              */
    int reason;             /* enum tinycvirt_amd_exit_reason  */
    uint64_t info1, info2;  /* raw exit info words             */
    uint32_t int_info;      /* exit interrupt info             */
    uint64_t vmgexit_code;  /* VMGEXIT: GHCB SW_EXITCODE       */
    uint64_t fault_gpa;     /* NPF: the faulting guest address */
    uint32_t vector;        /* EXCEPTION: the vector           */
};

/* The interception chain, same discipline as the Intel face:
 * the handler runs first and decides - resume the guest,
 * forward to the registered backend (the default device
 * handling), or terminate.  Forwarding is a callable
 * function, not just a return value: a handler may inspect
 * or modify the exit, forward, then inspect or modify the
 * result on the way back.  Backend yields re-enter the
 * handler each time. */
enum tinycvirt_amd_decision {
    TINYCVIRT_AMD_RESUME = 0,
    TINYCVIRT_AMD_FORWARD,
    TINYCVIRT_AMD_TERMINATE
};

/* A backend-only answer, never a handler decision: the
 * handling needs further guest entries (a yielding bounce).
 * The run loop re-enters the handler with the same exit, or
 * simply re-enters the guest when no handler is
 * registered. */
#define TINYCVIRT_AMD_YIELD 3

/* vCPUs one guest may carry in this face's bookkeeping. */
#define TINYCVIRT_AMD_MAX_VCPUS 64

typedef int (*tinycvirt_amd_exit_fn)(void *ctx,
                                     struct tinycvirt_amd_vcpu *vcpu,
                                     struct tinycvirt_amd_exit *exit);

struct tinycvirt_amd_exit_handler {
    tinycvirt_amd_exit_fn cb;
    void *ctx;
};

struct tinycvirt_amd_vm {
    struct tinycvirt_amd_svm_caps caps;
    struct tinycvirt_amd_npt npt;
    uint32_t asid;
    uint64_t gctx_pa;       /* firmware guest context page     */
    uint64_t policy;
    int state;              /* enum tinycvirt_amd_vm_state     */
    uint32_t last_fw_error; /* firmware status of last command */
    struct tinycvirt_amd_vcpu *vcpus[TINYCVIRT_AMD_MAX_VCPUS];
    unsigned nvcpus;
    struct tinycvirt_amd_exit_handler handler;
    struct tinycvirt_amd_exit_handler backend;
    void *launch_scratch;   /* one page, set by vm_create      */
    uint64_t launch_scratch_pa;
    void *host_save;        /* host save area page (HSAVE)     */
    uint64_t host_save_pa;
};

/* Create the bookkeeping for a guest: probe, ASID, NPT over
 * the caller's pool memory, the host save area page (the
 * caller keeps it for the VMM's lifetime), and one scratch
 * page for command buffers taken from the pool.  No firmware
 * command is issued here; the firmware context appears at
 * measured launch. */
int tinycvirt_amd_vm_create(struct tinycvirt_amd_vm *vm,
                            void *host_save_page,
                            void *npt_pool_mem,
                            unsigned long npt_pool_size,
                            struct tinycvirt_amd_asids *asids,
                            uint64_t policy);
void tinycvirt_amd_vm_destroy(struct tinycvirt_amd_vm *vm,
                              struct tinycvirt_amd_asids *asids);

/* Map guest memory into the NPT (layer-2 spelling of the
 * layer-1 builder). */
int tinycvirt_amd_vm_map(struct tinycvirt_amd_vm *vm, uint64_t gpa,
                         uint64_t hpa, uint64_t flags);
int tinycvirt_amd_vm_unmap(struct tinycvirt_amd_vm *vm, uint64_t gpa);

int tinycvirt_amd_vcpu_create(struct tinycvirt_amd_vm *vm,
                              struct tinycvirt_amd_vcpu *vcpu,
                              void *vmcb_page, uint64_t vmcb_pa,
                              void *vmsa_page, uint64_t vmsa_pa,
                              void *ghcb_page, uint64_t ghcb_pa);
void tinycvirt_amd_vcpu_destroy(struct tinycvirt_amd_vcpu *vcpu);

/* Register the exit handler / the backend it forwards to. */
void tinycvirt_amd_set_handler(struct tinycvirt_amd_vm *vm,
                               tinycvirt_amd_exit_fn cb, void *ctx);
void tinycvirt_amd_backend_register(struct tinycvirt_amd_vm *vm,
                                    tinycvirt_amd_exit_fn cb, void *ctx);
/* Forward one exit to the registered backend, callable from
 * inside a handler.  With no backend registered, the
 * library's default backend answers (CPUID from the host's
 * leaves, guest requests via the PSP transport, HV_FEATURES
 * in the GHCB). */
int tinycvirt_amd_exit_forward(struct tinycvirt_amd_vcpu *vcpu,
                               struct tinycvirt_amd_exit *exit);

/* Inject a virtual interrupt / an exception through the
 * VMCB's event injection, callable from anywhere including
 * inside a handler. */
int tinycvirt_amd_inject_irq(struct tinycvirt_amd_vcpu *vcpu,
                             unsigned vector);
int tinycvirt_amd_inject_exception(struct tinycvirt_amd_vcpu *vcpu,
                                   unsigned vector, int has_error,
                                   uint32_t error_code);

/* Run the vCPU until the handler terminates it or an
 * unhandled exit makes the run fail with a named code.
 * Requires a launched guest. */
int tinycvirt_amd_vcpu_run(struct tinycvirt_amd_vcpu *vcpu);

/* Terminate the guest: decommission the firmware context
 * (when one exists) and move the state machine; the ASID is
 * released by vm_destroy. */
int tinycvirt_amd_vm_terminate(struct tinycvirt_amd_vm *vm);

/* ========================================================== */
/* Layer 2: measured launch and guest-message forwarding       */
/* ========================================================== */

struct tinycvirt_amd_snp_image {
    const uint8_t *kernel;
    size_t kernel_len;
    const uint8_t *ramfs;
    size_t ramfs_len;
    struct tinycsnp_boot_cfg cfg;
};

/* Measured launch: create the firmware guest context, feed
 * the boot item page by page in the shared layout's order
 * (tinycsnp_layout_emit drives both the digest and the
 * firmware updates, so the two cannot drift), activate, and
 * finish.  On success *measurement holds the launch digest -
 * the same value tinycsnp_measure computes for this item and
 * the ramfs tool prints - and the guest is ready to run.
 * Pages are staged through the caller's page: contents_pa in
 * each update names the staging page the layout walk fills.
 *
 * Fails with TINYCVIRT_E_VENDOR / TINYCVIRT_E_NODEV from the
 * probe, TINYCVIRT_E_NODEV when no PSP transport is
 * registered, or TINYCVIRT_E_IO with vm->last_fw_error set
 * when the firmware refuses a step.  A failed launch leaves
 * no half-launched guest: the context is decommissioned
 * before returning. */
int tinycvirt_amd_snp_launch_measured(
    struct tinycvirt_amd_vm *vm,
    const struct tinycvirt_amd_snp_image *img,
    uint8_t *staging_page, uint64_t staging_pa,
    uint8_t measurement[TINYCSHA384_DIGEST_SIZE]);

/* Forward one guest message to the firmware: the request
 * page and response page are the guest's own encrypted
 * pages; this function composes the SNP_GUEST_REQUEST
 * command and issues it.  It neither decrypts nor inspects
 * the contents.  Returns 0, TINYCVIRT_E_NODEV (no
 * transport), or TINYCVIRT_E_IO with *fw_error set. */
int tinycvirt_amd_snp_guest_request(struct tinycvirt_amd_vm *vm,
                                    uint64_t req_pa, uint64_t res_pa,
                                    uint32_t *fw_error);

/* The extended form additionally names a certificate page
 * the firmware fills alongside the response. */
int tinycvirt_amd_snp_ext_guest_request(struct tinycvirt_amd_vm *vm,
                                        uint64_t req_pa, uint64_t res_pa,
                                        uint64_t certs_pa,
                                        uint32_t *fw_error);

#endif /* TINYCVIRT_SEV_H */
