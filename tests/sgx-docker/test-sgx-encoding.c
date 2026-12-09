/* Encoding-level test for the SGX presentation face: the
 * EPC leaf decoding against hand-computed SDM encodings,
 * the platform query's vendor/capability read, and the
 * probe's honest answer on the machine running the test -
 * E_VENDOR on a non-Intel machine, E_NODEV on an Intel
 * machine without SGX; both are environment facts, printed,
 * not failures. */
#include <stdio.h>
#include <string.h>
#include "tinycvirt-sgx.h"

int main(void)
{
    struct tinycvirt_sgx_epc_section s;
    struct tinycvirt_sgx_caps caps;
    int fails = 0, rc;

    /* subleaf encoding for base 0x8000_0000, size 128 MiB:
     * EAX = type 1 | base[31:12]<<12, EBX = base[51:32],
     * ECX = size[31:12]<<12, EDX = size[51:32] */
    rc = tinycvirt_x86_sgx_decode_epc_leaf(
        0x80000001u, 0x0u, 0x08000000u, 0x0u, &s);
    if (rc != 0 || s.base != 0x80000000ul || s.size != 0x08000000ul) {
        printf("FAIL decode1 rc=%d base=%#lx size=%#lx\n",
               rc, s.base, s.size);
        fails++;
    }
    /* a section above 4 GiB: base 0x1_0000_0000, size 1 GiB */
    rc = tinycvirt_x86_sgx_decode_epc_leaf(
        0x00000001u, 0x1u, 0x40000000u, 0x0u, &s);
    if (rc != 0 || s.base != 0x100000000ul || s.size != 0x40000000ul) {
        printf("FAIL decode2 rc=%d base=%#lx size=%#lx\n",
               rc, s.base, s.size);
        fails++;
    }
    /* a non-section leaf (type 0) is an error, not a section */
    rc = tinycvirt_x86_sgx_decode_epc_leaf(0u, 0u, 0u, 0u, &s);
    if (rc != TINYCVIRT_E_INVAL) {
        printf("FAIL decode3 rc=%d\n", rc);
        fails++;
    }
    /* ENCLS leaf numbers and the exit reason are the SDM's */
    if (TINYCVIRT_ENCLS_EINIT != 2 || TINYCVIRT_ENCLS_EAUG != 12
        || TINYCVIRT_EXIT_REASON_ENCLS != 67) {
        printf("FAIL constants\n");
        fails++;
    }

    /* Platform query: vendor from leaf 0, capability bits
     * only from that vendor's leaves.  The assertions are
     * conditional on the machine the test runs on - what is
     * asserted everywhere is consistency: the SGX probe's
     * refusal must match the vendor the query reports. */
    {
        struct tinycvirt_plat_info plat;
        rc = tinycvirt_plat_query(&plat);
        printf("plat: rc=%d vendor=%d str=%s caps=%#x\n",
               rc, plat.vendor, plat.vendor_str, plat.caps);
        if (rc != 0 || plat.vendor_str[0] == '\0') {
            printf("FAIL plat query\n");
            fails++;
        }
        if (tinycvirt_plat_query(NULL) != TINYCVIRT_E_INVAL) {
            printf("FAIL plat NULL\n");
            fails++;
        }
        if (plat.vendor == TINYCVIRT_VENDOR_AMD
            && (plat.caps & TINYCVIRT_CAP_SGX)) {
            printf("FAIL SGX bit set from an AMD leaf\n");
            fails++;
        }
        if (plat.vendor == TINYCVIRT_VENDOR_INTEL
            && (plat.caps & (TINYCVIRT_CAP_SEV | TINYCVIRT_CAP_SVM))) {
            printf("FAIL AMD bit set from an Intel leaf\n");
            fails++;
        }

        memset(&caps, 0, sizeof caps);
        rc = tinycvirt_x86_sgx_probe(&caps);
        printf("probe: rc=%d sgx_present=%d sections=%d\n",
               rc, caps.sgx_present, caps.n_sections);
        if (plat.vendor != TINYCVIRT_VENDOR_INTEL
            && rc != TINYCVIRT_E_VENDOR) {
            printf("FAIL probe on non-Intel: rc=%d, want E_VENDOR\n", rc);
            fails++;
        }
        if (plat.vendor == TINYCVIRT_VENDOR_INTEL
            && !(plat.caps & TINYCVIRT_CAP_SGX)
            && rc != TINYCVIRT_E_NODEV) {
            printf("FAIL probe on Intel w/o SGX: rc=%d, want E_NODEV\n", rc);
            fails++;
        }
        if (rc == 0 && !caps.sgx_present) {
            printf("FAIL probe claims success without SGX\n");
            fails++;
        }
    }
    printf(fails ? "SGX-ENCODING: FAIL\n" : "SGX-ENCODING: PASS\n");
    return fails != 0;
}
