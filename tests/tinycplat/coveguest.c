/* Round 169 CoVE acceptance, rewritten in round 173: the TVM
 * guest payload, using only the library's CoVE operation
 * layer (tinycvirt-cove.h).
 *
 * This is the smallest program that proves a measured page
 * set became a running TVM: Salus enters it at the Finalize
 * entry address with A0 = vCPU id and A1 = the entry argument
 * the host passed to Finalize.  It proves itself twice
 * through the library's standard guest channel:
 *
 *  1. It shares a fresh page of the guest RAM region (region
 *     page 40) through tinycvirt_cove_guest_share_memory and
 *     writes the marker (marker word, entry argument + 1,
 *     COVG probe result, and the address of step 2's page)
 *     into it.  The host's run loop answers the share and
 *     backs the page, so the marker lands in host memory.
 *  2. It then shares a page that already holds guest data -
 *     the dedicated data page below, part of the measured
 *     image - and writes a second marker into it.  Completing
 *     this share is the host library's work entirely; the
 *     guest issues the same one call as in step 1.
 *
 * Finally it shuts down through SBI system reset, which the
 * host's run loop decodes as the normal end of the run and
 * verifies both markers against.  All data crosses as shared
 * page content: nothing rides in call registers, and the
 * guest never names an extension or function id itself - the
 * channel's ids are the library's (an unassigned id is not
 * forwarded to the host at all, and spare registers do not
 * survive forwarding; round 169 established both the hard
 * way, which is why this layer exists).
 *
 * The stack lives in .data on purpose: measured pages copy
 * file bytes only, so the guest's stack must be inside the
 * measured image.  The entry shim is the library's CoVE stub
 * (tinycvirt-cove-entry.s, staged as this payload's
 * flatstart.o): it sets SP from cove_stack / cove_stack_size,
 * clears .bss, and saves the entry registers into
 * tinycvirt_cove_boot_a0 / a1 before main runs.
 */
#include <tinycvirt.h>
#include <tinycvirt-cove.h>

/* File-backed stack (16 KiB): the leading 1 forces .data. */
char cove_stack[16384] = { 1 };
unsigned long cove_stack_size = 16384;

/* The step-1 channel page: a page of the guest RAM region
 * that is never populated with confidential pages.  The
 * address must agree with the host payload's registration
 * (COVE_SHARE_GPA there). */
#define COVE_SHARE_GPA	0x80228000ul	/* region page 40 */

/* The step-2 channel page: a dedicated page inside the
 * measured image, already holding guest data when the share
 * is requested.  Page-aligned, in .data (the leading bytes
 * force the section and give the page real content). */
static unsigned char cove_data_page[4096]
	__attribute__((aligned(4096))) = { 0xC0, 0xFE };

#define COVE_MARK_WORD	0x434F56454D41524Bul	/* "COVEMARK" */
#define COVE_MARK2_WORD	0x434F5645324F4B21ul	/* "COVE2OK!" */

/* The payload's own memory functions: the flat link pulls
 * only referenced archive members, and the compiler's code
 * generation for the SBI call's struct return names memmove -
 * a freestanding payload provides these itself. */
void *memmove(void *dst, const void *src, unsigned long n)
{
	unsigned char *d = (unsigned char *)dst;
	const unsigned char *s = (const unsigned char *)src;
	unsigned long i;

	if (d == s)
		return dst;
	if (d < s) {
		for (i = 0; i < n; i++)
			d[i] = s[i];
	} else {
		for (i = n; i > 0; i--)
			d[i - 1] = s[i - 1];
	}
	return dst;
}

void *memcpy(void *dst, const void *src, unsigned long n)
{
	return memmove(dst, src, n);
}

void *memset(void *dst, int c, unsigned long n)
{
	unsigned char *d = (unsigned char *)dst;
	unsigned long i;

	for (i = 0; i < n; i++)
		d[i] = (unsigned char)c;
	return dst;
}

/* Uninitialised storage spanning two pages: it lives in the
 * image's zero-filled tail beyond the file bytes, so touching
 * it exercises the host library's demand zero-fill of the
 * tail - the guest simply uses its own .bss, as any program
 * would. */
static unsigned char guest_bss_probe[8192];

int main(void)
{
	long covg;
	struct tinycvirt_rv_sbi_ret r;

	guest_bss_probe[0] = 0xA5;
	guest_bss_probe[8191] = 0x5A;
	if (guest_bss_probe[0] != 0xA5 || guest_bss_probe[8191] != 0x5A)
		for (;;)
			;

	covg = tinycvirt_cove_guest_probe();

	/* Step 1: share the fresh channel page, then write the
	 * marker into it.  The first store faults to the host,
	 * which backs the page with its own memory, so these
	 * words land where the host can read them. */
	r = tinycvirt_cove_guest_share_memory(COVE_SHARE_GPA, 4096);
	if (r.error == 0) {
		volatile unsigned long *mp =
			(volatile unsigned long *)COVE_SHARE_GPA;

		mp[0] = COVE_MARK_WORD;
		mp[1] = tinycvirt_cove_boot_a1 + 1;
		mp[2] = (unsigned long)covg;
		/* Step 2's page address travels as channel
		 * content - the only data plane there is. */
		mp[3] = (unsigned long)cove_data_page;

		/* Step 2: share the populated data page with the
		 * same single call, then write the second
		 * marker into it. */
		r = tinycvirt_cove_guest_share_memory(
			(unsigned long)cove_data_page, 4096);
		if (r.error == 0) {
			volatile unsigned long *dp =
				(volatile unsigned long *)cove_data_page;

			dp[0] = COVE_MARK2_WORD;
			dp[1] = tinycvirt_cove_boot_a1 + 2;
		}

		/* Standard SBI system reset, shutdown: the host
		 * treats this exit as the end of the run and
		 * verifies the markers in its backing pages.  If
		 * it ever returned, fall into the spin. */
		tinycvirt_rv_sbi_call(TINYCVIRT_RV_SBI_SRST, 0,
				      0, 0, 0, 0, 0, 0);
	}
	for (;;)
		;
	return 0;
}
