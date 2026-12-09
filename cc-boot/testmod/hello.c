/* hello.c - a trivial test module for the unified flow's
 * module stage (round 192 acceptance equipment).  It exists
 * so the acceptance runs can prove, from the serial log,
 * that a module listed in the manifest was really loaded by
 * the checker between verification and handover - in
 * particular one loaded from a checker-verified root path
 * (the manifest's "root:" form).  Built out-of-tree against
 * the boot item's kernel of the run's architecture. */
#include <linux/init.h>
#include <linux/module.h>
#include <linux/printk.h>

static int __init ccflow_hello_init(void)
{
    pr_info("CCFLOWHELLO: module alive\n");
    return 0;
}

static void __exit ccflow_hello_exit(void)
{
    pr_info("CCFLOWHELLO: module out\n");
}

module_init(ccflow_hello_init);
module_exit(ccflow_hello_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ccflow module-stage test module");
