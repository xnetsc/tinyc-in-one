/* svcwork.c - the service image's resource worker, peer
 * seat only: the service side of the partition's resource
 * ledger (tinycsvc-peer.h).
 *
 * The peer image's init starts this program beside the
 * channel daemon.  It owns the service side of every
 * ledger handover:
 *
 *   - the heartbeat: while this program runs, the service
 *     Linux is alive, and the flat side reads exactly that
 *     off the ledger - no more, no less;
 *   - CPU migration: when the flat side asks, the worker
 *     onlines the migratable CPU for the service (and runs
 *     a counting loop on it, so the work the CPU does is a
 *     number in the ledger) or offlines it and frees it;
 *     the worker never takes a CPU - it answers requests
 *     and publishes outcomes;
 *   - the frame pool: when asked, the worker claims pool
 *     blocks as the service's arena, maps them through the
 *     channel device, and proves them with a pattern;
 *   - the service's own restart: when the flat side asks
 *     through the ledger's control word, the worker
 *     announces the restart in the state word and kexecs
 *     into the boot image the rootfs carries at /kernel +
 *     /initrd.img - since the two-stage boot, that pair is
 *     the first stage (its kernel and initramfs), so a
 *     restart passes the boot decision like any other
 *     service boot, and the first stage hands over to the
 *     full kernel from there.  Nothing on the flat side
 *     participates in the restart itself.
 *
 * Like the image's other programs it is raw syscalls, no
 * libc.  The partition constants arrive as -D defines from
 * the image build, from the same variables that generate
 * the device tree and the partition plan.
 */
#include "svc-sys.h"
#include "tinycsvc-proto.h"
#include "tinycsvc-peer.h"

#ifndef SVCWORK_MIG_CPU
#define SVCWORK_MIG_CPU 3
#endif
/* the migratable CPU's number inside the service kernel's
 * own numbering (the sysfs cpu<N> name and the affinity
 * mask bit). The ledger index above and this number are
 * the same value only where the kernel numbers its CPUs
 * exactly like the ledger does; where the kernel compacts
 * its numbering (riscv assigns logical ids to the enabled
 * harts only, so the migratable hart is the kernel's
 * cpu2 while its ledger index stays 3) the build passes
 * the kernel's number separately. On this seat the same
 * compaction applies: the service tree describes cpu@1..3
 * only (cpu@0 is the flat side's), the kernel numbers
 * them 0..2 - measured in-seat: "CPU1: Booted secondary
 * processor 0x0000000002" - so the migratable CPU (ledger
 * index 3, MPIDR 3) is the kernel's cpu2 and the peer
 * build passes 2. */
#ifndef SVCWORK_MIG_OS_CPU
#define SVCWORK_MIG_OS_CPU SVCWORK_MIG_CPU
#endif
#ifndef SVCWORK_KERNEL_PA
#define SVCWORK_KERNEL_PA 0x40080000ul
#endif
#ifndef SVCWORK_BOOTARGS
#define SVCWORK_BOOTARGS "console=hvc0 maxcpus=2 nohz=off"
#endif
#ifndef SVCWORK_BLOCK_SIZE
#define SVCWORK_BLOCK_SIZE 0x200000ul
#endif

#if defined(__x86_64__)
#define SYS_sched_setaffinity 203
#define SYS_reboot            169
#define SYS_syslog            103
#define SYS_kexec_file_load   320
#else
#define SYS_sched_setaffinity 122
#define SYS_reboot            142
#define SYS_kexec_load        401
#define SYS_syslog            116
#define SYS_kexec_file_load   294   /* asm-generic numbering
                                     * on this kernel (6.6.58
                                     * include/uapi/asm-generic/
                                     * unistd.h) */
#endif

#define SIGKILL 9
#define LINUX_REBOOT_MAGIC1   0xfee1dead
#define LINUX_REBOOT_MAGIC2   672274793
#define LINUX_REBOOT_CMD_KEXEC 0x45584543u

#define PAGE 4096ul

static void note(const char *s)
{
    svc_puts(1, s);
}

static void sleep_ms(long ms)
{
    struct svc_timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000;
    sc2(SYS_nanosleep, &ts, 0);
}

/* "[svcwork] <prefix><value>\n" - the verdicts the resource
 * sender reports are numbers, and this worker has no
 * printf */
static void note_num(const char *prefix, long v)
{
    char buf[96];
    unsigned n = 0;
    const char *p;
    char dig[20];
    unsigned d = 0;
    unsigned long u;

    for (p = prefix; *p && n < 70; p++)
        buf[n++] = *p;
    if (v < 0) {
        buf[n++] = '-';
        u = (unsigned long)(-(v + 1)) + 1;
    } else
        u = (unsigned long)v;
    do {
        dig[d++] = (char)('0' + (u % 10));
        u /= 10;
    } while (u);
    while (d)
        buf[n++] = dig[--d];
    buf[n++] = '\n';
    buf[n] = 0;
    note(buf);
}

/* the ledger lock: the architecture's exclusive atomics,
 * the same protocol the flat side's assembly speaks */
static void led_lock(volatile struct tinycsvc_ledger *l)
{
    while (__atomic_exchange_n((uint32_t *)&l->lock, 1,
                                __ATOMIC_ACQ_REL))
        ;
}
static void led_unlock(volatile struct tinycsvc_ledger *l)
{
    __atomic_store_n((uint32_t *)&l->lock, 0,
                     __ATOMIC_RELEASE);
}

/* ------------------------------------------------------------------ */
/* sysfs CPU hotplug                                                  */
/* ------------------------------------------------------------------ */

static int cpu_online_path(char *buf, unsigned idx)
{
    static const char pre[] = "/sys/devices/system/cpu/cpu";
    static const char post[] = "/online";
    unsigned i = 0, j;

    for (j = 0; pre[j]; j++)
        buf[i++] = pre[j];
    buf[i++] = (char)('0' + idx);
    for (j = 0; post[j]; j++)
        buf[i++] = post[j];
    buf[i] = 0;
    return (int)i;
}

static long cpu_set_online(unsigned idx, int on)
{
    char path[64];
    long fd, rc;

    cpu_online_path(path, idx);
    fd = sc3(SYS_openat, AT_FDCWD, path, O_WRONLY);
    if (fd < 0)
        return fd;
    rc = sc3(SYS_write, fd, on ? "1" : "0", 1);
    sc1(SYS_close, fd);
    return rc;
}



/* ------------------------------------------------------------------ */
/* the counting child on the migratable CPU                           */
/* ------------------------------------------------------------------ */

static long counter_pid = -1;

static void counter_child(volatile struct tinycsvc_ledger *l,
                          unsigned idx)
{
    unsigned long mask = 1ul << SVCWORK_MIG_OS_CPU;

    sc3(SYS_sched_setaffinity, 0, sizeof(mask), &mask);
    l->cpu_started[idx] = 1;
    for (;;)
        l->svc_work[idx]++;
}

static void counter_start(volatile struct tinycsvc_ledger *l,
                          unsigned idx)
{
    long pid = sc1(SYS_clone, 17 /* SIGCHLD */);

    if (pid == 0) {
        counter_child(l, idx);
        sc1(SYS_exit_group, 0);
    }
    if (pid > 0)
        counter_pid = pid;
}

static void counter_stop(volatile struct tinycsvc_ledger *l,
                         unsigned idx)
{
    int status = 0;

    if (counter_pid > 0) {
        sc2(SYS_kill, counter_pid, SIGKILL);
        sc4(SYS_wait4, counter_pid, &status, 0, 0);
        counter_pid = -1;
    }
    l->cpu_started[idx] = 0;
}

/* ------------------------------------------------------------------ */
/* the arena (frame-pool claims held by the service)                  */
/* ------------------------------------------------------------------ */

static int arena_blocks[TINYCSVC_LEDGER_MAX_BLOCKS];
static unsigned arena_n;
static uint8_t *arena_map[TINYCSVC_LEDGER_MAX_BLOCKS];

static unsigned arena_pat(unsigned blk, unsigned long page)
{
    return (blk * 7 + page * 3 + 1) & 0xFF;
}

static int arena_claim(volatile struct tinycsvc_ledger *l,
                       long chan_fd, unsigned n)
{
    unsigned i, got = 0;

    if (arena_n)
        return TINYCSVC_PEER_E_STATE;
    led_lock(l);
    for (i = 0; i < TINYCSVC_LEDGER_MAX_BLOCKS && got < n; i++)
        if (l->pool_owner[i] == TINYCSVC_PEER_OWNER_FREE)
            got++;
    if (got < n) {
        led_unlock(l);
        return TINYCSVC_PEER_E_NOMEM;
    }
    got = 0;
    for (i = 0; i < TINYCSVC_LEDGER_MAX_BLOCKS && got < n; i++) {
        if (l->pool_owner[i] == TINYCSVC_PEER_OWNER_FREE) {
            l->pool_owner[i] = TINYCSVC_PEER_OWNER_SVC;
            arena_blocks[got++] = (int)i;
        }
    }
    l->pool_held_svc += n;
    led_unlock(l);
    arena_n = n;

    for (i = 0; i < n; i++) {
        unsigned blk = (unsigned)arena_blocks[i];
        long base = (long)(TINYCSVC_PEER_MMAP_ARENA_PGOFF
                           + blk * TINYCSVC_PEER_MMAP_BLOCK_PAGES)
                    * (long)PAGE;
        long m = sc6(SYS_mmap, 0, SVCWORK_BLOCK_SIZE, 3 /* RW */,
                     1 /* MAP_SHARED */, chan_fd, base);
        unsigned long p;

        if (m < 0) {
            note("[svcwork] arena mmap failed\n");
            return SVC_EIO;
        }
        arena_map[i] = (uint8_t *)m;
        for (p = 0; p < SVCWORK_BLOCK_SIZE / PAGE; p++)
            svc_memset(arena_map[i] + p * PAGE,
                       (int)arena_pat(blk, p), PAGE);
    }
    svc_barrier();
    l->svc_arena_first = (uint32_t)arena_blocks[0];
    l->svc_arena_bytes = (uint64_t)n * SVCWORK_BLOCK_SIZE;
    note("[svcwork] arena claimed and patterned\n");
    return 0;
}

static int arena_release(volatile struct tinycsvc_ledger *l)
{
    unsigned i;
    int bad = 0;

    if (!arena_n)
        return TINYCSVC_PEER_E_STATE;
    for (i = 0; i < arena_n; i++) {
        unsigned blk = (unsigned)arena_blocks[i];
        unsigned long p;

        for (p = 0; p < SVCWORK_BLOCK_SIZE / PAGE; p++) {
            uint8_t *pg = arena_map[i] + p * PAGE;
            if (pg[0] != (uint8_t)arena_pat(blk, p)
                || pg[PAGE - 1] != (uint8_t)arena_pat(blk, p))
                bad = 1;
        }
        sc2(SYS_munmap, arena_map[i], SVCWORK_BLOCK_SIZE);
        arena_map[i] = 0;
    }
    if (bad) {
        note("[svcwork] arena pattern MISMATCH on release\n");
        return SVC_EIO;
    }
    led_lock(l);
    for (i = 0; i < arena_n; i++)
        l->pool_owner[arena_blocks[i]] =
            TINYCSVC_PEER_OWNER_FREE;
    l->pool_held_svc -= arena_n;
    l->svc_arena_bytes = 0;
    led_unlock(l);
    arena_n = 0;
    note("[svcwork] arena verified and released\n");
    return 0;
}

/* ------------------------------------------------------------------ */
/* the service's own restart (kexec into a fresh copy)                */
/* ------------------------------------------------------------------ */

#ifndef SVCWORK_CMDLINE
#define SVCWORK_CMDLINE ""
#endif

/* The load goes through kexec_file_load, not the legacy
 * segment syscall: on arm64 the legacy path never records
 * a device tree address for the new kernel (struct
 * kimage's arch.dtb_mem is written only by the file-based
 * loader, machine_kexec_file.c), so a kernel entered
 * through it starts with x0 = 0 and dies in
 * setup_machine_fdt on the invalid blob - measured
 * in-seat, the boot CPU parked in that check's hang loop
 * with the message in its registers.  The file form has
 * the kernel place the Image and the initrd itself and
 * build the new kernel's FDT from the live one (current
 * boot arguments kept, initrd span filled in), which is
 * also why no segment addresses are computed here any
 * more. */
static void do_kexec(void)
{
#if defined(__x86_64__)
    /* the file-based form: a bzImage is a boot-protocol
     * object, not a flat binary the segment form could
     * place, so the kernel's own bzImage loader builds the
     * new boot parameters - it inherits this kernel's view
     * of the partition (its e820 came from the stub), and
     * the command line is the one the image build compiled
     * in here, the same string the stub hands the first
     * boot.  No /svc.dtb exists on this seat: the third
     * component of the image is the boot data block, which
     * the new kernel does not need - its tables come from
     * the boot parameters the kexec loader builds. */
    long kfd, ifd, rc;
    unsigned long clen = 0;

    kfd = sc3(SYS_openat, AT_FDCWD, "/kernel", O_RDONLY);
    ifd = sc3(SYS_openat, AT_FDCWD, "/initrd.img", O_RDONLY);
    if (kfd < 0 || ifd < 0) {
        note("[svcwork] kexec: boot parts missing in image\n");
        return;
    }
    while (SVCWORK_CMDLINE[clen])
        clen++;
    rc = sc5(SYS_kexec_file_load, kfd, ifd,
             clen + 1, SVCWORK_CMDLINE, 0);
    sc1(SYS_close, kfd);
    sc1(SYS_close, ifd);
    if (rc < 0) {
        note("[svcwork] kexec_file_load failed\n");
        return;
    }
    note("[svcwork] kexec loaded, restarting the service "
         "kernel\n");
    /* Drop the console to emergency-only for the jump,
     * the same move the arm64 path below makes, and for
     * the same measured reason: kernel_restart_prepare
     * shuts the devices down before kernel_kexec's own
     * pr_notice ("Starting new kernel"), the PCI shutdown
     * clears bus mastering on the virtio console's device,
     * and that printk's flush then waits forever in
     * __send_to_port for the host to consume a buffer the
     * device can no longer DMA - the service never jumps.
     * Measured in-seat on this architecture: the reboot
     * thread parked in __send_to_port under put_chars /
     * hvc_console_print / console_unlock, called from
     * kernel_kexec's printk, interrupts off, while the
     * rest of the system ran on.  The message is notice
     * level; the fresh kernel starts again at its own
     * default console level. */
    sc3(SYS_syslog, 8 /* SYSLOG_ACTION_CONSOLE_LEVEL */,
        0, 1);
    sc4(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
        LINUX_REBOOT_CMD_KEXEC, 0);
    note("[svcwork] kexec reboot call failed\n");
#else
    long kfd, ifd, rc;

    kfd = sc3(SYS_openat, AT_FDCWD, "/kernel", O_RDONLY);
    ifd = sc3(SYS_openat, AT_FDCWD, "/initrd.img", O_RDONLY);
    if (kfd < 0 || ifd < 0) {
        note_num("[svcwork] kexec: kernel fd", kfd);
        note_num("[svcwork] kexec: initrd fd", ifd);
        if (kfd >= 0)
            sc1(SYS_close, kfd);
        if (ifd >= 0)
            sc1(SYS_close, ifd);
        return;
    }
    /* the boot arguments go in explicitly: with a NULL
     * command line the file loader DELETES bootargs from
     * the FDT it builds (of_kexec_alloc_and_setup_fdt),
     * and the fresh kernel then boots with no console at
     * all - measured in-seat: the restart completed, the
     * daemon served again, and not one line of the second
     * boot reached the service log.  The string is the
     * device tree's own, extracted by the build.  The
     * length includes the terminating NUL: the syscall
     * refuses a command line whose last byte is not NUL
     * with EINVAL (kimage_file_alloc_init), which is
     * what sizeof-1 answered on the first attempt. */
    rc = sc5(SYS_kexec_file_load, kfd, ifd,
             sizeof(SVCWORK_BOOTARGS), SVCWORK_BOOTARGS, 0);
    sc1(SYS_close, kfd);
    sc1(SYS_close, ifd);
    if (rc < 0) {
        note_num("[svcwork] kexec_file_load failed rc", rc);
        return;
    }
    note("[svcwork] kexec loaded, restarting the service "
         "kernel\n");
    /* Drop the console to emergency-only for the jump.
     * The reboot path shuts the devices down before it
     * jumps, and the PCI shutdown clears bus mastering on
     * the virtio console's device; this seat's only
     * console is that virtio console, so the path's own
     * remaining printks ("Starting new kernel", "Bye!")
     * would wait forever in the console's send path for
     * the host to consume a buffer the device can no
     * longer DMA - measured in-seat: the reboot thread
     * spun in __send_to_port and the service never
     * jumped, while the rest of the system ran on.  The
     * messages on that path are notice/info level; the
     * fresh kernel starts again at its own default
     * console level. */
    sc3(SYS_syslog, 8 /* SYSLOG_ACTION_CONSOLE_LEVEL */,
        0, 1);
    sc4(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
        LINUX_REBOOT_CMD_KEXEC, 0);
    note("[svcwork] kexec reboot call failed\n");
#endif
}

/* ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ */
/* resource requests to the flat side                                 */
/*                                                                    */
/* Ownership is not a wall: this worker's log belongs on the          */
/* operator console, which the flat side owns outright.  The          */
/* worker never touches the console; it queues a console-             */
/* write request in the ledger, rings the resource bell, and          */
/* reads the verdict out of the slot - a definite answer,             */
/* never a silent drop and never a hang.  The three sends             */
/* below are the acceptance sequence: one before the flat             */
/* side registers any callback (the framework's default               */
/* handler forwards it), then one per phase word the flat             */
/* side raises.                                                       */
/* ------------------------------------------------------------------ */

static int rsrc_stage;
static int rsrc_enabled;
static volatile struct tinycsvc_rsrc_slot *rsrc_pending;

static void rsrc_send(volatile struct tinycsvc_ledger *l,
                      long chan_fd, const char *text)
{
    volatile struct tinycsvc_rsrc_slot *s =
        &l->rsrcq[l->rsrc_head % TINYCSVC_RSRC_SLOTS];
    unsigned n = 0;

    while (text[n] && n < TINYCSVC_RSRC_TEXT - 1) {
        s->text[n] = text[n];
        n++;
    }
    s->text[n] = 0;
    s->len = n;
    s->op = TINYCSVC_RSRC_OP_CONSOLE_WRITE;
    s->seq = l->rsrc_head + 1;
    svc_barrier();
    s->status = TINYCSVC_RSRC_ST_PENDING;
    svc_barrier();
    l->rsrc_head++;
    rsrc_pending = s;
    sc3(SYS_ioctl, chan_fd, TINYCSVC_IOC_PEND_RSRC, 0);
}

static void rsrc_tick(volatile struct tinycsvc_ledger *l,
                      long chan_fd,
                      volatile struct tinycsvc_hdr *win)
{
    if (!rsrc_enabled)
        return;
    switch (rsrc_stage) {
    case 0:
        if (win && win->session != 0) {
            rsrc_send(l, chan_fd, "SVC-LOG-DEFAULT-MARKER\n");
            l->rsrc_svc_state = 1;
            rsrc_stage = 1;
        }
        break;
    case 1:
        if (rsrc_pending
            && rsrc_pending->status != TINYCSVC_RSRC_ST_PENDING) {
            l->rsrc_svc_last_status = rsrc_pending->status;
            l->rsrc_svc_state = 2;
            note_num("[svcwork] rsrc default: status=",
                     rsrc_pending->status);
            rsrc_stage = 2;
        }
        break;
    case 2:
        if (l->rsrc_phase >= 1) {
            rsrc_send(l, chan_fd, "SVC-LOG-CALLBACK-MARKER\n");
            l->rsrc_svc_state = 3;
            rsrc_stage = 3;
        }
        break;
    case 3:
        if (rsrc_pending
            && rsrc_pending->status != TINYCSVC_RSRC_ST_PENDING) {
            l->rsrc_svc_last_status = rsrc_pending->status;
            l->rsrc_svc_state = 4;
            note_num("[svcwork] rsrc callback: status=",
                     rsrc_pending->status);
            rsrc_stage = 4;
        }
        break;
    case 4:
        if (l->rsrc_phase >= 2) {
            rsrc_send(l, chan_fd, "SVC-LOG-REJECT-MARKER\n");
            l->rsrc_svc_state = 5;
            rsrc_stage = 5;
        }
        break;
    case 5:
        if (rsrc_pending
            && rsrc_pending->status != TINYCSVC_RSRC_ST_PENDING) {
            l->rsrc_svc_last_status = rsrc_pending->status;
            l->rsrc_svc_state = 6;
            note_num("[svcwork] rsrc reject: status=",
                     rsrc_pending->status);
            rsrc_stage = 6;
        }
        break;
    default:
        break;
    }
}

void _start(void)
{
    long chan_fd = -1;
    volatile struct tinycsvc_ledger *l;
    volatile struct tinycsvc_hdr *win =
        (volatile struct tinycsvc_hdr *)0;
    uint32_t cpu_seq_seen, mem_seq_seen;
    unsigned i;

    note("[svcwork] resource worker starting\n");

    sc5(SYS_mount, "sysfs", "/sys", "sysfs", 0, 0);

    for (i = 0; i < 200 && chan_fd < 0; i++) {
        chan_fd = sc3(SYS_openat, AT_FDCWD, "/dev/tinycsvc",
                      O_RDWR);
        if (chan_fd < 0)
            sleep_ms(100);
    }
    if (chan_fd < 0) {
        note("[svcwork] FATAL: no channel device\n");
        for (;;)
            sleep_ms(1000);
    }
    {
        long m = sc6(SYS_mmap, 0, PAGE, 3 /* RW */,
                     1 /* MAP_SHARED */, chan_fd,
                     (long)TINYCSVC_PEER_MMAP_LEDGER_PGOFF
                         * (long)PAGE);
        if (m < 0) {
            note("[svcwork] FATAL: ledger mmap failed\n");
            for (;;)
                sleep_ms(1000);
        }
        l = (volatile struct tinycsvc_ledger *)m;
    }
    {
        /* the channel window's first page, read-only in
         * practice: the resource sender waits for the
         * daemon's session before its first request */
        long m = sc6(SYS_mmap, 0, PAGE, 3 /* RW */,
                     1 /* MAP_SHARED */, chan_fd, 0);
        win = m < 0 ? (volatile struct tinycsvc_hdr *)0
                    : (volatile struct tinycsvc_hdr *)m;
    }

    led_lock(l);
    if (l->magic != TINYCSVC_LEDGER_MAGIC) {
        l->magic = TINYCSVC_LEDGER_MAGIC;
        l->version = TINYCSVC_LEDGER_VERSION;
    }
    /* a fresh boot of the service owns its partition's CPUs
     * (the migratable one starts offline, ours), and any
     * pool blocks a previous life of the service held are
     * free again - the flat side's claims are untouched */
    for (i = 0; i < TINYCSVC_LEDGER_MAX_CPUS; i++) {
        if (i >= 1 && i <= 3)
            l->cpu_owner[i] = TINYCSVC_PEER_OWNER_SVC;
        l->cpu_started[i] = 0;
        l->cpu_ack_seq[i] = l->cpu_cmd_seq[i];
    }
    for (i = 0; i < TINYCSVC_LEDGER_MAX_BLOCKS; i++)
        if (l->pool_owner[i] == TINYCSVC_PEER_OWNER_SVC)
            l->pool_owner[i] = TINYCSVC_PEER_OWNER_FREE;
    l->pool_held_svc = 0;
    l->svc_arena_bytes = 0;
    l->mem_ack_seq = l->mem_cmd_seq;
    l->rsrc_head = 0;
    l->rsrc_tail = 0;
    l->rsrc_svc_state = 0;
    l->rsrc_svc_last_status = 0;
    l->control &= ~TINYCSVC_PEER_CTL_REBOOT_REQ;
    l->svc_state = TINYCSVC_PEER_SVC_ALIVE;
    led_unlock(l);
    /* the acceptance sender runs in this worker's first
     * life only: the flat side raises the phase word to 3
     * when the sequence is over, and a restarted worker
     * (whose flat peer is long past it) stays quiet */
    rsrc_enabled = l->rsrc_phase < 3 ? 1 : 0;
    rsrc_stage = 0;
    rsrc_pending = (volatile struct tinycsvc_rsrc_slot *)0;
    cpu_seq_seen = l->cpu_cmd_seq[SVCWORK_MIG_CPU];
    mem_seq_seen = l->mem_cmd_seq;
    note("[svcwork] resource worker ready\n");

    for (;;) {
        l->svc_heartbeat++;

        if (l->cpu_cmd_seq[SVCWORK_MIG_CPU] != cpu_seq_seen) {
            uint32_t cmd = l->cpu_cmd[SVCWORK_MIG_CPU];

            cpu_seq_seen = l->cpu_cmd_seq[SVCWORK_MIG_CPU];
            if (cmd == TINYCSVC_PEER_CPU_CMD_ONLINE_SVC) {
                long rc = cpu_set_online(SVCWORK_MIG_OS_CPU, 1);
                if (rc >= 0) {
                    led_lock(l);
                    l->cpu_owner[SVCWORK_MIG_CPU] =
                        TINYCSVC_PEER_OWNER_SVC;
                    led_unlock(l);
                    counter_start(l, SVCWORK_MIG_CPU);
                    note("[svcwork] migratable CPU onlined "
                         "for the service\n");
                } else {
                    note("[svcwork] CPU online failed\n");
                }
            } else if (cmd
                       == TINYCSVC_PEER_CPU_CMD_OFFLINE) {
                counter_stop(l, SVCWORK_MIG_CPU);
                if (cpu_set_online(SVCWORK_MIG_OS_CPU, 0) >= 0) {
                    led_lock(l);
                    l->cpu_owner[SVCWORK_MIG_CPU] =
                        TINYCSVC_PEER_OWNER_FREE;
                    led_unlock(l);
                    note("[svcwork] migratable CPU offlined "
                         "and freed\n");
                } else {
                    note("[svcwork] CPU offline failed\n");
                }
            }
            l->cpu_ack_seq[SVCWORK_MIG_CPU] = cpu_seq_seen;
        }

        if (l->mem_cmd_seq != mem_seq_seen) {
            uint32_t cmd = l->mem_cmd;
            int32_t res;

            mem_seq_seen = l->mem_cmd_seq;
            if (cmd == TINYCSVC_PEER_MEM_CMD_CLAIM)
                res = arena_claim(l, chan_fd,
                                  l->mem_cmd_blocks);
            else if (cmd == TINYCSVC_PEER_MEM_CMD_RELEASE)
                res = arena_release(l);
            else
                res = 0;
            l->mem_result = res;
            l->mem_ack_seq = mem_seq_seen;
            sc3(SYS_ioctl, chan_fd, TINYCSVC_IOC_PEND_RSRC, 0);
        }

        if (l->control & TINYCSVC_PEER_CTL_REBOOT_REQ) {
            l->svc_state = TINYCSVC_PEER_SVC_REBOOTING;
            svc_barrier();
            note("[svcwork] restart requested: the service "
                 "restarts itself\n");
            /* the request is consumed now, before the
             * kexec: the ledger outlives this kernel, and
             * a snapshot restore returns a fresh worker to
             * the same ledger - a bit left set would be
             * acted on a second time by the restored
             * worker (measured: the restored service
             * restarted itself again).  A failed kexec
             * drops the request either way, as it did
             * when the bit was cleared on the way back. */
            led_lock(l);
            l->control &= ~TINYCSVC_PEER_CTL_REBOOT_REQ;
            led_unlock(l);
            sleep_ms(200);
            do_kexec();
            /* only reached when the restart could not be
             * performed: say so and carry on serving */
            l->svc_state = TINYCSVC_PEER_SVC_ALIVE;
            note("[svcwork] restart NOT performed, still "
                 "alive\n");
        }

        rsrc_tick(l, chan_fd, win);

        sleep_ms(20);
    }
}
