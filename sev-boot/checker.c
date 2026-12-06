/* checker.c - the measured-boot checker: the first userland
 * program of the fixed boot item (it is the ramfs /init),
 * and the guest-side end of the measurement chain the
 * library's launch digest starts.
 *
 * The chain of decisions is deliberately narrow.  The
 * checker reads exactly one input: the manifest that was
 * injected into its ramfs before launch, and is therefore
 * inside the launch measurement.  From the manifest alone
 * it learns which root device to verify, which files and
 * directories (with which SHA-384 values) the root must
 * contain, which paths are excluded from verification (the
 * exclusions are in the manifest, hence measured, hence
 * auditable - there are no silent holes), which drivers to
 * load and in which order, and which agent to hand over to.
 * Nothing that arrives at runtime - from the host, the VMM,
 * or the environment - can change what is verified, loaded,
 * or run.
 *
 * Sequence: verify the root filesystem against the manifest
 * -> load the manifest's drivers in order (from the ramfs,
 * which is measured, or from root paths the manifest itself
 * verified) -> chroot into the verified root and exec the
 * agent.  Any failure at any step - a hash mismatch, a
 * missing file, an unloadable driver, a manifest that
 * contradicts itself - stops the machine immediately:
 * message on the console, power off, no fallback, no shell,
 * no second chance.  A checker that continued after a failed
 * check would make the measurement decorative.
 *
 * The data device named in the manifest is not touched
 * here: opening it (with a firmware-derived key) is the
 * agent's work.  The checker passes the device names to the
 * agent through its environment, which is a measured
 * manifest value handed over, not a runtime input.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

#include "tinycsha384.h"

#define MANIFEST_PATH "/manifest"
#define NEWROOT "/newroot"
#define MAX_ENTRIES 4096
#define MAX_MODULES 256
#define MAX_XCLUDE 64
#define PATHBUF 1024

struct file_entry {
    char path[PATHBUF];
    uint8_t hash[TINYCSHA384_DIGEST_SIZE];
    int is_dir;
    int verified;
};

static struct file_entry entries[MAX_ENTRIES];
static int n_entries;
static char modules[MAX_MODULES][PATHBUF];
static int n_modules;
static char xcludes[MAX_XCLUDE][PATHBUF];
static int n_xcludes;
static char root_dev[PATHBUF];
static char data_dev[PATHBUF];
static char agent_path[PATHBUF];

static void fail(const char *what, const char *detail)
{
    printf("SEVCHK: FAIL %s %s\n", what, detail ? detail : "");
    fflush(stdout);
    sync();
    reboot(RB_POWER_OFF);
    /* PID 1 exiting panics the kernel; if even that path is
     * unavailable, spin - this machine must not continue. */
    _exit(1);
    for (;;)
        pause();
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int parse_hash(const char *s, uint8_t out[48])
{
    int i;
    if (strlen(s) != 96)
        return -1;
    for (i = 0; i < 48; i++) {
        int hi = hexval((unsigned char)s[2 * i]);
        int lo = hexval((unsigned char)s[2 * i + 1]);
        if (hi < 0 || lo < 0)
            return -1;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return 0;
}

static int under_xclude(const char *path)
{
    int i;
    for (i = 0; i < n_xcludes; i++) {
        size_t n = strlen(xcludes[i]);
        if (strncmp(path, xcludes[i], n) == 0)
            return 1;
    }
    return 0;
}

/* Read the whole manifest.  It lives in the ramfs, so it is
 * part of the measured boot item by construction. */
static void load_manifest(void)
{
    FILE *f = fopen(MANIFEST_PATH, "r");
    char line[PATHBUF + 128];
    int have_root = 0, have_agent = 0;

    if (!f)
        fail("manifest", "cannot open " MANIFEST_PATH);
    while (fgets(line, sizeof line, f)) {
        char *save = NULL;
        char *kw = strtok_r(line, " \t\r\n", &save);
        if (!kw || kw[0] == '#')
            continue;
        if (!strcmp(kw, "root") || !strcmp(kw, "data") ||
            !strcmp(kw, "agent")) {
            char *v = strtok_r(NULL, " \t\r\n", &save);
            if (!v)
                fail("manifest", "missing value");
            if (!strcmp(kw, "root")) {
                if (have_root)
                    fail("manifest", "duplicate root");
                snprintf(root_dev, sizeof root_dev, "%s", v);
                have_root = 1;
            } else if (!strcmp(kw, "data")) {
                snprintf(data_dev, sizeof data_dev, "%s", v);
            } else {
                if (have_agent)
                    fail("manifest", "duplicate agent");
                snprintf(agent_path, sizeof agent_path, "%s", v);
                have_agent = 1;
            }
        } else if (!strcmp(kw, "file") || !strcmp(kw, "dir")) {
            char *h = strtok_r(NULL, " \t\r\n", &save);
            char *p = strtok_r(NULL, " \t\r\n", &save);
            struct file_entry *e;
            if (!h || !p)
                fail("manifest", "bad file/dir line");
            if (n_entries >= MAX_ENTRIES)
                fail("manifest", "too many entries");
            e = &entries[n_entries];
            if (parse_hash(h, e->hash) != 0)
                fail("manifest", "bad hash");
            snprintf(e->path, sizeof e->path, "%s", p);
            e->is_dir = !strcmp(kw, "dir");
            e->verified = 0;
            n_entries++;
        } else if (!strcmp(kw, "xclude")) {
            char *p = strtok_r(NULL, " \t\r\n", &save);
            if (!p || n_xcludes >= MAX_XCLUDE)
                fail("manifest", "bad xclude");
            snprintf(xcludes[n_xcludes], PATHBUF, "%s", p);
            n_xcludes++;
        } else if (!strcmp(kw, "module")) {
            char *p = strtok_r(NULL, " \t\r\n", &save);
            if (!p || n_modules >= MAX_MODULES)
                fail("manifest", "bad module");
            snprintf(modules[n_modules], PATHBUF, "%s", p);
            n_modules++;
        } else {
            fail("manifest", "unknown directive");
        }
    }
    fclose(f);
    if (!have_root)
        fail("manifest", "no root device");
    if (!have_agent)
        fail("manifest", "no agent");
    /* A listed entry under an excluded prefix is a manifest
     * that contradicts itself: the exclusion would silently
     * swallow the entry.  Refuse it. */
    {
        int i;
        for (i = 0; i < n_entries; i++)
            if (under_xclude(entries[i].path))
                fail("manifest", "entry under excluded prefix");
    }
}

static void hash_file(const char *path, uint8_t out[48])
{
    struct tinycsha384 s;
    uint8_t buf[65536];
    struct stat st;
    int fd;
    ssize_t n;

    if (lstat(path, &st) != 0)
        fail("verify", path);
    tinycsha384_init(&s);
    if (S_ISLNK(st.st_mode)) {
        char target[PATHBUF];
        ssize_t m = readlink(path, target, sizeof target - 1);
        if (m < 0)
            fail("verify", path);
        tinycsha384_update(&s, target, (size_t)m);
    } else if (S_ISREG(st.st_mode)) {
        fd = open(path, O_RDONLY);
        if (fd < 0)
            fail("verify", path);
        while ((n = read(fd, buf, sizeof buf)) > 0)
            tinycsha384_update(&s, buf, (size_t)n);
        close(fd);
        if (n < 0)
            fail("verify", path);
    } else {
        fail("verify-type", path);
    }
    tinycsha384_final(&s, out);
}

static int cmp_str(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

/* Canonical directory digest, the same construction the
 * manifest generator uses: entry names sorted byte-wise,
 * each followed by '/' when it names a directory, each
 * terminated by a newline; SHA-384 over the concatenation. */
static void hash_dir(const char *path, uint8_t out[48])
{
    DIR *d = opendir(path);
    static char names[1024][256];
    int n = 0, i;
    struct tinycsha384 s;

    if (!d)
        fail("verify", path);
    for (;;) {
        struct dirent *de = readdir(d);
        if (!de)
            break;
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        if (n >= 1024) {
            closedir(d);
            fail("verify", "directory too large");
        }
        snprintf(names[n], 256, "%s", de->d_name);
        n++;
    }
    closedir(d);
    qsort(names, (size_t)n, 256, cmp_str);
    tinycsha384_init(&s);
    for (i = 0; i < n; i++) {
        char full[PATHBUF];
        struct stat st;
        snprintf(full, sizeof full, "%s/%s", path, names[i]);
        tinycsha384_update(&s, names[i], strlen(names[i]));
        if (lstat(full, &st) == 0 && S_ISDIR(st.st_mode))
            tinycsha384_update(&s, "/", 1);
        tinycsha384_update(&s, "\n", 1);
    }
    tinycsha384_final(&s, out);
}

static void verify_root(void)
{
    int i, files = 0, dirs = 0;
    for (i = 0; i < n_entries; i++) {
        char full[PATHBUF + 16];
        uint8_t got[48];
        snprintf(full, sizeof full, "%s%s", NEWROOT, entries[i].path);
        if (entries[i].is_dir) {
            hash_dir(full, got);
            dirs++;
        } else {
            hash_file(full, got);
            files++;
        }
        if (memcmp(got, entries[i].hash, 48) != 0)
            fail("hash-mismatch", entries[i].path);
        entries[i].verified = 1;
    }
    printf("SEVCHK: verify ok files=%d dirs=%d\n", files, dirs);
    fflush(stdout);
}

static void load_modules(void)
{
    int i;
    for (i = 0; i < n_modules; i++) {
        const char *spec = modules[i];
        char path[PATHBUF + 16];
        int fd, rc;
        if (!strncmp(spec, "root:", 5)) {
            /* A module from the root filesystem is kernel
             * code from an unmeasured place unless the
             * manifest itself verified the file.  Require the
             * exact path in the verified set. */
            const char *rel = spec + 5;
            int j, found = 0;
            for (j = 0; j < n_entries; j++)
                if (!entries[j].is_dir && entries[j].verified &&
                    !strcmp(entries[j].path, rel))
                    found = 1;
            if (!found)
                fail("module-unverified", rel);
            snprintf(path, sizeof path, "%s%s", NEWROOT, rel);
        } else {
            /* Ramfs modules are inside the measurement. */
            snprintf(path, sizeof path, "%s", spec);
        }
        fd = open(path, O_RDONLY);
        if (fd < 0)
            fail("module-open", spec);
        rc = (int)syscall(SYS_finit_module, fd, "", 0);
        close(fd);
        if (rc != 0)
            fail("module-load", spec);
        printf("SEVCHK: module loaded %s\n", spec);
        fflush(stdout);
    }
}

static void wait_for_dev(const char *path)
{
    int i;
    for (i = 0; i < 50; i++) {
        if (access(path, F_OK) == 0)
            return;
        usleep(100000);
    }
    fail("device", path);
}

int main(void)
{
    char *argv[2];
    char *envp[4];
    char env_root[PATHBUF + 16];
    char env_data[PATHBUF + 16];
    int n_env = 0;

    setvbuf(stdout, NULL, _IONBF, 0);
    printf("SEVCHK: start\n");

    mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
    mount("proc", "/proc", "proc", 0, NULL);
    mount("sysfs", "/sys", "sysfs", 0, NULL);

    load_manifest();

    wait_for_dev(root_dev);
    mkdir(NEWROOT, 0755);
    if (mount(root_dev, NEWROOT, "ext4", MS_RDONLY, NULL) != 0 &&
        mount(root_dev, NEWROOT, NULL, MS_RDONLY, NULL) != 0)
        fail("mount-root", root_dev);
    printf("SEVCHK: root mounted %s\n", root_dev);

    verify_root();
    load_modules();

    if (chdir(NEWROOT) != 0)
        fail("handoff", "chdir");
    if (chroot(".") != 0)
        fail("handoff", "chroot");
    if (chdir("/") != 0)
        fail("handoff", "chdir-root");

    argv[0] = agent_path;
    argv[1] = NULL;
    snprintf(env_root, sizeof env_root, "SEV_ROOT_DEV=%s", root_dev);
    envp[n_env++] = env_root;
    if (data_dev[0]) {
        snprintf(env_data, sizeof env_data, "SEV_DATA_DEV=%s", data_dev);
        envp[n_env++] = env_data;
    }
    envp[n_env] = NULL;

    printf("SEVCHK: exec %s\n", agent_path);
    execve(agent_path, argv, envp);
    fail("handoff-exec", agent_path);
    return 1;
}
