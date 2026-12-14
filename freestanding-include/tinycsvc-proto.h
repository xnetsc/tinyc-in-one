/* tinycsvc-proto.h - the service channel wire protocol.
 *
 * One definition, three readers: the flat-side channel client
 * (tinycvirt-svc.c), the guest kernel module that exposes the
 * channel device, and the service daemon in the service Linux
 * that executes the intents.  The channel itself is three
 * pieces and nothing else:
 *
 *   - a descriptor queue pair (submission / completion rings)
 *     in a shared memory window,
 *   - the shared window's data area, which carries the bytes
 *     themselves - descriptors only ever reference it, payload
 *     bytes never travel inside a descriptor,
 *   - a doorbell each way: the guest writes a doorbell page
 *     whose stage-2 translation is absent, so the write traps
 *     to the framework; the framework injects a virtual
 *     interrupt into the guest.  Neither side polls.
 *
 * Intents are semantic, never syscall-shaped: one OPEN asks
 * for a file, one LIST asks for a whole directory, a transfer
 * larger than the window is expressed by the client as a run
 * of RANGE intents over the same handle.  The daemon executes
 * each intent as a local sequence of system calls inside the
 * service Linux.
 */
#ifndef TINYCSVC_PROTO_H
#define TINYCSVC_PROTO_H

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stdint.h>
#endif

#define TINYCSVC_MAGIC        0x43535654u /* "TSVC" */
#define TINYCSVC_PROTO_VER    1u

/* window layout (offsets inside the shared window) */
#define TINYCSVC_HDR_OFF      0x0000u
#define TINYCSVC_REQ_OFF      0x1000u
#define TINYCSVC_CMP_OFF      0x3000u
#define TINYCSVC_DATA_OFF     0x10000u
#define TINYCSVC_WINDOW_SIZE  0x200000u /* 2 MiB */
#define TINYCSVC_DATA_SIZE    (TINYCSVC_WINDOW_SIZE - TINYCSVC_DATA_OFF)
#define TINYCSVC_RING_SLOTS   64u
#define TINYCSVC_DESC_SIZE    128u

/* intent opcodes */
#define TINYCSVC_OP_HELLO        1u  /* daemon -> framework, unsolicited */
#define TINYCSVC_OP_PING         2u
#define TINYCSVC_OP_CONFIG       3u  /* framework -> daemon, net setup */
#define TINYCSVC_OP_OPEN         4u
#define TINYCSVC_OP_READ         5u
#define TINYCSVC_OP_WRITE        6u
#define TINYCSVC_OP_STAT_PATH    7u
#define TINYCSVC_OP_STAT_HANDLE  8u
#define TINYCSVC_OP_LIST         9u
#define TINYCSVC_OP_CLOSE        10u
#define TINYCSVC_OP_SOCK_OPEN    11u
#define TINYCSVC_OP_SOCK_CONNECT 12u
#define TINYCSVC_OP_SOCK_SEND    13u
#define TINYCSVC_OP_SOCK_RECV    14u
#define TINYCSVC_OP_SOCK_CLOSE   15u
#define TINYCSVC_OP_DNS          16u
#define TINYCSVC_OP_KILL         17u /* test trigger: daemon exits at once */

/* SEV assistant intents.  The flat program drives an SEV-SNP
 * measured launch one operation at a time through its platform
 * library (tinycsev.h); the framework's built-in execution
 * face performs each step against the PSP and the service
 * side's framework component (sevcd) supplies the boot image's
 * pages.  These intents are the component's half of that
 * conversation: the execution face asks, the component
 * answers.  No intent carries a decision: which image, which
 * policy and when to stop are the flat program's, expressed
 * through the library calls that produced the request the
 * execution face is serving. */
#define TINYCSVC_OP_SEV_CREATE   18u /* open a boot image by name */
#define TINYCSVC_OP_SEV_FETCH    19u /* next batch of layout pages */
#define TINYCSVC_OP_SEV_CLOSE    21u /* release the image (20 was a
                                        draft sync intent; the
                                        fetch cursor is the
                                        component's own state and
                                        needs no sync, so 20 is
                                        never used) */

/* CCA assistant intents.  The flat program drives a CCA realm
 * launch one operation at a time through its platform library
 * (tinyccca.h); the framework's built-in execution face
 * performs each RMI step and the service side's framework
 * component (ccacd) supplies the realm image's pages.  These
 * intents are the component's half of that conversation, in
 * the SEV intents' shape exactly: the execution face asks,
 * the component answers.  No intent carries a decision: which
 * image, which VMID and when to stop are the flat program's,
 * expressed through the library calls that produced the
 * request the execution face is serving. */
#define TINYCSVC_OP_CCA_CREATE   22u /* open a realm image by name */
#define TINYCSVC_OP_CCA_FETCH    23u /* next batch of image pages */
#define TINYCSVC_OP_CCA_CLOSE    24u /* release the image */
/* TDX assistant intents, the SEV group's twin.  The flat
 * program drives a measured TD launch one operation at a
 * time through its platform library (tinyctdx.h); the
 * framework's built-in execution face performs each SEAMCALL
 * step against the TDX module and the service side's
 * framework component (tdxcd) supplies the TD image's pages
 * and runs the quote exchange.  Same division as the SEV
 * group: the component holds custody and decides nothing -
 * which image, which host key id and when to stop are the
 * flat program's, expressed through the library calls that
 * produced the request the execution face is serving.  The
 * quote intent is the one addition the technology forces:
 * an SNP guest-status report is the firmware's to give, but
 * a TD report is the guest's own product, so what the host
 * side exchanges for a quote lives on the service side (the
 * attestation handoff of tinycvirt-tdx.h), and the exchange
 * rides the channel like everything else. */
#define TINYCSVC_OP_TDX_CREATE   25u /* open a TD image by name */
#define TINYCSVC_OP_TDX_FETCH    26u /* next batch of layout pages */
#define TINYCSVC_OP_TDX_QUOTE    27u /* exchange a TD report for
                                        a quote */
#define TINYCSVC_OP_TDX_CLOSE    28u /* release the image; the
                                        numbers are the settled
                                        cross-face allocation
                                        (25/26/27/28), replacing
                                        the draft numbers this
                                        face first shipped with
                                        in its own tree (22/23/
                                        24/26), which collided
                                        with the CCA group; the
                                        fetch
                                        cursor is the component's
                                        own state and needs no
                                        sync, so 25 is never
                                        used) */


/* descriptor flags */
#define TINYCSVC_F_PATH_WINDOW 0x1u  /* path lives in the data area */

/* capability bits (HELLO / CONFIG completions, aux field) */
#define TINYCSVC_CAP_FS_FAT   0x1u
#define TINYCSVC_CAP_FS_EXT4  0x2u
#define TINYCSVC_CAP_FS_NTFS  0x4u
#define TINYCSVC_CAP_NET      0x8u

/* open flags carried by OPEN (Linux values, the daemon passes
 * them to openat unchanged) */
#define TINYCSVC_O_RDONLY 0
#define TINYCSVC_O_WRONLY 1
#define TINYCSVC_O_RDWR   2
#define TINYCSVC_O_CREAT  0x40
#define TINYCSVC_O_EXCL   0x80
#define TINYCSVC_O_TRUNC  0x200
#define TINYCSVC_O_APPEND 0x400

/* socket types carried by SOCK_OPEN (aux field) */
#define TINYCSVC_SOCK_TCP 1
#define TINYCSVC_SOCK_UDP 2

struct tinycsvc_hdr {
    uint32_t magic;
    uint32_t version;
    uint64_t session;        /* daemon-chosen, new per daemon boot */
    uint32_t req_head;       /* framework-owned: next slot to fill */
    uint32_t req_tail;       /* daemon-owned: next slot to consume */
    uint32_t cmp_head;       /* daemon-owned: next slot to fill */
    uint32_t cmp_tail;       /* framework-owned: next slot to consume */
    uint32_t data_off;
    uint32_t data_size;
    uint64_t daemon_boots;   /* incremented by the daemon per start */
    uint8_t  reserved[4096 - 48];
};

/* the stat block a completion carries: size, type/mode and
 * mtime are the file service's carried set; every other field
 * of a struct stat reads as zero on the flat side, whichever
 * filesystem served the request */
struct tinycsvc_stat {
    uint64_t size;
    uint64_t mtime;          /* seconds since the epoch */
    uint32_t mode;           /* type and permission bits */
    uint32_t carried;        /* always TINYCSVC_STAT_CARRIED */
};
#define TINYCSVC_STAT_CARRIED 0x7u /* size | mode | mtime */

struct tinycsvc_desc {
    uint32_t op;
    uint32_t flags;
    int64_t  status;         /* completion: 0 or a negative errno */
    uint64_t token;          /* client correlation, echoed back */
    uint64_t handle;         /* daemon handle (files and sockets) */
    uint64_t offset;         /* READ/WRITE: absolute file offset */
    uint64_t length;         /* transfer length / result length */
    uint64_t aux;            /* per-op: size, caps, ipv4, count */
    union {
        char path[80];       /* OPEN/STAT_PATH/LIST/DNS name */
        struct tinycsvc_stat stat; /* completion stat block */
    };
};

/* one LIST result record in the data area */
struct tinycsvc_dirent {
    uint32_t type;           /* DT_REG 8, DT_DIR 4, DT_LNK 10 */
    uint32_t name_len;
    char     name[56];
};
#define TINYCSVC_DIRENT_SIZE 64u

/* ---------------------------------------------------------- */
/* SEV_CREATE / SEV_FETCH / SEV_CLOSE payloads                 */
/* ---------------------------------------------------------- */

/* The boot image the component opens: a framework container
 * whose header names the fixed boot item (the kernel and
 * ramfs the measurement pins) and the boot configuration the
 * layout builders consume.  The configuration travels inside
 * the image, never in a request: the measurement pins these
 * exact values, so the side that holds the image is the only
 * side that may state them. */
#define TINYCSEV_IMAGE_MAGIC 0x56455354u /* "TSEV" */
struct tinycsev_image_hdr {
    uint32_t magic;          /* TINYCSEV_IMAGE_MAGIC */
    uint32_t version;        /* 1 */
    uint64_t kernel_off;     /* byte offsets inside the image */
    uint64_t kernel_len;
    uint64_t ramfs_off;
    uint64_t ramfs_len;
    uint64_t mem_size;       /* boot cfg: guest RAM size */
    uint64_t entry_rip;      /* boot cfg: VMSA initial RIP */
    uint64_t entry_rsp;      /* boot cfg: VMSA initial RSP */
    uint64_t entry_cr3;      /* boot cfg: VMSA initial CR3 */
    char     cmdline[256];   /* boot cfg: kernel command line */
};

/* SEV_CREATE: the request's path names the image (resolved by
 * the daemon's path rules, like OPEN); the completion's aux
 * carries the image's total layout page count, so the caller
 * knows the whole sequence's length before the first page
 * moves.  The completion's handle is the component's image
 * handle for FETCH and CLOSE. */

/* SEV_FETCH: the request names the image handle and a page
 * budget in aux; the completion answers with the batch in the
 * data area at offset 0 (layout below), its length field set
 * to the batch's byte count and TINYCSVC_F_SEV_DONE in flags
 * when the sequence is complete.  A fetch past the end answers
 * an empty batch with DONE set: the cursor is the component's
 * own state, so completion is idempotent and no separate
 * end-of-sequence intent exists. */
#define TINYCSVC_F_SEV_DONE 0x2u

/* one fetched page's descriptor inside a batch */
struct tinycsev_page_desc {
    uint64_t gpa;            /* guest physical address */
    uint32_t ld_type;        /* TINYCSNP_LD_PAGE_* numbering */
    uint32_t reserved;
};

/* a SEV_FETCH batch, in the data area at offset 0: the page
 * descriptors first, then the pages' contents back to back in
 * descriptor order, each exactly TINYCSNP_PAGE_SIZE bytes.
 * The descriptor area is sized for a full batch, so the
 * contents offset is the same however many pages a given
 * batch carries. */
#define TINYCSEV_BATCH_MAX 32u  /* pages per fetch, both sides */
struct tinycsev_batch {
    uint32_t count;
    uint32_t reserved;
    struct tinycsev_page_desc pages[1]; /* count entries */
};
#define TINYCSEV_BATCH_DATA_OFF \
    (sizeof(struct tinycsev_batch) \
     - sizeof(struct tinycsev_page_desc) \
     + TINYCSEV_BATCH_MAX * sizeof(struct tinycsev_page_desc))

/* ---------------------------------------------------------- */
/* CCA_CREATE / CCA_FETCH / CCA_CLOSE payloads                 */
/* ---------------------------------------------------------- */

/* The image the component opens is the realm image itself:
 * a flat binary the manager loads at realm IPA 0, one
 * granule per page, every page measured.  There is no
 * container header and no layout walk - page i of the image
 * is realm IPA i * 4096, in file order - so the component's
 * whole custody state is the image and a fetch cursor, as
 * with the SEV component.  The image's length need not be a
 * whole number of granules: the component serves whole
 * granules and pads the final page with zeros, and that
 * padding is part of the measured content - the rule is
 * stated here, where both sides read it, so the measurement
 * means the same thing to everyone. */

/* CCA_CREATE: the request's path names the image (resolved
 * by the daemon's path rules, like OPEN); the completion's
 * aux carries the image's total page count, so the caller
 * knows the whole sequence's length before the first page
 * moves.  The completion's handle is the component's image
 * handle for FETCH and CLOSE. */

/* CCA_FETCH: the request names the image handle and a page
 * budget in aux; the completion answers with the batch in
 * the data area at offset 0 (layout below), its length field
 * set to the batch's byte count and TINYCSVC_F_CCA_DONE in
 * flags when the sequence is complete.  A fetch past the end
 * answers an empty batch with DONE set: the cursor is the
 * component's own state, so completion is idempotent and no
 * separate end-of-sequence intent exists. */
#define TINYCSVC_F_CCA_DONE 0x2u

/* one fetched page's descriptor inside a batch: the realm
 * IPA it is created at, and its kind.  Every image page has
 * the one kind - measured data - because a realm image is
 * uniform in a way a measured-boot layout is not; the field
 * is carried anyway, so the descriptor shape stays the SEV
 * shape and a page's disposition is stated, not implied. */
#define TINYCCCA_PAGE_MEASURED 1u
struct tinyccca_page_desc {
    uint64_t ipa;            /* realm IPA of this page */
    uint32_t kind;           /* TINYCCCA_PAGE_* numbering */
    uint32_t reserved;
};

/* a CCA_FETCH batch, in the data area at offset 0: the page
 * descriptors first, then the pages' contents back to back
 * in descriptor order, each exactly one granule (4096
 * bytes).  The descriptor area is sized for a full batch, so
 * the contents offset is the same however many pages a given
 * batch carries. */
#define TINYCCCA_BATCH_MAX 32u  /* pages per fetch, both sides */
#define TINYCCCA_GRANULE   4096u
struct tinyccca_batch {
    uint32_t count;
    uint32_t reserved;
    struct tinyccca_page_desc pages[1]; /* count entries */
};
#define TINYCCCA_BATCH_DATA_OFF \
    (sizeof(struct tinyccca_batch) \
     - sizeof(struct tinyccca_page_desc) \
     + TINYCCCA_BATCH_MAX * sizeof(struct tinyccca_page_desc))


/* ---------------------------------------------------------- */
/* CoVE assistant intents                                      */
/* ---------------------------------------------------------- */

/* The flat program drives a CoVE TVM launch one operation at
 * a time through its platform library (tinycove.h); each
 * operation is executed by the flat program itself, through
 * the CoVE operation layer (tinycvirt-cove.h), against the
 * TSM, and the service side's framework component (coved)
 * supplies the TVM image's pages.  These intents are the
 * component's half of that conversation: the flat program
 * asks, the component answers.  No intent carries a decision:
 * which image and when to stop are the flat program's,
 * expressed through the library calls that produced the
 * request; the load contract the launch consumes travels
 * inside the image itself (struct tinycove_image_hdr), so it
 * cannot be restated - or quietly changed - by any caller. */
#define TINYCSVC_OP_COVE_CREATE  29u /* open a TVM image by name */
#define TINYCSVC_OP_COVE_FETCH   30u /* next batch of image pages */
#define TINYCSVC_OP_COVE_CLOSE   31u /* release the image */

/* Session re-adoption.  The daemon posts its HELLO once,
 * when it starts; a framework that detached and comes
 * back (on the peer seats disable tears down only the
 * framework's own side - the service is not stopped, not
 * signalled, not touched) has already consumed that
 * HELLO, and no other will ever come on its own.
 * REHELLO is the framework's ask, sent when its handshake
 * finds no HELLO waiting: the daemon answers with a
 * fresh HELLO completion carrying the current session -
 * or, if the boot HELLO is still unconsumed in the
 * completion ring, with this request's own completion
 * and no second HELLO, so a session is never adopted
 * twice and the ring never holds two HELLOs of one
 * life. */
#define TINYCSVC_OP_REHELLO      32u /* framework -> daemon:
                                        re-post HELLO */

/* The snapshot intent.  The flat program asks the service
 * Linux to take a snapshot of itself (tinycvirt-svc.h's
 * tinycvirt_svc_snapshot_take); the daemon answers with the
 * snapshot's information block in the data area (below).
 * The snapshot's management - the reserved area it lands
 * in, its header, its integrity - is the service Linux's
 * own business; this intent is the whole of the flat side's
 * part in taking one. */
#define TINYCSVC_OP_SNAPSHOT     33u /* take a snapshot of the
                                        service Linux */

/* The intent numbers are one allocation across all the
 * assistant faces: 18/19/21 SEV, 22/23/24 CCA, 25/26/27/28
 * TDX, 29/30/31 CoVE, 32 REHELLO, 33 snapshot.  Numbers are never reused
 * across faces; a draft number a face shipped in its own
 * tree before the allocation was settled (CoVE's first tree
 * used 22/23/24) is void, not legacy. */

/* The TVM image the component opens: a framework container
 * whose first page is the header below and whose remaining
 * bytes are the guest image file itself.  The header names
 * the load contract the operation layer consumes - the guest
 * address the image was linked at, its entry and the entry
 * argument, the file's length and the image's whole memory
 * footprint - because those are facts of the image, stated
 * by the side that holds it. */
#define TINYCOVE_IMAGE_MAGIC 0x564F4354u /* "TCOV" */
struct tinycove_image_hdr {
    uint32_t magic;          /* TINYCOVE_IMAGE_MAGIC */
    uint32_t version;        /* 1 */
    uint64_t guest_base;     /* guest address the image was
                                linked at */
    uint64_t entry;          /* entry guest address */
    uint64_t entry_arg;      /* argument handed to the entry */
    uint64_t file_len;       /* the guest image file's bytes
                                (the container's header page
                                is not part of them) */
    uint64_t footprint_len;  /* file bytes plus the zero-filled
                                tail the image's link reserves
                                after them */
    uint64_t region_pages;   /* declared guest region, pages
                                (0 = exactly the footprint) */
};

/* COVE_CREATE: the request's path names the image (resolved
 * by the component's path rules, like OPEN); the completion
 * answers with the header copied into the data area at
 * offset 0 (the completion's length is the header's size) and
 * the image's total page count in aux, so the caller knows
 * the whole sequence's length before the first page moves.
 * The completion's handle is the component's image handle
 * for FETCH and CLOSE. */

/* COVE_FETCH: the request names the image handle and a page
 * budget in aux; the completion answers with the batch in the
 * data area at offset 0 (layout below), its length field set
 * to the batch's byte count and TINYCSVC_F_COVE_DONE in flags
 * when the sequence is complete.  A fetch past the end
 * answers an empty batch with DONE set: the cursor is the
 * component's own state, so completion is idempotent and no
 * separate end-of-sequence intent exists. */
#define TINYCSVC_F_COVE_DONE 0x2u

/* one fetched page's descriptor inside a batch: the guest
 * address the page will occupy (the image is a flat binary,


/* one fetched page's descriptor inside a batch: the guest
 * address the page will occupy (the image is a flat binary,
 * so the sequence is the file's pages in order) and its kind.
 * Every page of the file is measured into the TVM; the kind
 * field exists so the descriptor shape is the SEV batch's. */
#define TINYCOVE_PAGE_MEASURED 1u
struct tinycove_page_desc {
    uint64_t gpa;            /* guest physical address */
    uint32_t type;           /* TINYCOVE_PAGE_* */
    uint32_t reserved;
};

/* a COVE_FETCH batch, in the data area at offset 0: the page
 * descriptors first, then the pages' contents back to back
 * in descriptor order, each exactly one page.  The descriptor
 * area is sized for a full batch, so the contents offset is
 * the same however many pages a given batch carries. */
#define TINYCOVE_BATCH_MAX 32u  /* pages per fetch, both sides */
struct tinycove_batch {
    uint32_t count;
    uint32_t reserved;
    struct tinycove_page_desc pages[1]; /* count entries */
};
#define TINYCOVE_BATCH_DATA_OFF \
    (sizeof(struct tinycove_batch) \
     - sizeof(struct tinycove_page_desc) \
     + TINYCOVE_BATCH_MAX * sizeof(struct tinycove_page_desc))

/* ---------------------------------------------------------- */
/* TDX_CREATE / TDX_FETCH / TDX_QUOTE / TDX_CLOSE payloads     */
/* ---------------------------------------------------------- */

/* The TD image the component opens: a framework container
 * whose header names the fixed boot item (the kernel and
 * ramfs the measurement pins) and the TD's launch inputs.
 * Everything the measurement pins travels inside the image,
 * never in a request: TD_PARAMS and the initial pages are
 * MRTD inputs, so the side that holds the image is the only
 * side that may state them.  The host key id is not here -
 * it is a host allocation, stated by the flat program at
 * create, like the SEV launch policy. */
#define TINYCTDX_IMAGE_MAGIC 0x58445454u /* "TTDX" */
struct tinyctdx_image_hdr {
    uint32_t magic;          /* TINYCTDX_IMAGE_MAGIC */
    uint32_t version;        /* 1 */
    uint64_t params_off;     /* byte offset of the params page */
    uint64_t kernel_off;     /* byte offsets inside the image */
    uint64_t kernel_len;
    uint64_t ramfs_off;
    uint64_t ramfs_len;
    uint64_t mem_size;       /* the TD's RAM size; the layout's
                                span must fit inside it */
    uint64_t base_gpa;       /* GPA of the layout's first page */
};

/* The params page: one 4 KiB page of the image, delivered in
 * the data area by the TDX_CREATE completion.  Its first
 * 1024 bytes are the TD_PARAMS the execution face hands to
 * TDH.MNG.INIT (the layout of tinycvirt-tdx.h's
 * struct tinycvirt_tdx_params); the trailer carries the
 * remaining launch inputs that are the image's to state -
 * the first vCPU's bring-up operands and the TDCS field
 * identifier of MRTD, which is module-ABI data the image
 * builder takes from the module in use, exactly as the
 * TD_PARAMS CPUID values are. */
#define TINYCTDX_PARAMS_SIZE 1024u
struct tinyctdx_params_page {
    uint8_t  td_params[TINYCTDX_PARAMS_SIZE];
    uint64_t vp_init_rcx;    /* TDH.VP.INIT's initial RCX */
    uint32_t vp_x2apic_id;   /* TDH.VP.INIT's x2APIC ID */
    uint32_t nr_vp_pages;    /* TDVPS pages for vCPU 0
                                (TDH.VP.ADDCX count) */
    uint64_t mrtd_field;     /* TDCS field id of MRTD */
    uint8_t  reserved[4096 - 1024 - 8 - 4 - 4 - 8];
};

/* TDX_CREATE: the request's path names the image (resolved
 * by the daemon's path rules, like OPEN); the completion's
 * aux carries the layout's total memory-page count (the
 * params page is not a layout page), its length is the
 * params page's 4096 bytes, which the completion leaves in
 * the data area at offset 0, and its handle is the
 * component's image handle for FETCH, QUOTE and CLOSE. */

/* TDX_FETCH: the request names the image handle and a page
 * budget in aux; the completion answers with the batch in
 * the data area at offset 0 (layout below), its length field
 * set to the batch's byte count and TINYCSVC_F_TDX_DONE in
 * flags when the sequence is complete.  A fetch past the end
 * answers an empty batch with DONE set: the cursor is the
 * component's own state, so completion is idempotent and no
 * separate end-of-sequence intent exists. */
#define TINYCSVC_F_TDX_DONE 0x4u

/* one fetched page's descriptor inside a batch */
struct tinyctdx_page_desc {
    uint64_t gpa;            /* guest physical address */
    uint32_t reserved0;
    uint32_t reserved1;
};

/* a TDX_FETCH batch, in the data area at offset 0: the page
 * descriptors first, then the pages' contents back to back
 * in descriptor order, each exactly 4096 bytes.  The
 * descriptor area is sized for a full batch, so the contents
 * offset is the same however many pages a given batch
 * carries. */
#define TINYCTDX_BATCH_MAX 32u  /* pages per fetch, both sides */
#define TINYCTDX_PAGE_SIZE 4096u
struct tinyctdx_batch {
    uint32_t count;
    uint32_t reserved;
    struct tinyctdx_page_desc pages[1]; /* count entries */
};
#define TINYCTDX_BATCH_DATA_OFF \
    (sizeof(struct tinyctdx_batch) \
     - sizeof(struct tinyctdx_page_desc) \
     + TINYCTDX_BATCH_MAX * sizeof(struct tinyctdx_page_desc))

/* TDX_QUOTE: the request names no handle (the exchange is
 * not custody) and carries the TD report's length in aux
 * (TINYCVIRT_TDX_TDREPORT_SIZE bytes, the guest's own
 * product, tinycvirt-tdx.h); the report travels in the data
 * area at offset 0.  The completion answers with the quote
 * in the data area at offset 0 and its length in the length
 * field, or with the exchange's own negative errno when the
 * service side cannot exchange - a component with no quoting
 * backend bound answers -ENOSYS by name, never a fabricated
 * quote. */

/* ---------------------------------------------------------- */
/* SNAPSHOT payload and the snapshot vocabulary                */
/* ---------------------------------------------------------- */

/* The snapshot information block: what the service Linux's
 * first boot stage reads out of the snapshot header in its
 * reserved area and reports to the flat program at the boot
 * decision, and what the daemon answers a SNAPSHOT intent
 * with (in the data area at offset 0, the completion's
 * length set to this structure's size).  Every field is a
 * fact of the snapshot as recorded; the source identity is
 * the service image that took it, in the image identity's
 * own bytes (TINYCSVC_SNAP_ID_SIZE of SHA-384). */
#define TINYCSVC_SNAP_ID_SIZE   48u  /* a SHA-384 digest */
#define TINYCSVC_SNAP_HASH_SIZE 48u
struct tinycsvc_snap_info {
    uint32_t present;        /* a snapshot is recorded */
    uint32_t header_ok;      /* its header's own hash checks
                              * out (says nothing about the
                              * image bytes; those are hashed
                              * at the restore itself) */
    int32_t  last_result;    /* the previous decision's
                              * outcome at this wait: 0, or a
                              * TINYCSVC_SNAP_E_* when the
                              * restore the program chose was
                              * refused - the program is
                              * consulted again and may choose
                              * differently */
    uint32_t reserved0;
    uint64_t time;           /* when the snapshot was taken,
                              * seconds since the epoch */
    uint64_t size;           /* the image's bytes in the
                              * reserved area */
    uint8_t  image_id[TINYCSVC_SNAP_ID_SIZE];
};

/* named negative results of the snapshot face, one
 * vocabulary for the daemon's completions, the ledger's
 * result word and the flat client's returns */
#define TINYCSVC_SNAP_E_NORESV  (-510) /* no reserved area on
    * the service's disks: this deployment has nowhere for a
    * snapshot to live */
#define TINYCSVC_SNAP_E_NOHIB   (-511) /* the service kernel
    * has no hibernation machinery (the snapshot device is
    * absent) */
#define TINYCSVC_SNAP_E_NOID    (-512) /* this service image
    * carries no snapshot identity, so it cannot stamp or
    * check a snapshot's source */
#define TINYCSVC_SNAP_E_NOSNAP  (-513) /* a restore was chosen
    * but no snapshot is recorded */
#define TINYCSVC_SNAP_E_BADHDR  (-514) /* the snapshot header
    * fails its integrity check */
#define TINYCSVC_SNAP_E_IMAGE   (-515) /* the snapshot was
    * taken by a different service image than the one now
    * running: snapshots never cross images */
#define TINYCSVC_SNAP_E_HASH    (-516) /* the snapshot image's
    * bytes do not match the hash its header records */
#define TINYCSVC_SNAP_E_IO      (-517) /* the reserved area
    * could not be read or written */
#define TINYCSVC_SNAP_E_RESTORE (-518) /* the kernel refused
    * the restore itself */
#define TINYCSVC_SNAP_E_KEXEC   (-519) /* the handover to the
    * full service kernel failed */

/* the CONFIG intent's payload, in the data area at offset 0:
 * the network identity the framework assigns to the service
 * VM (all IPv4 fields in network byte order), and the
 * entropy the program offers the service at configuration
 * time.  The entropy is mixed into the service kernel's
 * random pool when the configuration is applied - on a
 * first boot and after a snapshot restore alike, because a
 * restored kernel's pool is the snapshot's pool until
 * something reseeds it. */
struct tinycsvc_net_config {
    uint32_t ip;
    uint32_t netmask;
    uint32_t gateway;
    uint32_t dns_ip;
    uint16_t dns_port;       /* network byte order */
    uint16_t reserved;
    uint32_t entropy_len;    /* bytes at entropy[], at most
                              * TINYCSVC_CONFIG_ENTROPY_MAX */
    uint8_t  entropy[64];
};
#define TINYCSVC_CONFIG_ENTROPY_MAX 64u

#endif /* TINYCSVC_PROTO_H */
