/* sevramfs.c - the ramfs tool of the measured boot chain.
 *
 * A small source tool shipped with the package, meant to be
 * compiled and run by the package's own compiler at use time
 * (the same shape as the deployment tool), never a prebuilt
 * per-host binary.  It prepares the ramfs half of a measured
 * boot item:
 *
 *   gen      walk a root filesystem staging directory and
 *            write the manifest the boot chain's checker
 *            will verify it against (file and directory
 *            SHA-384 values, exclusion prefixes, the driver
 *            list, the agent entry point).
 *   inject   place the manifest into a ramfs archive
 *            (newc cpio), repacking deterministically: the
 *            same inputs produce the same archive bytes, so
 *            the measurement below is reproducible.
 *   measure  print the expected launch measurement of a
 *            boot item (kernel + ramfs + boot parameters),
 *            computed with the same shared layout code the
 *            VMM library launches with (tinycsnp-ld), so the
 *            value printed here is the value a verifier
 *            pins.
 *
 * The manifest format is the checker's (sev-boot/checker.c):
 * one directive per line -
 *   root <device>            root device the checker mounts
 *   data <device>            data device, handed to the agent
 *   agent <path>             the program handed over to
 *   file <sha384hex> <path>  a file and its expected hash
 *   dir  <sha384hex> <path>  a directory and its listing hash
 *   xclude <prefix>          paths never verified (measured
 *                            by being listed here)
 *   module <spec>            driver, in load order; a plain
 *                            path names a ramfs file, and
 *                            root:<path> a root file the
 *                            manifest itself verifies
 * Directory listing hash: entry names sorted byte-wise, '/'
 * appended to directory names, '\n' after each, SHA-384 over
 * the concatenation - one construction, used by this tool
 * and the checker alike.
 */
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "tinycsha384.h"
#include "tinycsnp-ld.h"

static void die(const char *msg, const char *arg)
{
    fprintf(stderr, "sevramfs: %s%s%s\n", msg, arg ? ": " : "",
            arg ? arg : "");
    exit(1);
}

static void hexout(FILE *f, const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        fprintf(f, "%02x", p[i]);
}

/* ---------------------------------------------------------- */
/* shared: file and directory hashing (the checker's rules)    */
/* ---------------------------------------------------------- */

static void hash_path(const char *path, int is_dir, uint8_t out[48]);

static int cmp_strp(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static void hash_dir_listing(const char *path, uint8_t out[48])
{
    DIR *d = opendir(path);
    char **names = NULL;
    size_t n = 0, cap = 0, i;
    struct tinycsha384 s;
    struct dirent *de;

    if (!d)
        die("cannot open directory", path);
    while ((de = readdir(d)) != NULL) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        if (n == cap) {
            cap = cap ? cap * 2 : 64;
            names = realloc(names, cap * sizeof *names);
            if (!names)
                die("out of memory", NULL);
        }
        names[n] = malloc(strlen(de->d_name) + 1);
        strcpy(names[n], de->d_name);
        n++;
    }
    closedir(d);
    qsort(names, n, sizeof *names, cmp_strp);
    tinycsha384_init(&s);
    for (i = 0; i < n; i++) {
        char full[2048];
        struct stat st;
        snprintf(full, sizeof full, "%s/%s", path, names[i]);
        tinycsha384_update(&s, names[i], strlen(names[i]));
        if (lstat(full, &st) == 0 && S_ISDIR(st.st_mode))
            tinycsha384_update(&s, "/", 1);
        tinycsha384_update(&s, "\n", 1);
        free(names[i]);
    }
    free(names);
    tinycsha384_final(&s, out);
}

static void hash_path(const char *path, int is_dir, uint8_t out[48])
{
    struct stat st;
    if (lstat(path, &st) != 0)
        die("cannot stat", path);
    if (is_dir) {
        hash_dir_listing(path, out);
        return;
    }
    if (S_ISLNK(st.st_mode)) {
        char target[1024];
        ssize_t m = readlink(path, target, sizeof target - 1);
        if (m < 0)
            die("cannot readlink", path);
        tinycsha384(target, (size_t)m, out);
        return;
    }
    if (S_ISREG(st.st_mode)) {
        struct tinycsha384 s;
        uint8_t buf[65536];
        size_t n;
        FILE *f = fopen(path, "rb");
        if (!f)
            die("cannot open", path);
        tinycsha384_init(&s);
        while ((n = fread(buf, 1, sizeof buf, f)) > 0)
            tinycsha384_update(&s, buf, n);
        fclose(f);
        tinycsha384_final(&s, out);
        return;
    }
    die("unsupported file type in root (only file/dir/symlink)", path);
}

/* ---------------------------------------------------------- */
/* gen                                                         */
/* ---------------------------------------------------------- */

struct gen_entry {
    char *path;   /* root-relative, leading '/' */
    int is_dir;
    uint8_t hash[48];
};

static struct gen_entry *gen_list;
static size_t gen_n, gen_cap;
static const char **gen_xcludes;
static int gen_nx;

static void gen_add(const char *path, int is_dir, const uint8_t hash[48])
{
    if (gen_n == gen_cap) {
        gen_cap = gen_cap ? gen_cap * 2 : 128;
        gen_list = realloc(gen_list, gen_cap * sizeof *gen_list);
        if (!gen_list)
            die("out of memory", NULL);
    }
    gen_list[gen_n].path = malloc(strlen(path) + 1);
    strcpy(gen_list[gen_n].path, path);
    gen_list[gen_n].is_dir = is_dir;
    memcpy(gen_list[gen_n].hash, hash, 48);
    gen_n++;
}

static int gen_excluded(const char *relpath)
{
    int i;
    for (i = 0; i < gen_nx; i++)
        if (!strncmp(relpath, gen_xcludes[i], strlen(gen_xcludes[i])))
            return 1;
    return 0;
}

static void gen_check_name(const char *name)
{
    const char *p;
    for (p = name; *p; p++)
        if (*p == ' ' || *p == '\t' || *p == '\n')
            die("path contains whitespace (not representable "
                "in the manifest)", name);
}

static void gen_walk(const char *fs_path, const char *rel)
{
    DIR *d = opendir(fs_path);
    struct dirent *de;
    if (!d)
        die("cannot open directory", fs_path);
    while ((de = readdir(d)) != NULL) {
        char child_fs[2048], child_rel[1024];
        struct stat st;
        uint8_t hash[48];
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        gen_check_name(de->d_name);
        snprintf(child_fs, sizeof child_fs, "%s/%s", fs_path, de->d_name);
        snprintf(child_rel, sizeof child_rel, "%s/%s", rel, de->d_name);
        if (gen_excluded(child_rel))
            continue;
        if (lstat(child_fs, &st) != 0)
            die("cannot stat", child_fs);
        if (S_ISDIR(st.st_mode)) {
            hash_path(child_fs, 1, hash);
            gen_add(child_rel, 1, hash);
            gen_walk(child_fs, child_rel);
        } else {
            hash_path(child_fs, 0, hash);
            gen_add(child_rel, 0, hash);
        }
    }
    closedir(d);
}

static int cmp_gen(const void *a, const void *b)
{
    return strcmp(((const struct gen_entry *)a)->path,
                  ((const struct gen_entry *)b)->path);
}

static const char *argval(int argc, char **argv, int *i,
                          const char *flag)
{
    if (*i + 1 >= argc)
        die("missing value for flag", flag);
    return argv[++(*i)];
}

static int cmd_gen(int argc, char **argv)
{
    const char *root = NULL, *out = NULL, *agent = NULL;
    const char *root_dev = NULL, *data_dev = NULL;
    const char *modules[256];
    const char *xcludes[64];
    const char *containers[8];
    int nmod = 0, ncont = 0, i;
    FILE *f;
    size_t k;

    gen_nx = 0;
    for (i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--root"))
            root = argval(argc, argv, &i, "--root");
        else if (!strcmp(argv[i], "--out"))
            out = argval(argc, argv, &i, "--out");
        else if (!strcmp(argv[i], "--agent"))
            agent = argval(argc, argv, &i, "--agent");
        else if (!strcmp(argv[i], "--root-dev"))
            root_dev = argval(argc, argv, &i, "--root-dev");
        else if (!strcmp(argv[i], "--data-dev"))
            data_dev = argval(argc, argv, &i, "--data-dev");
        else if (!strcmp(argv[i], "--exclude")) {
            if (gen_nx >= 64)
                die("too many exclusions", NULL);
            xcludes[gen_nx++] = argval(argc, argv, &i, "--exclude");
        } else if (!strcmp(argv[i], "--module")) {
            if (nmod >= 256)
                die("too many modules", NULL);
            modules[nmod++] = argval(argc, argv, &i, "--module");
        } else if (!strcmp(argv[i], "--container")) {
            if (ncont >= 8)
                die("too many containers", NULL);
            containers[ncont++] = argval(argc, argv, &i, "--container");
        } else {
            die("unknown gen argument", argv[i]);
        }
    }
    if (!root || !out || !agent || !root_dev)
        die("gen needs --root --out --agent --root-dev", NULL);
    gen_xcludes = xcludes;

    gen_walk(root, "");
    qsort(gen_list, gen_n, sizeof *gen_list, cmp_gen);

    f = fopen(out, "w");
    if (!f)
        die("cannot write manifest", out);
    fprintf(f, "root %s\n", root_dev);
    if (data_dev)
        fprintf(f, "data %s\n", data_dev);
    fprintf(f, "agent %s\n", agent);
    for (k = 0; k < gen_n; k++) {
        int j, is_cont = 0;
        /* a file named by --container is emitted on a
         * "container" line instead of its "file" line: the
         * same hash, the same verification, plus the
         * checker's handover of the path to the agent */
        if (!gen_list[k].is_dir)
            for (j = 0; j < ncont; j++)
                if (!strcmp(gen_list[k].path, containers[j]))
                    is_cont = 1;
        fprintf(f, "%s ", gen_list[k].is_dir ? "dir"
                          : is_cont ? "container" : "file");
        hexout(f, gen_list[k].hash, 48);
        fprintf(f, " %s\n", gen_list[k].path);
    }
    for (i = 0; i < ncont; i++) {
        size_t k2;
        int found = 0;
        for (k2 = 0; k2 < gen_n; k2++)
            if (!gen_list[k2].is_dir &&
                !strcmp(gen_list[k2].path, containers[i]))
                found = 1;
        if (!found)
            die("container path not a file in the root", containers[i]);
    }
    for (i = 0; i < gen_nx; i++)
        fprintf(f, "xclude %s\n", xcludes[i]);
    for (i = 0; i < nmod; i++)
        fprintf(f, "module %s\n", modules[i]);
    fclose(f);
    printf("sevramfs: manifest written: %zu entries, %d exclusions, "
           "%d modules\n", gen_n, gen_nx, nmod);
    return 0;
}

/* ---------------------------------------------------------- */
/* inject: deterministic newc cpio repack                      */
/* ---------------------------------------------------------- */

struct cpio_entry {
    char *name;
    uint32_t mode;
    uint32_t rdevmajor; /* device nodes: the device they name; */
    uint32_t rdevminor; /* carried through the repack verbatim */
    uint8_t *data;
    uint32_t size;
};

static struct cpio_entry *cpio_list;
static size_t cpio_n, cpio_cap;

static void cpio_add(const char *name, uint32_t mode,
                     uint32_t rdevmajor, uint32_t rdevminor,
                     const uint8_t *data, uint32_t size)
{
    struct cpio_entry *e;
    if (cpio_n == cpio_cap) {
        cpio_cap = cpio_cap ? cpio_cap * 2 : 64;
        cpio_list = realloc(cpio_list, cpio_cap * sizeof *cpio_list);
        if (!cpio_list)
            die("out of memory", NULL);
    }
    e = &cpio_list[cpio_n++];
    e->name = malloc(strlen(name) + 1);
    strcpy(e->name, name);
    e->mode = mode;
    e->rdevmajor = rdevmajor;
    e->rdevminor = rdevminor;
    e->data = malloc(size ? size : 1);
    if (size)
        memcpy(e->data, data, size);
    e->size = size;
}

static uint8_t *read_all(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long n;
    if (!f)
        die("cannot open", path);
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = malloc(n > 0 ? (size_t)n : 1);
    if (n > 0 && fread(buf, 1, (size_t)n, f) != (size_t)n)
        die("short read", path);
    fclose(f);
    *len = (size_t)n;
    return buf;
}

static uint32_t hex8(const uint8_t *p)
{
    uint32_t v = 0;
    int i;
    for (i = 0; i < 8; i++) {
        char c = (char)p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (uint32_t)(c - 'A' + 10);
        else die("bad cpio header", NULL);
    }
    return v;
}

static void cpio_parse(const uint8_t *buf, size_t len)
{
    size_t off = 0;
    while (off + 110 <= len) {
        uint32_t mode, filesize, namesize, rdevmajor, rdevminor;
        const char *name;
        if (memcmp(buf + off, "070701", 6) != 0)
            die("not a newc cpio archive", NULL);
        mode = hex8(buf + off + 14);
        filesize = hex8(buf + off + 54);
        rdevmajor = hex8(buf + off + 78);
        rdevminor = hex8(buf + off + 86);
        namesize = hex8(buf + off + 94);
        name = (const char *)(buf + off + 110);
        if (!strcmp(name, "TRAILER!!!"))
            return;
        {
            size_t hdr_total = 110 + namesize;
            const uint8_t *data = buf + off + hdr_total +
                                  ((4 - (hdr_total % 4)) % 4);
            const char *nm = name;
            while (nm[0] == '.' && nm[1] == '/') nm += 2;
            if (nm[0] == '/') nm++;
            if (strcmp(nm, "manifest") != 0 && nm[0])
                cpio_add(nm, mode, rdevmajor, rdevminor, data, filesize);
            off += hdr_total + ((4 - (hdr_total % 4)) % 4);
            off += filesize + ((4 - (filesize % 4)) % 4);
        }
    }
    die("cpio archive has no trailer", NULL);
}

static int cmp_cpio(const void *a, const void *b)
{
    return strcmp(((const struct cpio_entry *)a)->name,
                  ((const struct cpio_entry *)b)->name);
}

static void cpio_write(FILE *f, const char *outpath)
{
    size_t i;
    uint32_t ino = 1;
    (void)outpath;
    qsort(cpio_list, cpio_n, sizeof *cpio_list, cmp_cpio);
    for (i = 0; i < cpio_n; i++) {
        struct cpio_entry *e = &cpio_list[i];
        uint32_t namesize = (uint32_t)strlen(e->name) + 1;
        size_t hdr_total = 110 + namesize;
        size_t pad;
        fprintf(f, "070701%08X%08X%08X%08X%08X%08X%08X%08X%08X%08X"
                   "%08X%08X%08X",
                ino++, e->mode, 0, 0,
                (e->mode & 0170000) == 0040000 ? 2u : 1u,
                0, e->size, 0, 0, e->rdevmajor, e->rdevminor,
                namesize, 0);
        fwrite(e->name, 1, namesize, f);
        pad = (4 - (hdr_total % 4)) % 4;
        while (pad--)
            fputc(0, f);
        if (e->size)
            fwrite(e->data, 1, e->size, f);
        pad = (4 - (e->size % 4)) % 4;
        while (pad--)
            fputc(0, f);
    }
    /* trailer */
    fprintf(f, "070701%08X%08X%08X%08X%08X%08X%08X%08X%08X%08X"
               "%08X%08X%08X",
            0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 11, 0);
    fwrite("TRAILER!!!\0", 1, 11, f);
    {
        size_t pad = (4 - ((110 + 11) % 4)) % 4;
        while (pad--)
            fputc(0, f);
    }
}

static int cmd_inject(int argc, char **argv)
{
    const char *ramfs = NULL, *manifest = NULL, *out = NULL;
    int i;
    size_t len, mlen;
    uint8_t *buf, *mbuf;
    FILE *f;

    for (i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--ramfs"))
            ramfs = argval(argc, argv, &i, "--ramfs");
        else if (!strcmp(argv[i], "--manifest"))
            manifest = argval(argc, argv, &i, "--manifest");
        else if (!strcmp(argv[i], "--out"))
            out = argval(argc, argv, &i, "--out");
        else
            die("unknown inject argument", argv[i]);
    }
    if (!ramfs || !manifest || !out)
        die("inject needs --ramfs --manifest --out", NULL);
    buf = read_all(ramfs, &len);
    cpio_parse(buf, len);
    free(buf);
    mbuf = read_all(manifest, &mlen);
    cpio_add("manifest", 0100644, 0, 0, mbuf, (uint32_t)mlen);
    free(mbuf);
    f = fopen(out, "wb");
    if (!f)
        die("cannot write", out);
    cpio_write(f, out);
    fclose(f);
    printf("sevramfs: ramfs written: %zu entries\n", cpio_n);
    return 0;
}

/* ---------------------------------------------------------- */
/* measure                                                     */
/* ---------------------------------------------------------- */

static int cmd_measure(int argc, char **argv)
{
    const char *kernel = NULL, *ramfs = NULL, *cmdline = "";
    struct tinycsnp_boot_cfg cfg;
    size_t klen, rlen;
    uint8_t *k, *r, out[48];
    int i;

    memset(&cfg, 0, sizeof cfg);
    for (i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--kernel"))
            kernel = argval(argc, argv, &i, "--kernel");
        else if (!strcmp(argv[i], "--ramfs"))
            ramfs = argval(argc, argv, &i, "--ramfs");
        else if (!strcmp(argv[i], "--mem"))
            cfg.mem_size = strtoull(argval(argc, argv, &i, "--mem"),
                                    NULL, 0);
        else if (!strcmp(argv[i], "--rip"))
            cfg.entry_rip = strtoull(argval(argc, argv, &i, "--rip"),
                                     NULL, 0);
        else if (!strcmp(argv[i], "--rsp"))
            cfg.entry_rsp = strtoull(argval(argc, argv, &i, "--rsp"),
                                     NULL, 0);
        else if (!strcmp(argv[i], "--cr3"))
            cfg.entry_cr3 = strtoull(argval(argc, argv, &i, "--cr3"),
                                     NULL, 0);
        else if (!strcmp(argv[i], "--cmdline"))
            cmdline = argval(argc, argv, &i, "--cmdline");
        else
            die("unknown measure argument", argv[i]);
    }
    if (!kernel || !ramfs)
        die("measure needs --kernel --ramfs", NULL);
    cfg.cmdline = cmdline;
    k = read_all(kernel, &klen);
    r = read_all(ramfs, &rlen);
    if (tinycsnp_measure(k, klen, r, rlen, &cfg, out) != 0)
        die("measurement failed", NULL);
    printf("measurement ");
    hexout(stdout, out, 48);
    printf("\n");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr,
                "usage: sevramfs gen --root <dir> --out <manifest> "
                "--agent <path> --root-dev <dev> [--data-dev <dev>] "
                "[--exclude <prefix>]... [--module <spec>]... "
                "[--container <path>]...\n"
                "       sevramfs inject --ramfs <in.cpio> "
                "--manifest <file> --out <out.cpio>\n"
                "       sevramfs measure --kernel <img> --ramfs <cpio> "
                "--mem <n> --rip <n> --rsp <n> --cr3 <n> "
                "[--cmdline <s>]\n");
        return 2;
    }
    if (!strcmp(argv[1], "gen"))
        return cmd_gen(argc - 2, argv + 2);
    if (!strcmp(argv[1], "inject"))
        return cmd_inject(argc - 2, argv + 2);
    if (!strcmp(argv[1], "measure"))
        return cmd_measure(argc - 2, argv + 2);
    fprintf(stderr, "sevramfs: unknown subcommand: %s\n", argv[1]);
    return 2;
}
