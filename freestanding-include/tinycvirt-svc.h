/* tinycvirt-svc.h - the framework's service component: a
 * minimal service Linux that runs in its own VM beside the
 * user program and serves the complex I/O (filesystems,
 * networking) the flat world does not implement natively.
 *
 * The service VM is a working component of the framework,
 * not a guest the user program manages: the framework builds
 * it, assigns it whole devices through the passthrough
 * surface (tinycvirt-pt.h), loads the service image, opens
 * the service channel, starts the service process inside it
 * and supervises all of that for the program's whole life.
 * Its interrupts, exceptions and exits are handled by the
 * framework's own internal exit handling; none of them ever
 * reaches a callback the user registered, and the service
 * VM's survival never depends on user code.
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
 * service VM or its process died and is being brought back).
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
 * doorbell each way (a stage-2 trap out, a virtual interrupt
 * in), completions queued for the drain side.  The client
 * below serves the fine-grained file table of
 * tinycplat-stdio.h from those intents with the batching
 * that header describes.
 *
 * The socket surface has no flat-world spelling of its own
 * to preserve (the platform library ships no native socket
 * face), so it is named here directly: open / connect /
 * send / receive / close over the service's network, plus
 * name resolution through the service's resolver.
 *
 * Deployment: the combined service image (kernel +
 * initramfs + device tree, packed by service-image/
 * build-image.sh under the header below) lives in the
 * package environment as service-<arch>-none.img beside
 * libtinycplat.a.  When a flat program that references this
 * surface is linked to a file, the compiler copies the
 * image for the target architecture next to the output, so
 * a deployment unit is the program plus its image as two
 * files; a program that never references the service
 * surface gets no image.  A program that references the
 * surface in an environment without the image fails its
 * link, naming the missing image: a deployment unit that
 * cannot be formed is not silently half-formed.
 *
 * Architecture evidence: the service machine is implemented
 * on aarch64 in this build.  The x86_64 and riscv64 sections
 * carry the same declarations; their enable path reports
 * TINYCVIRT_SVC_E_UNSUPPORTED until their machines land.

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
#define TINYCVIRT_SVC_E_UNSUPPORTED (-202) /* the service
    * machine is not implemented for this architecture in
    * this build */
#define TINYCVIRT_SVC_E_NODEV       (-203) /* a device the
    * service requires (an assigned disk or NIC) is absent */


struct tinycvirt_svc_options {
    int enable;             /* the switch: 0 leaves the
                             * service CLOSED */
    const void *image;      /* image in memory; NULL = the
                             * boot handoff's image */
    unsigned long image_size;   /* bytes at image; with
                                 * image == NULL, 0 */
    /* The service VM's network identity, in network byte

     * order; a zero field takes the default beside it. */
    uint32_t ip;            /* default 10.0.2.15 */
    uint32_t netmask;       /* default 255.255.255.0 */
    uint32_t gateway;       /* default 10.0.2.2 */
    uint32_t dns_ip;        /* default 10.0.2.3 */
    uint16_t dns_port;      /* host order; default 53 */
};

/* Arm the service and drive it to READY (or to the named
 * failure).  With opts == NULL the defaults apply: enabled,
 * the handoff's image, the default network identity.
 * Calling enable on a READY service is a no-op success.
 * The file operations bind themselves (ops + gate) at first
 * use; a program that wants the service up before its first
 * file call enables it here explicitly. */
int tinycvirt_svc_enable(const struct tinycvirt_svc_options *opts);

/* Close the service: the VM is stopped, the state reads
 * CLOSED, and the file surface fails by the gate until the
 * service is enabled again. */
int tinycvirt_svc_disable(void);

/* The state query: reads the framework's state machine.
 * While the state is STARTING or RESTARTING the call also
 * runs the service machine briefly, so polling the query is
 * how a program waits for a restart to complete; the query
 * itself never touches the service's devices and answers in
 * every state, including CLOSED. */
tinycplat_stdio_svc_state_t tinycvirt_svc_state(void);

/* Capability bits (TINYCSVC_CAP_*) the running service
 * reported at its last handshake; 0 while not READY. */
uint32_t tinycvirt_svc_capabilities(void);

/* Framework counters, for supervision and tests: exits the
 * internal handler has serviced, channel requests submitted,
 * service restarts completed, doorbell interrupts injected. */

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
