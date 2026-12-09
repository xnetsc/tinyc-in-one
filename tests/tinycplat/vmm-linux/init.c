/* The round-153 guest's /init: a static, libc-free program on
 * raw arm64 syscalls.  It proves the guest reached userspace
 * and that the virtual console carries a command round trip:
 *
 *   boot        -> prints "VMM-GUEST-INIT" and the uname line
 *   UNAME       -> "UNAME <sysname> <release> <machine>"
 *   ECHO <txt>  -> "<txt>"
 *   OFF         -> prints "VMM-GUEST-OFF" and powers off
 *                  (the kernel turns it into a PSCI SYSTEM_OFF)
 *
 * Input arrives on fd 0 (the console the kernel opened for
 * init); replies go to fd 1.
 */

typedef unsigned long u64;

/* the compiler may turn loops into calls to these even in a
 * freestanding build; they are part of the program */
void *memset(void *dst, int c, unsigned long n)
{
    unsigned char *d = dst;
    while (n--)
        *d++ = (unsigned char)c;
    return dst;
}

void *memcpy(void *dst, const void *src, unsigned long n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    while (n--)
        *d++ = *s++;
    return dst;
}

static long sys_call(long n, long a, long b, long c, long d)
{
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    __asm__ volatile("svc 0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3)
                     : "memory");
    return x0;
}

#define SYS_read      63
#define SYS_write     64
#define SYS_nanosleep 101
#define SYS_reboot    142
#define SYS_uname     160

static unsigned slen(const char *s)
{
    unsigned n = 0;
    while (s[n])
        n++;
    return n;
}

static void puts1(const char *s)
{
    sys_call(SYS_write, 1, (long)s, slen(s), 0);
}

static int seq(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static int starts(const char *s, const char *pfx)
{
    while (*pfx) {
        if (*s++ != *pfx++)
            return 0;
    }
    return 1;
}

struct utsname {
    char sysname[65];
    char nodename[65];
    char release[65];
    char version[65];
    char machine[65];
    char domainname[65];
};

static void print_uname(void)
{
    struct utsname u;
    long i;
    for (i = 0; i < (long)sizeof u; i++)
        ((char *)&u)[i] = 0;
    sys_call(SYS_uname, (long)&u, 0, 0, 0);
    puts1("UNAME ");
    puts1(u.sysname);
    puts1(" ");
    puts1(u.release);
    puts1(" ");
    puts1(u.machine);
    puts1("\n");
}

static void poweroff(void)
{
    puts1("VMM-GUEST-OFF\n");
    /* LINUX_REBOOT_MAGIC1 / MAGIC2 / CMD_POWER_OFF */
    sys_call(SYS_reboot, 0xfee1dead, 672274793, 0x4321fedc, 0);
    for (;;)
        sys_call(SYS_nanosleep, (long)&(struct { long s; long ns; }){1, 0},
                 0, 0, 0);
}

static char line[256];

void _start(void)
{
    unsigned n = 0;
    puts1("VMM-GUEST-INIT\n");
    print_uname();
    for (;;) {
        char ch;
        long r = sys_call(SYS_read, 0, (long)&ch, 1, 0);
        if (r <= 0) {
            struct { long s; long ns; } ts = {0, 1000000};
            sys_call(SYS_nanosleep, (long)&ts, 0, 0, 0);
            continue;
        }
        if (ch == '\r')
            continue;
        if (ch != '\n') {
            if (n < sizeof line - 1)
                line[n++] = ch;
            continue;
        }
        line[n] = 0;
        n = 0;
        if (seq(line, "UNAME"))
            print_uname();
        else if (starts(line, "ECHO "))
            puts1(line + 5), puts1("\n");
        else if (seq(line, "OFF"))
            poweroff();
        else if (line[0])
            puts1("VMM-GUEST-UNKNOWN\n");
    }
}
