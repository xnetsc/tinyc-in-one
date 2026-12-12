/* tinycsvc.c - the service channel device: a small kernel
 * module for the service Linux, built out of tree against
 * the service kernel and shipped inside the service
 * initramfs.
 *
 * The device tree node "tinyc,svcchan-1.0" describes the
 * channel exactly as the framework presents it: a 2 MiB
 * shared window (the rings and the data area of
 * tinycsvc-proto.h), a doorbell page whose stage-2
 * translation is absent, and the doorbell interrupt the
 * framework injects when it has posted requests.
 *
 * The module's whole job is to hand those three things to
 * the service daemon:
 *   - the window, mmap-able through /dev/tinycsvc;
 *   - the framework->daemon doorbell, as poll()/read()
 *     readiness on the same file (the interrupt wakes the
 *     wait queue; readiness itself is read off the shared
 *     header, so a doorbell that lands before the daemon
 *     waits is never lost);
 *   - the daemon->framework doorbell, as write(): any write
 *     stores to the doorbell page, the store traps to the
 *     framework, and the framework scans the completion
 *     ring.
 *
 * In the peer seat (tinycsvc-peer.h) there is no framework
 * and no stage 2: the node names the real distributor as
 * the second resource, and a write pends the doorbell
 * interrupt toward the flat CPU itself.  The peer
 * properties additionally describe the resource ledger and
 * the frame pool, which the mmap offsets above the window
 * hand to the resource worker (svcwork) - the channel
 * daemon's own view of the device is unchanged.
 *
 * On x86_64 there is no device tree to describe the seat,
 * so the same facts arrive as this module's parameters
 * (the image build generates them from the partition
 * constants, on the kernel command line): the window's
 * physical address, the IOAPIC pin the flat side rings
 * (this module requests it as its interrupt), the local
 * APIC vectors and the flat CPU's APIC id the module
 * rings back with - a write sends a real inter-processor
 * interrupt to the flat CPU, the x86_64 shape of pending
 * the doorbell line - and the ledger and frame pool, as
 * on the device-tree path.  With no parameters the module
 * is only the platform device's driver, exactly as
 * before.
 */
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/miscdevice.h>
#include <linux/interrupt.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/io.h>
#include <linux/mm.h>
#include <linux/of.h>

#include "tinycsvc-proto.h"
#include "tinycsvc-peer.h"
#include "tinycsvc-pipe.h"

/* how a write rings the other side */
#define BELL_TRAP  0	/* the zero default: riscv64 rings
			 * through the CLINT instead; this
			 * value is never assigned explicitly */
#define BELL_GICD  1	/* peer seat, aarch64: pend the line
			 * in the real distributor */
#define BELL_LAPIC 2	/* peer seat, x86_64: send an IPI to
			 * the flat CPU's local APIC */

struct svcchan {
	void __iomem *bell;
	void *window;
	phys_addr_t window_phys;
	struct wait_queue_head wq;
	int irq;
	/* peer seat (tinycsvc-peer.h): when the device tree
	 * node carries the peer properties, the "doorbell
	 * page" resource is the real GIC distributor instead
	 * of a trapping page - a write pends the doorbell
	 * interrupt toward the flat CPU directly - and the
	 * ledger and frame pool are exposed through the
	 * peer mmap offsets for the resource worker. */
	int peer;
	int bell_kind;
	void __iomem *gicd;
	void __iomem *lapic;
	u32 bell_out_intid;
	u32 rsrc_intid;
	u32 flat_apic;
	/* riscv64 peer seat: there is no distributor to pend
	 * through - the second resource is the CLINT and a
	 * write pends the flat hart's machine software
	 * interrupt directly.  The channel bell and the
	 * resource bell are that one line, so both pends are
	 * the same write. */
	void __iomem *clint;
	u32 bell_out_hart;
	/* peer seat, second phase (tinycsvc-pipe.h): when
	 * the node also names the pipe's lines, this kernel
	 * shares its CPU with the flat domain, and this
	 * module arms the pipe at the end of its probe */
	int pipe;
	u32 pipe_intids[3];
	phys_addr_t ledger_phys;
	phys_addr_t pool_phys;
	u64 pool_size;
	u32 pool_block_size;
};

/* the x86_64 peer seat's facts, as module parameters (see
 * the file header): zero when the module serves a
 * device-tree seat, in which case none of this is read */
static unsigned long window_pa;
module_param(window_pa, ulong, 0);
static unsigned int bell_gsi;
module_param(bell_gsi, uint, 0);
static unsigned int bell_vec;
module_param(bell_vec, uint, 0);
static unsigned int rsrc_vec;
module_param(rsrc_vec, uint, 0);
static unsigned int flat_apic;
module_param(flat_apic, uint, 0);
static unsigned long ledger_pa;
module_param(ledger_pa, ulong, 0);
static unsigned long pool_pa;
module_param(pool_pa, ulong, 0);
static unsigned long pool_size;
module_param(pool_size, ulong, 0);
static unsigned int pool_block;
module_param(pool_block, uint, 0);

static struct svcchan *g_chan;

static irqreturn_t svcchan_irq(int irq, void *data)
{
	struct svcchan *c = data;

	(void)irq;
	wake_up_interruptible(&c->wq);
	return IRQ_HANDLED;
}

static void svcchan_pend(void __iomem *gicd, u32 intid)
{
	writel(1u << (intid & 31),
	       gicd + 0x200 + 4 * (intid >> 5));
}

#define LAPIC_ICRLO	0x300
#define LAPIC_ICRHI	0x310

/* ring the flat CPU: an inter-processor interrupt at the
 * given vector, addressed to the flat side's boot CPU.
 * The delivery-status bit is polled with a bound - the
 * send itself is posted to the APIC, never waited on for
 * an answer. */
static void svcchan_ipi(struct svcchan *c, u32 vector)
{
	unsigned long i;

	writel(c->flat_apic << 24, c->lapic + LAPIC_ICRHI);
	writel(vector | (1u << 14), c->lapic + LAPIC_ICRLO);
	for (i = 0; i < 100000; i++)
		if (!(readl(c->lapic + LAPIC_ICRLO) & (1u << 12)))
			break;
}

/* pend one of this side's bells toward the flat side, by
 * the seat's own means: a CLINT MSIP write where the seat
 * has no distributor (riscv64: the channel bell and the
 * resource bell are the same line, so the intid argument
 * changes nothing there), an IPI on x86_64, a distributor
 * pend on aarch64 */
static void svcchan_ring(struct svcchan *c, u32 which)
{
	if (c->clint) {
		writel(1, c->clint + 4 * c->bell_out_hart);
		return;
	}
	if (c->bell_kind == BELL_LAPIC)
		svcchan_ipi(c, which);
	else
		svcchan_pend(c->gicd, which);
}

static int svcchan_mmap(struct file *filp, struct vm_area_struct *vma)
{
	struct svcchan *c = g_chan;
	unsigned long size = vma->vm_end - vma->vm_start;

	if (vma->vm_pgoff == 0) {
		if (size > TINYCSVC_WINDOW_SIZE)
			return -EINVAL;
		return remap_pfn_range(vma, vma->vm_start,
				       c->window_phys >> PAGE_SHIFT,
				       size, vma->vm_page_prot);
	}
	if (!c->peer)
		return -EINVAL;
	if (vma->vm_pgoff == TINYCSVC_PEER_MMAP_LEDGER_PGOFF) {
		if (size > PAGE_SIZE)
			return -EINVAL;
		return remap_pfn_range(vma, vma->vm_start,
				       c->ledger_phys >> PAGE_SHIFT,
				       size, vma->vm_page_prot);
	}
	if (vma->vm_pgoff >= TINYCSVC_PEER_MMAP_ARENA_PGOFF) {
		unsigned long rel = vma->vm_pgoff
			- TINYCSVC_PEER_MMAP_ARENA_PGOFF;
		unsigned long blk = rel / TINYCSVC_PEER_MMAP_BLOCK_PAGES;
		unsigned long off = (rel % TINYCSVC_PEER_MMAP_BLOCK_PAGES)
			<< PAGE_SHIFT;
		phys_addr_t pa;

		if (!c->pool_block_size
		    || blk >= c->pool_size / c->pool_block_size
		    || off >= c->pool_block_size
		    || size > c->pool_block_size - off)
			return -EINVAL;
		pa = c->pool_phys + blk * c->pool_block_size + off;
		return remap_pfn_range(vma, vma->vm_start,
				       pa >> PAGE_SHIFT, size,
				       vma->vm_page_prot);
	}
	return -EINVAL;
}

static ssize_t svcchan_write(struct file *filp, const char __user *buf,
			     size_t count, loff_t *ppos)
{
	struct svcchan *c = g_chan;

	(void)filp;
	(void)buf;
	(void)ppos;
	if (c->peer)
		svcchan_ring(c, c->bell_out_intid);
	else
		writel(1, c->bell);
	return count ? (ssize_t)count : 1;
}

static long svcchan_ioctl(struct file *filp, unsigned int cmd,
			  unsigned long arg)
{
	struct svcchan *c = g_chan;

	(void)filp;
	(void)arg;
	if (c->peer && cmd == TINYCSVC_IOC_PEND_RSRC) {
		svcchan_ring(c, c->rsrc_intid);
		return 0;
	}
	return -ENOTTY;
}

static ssize_t svcchan_read(struct file *filp, char __user *buf,
			    size_t count, loff_t *ppos)
{
	struct svcchan *c = g_chan;
	struct tinycsvc_hdr *h = c->window;
	int ret;

	(void)buf;
	(void)count;
	(void)ppos;
	ret = wait_event_interruptible(c->wq,
				       h->req_head != h->req_tail);
	if (ret)
		return ret;
	return 1;
}

static __poll_t svcchan_poll(struct file *filp, poll_table *wait)
{
	struct svcchan *c = g_chan;
	struct tinycsvc_hdr *h = c->window;

	poll_wait(filp, &c->wq, wait);
	if (h->req_head != h->req_tail)
		return EPOLLIN | EPOLLRDNORM;
	return 0;
}

static const struct file_operations svcchan_fops = {
	.owner = THIS_MODULE,
	.read = svcchan_read,
	.write = svcchan_write,
	.poll = svcchan_poll,
	.mmap = svcchan_mmap,
	.unlocked_ioctl = svcchan_ioctl,
	.llseek = no_llseek,
};

static struct miscdevice svcchan_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "tinycsvc",
	.fops = &svcchan_fops,
	.mode = 0600,
};

/* one doorbell line's distributor state, established by
 * this side in the co-kernel seat: edge-triggered (the
 * doorbells are pulses pended through ISPENDR), the
 * pipe's priority for a flat-domain line, targeted at
 * the one shared CPU, pending clear, enabled */
static void svcchan_pipe_line(void __iomem *gicd, u32 intid,
			      u8 prio)
{
	u32 v;

	writel_relaxed(1u << (intid & 31),
		       gicd + 0x280 + 4 * (intid >> 5));  /* ICPENDR */
	v = readl_relaxed(gicd + 0xC00 + 4 * (intid >> 4));
	v = (v & ~(3u << (2 * (intid & 15))))
		| (2u << (2 * (intid & 15)));
	writel_relaxed(v, gicd + 0xC00 + 4 * (intid >> 4));
	writeb_relaxed(prio, gicd + 0x400 + intid);	  /* IPRIORITYR */
	writeb_relaxed(1, gicd + 0x800 + intid);	  /* ITARGETSR: CPU0 */
	writel_relaxed(1u << (intid & 31),
		       gicd + 0x100 + 4 * (intid >> 5));  /* ISENABLER */
}

/* Arm the co-kernel pipe and hand the processor over
 * for the first time.  The flat domain's lines are
 * programmed here, by the service side: in this seat
 * the flat side is frozen while this kernel boots -
 * and again while it restarts itself - so the side
 * that is awake to need the lines is the side that
 * establishes them, on first boot and on every
 * subsequent one.  The kick is the flat doorbell,
 * pended once: the pipe's hook in the GIC dispatch
 * consumes it and switches. */
static void svcchan_pipe_arm(struct platform_device *pdev,
			     struct svcchan *c)
{
	struct tinycpipe_page *pg;
	phys_addr_t pg_pa;

	pg_pa = c->ledger_phys + TINYCPIPE_PAGE_OFF;
	pg = ioremap(pg_pa, TINYCPIPE_PAGE_SIZE);
	if (!pg) {
		dev_warn(&pdev->dev,
			 "tinycpipe: cannot map the pipe page\n");
		return;
	}
	if (pg->magic != TINYCPIPE_MAGIC
	    || pg->version != TINYCPIPE_VERSION) {
		dev_warn(&pdev->dev,
			 "tinycpipe: the pipe page does not carry "
			 "the pipe's format (magic %08x); the boot "
			 "files were not built together\n",
			 pg->magic);
		goto out;
	}
	if (!pg->kern_trans_ttbr) {
		/* the built-in half of the pipe has not run:
		 * without its hook and transition table an
		 * armed pipe would strand both domains, so
		 * the pipe stays unarmed and the reason is
		 * on the console */
		dev_warn(&pdev->dev,
			 "tinycpipe: the kernel carries no pipe "
			 "hook (no transition table published); "
			 "not arming\n");
		goto out;
	}
	/* the flat domain's slice line is a banked PPI:
	 * its priority and enable are this CPU's bank */
	writeb_relaxed(0x70, c->gicd + 0x400 + c->pipe_intids[0]);
	writel_relaxed(1u << (c->pipe_intids[0] & 31),
		       c->gicd + 0x100);
	svcchan_pipe_line(c->gicd, c->pipe_intids[1], 0x80);
	svcchan_pipe_line(c->gicd, c->pipe_intids[2], 0x80);
	/* this kernel's distributor initialisation disabled
	 * every line it does not own, the flat side's among
	 * them - and the flat side's firmware is still
	 * resident and mid-work on the other side of the
	 * first hand-over, waiting on completions those
	 * lines signal.  Give its lines back before handing
	 * over: the snapshot the entry stub left in the
	 * page, written to the write-one-to-enable
	 * registers, so the kernel's own enables stand. */
	{
		int i;

		for (i = 0; i < 4; i++)
			if (pg->gicd_enable[i])
				writel_relaxed(pg->gicd_enable[i],
					       c->gicd + 0x100 + 4 * i);
	}
	mb();
	pg->state = TINYCPIPE_ST_LIVE;
	mb();
	svcchan_pend(c->gicd, c->bell_out_intid);
	dev_info(&pdev->dev,
		 "tinycpipe: co-kernel pipe armed, lines "
		 "%u/%u/%u, transition table %pa\n",
		 c->pipe_intids[0], c->pipe_intids[1],
		 c->pipe_intids[2], &pg->kern_trans_ttbr);
out:
	iounmap(pg);
}

static int svcchan_probe(struct platform_device *pdev)
{
	struct svcchan *c;
	struct resource *res;
	int ret;

	c = devm_kzalloc(&pdev->dev, sizeof(*c), GFP_KERNEL);
	if (!c)
		return -ENOMEM;
	init_waitqueue_head(&c->wq);

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res)
		return -ENODEV;
	c->window_phys = res->start;
	c->window = memremap(res->start, resource_size(res),
			     MEMREMAP_WB);
	if (!c->window)
		return -ENOMEM;

	c->bell = devm_platform_ioremap_resource(pdev, 1);
	if (IS_ERR(c->bell)) {
		ret = PTR_ERR(c->bell);
		goto out_unmap;
	}
	if (!of_property_read_u32(pdev->dev.of_node,
				  "tinyc,bell-out-intid",
				  &c->bell_out_intid)) {
		u64 v;

		c->peer = 1;
		c->bell_kind = BELL_GICD;
		c->gicd = c->bell;
		of_property_read_u32(pdev->dev.of_node,
				     "tinyc,rsrc-intid",
				     &c->rsrc_intid);
		if (!of_property_read_u64(pdev->dev.of_node,
					  "tinyc,ledger-base", &v))
			c->ledger_phys = v;
		if (!of_property_read_u64(pdev->dev.of_node,
					  "tinyc,pool-base", &v))
			c->pool_phys = v;
		if (!of_property_read_u64(pdev->dev.of_node,
					  "tinyc,pool-size", &v))
			c->pool_size = v;
		of_property_read_u32(pdev->dev.of_node,
				     "tinyc,pool-block",
				     &c->pool_block_size);
		if (!of_property_read_u32_array(
				pdev->dev.of_node,
				"tinyc,pipe-intids",
				c->pipe_intids, 3))
			c->pipe = 1;
	}
	if (!of_property_read_u32(pdev->dev.of_node,
				  "tinyc,bell-out-hart",
				  &c->bell_out_hart)) {
		u64 v;

		c->peer = 1;
		c->clint = c->bell;
		if (!of_property_read_u64(pdev->dev.of_node,
					  "tinyc,ledger-base", &v))
			c->ledger_phys = v;
		if (!of_property_read_u64(pdev->dev.of_node,
					  "tinyc,pool-base", &v))
			c->pool_phys = v;
		if (!of_property_read_u64(pdev->dev.of_node,
					  "tinyc,pool-size", &v))
			c->pool_size = v;
		of_property_read_u32(pdev->dev.of_node,
				     "tinyc,pool-block",
				     &c->pool_block_size);
	}
	c->irq = platform_get_irq(pdev, 0);
	if (c->irq < 0 && !c->clint) {
		ret = c->irq;
		goto out_unmap;
	}
	/* the riscv64 peer seat has no requestable inbound
	 * line for this device: the flat side's doorbell
	 * arrives as a supervisor software interrupt, which
	 * the kernel's IPI path owns and a module cannot
	 * request.  The bell is latency only on every seat -
	 * readiness is read off the shared header, and the
	 * daemon's poll carries a watchdog timeout that
	 * re-checks it - so the CLINT flavour runs without
	 * an irq and loses nothing but wake latency. */
	if (c->irq > 0) {
		ret = devm_request_irq(&pdev->dev, c->irq,
				       svcchan_irq, 0, "tinycsvc", c);
		if (ret)
			goto out_unmap;
	}
	g_chan = c;
	ret = misc_register(&svcchan_misc);
	if (ret) {
		g_chan = NULL;
		goto out_unmap;
	}
	dev_info(&pdev->dev,
		 "service channel: window at %pa, doorbell irq %d\n",
		 &c->window_phys, c->irq);
	/* last act of the probe, in the co-kernel seat:
	 * the channel is fully up before the flat domain
	 * gets the processor for the first time */
	if (c->pipe)
		svcchan_pipe_arm(pdev, c);
	return 0;

out_unmap:
	memunmap(c->window);
	return ret;
}

static int svcchan_remove(struct platform_device *pdev)
{
	(void)pdev;
	misc_deregister(&svcchan_misc);
	if (g_chan) {
		memunmap(g_chan->window);
		g_chan = NULL;
	}
	return 0;
}

static const struct of_device_id svcchan_of_match[] = {
	{ .compatible = "tinyc,svcchan-1.0" },
	{ }
};
MODULE_DEVICE_TABLE(of, svcchan_of_match);

static struct platform_driver svcchan_driver = {
	.probe = svcchan_probe,
	.remove = svcchan_remove,
	.driver = {
		.name = "tinycsvc",
		.of_match_table = svcchan_of_match,
	},
};

/* ---------------------------------------------------------- */
/* the x86_64 peer seat: no platform device describes the
 * channel on this architecture, so when the module's
 * parameters carry the partition, the channel is set up
 * directly from them - the same device, the same file
 * operations, the same peer mmap offsets; only the
 * doorbell's mechanism differs (an IPI out, an IOAPIC pin
 * in), and it is set up here rather than in a probe.     */
/* ---------------------------------------------------------- */

static struct svcchan *g_chan_x86;

static int svcchan_x86_setup(void)
{
	struct svcchan *c;
	int ret;

	c = kzalloc(sizeof(*c), GFP_KERNEL);
	if (!c)
		return -ENOMEM;
	init_waitqueue_head(&c->wq);
	c->window_phys = window_pa;
	c->window = memremap(window_pa, TINYCSVC_WINDOW_SIZE,
			     MEMREMAP_WB);
	if (!c->window) {
		ret = -ENOMEM;
		goto out_free;
	}
	c->lapic = ioremap(0xFEE00000UL, 0x1000);
	if (!c->lapic) {
		ret = -ENOMEM;
		goto out_unmap;
	}
	c->peer = 1;
	c->bell_kind = BELL_LAPIC;
	c->bell_out_intid = bell_vec;
	c->rsrc_intid = rsrc_vec;
	c->flat_apic = flat_apic;
	c->ledger_phys = ledger_pa;
	c->pool_phys = pool_pa;
	c->pool_size = pool_size;
	c->pool_block_size = pool_block;
	/* the flat side rings this pin through the IOAPIC;
	 * its interrupt is this module's doorbell in */
	c->irq = (int)bell_gsi;
	ret = request_irq(c->irq, svcchan_irq, IRQF_TRIGGER_RISING,
			  "tinycsvc", c);
	if (ret)
		goto out_iounmap;
	g_chan = c;
	g_chan_x86 = c;
	ret = misc_register(&svcchan_misc);
	if (ret) {
		g_chan = NULL;
		g_chan_x86 = NULL;
		goto out_irq;
	}
	pr_info("tinycsvc: peer channel: window at %pa, "
		"doorbell gsi %d in, ipi vectors %u/%u to "
		"apic %u out\n",
		&c->window_phys, c->irq, c->bell_out_intid,
		c->rsrc_intid, c->flat_apic);
	return 0;

out_irq:
	free_irq(c->irq, c);
out_iounmap:
	iounmap(c->lapic);
out_unmap:
	memunmap(c->window);
out_free:
	kfree(c);
	return ret;
}

static void svcchan_x86_teardown(void)
{
	struct svcchan *c = g_chan_x86;

	if (!c)
		return;
	misc_deregister(&svcchan_misc);
	free_irq(c->irq, c);
	iounmap(c->lapic);
	memunmap(c->window);
	g_chan = NULL;
	g_chan_x86 = NULL;
	kfree(c);
}

static int __init svcchan_init(void)
{
	int ret;

	ret = platform_driver_register(&svcchan_driver);
	if (ret)
		return ret;
	if (window_pa) {
		ret = svcchan_x86_setup();
		if (ret) {
			platform_driver_unregister(&svcchan_driver);
			return ret;
		}
	}
	return 0;
}

static void __exit svcchan_exit(void)
{
	svcchan_x86_teardown();
	platform_driver_unregister(&svcchan_driver);
}

module_init(svcchan_init);
module_exit(svcchan_exit);

MODULE_DESCRIPTION("tinyc service channel device");
MODULE_LICENSE("GPL");
