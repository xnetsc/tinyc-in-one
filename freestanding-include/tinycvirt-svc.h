/* tinycvirt-svc.h - the framework's service component: a
 * minimal service Linux that runs beside the user program,
 * on its own CPUs and memory, and serves the complex I/O
 * (filesystems, networking) the flat world does not
 * implement natively.
 *
 * The service Linux is a working component of the
 * framework, not a guest the user program manages: the
 * entry stub partitions the machine by the deployment's
 * partition plan and starts the service on its own side
 * before the program runs, with the machine's service
 * devices assigned to it whole.  The framework's part on
 * this side is the service channel and the state machine
 * below; the service's life is its own - it can restart
 * itself without this program's involvement, and its
 * survival never depends on user code.  Its interrupts and
 * internal events are its own business; none of them ever
 * reaches a callback the user registered.
 *
 * What user code sees of all this is exactly three things:
 *
 *   - the switch: tinycvirt_svc_enable() /
 *     tinycvirt_svc_disable().  A program that links the
 *     service client and was entered with a service image in
 *     its boot handoff is enabled by default; the switch is
 *     how a program turns the service off, or starts it
 *     eagerly instead of at first use;
 *   - the image selection: the options name an image in
 *     memory, or leave the choice to the boot handoff's
 *     service image (the default service image ships in the
 *     package environment, beside the platform library - it
 *     is never part of a compiled output; the compiler copies
 *     it beside an output only when the program references
 *     the service surface, see "Deployment" below);
 *   - the state query: tinycvirt_svc_state(), which reads
 *     the framework's state machine without touching the
 *     service and works in every state.
 *
 * The state machine is the framework's: CLOSED (no service),
 * STARTING (coming up), READY (usable), RESTARTING (the
 * service Linux or its daemon died and is coming back),
 * STAGE1 (the service's first boot stage is up and awaits
 * the program's boot decision - see "Snapshot management"
 * below).
 * The file surface consumes it through the lifecycle gate of
 * tinycplat-stdio.h, which the client binds together with
 * its file operations: while the state is not READY, calls
 * that would start an operation fail at once with ENOTCONN
 * and calls on live handles fail with ECONNRESET - nothing
 * waits, nothing falls back, nothing is half-served.  A
 * request that is in flight when the service drops fails
 * with ECONNRESET the same way; when the service is READY
 * again the surface serves again.
 *
 * The channel between the flat program and the service
 * process is the wire protocol of tinycsvc-proto.h: whole
 * operation intents at semantic granularity, bulk data in a
 * shared memory window the descriptors only reference, a
 * doorbell each way (a real interrupt pended toward the
 * other side's CPU), completions queued for the drain
 * side.  The client below serves the fine-grained file
 * table of tinycplat-stdio.h from those intents with the
 * batching that header describes.
 *
 * The socket surface has no flat-world spelling of its own
 * to preserve (the platform library ships no native socket
 * face), so it is named here directly: open / connect /
 * send / receive / close over the service's network, plus
 * name resolution through the service's resolver.
 *
 * Deployment: the peer service image (kernel + initramfs +
 * device tree, packed by service-image/
 * build-peer-image-<arch>.sh under the header below) and
 * its partition plan live in the package environment as
 * service-<arch>-peer-none.img and peerplan-<arch>.bin
 * beside libtinycplat.a.  When a flat program that
 * references this surface is linked to a file, the
 * compiler copies the image and the plan for the target
 * architecture next to the output, so a deployment unit
 * is the program plus the pair; at boot the entry stub
 * partitions the machine by the plan and starts the
 * service beside the program - the service is up because
 * the unit was booted, not because the program started
 * it.  A program that never references the service
 * surface gets neither file.  A program that references
 * the surface in an environment without the pair fails
 * its link, naming the missing file: a deployment unit
 * that cannot be formed is not silently half-formed.
 *
 * The co-resident seat's machine is implemented on
 * x86_64, aarch64 and riscv64; aarch64 carries a second
 * form of it, the single-CPU co-kernel seat, selected by
 * the same handoff.  A boot handoff that carries no
 * partition descriptor is no seat at all: enable reports
 * TINYCVIRT_SVC_E_UNSUPPORTED, by name, on the console.

 */
#ifndef TINYCVIRT_SVC_H
#define TINYCVIRT_SVC_H

#include "tinycvirt.h"
#include "tinycplat-stdio.h"

#include "tinycsvc-proto.h"

/* the combined service image: one file, three parts */
#define TINYCVIRT_SVC_IMAGE_MAGIC   0x49565354u /* "TSVI" */
#define TINYCVIRT_SVC_IMAGE_VERSION 1u

struct tinycvirt_svc_image_hdr {
    uint32_t magic;
    uint32_t version;
    uint64_t kernel_off, kernel_size;
    uint64_t initrd_off, initrd_size;
    uint64_t dtb_off,    dtb_size;
};

/* named negative results of this surface (the client face
 * reports errno values from <errno.h> instead; these are
 * the machine-level outcomes enable can return) */
#define TINYCVIRT_SVC_E_NOIMAGE     (-200) /* no image selected
    * and the boot handoff carries none */
#define TINYCVIRT_SVC_E_BADIMAGE    (-201) /* the image header
    * does not parse */
#define TINYCVIRT_SVC_E_UNSUPPORTED (-202) /* no co-resident
    * seat: the boot handoff carries no partition
    * descriptor, or one this build cannot read */
#define TINYCVIRT_SVC_E_NODEV       (-203) /* a device the
    * service requires (an assigned disk or NIC) is absent */


struct tinycvirt_svc_options {
    int enable;             /* the switch: 0 leaves the
                             * service CLOSED */
    const void *image;      /* image in memory; NULL = the
                             * boot handoff's image */
    unsigned long image_size;   /* bytes at image; with
                                 * image == NULL, 0 */
    /* The service's network identity, in network byte
     * order; a zero field takes the default beside it. */
    uint32_t ip;            /* default 10.0.2.15 */
    uint32_t netmask;       /* default 255.255.255.0 */
    uint32_t gateway;       /* default 10.0.2.2 */
    uint32_t dns_ip;        /* default 10.0.2.3 */
    uint16_t dns_port;      /* host order; default 53 */
    /* The boot decision (below): consulted when the
     * service's first stage reports in with its snapshot
     * information.  NULL (the default) decides the full
     * boot, always. */
    int (*on_snap_decide)(const struct tinycsvc_snap_info *info,
                          void *ctx);
    void *snap_decide_ctx;  /* handed to the callback as-is */
    /* Entropy offered to the service at configuration
     * time, mixed into its kernel's random pool - on a
     * first boot and after a snapshot restore alike (a
     * restored pool is the snapshot's pool until reseeded).
     * NULL or 0 (the default) offers none; at most
     * TINYCSVC_CONFIG_ENTROPY_MAX bytes are taken. */
    const void *entropy;
    unsigned long entropy_size;
};

/* Arm the service and drive it to READY (or to the named
 * failure).  With opts == NULL the defaults apply: enabled,
 * the handoff's image, the default network identity.
 * Calling enable on a READY service is a no-op success.
 * The file operations bind themselves (ops + gate) at first
 * use; a program that wants the service up before its first
 * file call enables it here explicitly.
 *
 * When the boot passes the first stage's decision wait and
 * the decision the program made (its callback, or the
 * default) chose a restore the first stage then refuses -
 * the snapshot's header or bytes do not check out, or the
 * snapshot belongs to another service image - enable
 * returns that refusal (a TINYCSVC_SNAP_E_* from
 * tinycsvc-proto.h) and the state stays STAGE1 with the
 * wait still open: call enable again (with a callback that
 * chooses the full boot, say) to proceed. */
int tinycvirt_svc_enable(const struct tinycvirt_svc_options *opts);

/* Close the service: this side's channel machinery is
 * stood down, the state reads CLOSED, and the file surface
 * fails by the gate until the service is enabled again.
 * The service Linux itself is not stopped - its life is
 * its own; disable is this program's switch, not the
 * service's. */
int tinycvirt_svc_disable(void);

/* The state query: reads the framework's state machine.
 * While the state is STARTING or RESTARTING the call also
 * drives the handshake one step, so polling the query is
 * how a program waits for a restart to complete; the query
 * itself never touches the service's devices and answers in
 * every state, including CLOSED. */
tinycplat_stdio_svc_state_t tinycvirt_svc_state(void);

/* Capability bits (TINYCSVC_CAP_*) the running service
 * reported at its last handshake; 0 while not READY. */
uint32_t tinycvirt_svc_capabilities(void);

/* Framework counters, for supervision and tests: doorbell
 * and resource interrupts taken from the service, channel
 * requests submitted, service restarts completed, doorbell
 * interrupts rung toward the service. */

struct tinycvirt_svc_stats {
    uint64_t exits;
    uint64_t requests;
    uint64_t restarts;
    uint64_t doorbells;
};
void tinycvirt_svc_stats(struct tinycvirt_svc_stats *out);

/* The file-service operations the client implements (the
 * table tinycplat_stdio_bind_fs takes).  Binding is normally
 * implicit - the client binds itself, ops and gate together,
 * the first time any of this surface is used - but the table
 * is public so a program can bind it by hand. */
extern const struct tinycplat_stdio_fs_ops tinycsvc_fs_ops;

/* Bind the client's file operations and the framework's
 * state query into the stdio surface.  Idempotent. */
void tinycvirt_svc_bind_stdio(void);

/* ---------------------------------------------------------- */
/* Snapshot management (the service's, called from here)      */
/* ---------------------------------------------------------- */

/* The service Linux can snapshot itself: its memory image,
 * written by its own kernel's hibernation machinery into a
 * reserved area on its own disks, under a header that
 * records when it was taken, its size, the service image
 * that took it and a hash of the whole image.  The reserved
 * area's place and size are the service image's own
 * business; nothing of it is in this side's contract, and
 * no snapshot byte ever crosses this channel.
 *
 * The service boots in two stages.  The first stage - a
 * minimal kernel with the disk drivers, this channel and
 * the hibernation machinery, no network, no user layer -
 * comes up to basic I/O, reads the snapshot header and
 * waits: the state reads TINYCPLAT_STDIO_SVC_STAGE1 and the
 * program is consulted through the options' on_snap_decide
 * callback with the information block the first stage read
 * (struct tinycsvc_snap_info, tinycsvc-proto.h).  The
 * callback returns TINYCSVC_SNAP_DEC_CONTINUE (boot the
 * full service kernel; the first stage hands over to it)
 * or TINYCSVC_SNAP_DEC_RESTORE (restore the snapshot: the
 * first stage verifies the whole image's hash first, then
 * the restore machinery lays the image over memory and the
 * service resumes at its snapshot point, re-handshakes,
 * and takes its identity, network and entropy from the
 * options in force at that moment - a snapshot carries no
 * secret and no machine identity).  Any other return value
 * is read as CONTINUE.  With no callback registered the
 * decision is always the full boot.
 *
 * A restore the first stage refuses - no snapshot, a header
 * that does not check out, a different source image, an
 * image hash mismatch - is never silently replaced by a
 * full boot: the refusal is reported (enable returns the
 * TINYCSVC_SNAP_E_*), the wait stays open in STAGE1, and
 * the program is consulted again on the next drive, with
 * the refusal in the information block's last_result.
 *
 * Taking a snapshot is the call below, while the service
 * is READY.  The snapshot is of the service at the moment
 * of the call: its files stay as they are on its disks
 * (they are not part of the image), its memory is frozen
 * into the image, and the service then carries on running -
 * the call returns when the image is written.  A later
 * restore returns the service's memory to the snapshot
 * point; what the service did after the call is gone from
 * its memory, exactly as a hibernation resume discards the
 * session that wrote the image. */

/* Ask the running service to snapshot itself now.  Returns
 * 0 with *info_out filled from the daemon's answer (the
 * recorded snapshot's facts), -ENOTCONN while the service
 * is not READY, or the daemon's named refusal (a
 * TINYCSVC_SNAP_E_*: no reserved area in this deployment,
 * no hibernation machinery in the service kernel, no
 * snapshot identity in this service image, an I/O failure
 * on the reserved area).  info_out may be NULL. */
int tinycvirt_svc_snapshot_take(struct tinycsvc_snap_info *info_out);

/* ---------------------------------------------------------- */
/* Socket surface (served by the service's network)           */
/* ---------------------------------------------------------- */

struct tinycvirt_svc_sock {
    uint64_t handle;        /* the service's handle */
    int is_udp;
    int is_open;
};

/* Each call returns 0 (or a byte count) on success and a
 * negative <errno.h> code on failure: -ENOTCONN while the
 * service is not READY, the service's own error otherwise. */
int  tinycvirt_svc_sock_open(int udp,
                             struct tinycvirt_svc_sock *s);
int  tinycvirt_svc_sock_connect(struct tinycvirt_svc_sock *s,
                                uint32_t ipv4_be, uint16_t port);
long tinycvirt_svc_sock_send(struct tinycvirt_svc_sock *s,
                             const void *buf, unsigned long len);
long tinycvirt_svc_sock_recv(struct tinycvirt_svc_sock *s,
                             void *buf, unsigned long len);
int  tinycvirt_svc_sock_close(struct tinycvirt_svc_sock *s);

/* Resolve a host name through the service's resolver:
 * 0 with *ipv4_be_out filled (network byte order), or a
 * negative errno code (-ENOTCONN, -EIO when the resolver
 * has no answer). */
int  tinycvirt_svc_dns_resolve(const char *name,
                               uint32_t *ipv4_be_out);

/* The deployment marker: defined by the client translation
 * unit, so its presence in a link is exactly "this program
 * references the service surface" - the fact the compiler's
 * image placement keys on.  Programs never reference it.
 * The framework's other deployment-unit faces (the
 * virtualization surface, the secure-world surface) carry a
 * weak definition of the same marker in their core TUs, so
 * referencing one of those surfaces forms the same unit;
 * the strong definition here stands when both are linked. */


extern const int __tinycsvc_required;


#endif /* TINYCVIRT_SVC_H */
