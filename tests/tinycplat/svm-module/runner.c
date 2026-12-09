/* Host runner for the module carrier (route A of the SVM
 * ladder): allocates the payload's 2 MiB region as one huge
 * page, learns its physical base from /proc/self/pagemap,
 * links the virtsvmrun payload at that base with the tree's
 * own flat compiler, copies it in, and asks the tc164svm
 * module to run it.  The payload's log page (region base +
 * 0x1F0000) is printed verbatim; the exit status is the
 * payload's own result.
 *
 * Run as root (pagemap frame numbers and the module device
 * both require it).
 *
 * Usage: runner <tcc-x86_64-none> <virtsvmrun.c>
 * Exit:  0 = payload result 0 and VIRTSVMRUN-OK in the log;
 *        1 = the run happened and failed; 2 = a carrier fact
 *        is missing (named on stderr).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define REGION_SIZE 0x200000ul
#define LOG_OFF     0x1F0000ul

struct tc164_run_args {
    uint64_t region_pa;
    uint64_t result;
    uint64_t events;
};
#define TC164_IOC_RUN _IOWR('T', 0x1, struct tc164_run_args)

static int fail2(const char *what)
{
    fprintf(stderr, "svm-runner: %s\n", what);
    return 2;
}

int main(int argc, char **argv)
{
    uint8_t *region;
    uint64_t entry, pfn, base;
    char cmd[1024], binpath[] = "/tmp/tc164-virtsvmrun.bin";
    FILE *f;
    long fsize;
    int fd, pm;
    struct tc164_run_args args;
    const char *logtext;
    unsigned long logrc;

    if (argc != 3) {
        fprintf(stderr, "usage: runner <tcc> <virtsvmrun.c>\n");
        return 2;
    }

    region = mmap(NULL, REGION_SIZE, PROT_READ | PROT_WRITE,
                  MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB
                  | (21 << 26) /* MAP_HUGE_2MB */, -1, 0);
    if (region == MAP_FAILED)
        return fail2("2 MiB huge page mmap failed (are huge "
                     "pages allocated? vm.nr_hugepages)");
    {
        unsigned long off;
        for (off = 0; off < REGION_SIZE; off += 4096)
            region[off] = 0;    /* fault the whole region in */
    }

    pm = open("/proc/self/pagemap", O_RDONLY);
    if (pm < 0)
        return fail2("open /proc/self/pagemap failed");
    if (pread(pm, &entry, 8,
              (off_t)((uintptr_t)region / 4096 * 8)) != 8)
        return fail2("read pagemap entry failed");
    close(pm);
    if (!(entry & (1ull << 63)))
        return fail2("region page not present in pagemap");
    pfn = entry & ((1ull << 55) - 1);
    base = pfn << 12;
    if (base & 0x1FFFFF)
        return fail2("huge page physical base is not 2 MiB "
                     "aligned (pagemap frame not the huge "
                     "page's first frame)");
    fprintf(stderr, "svm-runner: region at va %p, physical "
            "base 0x%lx\n", (void *)region,
            (unsigned long)base);

    snprintf(cmd, sizeof cmd, "%s %s -Wl,-Ttext=0x%lx -o %s",
             argv[1], argv[2], (unsigned long)base, binpath);
    fprintf(stderr, "svm-runner: linking payload: %s\n", cmd);
    if (system(cmd) != 0)
        return fail2("payload link failed");
    f = fopen(binpath, "rb");
    if (!f)
        return fail2("open linked payload failed");
    fseek(f, 0, SEEK_END);
    fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsize <= 0 || fsize > 0x100000) {
        fprintf(stderr, "svm-runner: payload size %ld out of "
                "range\n", fsize);
        return 2;
    }
    if (fread(region, 1, (size_t)fsize, f) != (size_t)fsize)
        return fail2("read linked payload failed");
    fclose(f);

    fd = open("/dev/tc164svm", O_RDWR);
    if (fd < 0)
        return fail2("open /dev/tc164svm failed (module "
                     "loaded?)");
    memset(&args, 0, sizeof args);
    args.region_pa = base;
    if (ioctl(fd, TC164_IOC_RUN, &args) < 0) {
        fprintf(stderr, "svm-runner: TC164_IOC_RUN: %s\n",
                strerror(errno));
        return 1;
    }
    close(fd);
    fprintf(stderr, "svm-runner: module reports payload "
            "result %llu, stub events %llu\n",
            (unsigned long long)args.result,
            (unsigned long long)args.events);

    memcpy(&logrc, region + LOG_OFF, 8);
    logtext = (const char *)region + LOG_OFF + 16;
    printf("svm-runner: payload log (rc slot 0x%lx):\n", logrc);
    {
        int i;
        for (i = 0; i < 4000 && logtext[i]; i++)
            putchar(logtext[i]);
        if (i == 0 || logtext[i - 1] != '\n')
            putchar('\n');
    }
    fflush(stdout);
    if (args.result == 0 && logrc == 0
        && strstr(logtext, "VIRTSVMRUN-OK"))
        return 0;
    return 1;
}
