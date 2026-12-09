/* hello.c - a trivial test module for the measured boot
 * chain's module stage (round 159 acceptance equipment).
 * It exists so the acceptance run can prove, from the serial
 * log, that a module listed in the manifest was really
 * loaded by the checker between verification and handover.
 * Built out-of-tree against the boot item's fixed kernel. */
#include <linux/init.h>
#include <linux/module.h>
#include <linux/printk.h>

static int __init r159_hello_init(void)
{
    pr_info("R159HELLO: module alive\n");
    return 0;
}

static void __exit r159_hello_exit(void)
{
    pr_info("R159HELLO: module out\n");
}

module_init(r159_hello_init);
module_exit(r159_hello_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("round 159 measured-boot module-stage test module");
