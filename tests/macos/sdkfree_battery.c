/* Functional battery for the bundled Darwin headers
 * (vendor-darwin/).  It is compiled twice by
 * run_macos_sdkfree.sh: once with clang and the platform SDK
 * headers (proves the battery itself is sound C), and once with
 * the packaged tinyc using only the bundled headers while the
 * SDK is hidden (proves the bundled set works end to end:
 * compile, link against the bundled .tbd stubs, run against the
 * system libSystem).
 *
 * Every section prints "ok <name>" or "FAIL <name>"; the program
 * exits with the number of failed sections and prints
 * "BATTERY OK" when all pass.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <fenv.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <signal.h>
#include <setjmp.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <stdatomic.h>
#include <pthread.h>
#include <poll.h>
#include <termios.h>
#include <glob.h>
#include <fnmatch.h>
#include <regex.h>
#include <semaphore.h>
#include <spawn.h>
#include <sys/wait.h>
#include <syslog.h>
#include <langinfo.h>
#include <iconv.h>
#include <search.h>
#include <fmtmsg.h>
#include <sys/statvfs.h>
#include <sys/times.h>
#include <sys/utsname.h>
#include <grp.h>
#include <pwd.h>

static int fails;

#define SECTION(name, cond) do { \
    if (cond) { printf("ok %s\n", name); } \
    else { printf("FAIL %s\n", name); fails++; } \
} while (0)

static int cmp_int(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

static _Atomic int shared_atomic;
static int shared_plain;
static pthread_mutex_t plain_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t once_ctrl = PTHREAD_ONCE_INIT;
static int once_ran;

static void run_once(void) { once_ran++; }

static void *worker(void *arg) {
    (void)arg;
    int i;
    pthread_once(&once_ctrl, run_once);
    for (i = 0; i < 25000; i++) {
        atomic_fetch_add(&shared_atomic, 1);
        pthread_mutex_lock(&plain_lock);
        shared_plain++;
        pthread_mutex_unlock(&plain_lock);
    }
    return NULL;
}

static volatile sig_atomic_t got_usr1;
static void on_usr1(int sig) { (void)sig; got_usr1 = 1; }

static jmp_buf jb;
static void jump_away(void) { longjmp(jb, 7); }

int main(void) {
    /* stdio */
    {
        char buf[64];
        int n = snprintf(buf, sizeof buf, "%d-%s", 42, "tinyc");
        FILE *f;
        char back[16] = {0};
        SECTION("stdio.snprintf", n == 8 && strcmp(buf, "42-tinyc") == 0);
        f = tmpfile();
        if (f) {
            fwrite("hello", 1, 5, f);
            rewind(f);
            SECTION("stdio.tmpfile", fread(back, 1, 5, f) == 5 &&
                    strcmp(back, "hello") == 0);
            fclose(f);
        } else SECTION("stdio.tmpfile", 0);
    }
    /* stdlib */
    {
        int v[5] = {5, 3, 4, 1, 2};
        char *end = NULL;
        long lv;
        char tmpl[] = "/tmp/tinyc-sdkfree-XXXXXX";
        int fd;
        qsort(v, 5, sizeof(int), cmp_int);
        lv = strtol("12345", &end, 10);
        fd = mkstemp(tmpl);
        SECTION("stdlib.qsort", v[0] == 1 && v[4] == 5);
        SECTION("stdlib.strtol", lv == 12345 && end && *end == '\0');
        SECTION("stdlib.getenv", getenv("PATH") != NULL);
        SECTION("stdlib.mkstemp", fd >= 0);
        if (fd >= 0) {
            struct stat st;
            write(fd, "abc", 3);
            SECTION("stat.file", fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
                    st.st_size == 3 && st.st_nlink >= 1 &&
                    stat(tmpl, &st) == 0 && st.st_size == 3);
            SECTION("stat.lstat", lstat(tmpl, &st) == 0 && S_ISREG(st.st_mode) &&
                    st.st_size == 3);
            SECTION("stat.fstatat", fstatat(AT_FDCWD, tmpl, &st, 0) == 0 &&
                    S_ISREG(st.st_mode) && st.st_size == 3);
            close(fd);
            unlink(tmpl);
        } else SECTION("stat.file", 0);
    }
    /* string */
    {
        char buf[32] = "abc";
        char *dup;
        strcat(buf, "def");
        dup = strdup(buf);
        SECTION("string.basics", strcmp(buf, "abcdef") == 0 &&
                strchr(buf, 'e') == buf + 4 &&
                strstr(buf, "cd") == buf + 2 && strlen(buf) == 6);
        SECTION("string.strdup", dup && strcmp(dup, "abcdef") == 0);
        free(dup);
        SECTION("string.strlcpy", strlcpy(buf, "xy", sizeof buf) == 2 &&
                strcmp(buf, "xy") == 0);
    }
    /* math */
    {
        double s = sin(0.0), c = cos(0.0), r = sqrt(144.0), p = pow(2.0, 10.0);
        double e = exp(1.0), l = log(e);
        volatile double zero = 0.0;
        SECTION("math.values", s == 0.0 && c == 1.0 && r == 12.0 &&
                p == 1024.0 && fabs(-3.5) == 3.5 &&
                floor(2.7) == 2.0 && ceil(2.1) == 3.0 &&
                fabs(l - 1.0) < 1e-9);
        SECTION("math.classify", isnan(zero / zero) && isinf(1.0 / zero) &&
                isfinite(1.5) && fpclassify(1.5) == FP_NORMAL);
    }
    /* fenv: the rounding mode is observable through rint on a
     * volatile operand (a plain constant could be folded at
     * the default rounding mode), and the exception flags
     * through raise/test. */
    {
        volatile double v = 1.5;
        int down_ok, up_ok, exc_ok;
        feclearexcept(FE_ALL_EXCEPT);
        feraiseexcept(FE_OVERFLOW);
        exc_ok = fetestexcept(FE_OVERFLOW) != 0;
        feclearexcept(FE_ALL_EXCEPT);
        fesetround(FE_DOWNWARD);
        down_ok = fegetround() == FE_DOWNWARD && rint(v) == 1.0;
        fesetround(FE_UPWARD);
        up_ok = fegetround() == FE_UPWARD && rint(v) == 2.0;
        fesetround(FE_TONEAREST);
        SECTION("fenv.round", down_ok && up_ok &&
                fegetround() == FE_TONEAREST && exc_ok);
    }
    /* pthread + stdatomic */
    {
        pthread_t th[4];
        int i, made = 0;
        for (i = 0; i < 4; i++)
            if (pthread_create(&th[i], NULL, worker, NULL) == 0) made++;
        for (i = 0; i < made; i++) pthread_join(th[i], NULL);
        SECTION("pthread.atomic", made == 4 &&
                atomic_load(&shared_atomic) == 100000 &&
                shared_plain == 100000 && once_ran == 1);
    }
    /* time */
    {
        time_t t0 = (time_t)0;
        struct tm tmv;
        struct timespec ts;
        SECTION("time.now", time(NULL) > 0);
        SECTION("time.gmtime", gmtime_r(&t0, &tmv) == &tmv &&
                tmv.tm_year == 70 && tmv.tm_mon == 0 && tmv.tm_mday == 1 &&
                tmv.tm_wday == 4);
        SECTION("time.clock", clock_gettime(CLOCK_MONOTONIC, &ts) == 0 &&
                ts.tv_sec >= 0 && ts.tv_nsec >= 0 && ts.tv_nsec < 1000000000L);
    }
    /* dirent */
    {
        const char *dir = "/tmp/tinyc-sdkfree-dir";
        char path[128];
        DIR *d;
        struct dirent *de;
        int found = 0, fd;
        mkdir(dir, 0755);
        snprintf(path, sizeof path, "%s/probe.txt", dir);
        fd = open(path, O_CREAT | O_WRONLY | O_TRUNC, 0644);
        if (fd >= 0) close(fd);
        d = opendir(dir);
        if (d) {
            while ((de = readdir(d)) != NULL)
                if (strcmp(de->d_name, "probe.txt") == 0) found = 1;
            closedir(d);
        }
        SECTION("dirent.scan", found);
        /* The same directory through the other $INODE64 entry
         * points: a wrong suffix on any of these is a missing
         * libSystem symbol, so the battery dies at the call -
         * that is the tripwire for the marking. */
        {
            int dfd = open(dir, O_RDONLY);
            DIR *fdd = dfd >= 0 ? fdopendir(dfd) : NULL;
            struct dirent entry, *result = NULL;
            int ffound = 0;
            if (fdd) {
                while (readdir_r(fdd, &entry, &result) == 0 && result != NULL)
                    if (strcmp(result->d_name, "probe.txt") == 0) ffound = 1;
                closedir(fdd);
            }
            SECTION("dirent.fdopendir", ffound);
        }
        /* No dirent.getdirentries section: the function is not
         * callable under 64-bit inodes -- the SDK redirects it to
         * _getdirentries_is_not_available_when_64_bit_inodes_are_in_effect,
         * and there is no $INODE64 variant either.  It is not tested
         * here, on either leg. */
        {
            struct dirent **list = NULL;
            int n = scandir(dir, &list, NULL, alphasort);
            int sfound = 0, i;
            for (i = 0; i < n; i++) {
                if (strcmp(list[i]->d_name, "probe.txt") == 0) sfound = 1;
                free(list[i]);
            }
            free(list);
            SECTION("dirent.scandir", n >= 3 && sfound);
        }
        unlink(path);
        rmdir(dir);
    }
    /* socket: a loopback stream pair, one exchange each way */
    {
        int ls = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in a;
        socklen_t alen = sizeof a;
        int ok = 0;
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = 0;
        if (ls >= 0 && bind(ls, (struct sockaddr *)&a, sizeof a) == 0 &&
            listen(ls, 4) == 0 &&
            getsockname(ls, (struct sockaddr *)&a, &alen) == 0) {
            int cs = socket(AF_INET, SOCK_STREAM, 0);
            if (cs >= 0 && connect(cs, (struct sockaddr *)&a, sizeof a) == 0) {
                int as = accept(ls, NULL, NULL);
                if (as >= 0) {
                    char buf[8] = {0};
                    ok = send(cs, "ping", 4, 0) == 4 &&
                         recv(as, buf, 4, MSG_WAITALL) == 4 &&
                         memcmp(buf, "ping", 4) == 0 &&
                         send(as, "pong", 4, 0) == 4 &&
                         recv(cs, buf, 4, MSG_WAITALL) == 4 &&
                         memcmp(buf, "pong", 4) == 0;
                    close(as);
                }
                close(cs);
            }
            close(ls);
        }
        SECTION("socket.loopback", ok);
    }
    /* netdb: numeric lookup, the localhost name, numeric reverse */
    {
        struct addrinfo hints, *res = NULL, *p;
        int ok_num = 0, ok_name = 0, ok_rev = 0;
        char host[NI_MAXHOST];
        memset(&hints, 0, sizeof hints);
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo("127.0.0.1", "80", &hints, &res) == 0 && res) {
            struct sockaddr_in *sin = (struct sockaddr_in *)res->ai_addr;
            ok_num = res->ai_family == AF_INET &&
                     sin->sin_addr.s_addr == htonl(INADDR_LOOPBACK) &&
                     sin->sin_port == htons(80);
            freeaddrinfo(res);
            res = NULL;
        }
        if (getaddrinfo("localhost", NULL, &hints, &res) == 0 && res) {
            for (p = res; p; p = p->ai_next) {
                struct sockaddr_in *sin = (struct sockaddr_in *)p->ai_addr;
                if (p->ai_family == AF_INET &&
                    sin->sin_addr.s_addr == htonl(INADDR_LOOPBACK))
                    ok_name = 1;
            }
            freeaddrinfo(res);
            res = NULL;
        }
        {
            struct sockaddr_in a;
            memset(&a, 0, sizeof a);
            a.sin_family = AF_INET;
            a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            a.sin_port = htons(80);
            ok_rev = getnameinfo((struct sockaddr *)&a, sizeof a,
                                 host, sizeof host, NULL, 0,
                                 NI_NUMERICHOST) == 0 &&
                     strcmp(host, "127.0.0.1") == 0;
        }
        SECTION("netdb.numeric", ok_num);
        SECTION("netdb.localhost", ok_name);
        SECTION("netdb.reverse", ok_rev);
    }
    /* mmap */
    {
        char *m = mmap(NULL, 4096, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANON, -1, 0);
        SECTION("mmap.anon", m != MAP_FAILED && (m[0] = 7, m[4095] = 9,
                m[0] + m[4095] == 16) && munmap(m, 4096) == 0);
    }
    /* signal + setjmp + errno */
    {
        int v;
        signal(SIGUSR1, on_usr1);
        raise(SIGUSR1);
        SECTION("signal.raise", got_usr1 == 1);
        v = setjmp(jb);
        if (v == 0) { jump_away(); SECTION("setjmp.longjmp", 0); }
        else SECTION("setjmp.longjmp", v == 7);
        errno = 0;
        SECTION("errno.value", open("/nonexistent-tinyc-probe", O_RDONLY) < 0 &&
                errno == ENOENT);
    }
    /* fnmatch + glob */
    {
        glob_t g;
        int ok = fnmatch("*.c", "main.c", 0) == 0 &&
                 fnmatch("*.c", "main.h", 0) == FNM_NOMATCH &&
                 fnmatch("a/*", "a/b/c", FNM_PATHNAME) == FNM_NOMATCH &&
                 fnmatch("a/*", "a/b/c", 0) == 0;
        SECTION("fnmatch.basic", ok);
        memset(&g, 0, sizeof g);
        ok = glob("/dev/null", 0, NULL, &g) == 0 && g.gl_pathc == 1 &&
             strcmp(g.gl_pathv[0], "/dev/null") == 0;
        globfree(&g);
        SECTION("glob.devnull", ok);
        memset(&g, 0, sizeof g);
        ok = glob("/tinyc-no-such-entry-*", 0, NULL, &g) == GLOB_NOMATCH;
        globfree(&g);
        SECTION("glob.nomatch", ok);
    }
    /* regex: compile, whole-match with offsets, a non-match */
    {
        regex_t re;
        regmatch_t m[1];
        int ok = regcomp(&re, "^tinyc[0-9]+$", REG_EXTENDED) == 0 &&
                 regexec(&re, "tinyc59", 1, m, 0) == 0 &&
                 m[0].rm_so == 0 && m[0].rm_eo == 7 &&
                 regexec(&re, "tinyc", 0, NULL, 0) == REG_NOMATCH;
        regfree(&re);
        SECTION("regex.basic", ok);
    }
    /* poll over a pipe */
    {
        int fds[2];
        struct pollfd pfd;
        int ok = 0;
        if (pipe(fds) == 0) {
            memset(&pfd, 0, sizeof pfd);
            pfd.fd = fds[1];
            pfd.events = POLLOUT;
            ok = poll(&pfd, 1, 1000) == 1 && (pfd.revents & POLLOUT) &&
                 write(fds[1], "x", 1) == 1;
            memset(&pfd, 0, sizeof pfd);
            pfd.fd = fds[0];
            pfd.events = POLLIN;
            ok = ok && poll(&pfd, 1, 1000) == 1 && (pfd.revents & POLLIN);
            close(fds[0]);
            close(fds[1]);
        }
        SECTION("poll.pipe", ok);
    }
    /* named semaphore round trip (the platform's unnamed
     * sem_init is not functional, so the named form is the
     * surface that can be exercised).  The count is proven
     * by the trywait pattern, not by sem_getvalue: the
     * platform's sem_getvalue is non-functional (it always
     * returns -1 and is marked deprecated in the SDK), so
     * the value is pinned by acquiring the posted unit and
     * observing the next trywait fail with EAGAIN. */
    {
        sem_t *s;
        int ok;
        sem_unlink("/tinyc-sdkfree-sem");
        s = sem_open("/tinyc-sdkfree-sem", O_CREAT | O_EXCL, 0600, 1);
        ok = s != SEM_FAILED &&
             sem_wait(s) == 0 &&
             sem_trywait(s) == -1 &&
             sem_post(s) == 0 &&
             sem_trywait(s) == 0 &&
             sem_post(s) == 0 &&
             sem_trywait(s) == 0 &&
             sem_trywait(s) == -1 && errno == EAGAIN &&
             sem_post(s) == 0 &&
             sem_close(s) == 0 &&
             sem_unlink("/tinyc-sdkfree-sem") == 0;
        SECTION("sem.named", ok);
    }
    /* posix_spawn of /usr/bin/true (the platform ships
     * true in /usr/bin; there is no /bin/true) */
    {
        pid_t pid = 0;
        char *const argv[] = { "/usr/bin/true", NULL };
        char *const envp[] = { NULL };
        int st = 0;
        int ok = posix_spawn(&pid, "/usr/bin/true", NULL, NULL, argv, envp) == 0 &&
                 pid > 0 &&
                 waitpid(pid, &st, 0) == pid &&
                 WIFEXITED(st) && WEXITSTATUS(st) == 0;
        SECTION("spawn.true", ok);
    }
    /* termios raw mode and speed words (pure header/libc
     * behaviour on a local structure) */
    {
        struct termios t;
        int ok;
        memset(&t, 0, sizeof t);
        t.c_lflag = ICANON | ECHO;
        t.c_iflag = ICRNL;
        cfmakeraw(&t);
        ok = (t.c_lflag & ICANON) == 0 && (t.c_iflag & ICRNL) == 0 &&
             cfsetspeed(&t, B9600) == 0 &&
             cfgetospeed(&t) == B9600 && cfgetispeed(&t) == B9600;
        SECTION("termios.raw", ok);
    }
    /* locale-adjacent surfaces */
    {
        const char *cs = nl_langinfo(CODESET);
        SECTION("langinfo.codeset", cs != NULL && cs[0] != '\0');
        SECTION("fmtmsg.print",
                fmtmsg(MM_UTIL | MM_PRINT, "tinyc:battery", MM_INFO,
                       "battery fmtmsg line", "no action", "TINYC") != MM_NOTOK);
        {
            int prev = setlogmask(LOG_MASK(LOG_ERR));
            int back = setlogmask(prev);
            SECTION("syslog.mask", prev != 0 && back == LOG_MASK(LOG_ERR));
        }
    }
    /* iconv: an identity-width conversion */
    {
        iconv_t cd = iconv_open("UTF-8", "US-ASCII");
        char inbuf[] = "abc";
        char outbuf[16] = {0};
        char *inp = inbuf, *outp = outbuf;
        size_t inleft = 3, outleft = sizeof outbuf;
        int ok = cd != (iconv_t)-1 &&
                 iconv(cd, &inp, &inleft, &outp, &outleft) == 0 &&
                 inleft == 0 && strcmp(outbuf, "abc") == 0 &&
                 iconv_close(cd) == 0;
        SECTION("iconv.ascii", ok);
    }
    /* search: hash table enter/find.  The key is a heap
     * copy: the platform's hdestroy frees the key pointers
     * stored in the table (its hsearch keeps the caller's
     * pointer), so a string literal here would be freed. */
    {
        ENTRY e, *found;
        int ok = hcreate(16) != 0;
        e.key = strdup("tinyc-key");
        e.data = "tinyc-val";
        ok = ok && hsearch(e, ENTER) != NULL;
        e.data = NULL;
        found = hsearch(e, FIND);
        ok = ok && found != NULL && strcmp((char *)found->data, "tinyc-val") == 0;
        hdestroy();
        SECTION("search.hash", ok);
    }
    /* system information surfaces */
    {
        struct utsname un;
        struct tms tmv;
        struct statvfs vfs;
        SECTION("sysinfo.uname", uname(&un) == 0 &&
                strcmp(un.sysname, "Darwin") == 0);
        SECTION("sysinfo.times", times(&tmv) != (clock_t)-1);
        SECTION("sysinfo.statvfs", statvfs("/", &vfs) == 0 &&
                vfs.f_bsize > 0 && vfs.f_namemax > 0);
        {
            struct passwd *pw = getpwnam("root");
            struct group *gr = getgrnam("wheel");
            SECTION("passwd.root", pw != NULL && pw->pw_uid == 0 &&
                    strcmp(pw->pw_name, "root") == 0);
            SECTION("group.wheel", gr != NULL && gr->gr_gid == 0);
        }
    }
    if (fails == 0) printf("BATTERY OK\n");
    return fails;
}
