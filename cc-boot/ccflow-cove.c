// SPDX-License-Identifier: GPL-2.0
/*
 * ccflow-cove.c - the CoVE seam module of the unified
 * confidential-computing flow (tinycplat-ccflow.h).
 *
 * The flow's one guest-side seam is "how does the running
 * guest obtain its own measurement context".  On CoVE the
 * context is the TVM page measurement - the measurement
 * register the TSM extends over every measured page it
 * loads into the TVM (TCG PCR index 2, "TvmPage") - and
 * the way to ask for it is the SBI attestation extension
 * (EID "ATST") the TSM opens to its TVMs: this module
 * issues its ReadMeasurement function once and serves the
 * returned bytes on /dev/ccflow, the flow's seam device:
 * read-only, no ioctls, no write side.  It is a manifest
 * module like any other - the checker loads it from the
 * measured ramfs before the handover, so its code is
 * inside the measurement it reports on.
 *
 * Outside a TVM the extension does not answer (a host's
 * SBI has no attestation extension for the TVM register
 * map, or no extension at all); the module then refuses
 * to load, by name, rather than serving invented bytes.
 * The ecall is spelled out in assembly here so the module
 * depends on nothing but the SBI contract itself.
 */
#include <asm/io.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/ioport.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

/* SBI attestation extension (the TSM's "ATST" EID) and
 * its ReadMeasurement function: a0 = output buffer
 * (guest physical), a1 = buffer length, a2 = measurement
 * register index (a TCG PCR index); the SBI return value
 * (a1 on success) is the measurement's length.  PCR 2 is
 * TvmPage, the register extended over the TVM's measured
 * pages - the boot item's measurement. */
#define SBI_EXT_ATST 0x41545354UL /* "ATST" */
#define SBI_ATST_READ_MEASUREMENT 3
#define ATST_PCR_TVM_PAGE 2

static u8 ccflow_msmt[64];
static int ccflow_msmt_len;

struct sbi_ret {
    long error;
    long value;
};

static struct sbi_ret ccflow_ecall(unsigned long eid,
                                   unsigned long fid,
                                   unsigned long a0,
                                   unsigned long a1,
                                   unsigned long a2)
{
    struct sbi_ret ret;

    register unsigned long r0 asm("a0") = a0;
    register unsigned long r1 asm("a1") = a1;
    register unsigned long r2 asm("a2") = a2;
    register unsigned long r6 asm("a6") = fid;
    register unsigned long r7 asm("a7") = eid;

    asm volatile("ecall"
                 : "+r"(r0), "+r"(r1)
                 : "r"(r2), "r"(r6), "r"(r7)
                 : "memory");
    ret.error = (long)r0;
    ret.value = (long)r1;
    return ret;
}

static ssize_t ccflow_read(struct file *f, char __user *buf,
                           size_t count, loff_t *ppos)
{
    if (ccflow_msmt_len <= 0)
        return -ENODEV;
    return simple_read_from_buffer(buf, count, ppos, ccflow_msmt,
                                   ccflow_msmt_len);
}

static const struct file_operations ccflow_fops = {
    .owner = THIS_MODULE,
    .read = ccflow_read,
    .llseek = default_llseek,
};

static struct miscdevice ccflow_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "ccflow",
    .fops = &ccflow_fops,
    .mode = 0444,
};

/* The TSM's guest extension (EID "COVG", spelled in
 * tinycvirt-cove.h): ShareMemory converts a guest range
 * to shared memory - the only way host content (the
 * flow's root image behind its phram window) can become
 * readable inside a TVM, because the TSM maps host pages
 * only into ranges the guest itself converted.  The
 * conversion is this seam's second job: the checker
 * loads this module from the measured ramfs before it
 * mounts the root, so the conversion lands before the
 * first read of the window.  There is no "populate"
 * call: the range is served as a host channel whose
 * supplied content is the image - the guest's first
 * touch faults out to the host side, which fills the
 * channel backing with the image and maps it whole, so
 * the module's work ends at the conversion.  (An earlier
 * draft of this module issued a FID-4 "PopulateShared"
 * call here; the TSM's guest extension has no such
 * function - FID 4 is AllowExternalInterrupt - and the
 * call was answered InvalidParam without ever reaching
 * the host.)  A machine without a phram root window
 * needs no conversion at all. */
#define SBI_EXT_COVG 0x434F5647UL /* "COVG" */
#define SBI_COVG_SHARE_MEMORY 2

static int ccflow_prepare_root_window(void)
{
    struct device_node *np;
    struct resource res;
    struct sbi_ret ret;

    np = of_find_compatible_node(NULL, NULL, "phram");
    if (!np)
        return 0;
    if (of_address_to_resource(np, 0, &res)) {
        of_node_put(np);
        pr_err("ccflow-cove: phram window has no reg range\n");
        return -ENODEV;
    }
    of_node_put(np);
    ret = ccflow_ecall(SBI_EXT_COVG, SBI_COVG_SHARE_MEMORY,
                       (unsigned long)res.start,
                       (unsigned long)resource_size(&res), 0);
    if (ret.error != 0) {
        pr_err("ccflow-cove: ShareMemory(%llx+%llx) error %ld - "
               "the root window cannot be converted\n",
               (unsigned long long)res.start,
               (unsigned long long)resource_size(&res), ret.error);
        return -ENODEV;
    }
    pr_info("ccflow-cove: root window %llx+%llx converted to "
            "shared memory; the host serves it as a channel\n",
            (unsigned long long)res.start,
            (unsigned long long)resource_size(&res));
    return 0;
}

static int __init ccflow_cove_init(void)
{
    /* The scratch buffer is kmalloc'd, not a static: the
     * TSM writes to it by guest physical address, and a
     * loadable module's own data lives in vmalloc space,
     * where virt_to_phys does not yield the page's address
     * (measured: a static buffer's "physical" address is
     * answered InvalidAddress by ReadMeasurement). */
    u8 *buf = kmalloc(64, GFP_KERNEL);
    struct sbi_ret ret;
    int rc;

    if (!buf)
        return -ENOMEM;
    rc = ccflow_prepare_root_window();
    if (rc) {
        kfree(buf);
        return rc;
    }
    ret = ccflow_ecall(SBI_EXT_ATST, SBI_ATST_READ_MEASUREMENT,
                       virt_to_phys(buf), 64,
                       ATST_PCR_TVM_PAGE);
    if (ret.error != 0 || ret.value <= 0 || ret.value > 64) {
        pr_err("ccflow-cove: ATST ReadMeasurement error %ld "
               "value %ld - not in a TVM, refusing to serve\n",
               ret.error, ret.value);
        kfree(buf);
        return -ENODEV;
    }
    memcpy(ccflow_msmt, buf, ret.value);
    ccflow_msmt_len = (int)ret.value;
    kfree(buf);
    rc = misc_register(&ccflow_dev);
    if (rc) {
        pr_err("ccflow-cove: misc_register failed %d\n", rc);
        return rc;
    }
    pr_info("ccflow-cove: /dev/ccflow serves the TVM page "
            "measurement (%d bytes)\n",
            ccflow_msmt_len);
    return 0;
}

static void __exit ccflow_cove_exit(void)
{
    misc_deregister(&ccflow_dev);
}

module_init(ccflow_cove_init);
module_exit(ccflow_cove_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ccflow seam: TVM page measurement on /dev/ccflow");
