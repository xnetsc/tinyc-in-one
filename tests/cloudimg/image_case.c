/* image_case.c - a user-style deployment program: build
 * the bootable deployment disk image through the
 * deployment interface (tools/tinycdeploy.h).
 *
 * The caller-side shape, same as the partition cases in
 * tests/deploy: this program implements the IO callbacks
 * (here with stdio streams, glue_stdio.c - the form that
 * compiles the same on every host), registers the unit's
 * files and the data partition's seed files as sources,
 * asks the library how large the image will be, prepares
 * a fresh target of that size with its own IO, and makes
 * one library call that drives the whole construction.
 * File policy is the caller's too: the program refuses
 * to overwrite an existing output file, because the file
 * is its own - the library only ever sees callbacks.
 *
 *   image_case <out.img> <aarch64|x86_64> <stub>
 *              <payload> <svcimg|-> <peerplan|->
 *              [NAME=path ...] [NAME=DIR ...]
 *
 * A seed's bytes come from its path; its directory-entry
 * time is the file's own modification time.  DIR records
 * a directory seed (no bytes).
 */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "tinycdeploy.h"
#include "glue.h"

#define MAX_SEEDS 16

static int exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

static int path_bytes(const char *path, uint64_t *out)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return -1;
    *out = (uint64_t)st.st_size;
    return 0;
}

/* The ESP is sized from the unit it must hold, with the
 * deployment library's 128 MiB default as its floor (the
 * peer suite's ESP is sized the same way since round
 * 239): the library's esp_bytes must be a whole number
 * of MiB, and the slack over the content covers the
 * FAT16 tables, the EFI and BOOT directory clusters and
 * per-file cluster rounding.  Content under the floor
 * yields exactly the default, so an image built from
 * small sources is unchanged. */
static int esp_for(uint64_t content, uint64_t *out)
{
    uint64_t esp = content + 4ull * 1024 * 1024;
    esp = (esp + 1024 * 1024 - 1) / (1024 * 1024) *
          (1024 * 1024);
    if (esp < 128ull * 1024 * 1024)
        esp = 128ull * 1024 * 1024;
    *out = esp;
    return 0;
}

int main(int argc, char **argv)
{
    struct deploy_glue *g = 0;
    struct tinyc_deploy_io io;
    struct tinyc_deploy_image_options o;
    struct tinyc_deploy_seed seeds[MAX_SEEDS];
    char seed_names[MAX_SEEDS][16];
    char err[512];
    uint64_t total = 0;
    int rc, i, nseeds = 0;

    if (argc < 7) {
        fprintf(stderr,
                "usage: image_case <out.img> "
                "<aarch64|x86_64> <stub> <payload> "
                "<svcimg|-> <peerplan|-> [NAME=path ...]\n");
        return 2;
    }
    if (exists(argv[1])) {
        fprintf(stderr,
                "image_case: %s already exists; refusing "
                "to overwrite (remove it first if a fresh "
                "image is wanted)\n", argv[1]);
        return 1;
    }
    if (glue_open_target(&g, argv[1], 0) != 0) {
        fprintf(stderr, "cannot create %s\n", argv[1]);
        return 1;
    }
    glue_add_source(g, argv[3]);                    /* stub */
    glue_add_source(g, argv[4]);                    /* payload */
    glue_add_source(g, strcmp(argv[5], "-") ? argv[5]
                                            : 0);   /* svcimg */
    glue_add_source(g, strcmp(argv[6], "-") ? argv[6]
                                            : 0);   /* peerplan */

    tinyc_deploy_image_options_defaults(&o);
    if (strcmp(argv[2], "aarch64") == 0)
        o.arch = TINYC_DEPLOY_AARCH64;
    else if (strcmp(argv[2], "x86_64") == 0)
        o.arch = TINYC_DEPLOY_X86_64;
    else {
        fprintf(stderr, "arch must be aarch64 or x86_64\n");
        glue_close(g);
        return 2;
    }
    {
        /* the unit the ESP must hold: stub, payload,
         * service image and plan (the last two may be
         * absent) */
        uint64_t content = 0, sz;
        int k;
        const char *unit[4];
        unit[0] = argv[3];
        unit[1] = argv[4];
        unit[2] = strcmp(argv[5], "-") ? argv[5] : 0;
        unit[3] = strcmp(argv[6], "-") ? argv[6] : 0;
        for (k = 0; k < 4; k++) {
            if (!unit[k])
                continue;
            if (path_bytes(unit[k], &sz) != 0) {
                fprintf(stderr, "cannot stat %s\n",
                        unit[k]);
                glue_close(g);
                return 1;
            }
            content += sz;
        }
        esp_for(content, &o.esp_bytes);
    }
    for (i = 7; i < argc; i++) {
        char *eq = strchr(argv[i], '=');
        const char *path;
        struct stat st;
        if (!eq || nseeds >= MAX_SEEDS) {
            fprintf(stderr, "bad seed argument %s\n",
                    argv[i]);
            glue_close(g);
            return 2;
        }
        if ((size_t)(eq - argv[i]) >= sizeof seed_names[0]) {
            fprintf(stderr, "seed name too long: %s\n",
                    argv[i]);
            glue_close(g);
            return 2;
        }
        memcpy(seed_names[nseeds], argv[i],
               (size_t)(eq - argv[i]));
        seed_names[nseeds][eq - argv[i]] = 0;
        path = eq + 1;
        seeds[nseeds].name = seed_names[nseeds];
        if (strcmp(path, "DIR") == 0) {
            seeds[nseeds].is_dir = 1;
            seeds[nseeds].mtime_unix = 0;
            glue_add_source(g, 0);
        } else {
            if (stat(path, &st) != 0) {
                fprintf(stderr, "cannot stat seed %s\n",
                        path);
                glue_close(g);
                return 1;
            }
            seeds[nseeds].is_dir = 0;
            seeds[nseeds].mtime_unix =
                (uint32_t)st.st_mtime;
            glue_add_source(g, path);
        }
        nseeds++;
    }
    o.seeds = seeds;
    o.seed_count = (size_t)nseeds;
    glue_fill_io(g, &io);

    rc = tinyc_deploy_image_size(&io, &o, &total, err,
                                 sizeof err);
    if (rc != TINYC_DEPLOY_OK) {
        fprintf(stderr, "image size failed (%d): %s\n",
                rc, err);
        glue_close(g);
        return 1;
    }
    if (glue_resize_target(g, (int64_t)total) != 0) {
        fprintf(stderr, "cannot size %s to %llu bytes\n",
                argv[1], (unsigned long long)total);
        glue_close(g);
        return 1;
    }
    rc = tinyc_deploy_build_image(&io, &o, err, sizeof err);
    if (rc != TINYC_DEPLOY_OK) {
        fprintf(stderr, "image build failed (%d): %s\n",
                rc, err);
        glue_close(g);
        return 1;
    }
    printf("IMAGE-OK %llu\n", (unsigned long long)total);
    glue_close(g);
    return 0;
}
