// SPDX-License-Identifier: GPL-2.0
/*
 * ccflow-rsi.c - the CCA seam module of the unified
 * confidential-computing flow (tinycplat-ccflow.h).
 *
 * The flow's one guest-side seam is "how does the running
 * guest obtain its own measurement context".  On CCA the
 * answer is the realm initial measurement, and the way to
 * ask for it is an RSI call (RSI_MEASUREMENT_READ, index
 * 0).  The guest kernel exposes attestation through its
 * configfs TSM interface, not as a plain byte device the
 * flow's agent can read; this module makes exactly that
 * one call and serves the 64 result bytes on /dev/ccflow,
 * the flow's seam device: read-only, no ioctls, no write
 * side.  It is a manifest module like any other - the
 * checker loads it from the measured ramfs before the
 * handover, so its code is inside the measurement it
 * reports on.
 *
 * Outside a realm the RSI call does not return success
 * (there is no RMM to answer it); the module then refuses
 * to load, by name, rather than serving invented bytes.
 */
#include <linux/arm-smccc.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/uaccess.h>

/* RSI_MEASUREMENT_READ (RMM specification, SMC64 RSI
 * range): FID 0xC4000192, arg1 = measurement index,
 * ret0 = status, ret1..ret8 = the measurement's 64 bytes
 * in little-endian words. */
#define RSI_MEASUREMENT_READ 0xc4000192
#define RSI_SUCCESS 0

static u8 ccflow_rim[64];
static bool ccflow_have_rim;

static ssize_t ccflow_read(struct file *f, char __user *buf,
                           size_t count, loff_t *ppos)
{
    if (!ccflow_have_rim)
        return -ENODEV;
    return simple_read_from_buffer(buf, count, ppos, ccflow_rim,
                                   sizeof(ccflow_rim));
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

static int __init ccflow_rsi_init(void)
{
    /* the 1.2 register form: the measurement comes back in
     * x1..x8, one register past the 1.1 result struct */
    struct arm_smccc_1_2_regs regs = { 0 };
    int i, rc;

    regs.a0 = RSI_MEASUREMENT_READ;
    regs.a1 = 0;    /* measurement index 0: the RIM */
    arm_smccc_1_2_smc(&regs, &regs);
    if (regs.a0 != RSI_SUCCESS) {
        pr_err("ccflow-rsi: RSI_MEASUREMENT_READ status %lu - "
               "not in a realm, refusing to serve\n",
               regs.a0);
        return -ENODEV;
    }
    for (i = 0; i < 8; i++) {
        unsigned long w = (&regs.a1)[i];

        memcpy(ccflow_rim + i * 8, &w, 8);
    }
    ccflow_have_rim = true;
    rc = misc_register(&ccflow_dev);
    if (rc) {
        pr_err("ccflow-rsi: misc_register failed %d\n", rc);
        return rc;
    }
    pr_info("ccflow-rsi: /dev/ccflow serves the realm initial "
            "measurement\n");
    return 0;
}

static void __exit ccflow_rsi_exit(void)
{
    misc_deregister(&ccflow_dev);
}

module_init(ccflow_rsi_init);
module_exit(ccflow_rsi_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ccflow seam: realm initial measurement on /dev/ccflow");
