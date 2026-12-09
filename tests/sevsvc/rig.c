/* rig.c - the sevsvc acceptance rig: test doubles for the
 * two things the flat side of the SEV assistant face talks
 * to, in one flat payload.
 *
 *   - The service machine (tinycvirt_svc_machine_*): the real
 *     x86_64 service machine is named not-implemented in this
 *     tree, so the rig supplies the contract's other side - a
 *     static channel window and a dispatcher that runs when
 *     the client pumps.  The dispatcher answers the handshake
 *     intents itself and hands the SEV intents to the real
 *     sevcd core (service-image/src/sevcd-core.c, linked in),
 *     bound to memory: images are buffers the payload
 *     registered by name, the data area is the window's.
 *     This is the svcd + sevcd pair with the guest, the rings'
 *     transport and the relay socket replaced by direct
 *     calls; the protocol, the core and the client are the
 *     shipped ones.
 *
 *   - The PSP transport: a recording mock in the shape of
 *     round 159's.  It logs every command id, the launch
 *     policy, and each LAUNCH_UPDATE's gpa, page type and a
 *     checksum of the staged page, and it answers
 *     GUEST_STATUS with a fixed pattern.  It can be armed to
 *     refuse one named command with a named firmware status.
 */
#include "rig.h"
#include "tinycsvc-proto.h"
#include "tinycvirt-svc-int.h"
#include "tinycvirt-sev.h"
#include "sevcd-core.h"

extern void *memcpy(void *dst, const void *src, unsigned long n);
extern void *memset(void *dst, int c, unsigned long n);

/* ---------------------------------------------------------- */
/* The channel window and the dispatcher                       */
/* ---------------------------------------------------------- */

/* The window sits at a fixed address outside the payload
 * image, the way the real service machine places it at an
 * address of its own choosing (the aarch64 machine maps it
 * at IPA 0x0B000000): the machine provides the window, it is
 * not part of the program.  0x400000 is inside the boot
 * stub's 8 MiB identity map and clear of the payload image
 * and the stub's stack below 0x200000. */
#define RIG_WINDOW_ADDR 0x400000u
static volatile uint8_t *sevsvc_win =
    (volatile uint8_t *)(unsigned long)RIG_WINDOW_ADDR;

static volatile struct tinycsvc_hdr *rig_hdr(void)
{
    return (volatile struct tinycsvc_hdr *)sevsvc_win;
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

unsigned sevsvc_rig_opens;
unsigned sevsvc_rig_closes;

void sevsvc_rig_add_image(const char *name, const uint8_t *base,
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
            sevsvc_rig_opens++;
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
    sevsvc_rig_closes++;
}

static void rig_barrier(void *ctx)
{
    (void)ctx;
    __asm__ volatile("" ::: "memory");
}

static struct sevcd_ops rig_ops = {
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
    case TINYCSVC_OP_SEV_CREATE:
    case TINYCSVC_OP_SEV_FETCH:
    case TINYCSVC_OP_SEV_CLOSE:
        sevcd_handle(&rig_ops, d);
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
        sevsvc_win[i] = 0;
    rig_ops.data = (uint8_t *)(unsigned long)
        (RIG_WINDOW_ADDR + TINYCSVC_DATA_OFF);
    h->magic = TINYCSVC_MAGIC;
    h->version = TINYCSVC_PROTO_VER;
    h->session = 0x5eed161ull;
    h->data_off = TINYCSVC_DATA_OFF;
    h->data_size = TINYCSVC_DATA_SIZE;
    h->daemon_boots = 1;

    memset(&hello, 0, sizeof hello);
    hello.op = TINYCSVC_OP_HELLO;
    hello.handle = h->session;
    hello.aux = TINYCSVC_CAP_FS_FAT | TINYCSVC_CAP_FS_EXT4
              | TINYCSVC_CAP_FS_NTFS | TINYCSVC_CAP_NET;
    rig_post((volatile struct tinycsvc_desc *)
                 (sevsvc_win + TINYCSVC_CMP_OFF),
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
                  (sevsvc_win + TINYCSVC_REQ_OFF))
                [h->req_tail % TINYCSVC_RING_SLOTS];
        uint8_t *dst = (uint8_t *)&d;
        unsigned i;
        for (i = 0; i < sizeof d; i++)
            dst[i] = src[i];
        h->req_tail = h->req_tail + 1;
        rig_dispatch(&d);
        rig_post((volatile struct tinycsvc_desc *)
                     (sevsvc_win + TINYCSVC_CMP_OFF),
                 (uint32_t *)&h->cmp_head, &d);
    }
    return 0;
}

void tinycvirt_svc_machine_doorbell(void)
{
}

volatile uint8_t *tinycvirt_svc_machine_window(void)
{
    return sevsvc_win;
}

void tinycvirt_svc_machine_stats(uint64_t *exits,
                                 uint64_t *doorbells)
{
    if (exits) *exits = 0;
    if (doorbells) *doorbells = 0;
}

/* ---------------------------------------------------------- */
/* The recording mock PSP transport                            */
/* ---------------------------------------------------------- */

uint32_t sevsvc_mock_cmds[SEVSVC_MOCK_MAX_CMDS];
unsigned sevsvc_mock_ncmds;
uint64_t sevsvc_mock_start_policy;
uint64_t sevsvc_mock_upd_gpa[SEVSVC_MOCK_MAX_UPD];
uint32_t sevsvc_mock_upd_type[SEVSVC_MOCK_MAX_UPD];
uint64_t sevsvc_mock_upd_sum[SEVSVC_MOCK_MAX_UPD];
unsigned sevsvc_mock_nupd;

static uint32_t mock_fail_cmd;
static uint32_t mock_fail_fw;

void sevsvc_mock_reset(void)
{
    sevsvc_mock_ncmds = 0;
    sevsvc_mock_nupd = 0;
    sevsvc_mock_start_policy = 0;
    mock_fail_cmd = 0;
    mock_fail_fw = 0;
}

void sevsvc_mock_fail_on(uint32_t cmd, uint32_t fw)
{
    mock_fail_cmd = cmd;
    mock_fail_fw = fw;
}

static uint64_t mock_checksum(const uint8_t *p)
{
    uint64_t h = 1469598103934665603ull;
    unsigned i;
    for (i = 0; i < 4096; i++) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

static int sevsvc_mock_psp(void *ctx, uint32_t cmd,
                           uint64_t buf_pa, uint32_t *fw_error)
{
    uint8_t *buf = (uint8_t *)(unsigned long)buf_pa;
    (void)ctx;

    if (sevsvc_mock_ncmds < SEVSVC_MOCK_MAX_CMDS)
        sevsvc_mock_cmds[sevsvc_mock_ncmds] = cmd;
    sevsvc_mock_ncmds++;
    *fw_error = 0;

    switch (cmd) {
    case TINYCVIRT_PSP_CMD_SNP_LAUNCH_START: {
        const struct tinycvirt_psp_snp_launch_start *ls =
            (const struct tinycvirt_psp_snp_launch_start *)buf;
        sevsvc_mock_start_policy = ls->policy;
        break;
    }
    case TINYCVIRT_PSP_CMD_SNP_LAUNCH_UPDATE: {
        const struct tinycvirt_psp_snp_launch_update *u =
            (const struct tinycvirt_psp_snp_launch_update *)buf;
        if (sevsvc_mock_nupd < SEVSVC_MOCK_MAX_UPD) {
            sevsvc_mock_upd_gpa[sevsvc_mock_nupd] = u->gpa;
            sevsvc_mock_upd_type[sevsvc_mock_nupd] = u->page_type;
            sevsvc_mock_upd_sum[sevsvc_mock_nupd] =
                mock_checksum((const uint8_t *)
                              (unsigned long)u->contents_pa);
        }
        sevsvc_mock_nupd++;
        break;
    }
    case TINYCVIRT_PSP_CMD_SNP_GUEST_STATUS: {
        unsigned i;
        uint64_t pol = SEVSVC_MOCK_GS_POLICY;
        memcpy(buf + 0, &pol, 8);
        for (i = 0; i < 48; i++)
            buf[8 + i] = (uint8_t)(0xA0 + i);
        for (i = 0; i < 32; i++)
            buf[56 + i] = (uint8_t)(0x50 + i);
        break;
    }
    default:
        break;
    }
    if (cmd == mock_fail_cmd) {
        *fw_error = mock_fail_fw;
        mock_fail_cmd = 0;
    }
    return 0;
}

/* the payload registers the mock through this, so the
 * registration call itself stays in the SEV face */
void sevsvc_rig_install_mock(void)
{
    tinycvirt_amd_psp_register(sevsvc_mock_psp, 0);
}

void sevsvc_rig_remove_mock(void)
{
    tinycvirt_amd_psp_register(0, 0);
}
