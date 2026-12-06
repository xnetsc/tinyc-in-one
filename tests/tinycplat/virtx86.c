/* x86_64 VT-x evidence at the level this environment
 * supports: the suite runs this payload on a qemu64 pinned
 * to an Intel vendor string (TCG has no VMX either way), so
 * the probe path is exercised for real - probe and vm_create
 * must refuse cleanly with E_NODEV, and the AMD substrate
 * probe must refuse with E_VENDOR - and everything that does
 * not need VMX operation is verified as data: the EPT builder
 * (map / lookup / unmap / pool exhaustion), the pure control
 * adjustments, and the VMCS field encodings against the SDM
 * literals.  Prints VIRTX86-OK and returns 0 when all holds.
 */
#include "tinycvirt.h"
#include "tinycvirt-sev.h"

extern void *memset(void *s, int c, unsigned long n);

static uint8_t ept_pool[64 * 1024] __attribute__((aligned(4096)));
static uint8_t small_pool[8192] __attribute__((aligned(4096)));
static uint8_t vmxon_page[4096] __attribute__((aligned(4096)));
static uint8_t pool_mem[3 * 4096] __attribute__((aligned(4096)));
static struct tinycvirt_x86_vm vm;

#define FAIL(code) return (code)

int main(void)
{
    struct tinycvirt_x86_vmx_caps caps;
    struct tinycvirt_x86_ept ept;
    struct tinycvirt_pool pool;
    unsigned long hpa;
    unsigned flags;
    int rc;

    tinycplat_console_bringup(0);

    /* probe: no VMX on this CPU, and the probe must not have
     * touched a VMX MSR to find out */
    rc = tinycvirt_x86_vmx_probe(&caps);
    if (rc != TINYCVIRT_E_NODEV)
        FAIL(11);
    if (caps.supported)
        FAIL(12);

    /* vm_create folds the same refusal and creates nothing */
    rc = tinycvirt_x86_vm_create(&vm, vmxon_page, ept_pool,
                                 sizeof ept_pool);
    if (rc != TINYCVIRT_E_NODEV)
        FAIL(13);
    if (vm.created)
        FAIL(14);

    /* the AMD substrate probe on an Intel-vendor CPU refuses
     * by vendor, a different name than a missing facility */
    {
        struct tinycvirt_amd_svm_caps svm_caps;
        rc = tinycvirt_amd_svm_probe(&svm_caps);
        if (rc != TINYCVIRT_E_VENDOR)
            FAIL(38);
    }

    /* the page pool: alignment and exhaustion as data */
    tinycvirt_pool_init(&pool, pool_mem, sizeof pool_mem);
    if (tinycvirt_pool_alloc(&pool, 4096, 4096) != (void *)pool_mem)
        FAIL(15);
    if (tinycvirt_pool_alloc(&pool, 4096, 4096)
        != (void *)(pool_mem + 4096))
        FAIL(16);
    if (tinycvirt_pool_alloc(&pool, 8192, 4096) != 0)
        FAIL(17);

    /* EPT builder: map, lookup with offset, unmap, exhaustion */
    rc = tinycvirt_x86_ept_init(&ept, ept_pool, sizeof ept_pool);
    if (rc != TINYCVIRT_OK)
        FAIL(18);
    if ((ept.eptp & 0xFFF) != (6 | (3 << 3) | (1 << 6)))
        FAIL(19);                   /* WB, walk 4, AD enabled */
    rc = tinycvirt_x86_ept_map(&ept, 0x1000000, 0x2000000,
                               TINYCVIRT_X86_EPT_RWX
                               | TINYCVIRT_X86_EPT_MT_WB);
    if (rc != TINYCVIRT_OK)
        FAIL(20);
    rc = tinycvirt_x86_ept_map(&ept, 0x1001000, 0x3000000,
                               TINYCVIRT_X86_EPT_R);
    if (rc != TINYCVIRT_OK)
        FAIL(21);
    rc = tinycvirt_x86_ept_lookup(&ept, 0x1000123, &hpa, &flags);
    if (rc != TINYCVIRT_OK || hpa != 0x2000123)
        FAIL(22);
    if (flags != (TINYCVIRT_X86_EPT_RWX | TINYCVIRT_X86_EPT_MT_WB))
        FAIL(23);
    rc = tinycvirt_x86_ept_lookup(&ept, 0x1001000, &hpa, &flags);
    if (rc != TINYCVIRT_OK || hpa != 0x3000000
        || flags != TINYCVIRT_X86_EPT_R)
        FAIL(24);
    rc = tinycvirt_x86_ept_lookup(&ept, 0x5000000, &hpa, &flags);
    if (rc == TINYCVIRT_OK)
        FAIL(25);                   /* never mapped */
    rc = tinycvirt_x86_ept_unmap(&ept, 0x1000000);
    if (rc != TINYCVIRT_OK)
        FAIL(26);
    rc = tinycvirt_x86_ept_lookup(&ept, 0x1000000, &hpa, &flags);
    if (rc == TINYCVIRT_OK)
        FAIL(27);
    rc = tinycvirt_x86_ept_unmap(&ept, 0x1000000);
    if (rc == TINYCVIRT_OK)
        FAIL(28);                   /* already gone */
    rc = tinycvirt_x86_ept_map(&ept, 0x1000123, 0x2000000,
                               TINYCVIRT_X86_EPT_RWX);
    if (rc != TINYCVIRT_E_INVAL)
        FAIL(29);                   /* unaligned GPA refused */

    /* a two-page pool fits the root and one table: the first
     * map must run out cleanly */
    rc = tinycvirt_x86_ept_init(&ept, small_pool, sizeof small_pool);
    if (rc != TINYCVIRT_OK)
        FAIL(30);
    rc = tinycvirt_x86_ept_map(&ept, 0x1000000, 0x2000000,
                               TINYCVIRT_X86_EPT_RWX);
    if (rc != TINYCVIRT_E_NOMEM)
        FAIL(31);

    /* pure adjustments, against hand-computed values */
    if (tinycvirt_x86_adjust_controls(0, 0x0000007F00000055ull)
        != 0x55)
        FAIL(32);
    if (tinycvirt_x86_adjust_controls(0xFF, 0x0000007F00000055ull)
        != 0x7F)
        FAIL(33);
    if (tinycvirt_x86_adjust_controls(0x20, 0x0000000100000000ull)
        != 0)
        FAIL(34);
    if (tinycvirt_x86_adjust_cr(0x10, 0x21, ~2ull) != 0x31)
        FAIL(35);
    if (tinycvirt_x86_adjust_cr(0xFFFFFFFFull, 0, 0x5555) != 0x5555)
        FAIL(36);

    /* VMCS field encodings against the SDM literals */
    if (TINYCVIRT_X86_F_GUEST_RIP != 0x681E
        || TINYCVIRT_X86_F_GUEST_RSP != 0x681C
        || TINYCVIRT_X86_F_GUEST_RFLAGS != 0x6820
        || TINYCVIRT_X86_F_GUEST_CR3 != 0x6802
        || TINYCVIRT_X86_F_HOST_RIP != 0x6C16
        || TINYCVIRT_X86_F_HOST_RSP != 0x6C14
        || TINYCVIRT_X86_F_EPT_POINTER != 0x201A
        || TINYCVIRT_X86_F_ENTRY_INTR_INFO != 0x4016
        || TINYCVIRT_X86_F_ENTRY_EXC_ERROR != 0x4018
        || TINYCVIRT_X86_F_EXIT_REASON != 0x4402
        || TINYCVIRT_X86_F_EXIT_QUAL != 0x6400
        || TINYCVIRT_X86_F_GUEST_PHYS_ADDR != 0x2400
        || TINYCVIRT_X86_F_GUEST_LINEAR_ADDR != 0x640A
        || TINYCVIRT_X86_F_PIN_CONTROLS != 0x4000
        || TINYCVIRT_X86_F_CPU_CONTROLS != 0x4002
        || TINYCVIRT_X86_F_CPU_CONTROLS2 != 0x401E
        || TINYCVIRT_X86_F_EXIT_CONTROLS != 0x400C
        || TINYCVIRT_X86_F_ENTRY_CONTROLS != 0x4012
        || TINYCVIRT_X86_F_GUEST_EFER != 0x2806
        || TINYCVIRT_X86_F_HOST_EFER != 0x2C02
        || TINYCVIRT_X86_F_HOST_SYSENTER_CS != 0x4C00
        || TINYCVIRT_X86_F_VPID != 0x0000)
        FAIL(37);

    tinycplat_puts("VIRTX86-OK\n");
    return 0;
}
