/* rig.c - the ccasvc acceptance rig: a test double for the
 * one thing the flat side of the CCA assistant face talks
 * to that this environment does not provide - the service
 * machine (tinycvirt_svc_machine_*).
 *
 * The real aarch64 service machine is the service
 * framework's (it builds the service VM and maps the
 * channel window into it); the rig supplies the contract's
 * other side - a static channel window in open DRAM and a
 * dispatcher that runs when the client pumps.  The
 * dispatcher answers the handshake intents itself and
 * hands the CCA intents to the real ccacd core
 * (service-image/src/ccacd-core.c, linked in), bound to
 * memory: images are buffers the payload registered by
 * name, the data area is the window's.  This is the svcd +
 * ccacd pair with the guest, the rings' transport and the
 * relay socket replaced by direct calls; the protocol, the
 * core and the client are the shipped ones.  The realm
 * manager side is not doubled at all: the payload runs
 * under the real TF-A / TF-RMM chain and every RMI call the
 * face issues reaches the real manager.
 */
#include "rig.h"
#include "tinycsvc-proto.h"
#include "tinycvirt-svc-int.h"
#include "ccacd-core.h"

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);

/* ---------------------------------------------------------- */
/* The channel window and the dispatcher                       */
/* ---------------------------------------------------------- */

/* The window sits at a fixed address in open DRAM, the way
 * the real service machine places it at an address of its
 * own choosing: the machine provides the window, it is not
 * part of the program.  0x80000000 is clear of the payload
 * image (0x60000000), its stack above it, and the direct
 * leg's pool and image staging (0x82000000 / 0x83000000). */
#define RIG_WINDOW_ADDR 0x80000000u
static volatile uint8_t *ccasvc_win =
    (volatile uint8_t *)(unsigned long)RIG_WINDOW_ADDR;

static volatile struct tinycsvc_hdr *rig_hdr(void)
{
    return (volatile struct tinycsvc_hdr *)ccasvc_win;
}

static void rig_post(volatile struct tinycsvc_desc *ring,
                     uint32_t *head, const struct tinycsvc_desc *d)
{
    volatile uint8_t *dst =
        (volatile uint8_t *)&ring[*head % TINYCSVC_RING_SLOTS];
    const uint8_t *src = (const uint8_t *)d;
    unsigned i;
    for (i = 0; i < sizeof(*d); i++)
        dst[i] = src[i];
    __asm__ volatile("" ::: "memory");
    *head = *head + 1;
}

/* images the payload registered */
#define RIG_MAX_IMAGES 4
static struct {
    char name[80];
    const uint8_t *base;
    uint64_t size;
} rig_images[RIG_MAX_IMAGES];
static unsigned rig_nimages;

unsigned ccasvc_rig_opens;
unsigned ccasvc_rig_closes;

void ccasvc_rig_add_image(const char *name, const uint8_t *base,
                          uint64_t size)
{
    unsigned i;
    if (rig_nimages >= RIG_MAX_IMAGES)
        return;
    for (i = 0; name[i] && i < 79; i++)
        rig_images[rig_nimages].name[i] = name[i];
    rig_images[rig_nimages].name[i] = 0;
    rig_images[rig_nimages].base = base;
    rig_images[rig_nimages].size = size;
    rig_nimages++;
}

static int rig_open_image(void *ctx, const char *path,
                          const uint8_t **base_out,
                          uint64_t *size_out)
{
    unsigned i;
    (void)ctx;
    for (i = 0; i < rig_nimages; i++) {
        const char *a = rig_images[i].name;
        const char *b = path;
        unsigned j = 0;
        while (a[j] && a[j] == b[j])
            j++;
        if (a[j] == b[j]) {
            *base_out = rig_images[i].base;
            *size_out = rig_images[i].size;
            ccasvc_rig_opens++;
            return 0;
        }
    }
    return -2;  /* ENOENT: the opener's own answer, as the
                   daemon's open would produce */
}

static void rig_close_image(void *ctx, const uint8_t *base,
                            uint64_t size)
{
    (void)ctx; (void)base; (void)size;
    ccasvc_rig_closes++;
}

static void rig_barrier(void *ctx)
{
    (void)ctx;
    __asm__ volatile("" ::: "memory");
}

static struct ccacd_ops rig_ops = {
    0, rig_open_image, rig_close_image, 0, rig_barrier
};

static void rig_dispatch(struct tinycsvc_desc *d)
{
    uint64_t token = d->token;

    switch (d->op) {
    case TINYCSVC_OP_PING:
        d->status = 0;
        break;
    case TINYCSVC_OP_CONFIG:
        d->status = 0;
        d->aux = TINYCSVC_CAP_FS_FAT | TINYCSVC_CAP_FS_EXT4
               | TINYCSVC_CAP_FS_NTFS | TINYCSVC_CAP_NET;
        break;
    case TINYCSVC_OP_CCA_CREATE:
    case TINYCSVC_OP_CCA_FETCH:
    case TINYCSVC_OP_CCA_CLOSE:
        ccacd_handle(&rig_ops, d);
        break;
    default:
        d->status = -22;  /* EINVAL */
        break;
    }
    d->token = token;
}

/* ---------------------------------------------------------- */
/* The service machine contract, doubled                       */
/* ---------------------------------------------------------- */

int tinycvirt_svc_machine_start(const void *image,
                                unsigned long image_size)
{
    volatile struct tinycsvc_hdr *h = rig_hdr();
    struct tinycsvc_desc hello;
    unsigned i;
    (void)image; (void)image_size;

    /* the header and the two rings are the parts the protocol
     * reads state from; the data area is written before it is
     * read on every crossing */
    for (i = 0; i < TINYCSVC_DATA_OFF; i++)
        ccasvc_win[i] = 0;
    rig_ops.data = (uint8_t *)(unsigned long)
        (RIG_WINDOW_ADDR + TINYCSVC_DATA_OFF);
    h->magic = TINYCSVC_MAGIC;
    h->version = TINYCSVC_PROTO_VER;
    h->session = 0x5eed174ull;
    h->data_off = TINYCSVC_DATA_OFF;
    h->data_size = TINYCSVC_DATA_SIZE;
    h->daemon_boots = 1;

    memset(&hello, 0, sizeof hello);
    hello.op = TINYCSVC_OP_HELLO;
    hello.handle = h->session;
    hello.aux = TINYCSVC_CAP_FS_FAT | TINYCSVC_CAP_FS_EXT4
              | TINYCSVC_CAP_FS_NTFS | TINYCSVC_CAP_NET;
    rig_post((volatile struct tinycsvc_desc *)
                 (ccasvc_win + TINYCSVC_CMP_OFF),
             (uint32_t *)&h->cmp_head, &hello);
    return 0;
}

void tinycvirt_svc_machine_stop(void)
{
}

int tinycvirt_svc_machine_alive(void)
{
    return 1;
}

int tinycvirt_svc_machine_pump(unsigned long budget_exits)
{
    volatile struct tinycsvc_hdr *h = rig_hdr();
    (void)budget_exits;
    while (h->req_tail != h->req_head) {
        struct tinycsvc_desc d;
        volatile uint8_t *src = (volatile uint8_t *)
            &((volatile struct tinycsvc_desc *)
                  (ccasvc_win + TINYCSVC_REQ_OFF))
                [h->req_tail % TINYCSVC_RING_SLOTS];
        uint8_t *dst = (uint8_t *)&d;
        unsigned i;
        for (i = 0; i < sizeof d; i++)
            dst[i] = src[i];
        h->req_tail = h->req_tail + 1;
        rig_dispatch(&d);
        rig_post((volatile struct tinycsvc_desc *)
                     (ccasvc_win + TINYCSVC_CMP_OFF),
                 (uint32_t *)&h->cmp_head, &d);
    }
    return 0;
}

void tinycvirt_svc_machine_doorbell(void)
{
}

volatile uint8_t *tinycvirt_svc_machine_window(void)
{
    return ccasvc_win;
}

void tinycvirt_svc_machine_stats(uint64_t *exits,
                                 uint64_t *doorbells)
{
    if (exits) *exits = 0;
    if (doorbells) *doorbells = 0;
}
