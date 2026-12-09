/* ccrun.c - the container runtime of the fixed boot item
 * (round 192, image composition settled 2026-12-07).
 *
 * The boot image carries a container runtime because the
 * business workload of a confidential VM does not, in the
 * general case, run bare in the VM: it arrives as a
 * container image and is started by the runtime after the
 * checker has verified it.  The business environment is
 * not part of the boot image; the image travels on the
 * verified root filesystem, the manifest carries its
 * SHA-384 on a "container" line, and the checker verifies
 * it with everything else before the handover - an image
 * whose hash does not match is never run, because the
 * machine has already stopped.
 *
 * This runtime is deliberately the smallest thing that is
 * still a container runtime: it unpacks the image (a ustar
 * archive holding a root filesystem and two small control
 * files), creates fresh mount/PID/UTS/IPC namespaces,
 * switches the root into the unpacked filesystem, and
 * execs the image's entrypoint as PID 1 of the new PID
 * namespace.  Those are the same kernel primitives every
 * container runtime is built from; what a larger runtime
 * adds (an OCI spec surface, image layers, registry pulls,
 * cgroup policy) is deployment surface, and it can replace
 * this binary behind the same seam - the agent invokes
 * the runtime by the one name /ccrun with the one argument
 * of the verified image path - without the flow changing.
 *
 * Image format (the control files sit at the root of the
 * image's filesystem):
 *   cc-entry    first line: the entrypoint path inside
 *               the image; optional second line: its
 *               arguments, blank-separated
 *   cc-hostname first line: the container's hostname
 *               (optional)
 * Everything else in the archive is the business root
 * filesystem as-is.
 *
 * Console markers: CCRUN lines are this program's; the
 * business program's own output follows between the
 * "starting" and "exit" lines.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define CTRDIR "/ctr"
#define ROOTFS "/ctr/rootfs"

static int fail(const char *what, const char *detail)
{
    printf("CCRUN: FAIL %s %s\n", what, detail ? detail : "");
    fflush(stdout);
    return 1;
}

/* ------------------------------------------------------ */
/* ustar extraction                                        */
/* ------------------------------------------------------ */

static int octal(const char *s, int n)
{
    int v = 0;
    while (n-- > 0 && *s >= '0' && *s <= '7')
        v = v * 8 + (*s++ - '0');
    return v;
}

/* A path is safe to extract when it has no absolute prefix
 * and no ".." component: the image is verified, but the
 * runtime does not let an archive write outside its root
 * even so. */
static int path_safe(const char *p)
{
    if (p[0] == '/')
        return 0;
    while (*p) {
        if (p[0] == '.' && p[1] == '.' &&
            (p[2] == '/' || p[2] == 0))
            return 0;
        while (*p && *p != '/')
            p++;
        if (*p == '/')
            p++;
    }
    return 1;
}

static void make_parents(char *path)
{
    char *p;
    for (p = path + 1; *p; p++)
        if (*p == '/') {
            *p = 0;
            mkdir(path, 0755);
            *p = '/';
        }
}

static int extract(const char *image)
{
    int fd = open(image, O_RDONLY);
    uint8_t blk[512];
    if (fd < 0)
        return fail("open image", image);
    for (;;) {
        char name[256], full[512];
        int size, type, mode, i, zero = 1;
        if (read(fd, blk, 512) != 512) {
            close(fd);
            return fail("image", "short read");
        }
        for (i = 0; i < 512; i++)
            if (blk[i])
                zero = 0;
        if (zero)
            break;               /* end-of-archive blocks */
        /* name, with the ustar prefix field when present */
        if (blk[345]) {
            snprintf(name, sizeof name, "%.*s/%.*s",
                     155, (char *)blk + 345, 100, (char *)blk);
        } else {
            snprintf(name, sizeof name, "%.*s", 100, (char *)blk);
        }
        size = octal((char *)blk + 124, 12);
        mode = octal((char *)blk + 100, 8);
        type = blk[156];
        /* strip a leading "./" the archiver may have added */
        {
            const char *rel = name;
            while (rel[0] == '.' && rel[1] == '/')
                rel += 2;
            if (!*rel)
                goto skip_data;  /* the "." entry itself */
            if (!path_safe(rel)) {
                close(fd);
                return fail("image", "unsafe path in archive");
            }
            snprintf(full, sizeof full, "%s/%s", ROOTFS, rel);
        }
        make_parents(full);
        if (type == '5') {
            mkdir(full, mode ? mode : 0755);
        } else if (type == '2') {
            char target[101];
            snprintf(target, sizeof target, "%.*s", 100,
                     (char *)blk + 157);
            symlink(target, full);
        } else if (type == '0' || type == 0) {
            int out = open(full, O_WRONLY | O_CREAT | O_TRUNC,
                           mode ? mode : 0644);
            int left = size;
            if (out < 0) {
                close(fd);
                return fail("extract", full);
            }
            while (left > 0) {
                uint8_t buf[512];
                int chunk = left > 512 ? 512 : left;
                if (read(fd, buf, 512) != 512 ||
                    write(out, buf, chunk) != chunk) {
                    close(out);
                    close(fd);
                    return fail("extract", full);
                }
                left -= chunk;
            }
            close(out);
            chmod(full, mode ? mode : 0644);
            continue;            /* data consumed */
        }
        /* any other type, and directories/symlinks (whose
         * size is 0 in practice): skip the data blocks */
    skip_data:
        {
            int blocks = (size + 511) / 512;
            while (blocks-- > 0)
                if (read(fd, blk, 512) != 512) {
                    close(fd);
                    return fail("image", "short skip");
                }
        }
    }
    close(fd);
    return 0;
}

int main(int argc, char **argv)
{
    char entry[256] = "", argsline[512] = "", host[128] = "";
    char *cargv[16];
    int nc = 0;
    pid_t pid;
    int status;
    FILE *f;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc != 2)
        return fail("usage", "ccrun <container-image>");
    printf("CCRUN: image %s\n", argv[1]);

    /* scratch space on a tmpfs: the verified root is
     * mounted read-only, and the container's filesystem
     * must not be written back into it */
    mkdir(CTRDIR, 0755);
    if (mount("tmpfs", CTRDIR, "tmpfs", 0, NULL) != 0 &&
        errno != EBUSY)
        return fail("mount tmpfs", CTRDIR);
    mkdir(ROOTFS, 0755);
    if (extract(argv[1]) != 0)
        return 1;

    f = fopen(ROOTFS "/cc-entry", "r");
    if (!f)
        return fail("image", "no cc-entry");
    if (!fgets(entry, sizeof entry, f))
        return fail("image", "bad cc-entry");
    entry[strcspn(entry, "\r\n")] = 0;
    if (fgets(argsline, sizeof argsline, f))
        argsline[strcspn(argsline, "\r\n")] = 0;
    fclose(f);

    f = fopen(ROOTFS "/cc-hostname", "r");
    if (f) {
        if (fgets(host, sizeof host, f))
            host[strcspn(host, "\r\n")] = 0;
        fclose(f);
    }

    cargv[nc++] = entry;
    if (argsline[0]) {
        char *save = NULL, *tok = strtok_r(argsline, " \t", &save);
        while (tok && nc < 15) {
            cargv[nc++] = tok;
            tok = strtok_r(NULL, " \t", &save);
        }
    }
    cargv[nc] = NULL;

    if (unshare(CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWUTS |
                CLONE_NEWIPC) != 0)
        return fail("unshare", strerror(errno));
    mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL);
    if (host[0])
        sethostname(host, strlen(host));

    printf("CCRUN: starting entry=%s\n", entry);
    pid = fork();
    if (pid < 0)
        return fail("fork", strerror(errno));
    if (pid == 0) {
        /* PID 1 of the new namespace */
        mkdir(ROOTFS "/proc", 0755);
        mount("proc", ROOTFS "/proc", "proc", 0, NULL);
        if (chroot(ROOTFS) != 0 || chdir("/") != 0) {
            printf("CCRUN: FAIL chroot %s\n", strerror(errno));
            fflush(stdout);
            _exit(127);
        }
        execv(entry, cargv);
        printf("CCRUN: FAIL exec %s\n", strerror(errno));
        fflush(stdout);
        _exit(127);
    }
    if (waitpid(pid, &status, 0) < 0)
        return fail("wait", strerror(errno));
    if (WIFEXITED(status)) {
        printf("CCRUN: exit %d\n", WEXITSTATUS(status));
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        printf("CCRUN: killed by signal %d\n", WTERMSIG(status));
        return 128 + WTERMSIG(status);
    }
    return fail("wait", "unknown status");
}
