/* coved-init.c - /init for the CoVE service image: bring
 * the console up and supervise the component.  The service
 * image's only job is the component, so init is a
 * supervisor and nothing else: start coved, and if it ever
 * exits, start it again (its HELLO on the fresh start is
 * how the flat side learns the component restarted - the
 * channel's session rules take it from there).  After five
 * restarts it gives up and powers the guest off rather than
 * spin.  Raw syscalls, no libc - the round-166 payload's
 * init is the shape (device nodes are static in the
 * initramfs, so there is nothing to mount or create here).
 */
#include <stdint.h>

#define SYS_write      64
#define SYS_exit_group 94
#define SYS_nanosleep  101
#define SYS_reboot     142
#define SYS_clone      220
#define SYS_execve     221
#define SYS_wait4      260

#define SIGCHLD        17

static long sc1(long n, long x)
{
    register long a7 __asm__("a7") = n;
    register long a0 __asm__("a0") = x;
    __asm__ volatile("ecall" : "=r"(a0) : "r"(a7), "r"(a0)
                     : "memory");
    return a0;
}

static long sc2(long n, long x, long y)
{
    register long a7 __asm__("a7") = n;
    register long a0 __asm__("a0") = x;
    register long a1 __asm__("a1") = y;
    __asm__ volatile("ecall" : "=r"(a0)
                     : "r"(a7), "r"(a0), "r"(a1) : "memory");
    return a0;
}

static long sc3(long n, long x, long y, long z)
{
    register long a7 __asm__("a7") = n;
    register long a0 __asm__("a0") = x;
    register long a1 __asm__("a1") = y;
    register long a2 __asm__("a2") = z;
    __asm__ volatile("ecall" : "=r"(a0)
                     : "r"(a7), "r"(a0), "r"(a1), "r"(a2)
                     : "memory");
    return a0;
}

static long sc4(long n, long x, long y, long z, long w)
{
    register long a7 __asm__("a7") = n;
    register long a0 __asm__("a0") = x;
    register long a1 __asm__("a1") = y;
    register long a2 __asm__("a2") = z;
    register long a3 __asm__("a3") = w;
    __asm__ volatile("ecall" : "=r"(a0)
                     : "r"(a7), "r"(a0), "r"(a1), "r"(a2),
                       "r"(a3) : "memory");
    return a0;
}

static unsigned xstrlen(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}

static void say(const char *s)
{
    sc3(SYS_write, 1, (long)s, xstrlen(s));
}

static void say_u32(uint32_t v)
{
    char buf[12];
    int i = 11;
    if (!v) {
        say("0");
        return;
    }
    buf[i] = 0;
    while (v) {
        buf[--i] = (char)('0' + (v % 10));
        v /= 10;
    }
    say(buf + i);
}

int main(void)
{
    uint32_t restarts = 0;

    say("COVESVC-INIT: service image up\n");
    for (;;) {
        long pid;
        int status = 0;

        say("COVESVC-INIT: starting coved\n");
        pid = sc2(SYS_clone, SIGCHLD, 0);   /* fork */
        if (pid == 0) {
            /* the argument vector is built on the stack,
             * not in static storage: measured on the
             * 6.6.58 service kernel with a diagnostic
             * init, execve of a static binary whose argv
             * sits in static storage fails -EFAULT while
             * the identical vector built on the stack
             * execs - so the supervisor hands the kernel
             * the vector from pages it wrote itself */
            const char *argv[2];
            const char *envp[1];
            argv[0] = "/coved";
            argv[1] = 0;
            envp[0] = 0;
            sc3(SYS_execve, (long)"/coved", (long)argv,
                (long)envp);
            say("COVESVC-INIT: exec /coved failed\n");
            sc1(SYS_exit_group, 127);
        }
        if (pid < 0) {
            say("COVESVC-INIT: fork failed\n");
            break;
        }
        sc4(SYS_wait4, pid, (long)&status, 0, 0);
        restarts++;
        say("COVESVC-INIT: coved exited, restarts=");
        say_u32(restarts);
        say("\n");
        if (restarts >= 5)
            break;
    }
    say("COVESVC-INIT: giving up, powering off\n");
    /* LINUX_REBOOT_CMD_POWER_OFF */
    sc4(SYS_reboot, 0xfee1deadL, 672274793L, 0x4321fedcL, 0);
    for (;;)
        sc2(SYS_nanosleep, 0, 0);
    return 0;
}

__asm__(
    ".option norvc\n"
    ".globl _start\n"
    "_start:\n"
    /* as in the component: the compiler may address
     * small data gp-relative and the kernel enters with
     * gp = 0, so set it to the linker's value first */
    "  .option push\n"
    "  .option norelax\n"
    "  la gp, __global_pointer$\n"
    "  .option pop\n"
    "  call main\n"
    "  li a7, 94\n"                   /* exit_group */
    "  ecall\n"
);

/* the compiler's runtime expectations, minimal */
void *memcpy(void *dst, const void *src, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = s[i];
    return dst;
}

void *memset(void *dst, int c, unsigned long n)
{
    uint8_t *d = (uint8_t *)dst;
    unsigned long i;
    for (i = 0; i < n; i++)
        d[i] = (uint8_t)c;
    return dst;
}
