/* CoVE assistant acceptance on the peer seat: the host
 * payload.
 *
 * Where the round-173 payload (covehost.c) drives the CoVE
 * operation layer directly with the guest image embedded in
 * its own bytes, this payload drives the assistant face
 * (tinycove.h) instead: the guest image lives in the
 * service Linux beside it - a peer operating system the
 * boot chain placed on its own harts before either side
 * started, not a guest of this program - and the launch is
 * the face's step sequence: enable the service switch (no
 * image selected: the boot handoff's service), create a
 * session on the named image, load it in batches (each
 * batch measured into the TVM as it arrives), register the
 * fresh channel, initialize the launch, run the guest
 * through the session's borrowed vCPU, destroy.  The guest
 * is the same payload the direct drive runs (coveguest.c,
 * packaged as a TCOV image in the service root), and the
 * evidence demanded is the same: both channel markers,
 * verified in the run handler when the guest's reset ends
 * the run, at the same strength as the direct drive's.
 *
 * The stages after the happy path are the face's own
 * contract, each on its own line so the harness can order
 * them: feeding a complete sequence again answers zero
 * pages and success; a missing image answers the opener's
 * own -ENOENT; initializing with pages still owed answers
 * TINYCVIRT_E_STATE and the half-fed session still
 * destroys cleanly; an image whose header does not parse
 * answers -EINVAL from the component.
 *
 * Console is SBI DBCN.  Entry conditions are the library's
 * CoVE entry stub's, as in the direct-drive payload.
 */
#include <tinycvirt.h>
#include <tinycvirt-cove.h>
#include <tinycove.h>
#include <tinycvirt-svc.h>

/* File-backed stack (256 KiB): the leading 1 forces .data.
 * The stack here carries the face's session bookkeeping
 * and the channel drain loops. */
char cove_stack[262144] = { 1 };
unsigned long cove_stack_size = 262144;

extern char _end[];

/* The payload's own memory functions, as the direct-drive
 * payload provides them. */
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

#define EID_DBCN	0x4442434Eul	/* "DBCN" */

/* the guest's contract, fixed by the TCOV image the runner
 * builds from coveguest.c (the direct drive's constants) */
#define COVE_SHARE_GPA	0x80228000ul
#define COVE_ENTRY_ARG	0x169ul
#define COVE_MARK_WORD	0x434F56454D41524Bul	/* "COVEMARK" */
#define COVE_MARK2_WORD	0x434F5645324F4B21ul	/* "COVE2OK!" */

/* ---- console (SBI debug console, write by address) ---- */

static void con_write(const char *s, unsigned long n)
{
	unsigned long a = (unsigned long)s;

	tinycvirt_rv_sbi_call(EID_DBCN, 0, n,
			      a & 0xFFFFFFFFul, a >> 32, 0, 0, 0);
}

static void puts_(const char *s)
{
	unsigned long n = 0;

	while (s[n])
		n++;
	con_write(s, n);
}

static void put_hex(unsigned long v)
{
	char buf[19];
	int i;

	buf[0] = '0';
	buf[1] = 'x';
	for (i = 0; i < 16; i++) {
		int d = (int)((v >> (60 - 4 * i)) & 0xF);
		buf[2 + i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
	}
	buf[18] = 0;
	puts_(buf);
}

static void put_dec(unsigned long v)
{
	char buf[24];
	int i = 24;

	if (!v) {
		puts_("0");
		return;
	}
	buf[--i] = 0;
	while (v) {
		buf[--i] = (char)('0' + (int)(v % 10));
		v /= 10;
	}
	puts_(&buf[i]);
}

static void put_int(int v)
{
	if (v < 0) {
		puts_("-");
		put_dec((unsigned long)(-(v + 1)) + 1);
	} else {
		put_dec((unsigned long)v);
	}
}

static void shutdown(void)
{
	volatile unsigned long i;

	for (i = 0; i < 30000000ul; i++)
		;
	tinycvirt_rv_sbi_call(TINYCVIRT_RV_SBI_SRST, 0, 0, 0, 0, 0, 0, 0);
}

static void die(const char *what)
{
	puts_("COVEASSIST: FAIL ");
	puts_(what);
	puts_("\n");
	shutdown();
	for (;;)
		;
}

static void die_rc(const char *what, int rc)
{
	puts_("COVEASSIST: FAIL ");
	puts_(what);
	puts_(" rc=");
	put_int(rc);
	puts_("\n");
	shutdown();
	for (;;)
		;
}

/* Long lines go out in chunks with a pause between them:
 * the debug console drops bytes from a single long write. */
static void puts_long(const char *s)
{
	unsigned long n = 0, i, chunk;

	while (s[n])
		n++;
	for (i = 0; i < n; i += chunk) {
		volatile unsigned long spin;

		chunk = n - i > 96 ? 96 : n - i;
		con_write(s + i, chunk);
		for (spin = 0; spin < 200000ul; spin++)
			;
	}
}

static void die_diag(const char *what, uint32_t id)
{
	struct tinycvirt_cove_diag d;

	puts_("COVEASSIST: FAIL ");
	puts_(what);
	if (tinycove_last_diag(id, &d) == 0) {
		puts_(": ");
		puts_long(d.text);
	}
	puts_("\n");
	shutdown();
	for (;;)
		;
}

/* ---- FDT: find the first memory node's reg (the direct
 * drive's walk, unchanged) ---- */

static unsigned int be32(const unsigned char *p)
{
	return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) |
	       ((unsigned int)p[2] << 8) | (unsigned int)p[3];
}

static int name_is(const char *a, const char *b)
{
	while (*b) {
		if (*a++ != *b++)
			return 0;
	}
	return *a == 0;
}

static int name_starts(const char *a, const char *prefix)
{
	while (*prefix) {
		if (*a++ != *prefix++)
			return 0;
	}
	return 1;
}

static unsigned long mem_base, mem_size;

static int fdt_find_memory(unsigned long fdt)
{
	const unsigned char *p = (const unsigned char *)fdt;
	const unsigned char *s;
	const char *strings;
	int addr_cells = 2, size_cells = 1;
	int depth = 0, in_memory = 0, found = 0;

	if (be32(p) != 0xd00dfeed)
		return -1;
	s = p + be32(p + 8);
	strings = (const char *)(p + be32(p + 12));
	for (;;) {
		unsigned int tok = be32(s);
		s += 4;
		if (tok == 1) {
			const char *name = (const char *)s;
			unsigned long len = 0;

			while (name[len])
				len++;
			if (depth == 1 && name_starts(name, "memory"))
				in_memory = 1;
			s += (len + 4) & ~3ul;
			depth++;
		} else if (tok == 2) {
			depth--;
			if (depth == 1)
				in_memory = 0;
		} else if (tok == 3) {
			unsigned int len = be32(s);
			const char *pname = strings + be32(s + 4);

			s += 8;
			if (depth == 1 && name_is(pname, "#address-cells"))
				addr_cells = (int)be32(s);
			else if (depth == 1 && name_is(pname, "#size-cells"))
				size_cells = (int)be32(s);
			else if (in_memory && name_is(pname, "reg")) {
				const unsigned char *q = s;
				unsigned long b = 0, z = 0;
				int i;

				for (i = 0; i < addr_cells; i++) {
					b = (b << 32) | be32(q);
					q += 4;
				}
				for (i = 0; i < size_cells; i++) {
					z = (z << 32) | be32(q);
					q += 4;
				}
				mem_base = b;
				mem_size = z;
				found = 1;
			}
			s += (len + 3) & ~3u;
		} else if (tok == 4) {
		} else if (tok == 9) {
			break;
		} else {
			return -1;
		}
	}
	return found ? 0 : -1;
}

/* ---- bump page allocator over the host's RAM, in the
 * library's allocator shape (the direct drive's, with the
 * start at the span's middle: the channel window and the
 * shared ledger sit in the low addresses the peer machine
 * contract fixes, and the bump region must not hand those
 * pages out as TVM pages) ---- */

static unsigned long bump_cur, bump_end;

static unsigned long bump_alloc(void *ctx, unsigned long n)
{
	unsigned long r = bump_cur;

	(void)ctx;
	bump_cur += n * 4096;
	if (bump_cur > bump_end)
		return 0;
	return r;
}

static struct tinycvirt_cove_alloc alloc = { 0, bump_alloc };

/* ---- the exit handler: the same decisions as the direct
 * drive's, taken through the session's lent TVM ---- */

static uint32_t run_id;
static int marker_ok, marker2_ok;

static enum tinycvirt_exit_decision on_exit(
	struct tinycvirt_cove_vcpu *v, struct tinycvirt_cove_exit *e,
	void *ctx)
{
	struct tinycvirt_cove_tvm *tvm = tinycove_tvm(run_id);
	struct tinycvirt_cove_diag d;

	(void)v;
	(void)ctx;
	if (!tvm)
		die("lent tvm gone");
	if (e->cls == TINYCVIRT_COVE_EXIT_SHARE) {
		unsigned long *data =
			tinycvirt_cove_channel_data(&tvm->channels[0]);

		if (!data || e->args[0] != data[3] || e->args[1] != 4096)
			die("second share range");
		if (tinycvirt_cove_channel_create(tvm, e->args[0],
						  e->args[1], 1,
						  &d) != TINYCVIRT_OK)
			die("channel create in handler");
		return TINYCVIRT_EXIT_RESUME;
	}
	if (e->cls == TINYCVIRT_COVE_EXIT_RESET) {
		unsigned long *m1 =
			tinycvirt_cove_channel_data(&tvm->channels[0]);
		unsigned long *m2 =
			tinycvirt_cove_channel_data(&tvm->channels[1]);

		if (!m1)
			die("reset before marker");
		if (m1[0] != COVE_MARK_WORD)
			die("shared marker word");
		if (m1[1] != COVE_ENTRY_ARG + 1)
			die("shared marker arg");
		if (m1[2] != 1)
			die("shared marker covg");
		marker_ok = 1;
		puts_("COVEASSIST: guest marker ok arg=");
		put_hex(m1[1]);
		puts_(" covg=");
		put_dec(m1[2]);
		puts_("\n");
		if (!m2)
			die("reset before populated marker");
		if (m2[0] != COVE_MARK2_WORD)
			die("populated marker word");
		if (m2[1] != COVE_ENTRY_ARG + 2)
			die("populated marker arg");
		marker2_ok = 1;
		puts_("COVEASSIST: channel-populated ok arg=");
		put_hex(m2[1]);
		puts_("\n");
		return TINYCVIRT_EXIT_TERMINATE;
	}
	die("unexpected exit class");
	return TINYCVIRT_EXIT_TERMINATE;
}

/* load a session's whole image, in batches of 7: an odd
 * batch size on purpose, so the batching itself (a short
 * last batch, the cursor advancing by what was fed) is
 * exercised rather than only the round-number path */
static void load_all(uint32_t id)
{
	for (;;) {
		uint32_t loaded = 0;
		int rc = tinycove_load(id, 7, &loaded);

		if (rc)
			die_diag("load", id);
		if (loaded == 0)
			return;
	}
}

int main(void)
{
	struct tinycove_params params;
	struct tinycove_status st;
	struct tinycvirt_cove_diag d;
	uint32_t id, loaded;
	int rc;

	puts_("COVEASSIST: start hart=");
	put_dec(tinycvirt_cove_boot_a0);
	puts_("\n");

	if (fdt_find_memory(tinycvirt_cove_boot_a1) != 0)
		die("fdt memory node");

	{
		unsigned long start = mem_base + mem_size / 2;
		unsigned long img_end = (unsigned long)_end;

		start = (start + 0x3FFF) & ~0x3FFFul;
		img_end = (img_end + 0x3FFF) & ~0x3FFFul;
		bump_cur = start > img_end ? start : img_end;
		bump_end = mem_base + mem_size;
	}

	/* the service switch: enable it with no image selected
	 * - the peer seat's service is the boot handoff's - and
	 * the handshake drives to READY */
	rc = tinycvirt_svc_enable(0);
	if (rc)
		die_rc("svc enable", rc);
	if (tinycvirt_svc_state() != TINYCPLAT_STDIO_SVC_READY)
		die("svc not ready");
	puts_("COVEASSIST: service ready\n");

	params.alloc = &alloc;

	/* ---- stage A: the full sequence, then a second
	 * create/destroy round on the same service ---- */
	{
		int round;

		for (round = 0; round < 2; round++) {
			params.image = "/guest.tcov";
			rc = tinycove_create(&params, &id);
			if (rc)
				die_rc("create", rc);
			rc = tinycove_status(id, &st);
			if (rc || st.stage != TINYCOVE_STAGE_FEEDING
			    || st.total_pages == 0)
				die("status after create");
			puts_("COVEASSIST: session created pages=");
			put_dec(st.total_pages);
			puts_("\n");

			/* the fresh channel, registered through the
			 * lent TVM before the seal, as the direct
			 * drive registers it before its load */
			if (tinycvirt_cove_channel_create(
				    tinycove_tvm(id), COVE_SHARE_GPA,
				    4096, 0, &d) != TINYCVIRT_OK)
				die("channel create");

			load_all(id);

			rc = tinycove_status(id, &st);
			if (rc || st.pages_fed != st.total_pages)
				die("status after load");

			/* feeding a complete sequence: zero pages,
			 * success */
			rc = tinycove_load(id, 7, &loaded);
			if (rc || loaded != 0)
				die_rc("load past end", rc);
			puts_("COVEASSIST: load-past-end ok\n");

			rc = tinycove_init(id);
			if (rc)
				die_diag("init", id);
			puts_("COVEASSIST: session initialized\n");

			/* the run goes through the session's borrowed
			 * vCPU, with this payload's exit handler, as
			 * the direct drive runs its own */
			run_id = id;
			marker_ok = 0;
			marker2_ok = 0;
			{
				struct tinycvirt_cove_vcpu *v =
					tinycove_vcpu(id);

				if (!v)
					die("lent vcpu gone");
				rc = tinycvirt_cove_vcpu_run(v, &alloc,
							     on_exit, 0,
							     &d);
				if (rc < 0) {
					puts_("COVEASSIST: FAIL run: ");
					puts_long(d.text);
					puts_("\n");
					shutdown();
					for (;;)
						;
				}
			}
			if (!marker_ok)
				die("run ended before marker");
			if (!marker2_ok)
				die("run ended before populated marker");
			rc = tinycove_status(id, &st);
			if (rc || st.shared_pages_backed != 2)
				die("channel backing count");
			if (st.zero_pages_filled == 0)
				die("image tail never zero-filled");

			rc = tinycove_destroy(id);
			if (rc)
				die_rc("destroy", rc);
			puts_("COVEASSIST: session destroyed round=");
			put_dec((unsigned long)round);
			puts_("\n");
		}
	}

	/* ---- stage B: a missing image answers the opener's
	 * own -ENOENT, before any TSM state exists ---- */
	params.image = "/missing.tcov";
	rc = tinycove_create(&params, &id);
	if (rc != -2)
		die_rc("missing image rc", rc);
	puts_("COVEASSIST: missing-image ok\n");

	/* ---- stage C: initialize with pages still owed
	 * answers E_STATE; the half-fed session still
	 * destroys ---- */
	params.image = "/guest.tcov";
	rc = tinycove_create(&params, &id);
	if (rc)
		die_rc("create C", rc);
	rc = tinycove_load(id, 1, &loaded);
	if (rc || loaded != 1)
		die_rc("load C", rc);
	rc = tinycove_init(id);
	if (rc != TINYCVIRT_E_STATE)
		die_rc("init-underfed rc", rc);
	puts_("COVEASSIST: init-underfed ok\n");
	rc = tinycove_destroy(id);
	if (rc)
		die_rc("destroy C", rc);
	puts_("COVEASSIST: underfed-destroy ok\n");

	/* ---- stage D: an image whose header does not parse
	 * answers the component's -EINVAL ---- */
	params.image = "/bad.tcov";
	rc = tinycove_create(&params, &id);
	if (rc != -22)
		die_rc("bad image rc", rc);
	puts_("COVEASSIST: bad-image ok\n");

	tinycvirt_svc_disable();
	puts_("COVEASSIST: PASS\n");
	shutdown();
	for (;;)
		;
	return 0;
}
