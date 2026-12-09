/* Kernel-module carrier for the virtsvmrun payload: route A
 * of the SVM ladder (tests/tinycplat/run_svm_launch.sh).
 *
 * The payload is a flat image linked at the physical base of
 * a 2 MiB region the runner allocated; it expects to run at
 * ring 0 with its own absolute addresses meaning what they
 * say.  This module provides exactly that environment for
 * one call:
 *
 *   - identity page tables (built per call, freed after):
 *     physical 0..4 GiB in 2 MiB leaves, the payload's
 *     region block, and the carrier's own stub / IDT / stack
 *     pages mapped at their kernel virtual addresses, so the
 *     transition stub (stub.S) survives its own CR3 switch;
 *     a level-5 root is added when the host runs LA57.
 *   - the stub runs the payload with maskable interrupts
 *     off, on the dedicated stack, under a private IDT whose
 *     gates all land on a counting handler.  It runs in
 *     place from the module's own text (already executable;
 *     the set_memory_* family is not exported to modules on
 *     every kernel), page-aligned and one page in size by
 *     construction in stub.S.
 *   - the host's EFER and VM_HSAVE_PA - the two MSRs the
 *     payload's SVM enable leaves written - are saved before
 *     and restored after, as are (in the stub) CR3, the IDT
 *     and the stack; the module unloads cleanly.
 *
 * The device is /dev/tc164svm (misc, root only).  The single
 * ioctl takes the region's physical base and returns the
 * payload's result and the stub's event count.
 */
#include <linux/module.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/mm.h>
#include <linux/gfp.h>
#include <linux/vmalloc.h>
#include <asm/io.h>
#include <asm/msr.h>
#include <asm/msr-index.h>
#include <asm/special_insns.h>
#include <asm/processor.h>
#include <asm/processor-flags.h>
#include <asm/cpufeature.h>
#include <asm/segment.h>

extern char tc164_stub_start[];
extern char tc164_stub_end[];
extern char tc164_stub_handler[];
extern char tc164_slots[];

struct tc164_run_args {
	__u64 region_pa;	/* in: 2 MiB-aligned physical base */
	__u64 result;		/* out: the payload's return value */
	__u64 events;		/* out: stub IDT event count */
};

#define TC164_IOC_RUN _IOWR('T', 0x1, struct tc164_run_args)

/* slot offsets within the stub image, matching stub.S */
#define SLOT_IDENTITY_CR3	16
#define SLOT_ENTRY_FN		24
#define SLOT_STACK_TOP		32
#define SLOT_IDT_VA		40
#define SLOT_RESULT		48
#define SLOT_EVENTS		56

struct carrier {
	struct page *root;	/* PML4, or PML5 under LA57 */
	struct page *pml4;	/* only under LA57 */
	struct page *pages[64];
	int npages;
	void *stub_va;
	void *idt_va;
	void *stack_va;
	unsigned long stub_phys;
};

static void *c_page(struct carrier *c)
{
	struct page *p = alloc_page(GFP_KERNEL | __GFP_ZERO);

	if (!p)
		return NULL;
	if (c->npages < (int)(sizeof(c->pages) / sizeof(c->pages[0])))
		c->pages[c->npages++] = p;
	return page_address(p);
}

static u64 *c_table(struct carrier *c)
{
	return (u64 *)c_page(c);
}

/* one VA -> phys 4 KiB mapping in the carrier tables */
static int map_va(struct carrier *c, u64 *root, int la57,
		  unsigned long va, unsigned long phys)
{
	u64 *l4, *l3, *l2, *l1;
	int i5, i4, i3, i2;

	if (la57) {
		i5 = (va >> 48) & 0x1FF;
		if (!root[i5]) {
			l4 = c_table(c);
			if (!l4)
				return -ENOMEM;
			root[i5] = virt_to_phys(l4) | 0x3;
		}
		l4 = phys_to_virt((phys_addr_t)(root[i5] & ~0xFFFul));
	} else {
		l4 = root;
	}
	i4 = (va >> 39) & 0x1FF;
	if (!l4[i4]) {
		l3 = c_table(c);
		if (!l3)
			return -ENOMEM;
		l4[i4] = virt_to_phys(l3) | 0x3;
	}
	l3 = phys_to_virt((phys_addr_t)(l4[i4] & ~0xFFFul));
	i3 = (va >> 30) & 0x1FF;
	if (!l3[i3]) {
		l2 = c_table(c);
		if (!l2)
			return -ENOMEM;
		l3[i3] = virt_to_phys(l2) | 0x3;
	}
	l2 = phys_to_virt((phys_addr_t)(l3[i3] & ~0xFFFul));
	i2 = (va >> 21) & 0x1FF;
	if (!(l2[i2] & 1) || (l2[i2] & 0x80)) {
		l1 = c_table(c);
		if (!l1)
			return -ENOMEM;
		l2[i2] = virt_to_phys(l1) | 0x3;
	}
	l1 = phys_to_virt((phys_addr_t)(l2[i2] & ~0xFFFul));
	l1[(va >> 12) & 0x1FF] = (phys & ~0xFFFul) | 0x3;
	return 0;
}

static int build_tables(struct carrier *c, unsigned long region_pa)
{
	u64 *root, *l4, *pdpt, *pd;
	int la57 = (__read_cr4() & X86_CR4_LA57) != 0;
	int i, j;

	c->root = alloc_page(GFP_KERNEL | __GFP_ZERO);
	if (!c->root)
		return -ENOMEM;
	root = page_address(c->root);
	if (la57) {
		c->pml4 = alloc_page(GFP_KERNEL | __GFP_ZERO);
		if (!c->pml4)
			return -ENOMEM;
		l4 = page_address(c->pml4);
		/* level-5 entries for the low half (identity and
		 * the region) and the kernel half (the carrier's
		 * own pages) both land on the one PML4 */
		root[0] = virt_to_phys(l4) | 0x3;
		root[0x1FF] = virt_to_phys(l4) | 0x3;
	} else {
		l4 = root;
	}

	/* identity: physical 0..4 GiB in 2 MiB leaves */
	pdpt = c_table(c);
	if (!pdpt)
		return -ENOMEM;
	l4[0] = virt_to_phys(pdpt) | 0x3;
	for (i = 0; i < 4; i++) {
		pd = c_table(c);
		if (!pd)
			return -ENOMEM;
		pdpt[i] = virt_to_phys(pd) | 0x3;
		for (j = 0; j < 512; j++)
			pd[j] = ((u64)i << 30) + ((u64)j << 21) + 0x83;
	}

	/* the payload's region, when it sits above 4 GiB */
	if (region_pa >= (1ul << 32)) {
		u64 *rpdpt, *rpd;
		int i4 = (region_pa >> 39) & 0x1FF;
		int i3 = (region_pa >> 30) & 0x1FF;
		int i2 = (region_pa >> 21) & 0x1FF;

		if (!l4[i4]) {
			rpdpt = c_table(c);
			if (!rpdpt)
				return -ENOMEM;
			l4[i4] = virt_to_phys(rpdpt) | 0x3;
		}
		rpdpt = phys_to_virt((phys_addr_t)(l4[i4] & ~0xFFFul));
		if (!rpdpt[i3]) {
			rpd = c_table(c);
			if (!rpd)
				return -ENOMEM;
			rpdpt[i3] = virt_to_phys(rpd) | 0x3;
		}
		rpd = phys_to_virt((phys_addr_t)(rpdpt[i3] & ~0xFFFul));
		rpd[i2] = region_pa | 0x83;
	}

	/* the carrier's own pages at their virtual addresses */
	if (map_va(c, root, la57, (unsigned long)c->stub_va,
		   c->stub_phys))
		return -ENOMEM;
	if (map_va(c, root, la57, (unsigned long)tc164_slots,
		   page_to_phys(vmalloc_to_page((void *)tc164_slots))))
		return -ENOMEM;
	if (map_va(c, root, la57, (unsigned long)c->idt_va,
		   virt_to_phys(c->idt_va)))
		return -ENOMEM;
	if (map_va(c, root, la57, (unsigned long)c->stack_va,
		   virt_to_phys(c->stack_va)))
		return -ENOMEM;
	return 0;
}

static void build_idt(void *idt, unsigned long handler_va)
{
	int i;

	for (i = 0; i < 256; i++) {
		u64 lo = (handler_va & 0xFFFF)
			| ((u64)__KERNEL_CS << 16)
			| (0x8Eull << 40)
			| (((handler_va >> 16) & 0xFFFF) << 48);
		u64 hi = handler_va >> 32;
		((u64 *)idt)[2 * i] = lo;
		((u64 *)idt)[2 * i + 1] = hi;
	}
}

static long run_payload(struct tc164_run_args *args)
{
	struct carrier c;
	unsigned long flags, efer0, hsave0, vmcr;
	int (*stub_fn)(void);
	long rc = 0;
	int i;

	memset(&c, 0, sizeof(c));

	rdmsrl(MSR_VM_CR, vmcr);
	if (vmcr & (1ul << 4)) {
		pr_info("tc164svm: SVM is disabled (VM_CR.SVMDIS set)\n");
		return -ENODEV;
	}

	c.stub_va = (void *)tc164_stub_start;
	c.idt_va = c_page(&c);
	c.stack_va = c_page(&c);
	if (!c.idt_va || !c.stack_va) {
		rc = -ENOMEM;
		goto out;
	}
	/* the stub runs in place from the module text; module
	 * pages are not in the direct map, so the physical
	 * address goes through vmalloc_to_page */
	c.stub_phys = page_to_phys(vmalloc_to_page(c.stub_va));
	build_idt(c.idt_va, (unsigned long)c.stub_va
		  + (tc164_stub_handler - tc164_stub_start));

	rc = build_tables(&c, args->region_pa);
	if (rc)
		goto out;

	{
		void *slots = (void *)tc164_slots;

		*(u64 *)((char *)slots + SLOT_IDENTITY_CR3) =
			virt_to_phys(page_address(c.root));
		*(u64 *)((char *)slots + SLOT_ENTRY_FN) = args->region_pa;
		*(u64 *)((char *)slots + SLOT_STACK_TOP) =
			(unsigned long)c.stack_va + PAGE_SIZE;
		*(u64 *)((char *)slots + SLOT_IDT_VA) =
			(unsigned long)c.idt_va;
		stub_fn = (int (*)(void))c.stub_va;
	}

	rdmsrl(MSR_EFER, efer0);
	rdmsrl(MSR_VM_HSAVE_PA, hsave0);
	get_cpu();
	local_irq_save(flags);
	args->result = stub_fn();
	local_irq_restore(flags);
	put_cpu();
	wrmsrl(MSR_VM_HSAVE_PA, hsave0);
	wrmsrl(MSR_EFER, efer0);

	args->events = *(u64 *)((char *)tc164_slots + SLOT_EVENTS);
	rc = 0;
out:
	for (i = 0; i < c.npages; i++)
		__free_page(c.pages[i]);
	if (c.root)
		__free_page(c.root);
	if (c.pml4)
		__free_page(c.pml4);
	return rc;
}

static long tc164_ioctl(struct file *f, unsigned int cmd,
			unsigned long arg)
{
	struct tc164_run_args args;
	long rc;

	if (cmd != TC164_IOC_RUN)
		return -ENOTTY;
	if (copy_from_user(&args, (void __user *)arg, sizeof(args)))
		return -EFAULT;
	if (args.region_pa & 0x1FFFFF)
		return -EINVAL;
	rc = run_payload(&args);
	if (rc)
		return rc;
	if (copy_to_user((void __user *)arg, &args, sizeof(args)))
		return -EFAULT;
	return 0;
}

static const struct file_operations tc164_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = tc164_ioctl,
};

static struct miscdevice tc164_dev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "tc164svm",
	.fops = &tc164_fops,
	.mode = 0600,
};

static int __init tc164_init(void)
{
	/* the stub image and its slots must each sit inside
	 * one page: each is mapped at its VA in the carrier
	 * tables as a single 4 KiB entry */
	if (((unsigned long)tc164_stub_start >> 12)
	    != (((unsigned long)tc164_stub_end - 1) >> 12)) {
		pr_err("tc164svm: stub image spans pages (%lu bytes)\n",
		       (unsigned long)(tc164_stub_end
				       - tc164_stub_start));
		return -EINVAL;
	}
	if (((unsigned long)tc164_slots >> 12)
	    != (((unsigned long)tc164_slots + 127) >> 12)) {
		pr_err("tc164svm: stub slots span pages\n");
		return -EINVAL;
	}
	pr_info("tc164svm: SVM module carrier loaded (vendor %d, SVM feature %d)\n",
		boot_cpu_data.x86_vendor,
		boot_cpu_has(X86_FEATURE_SVM) ? 1 : 0);
	return misc_register(&tc164_dev);
}

static void __exit tc164_exit(void)
{
	misc_deregister(&tc164_dev);
	pr_info("tc164svm: unloaded\n");
}

module_init(tc164_init);
module_exit(tc164_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("tinyc round-164 SVM launch carrier (route A)");
