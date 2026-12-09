/* svc_shim.c - the testfs seam of tests/stdio/stdio.c,
 * bound to the framework's service client instead of the
 * stand-in fixture.
 *
 * tests/stdio/stdio.c is the round-151 acceptance payload and
 * runs here byte for byte unmodified: its one backend-specific
 * act is binding &testfs_ops, and this translation unit is
 * what testfs_ops resolves to in this suite.  Every entry
 * forwards to the service client's own operations table
 * (tinycsvc_fs_ops), so the payload's file legs run over the
 * service channel against the real filesystems on the
 * assigned disks.  Binding the client (its ops and the
 * framework's lifecycle gate) is the client's own lazy work,
 * triggered by the first forwarded call.
 *
 * testfs_image is the stand-in's backing-store dump surface;
 * the service backend has no in-process image to dump, so the
 * symbol carries a zero block and this suite verifies the
 * bytes where they actually live: on the disk images, decoded
 * host-side after the run.
 */
#include "testfs.h"
#include "tinycvirt-svc.h"

unsigned char testfs_image[3] = { 0, 0, 0 };
const unsigned testfs_image_size = 3;

static void *shim_open(const char *path, unsigned flags, int *err)
{
    return tinycsvc_fs_ops.open(path, flags, err);
}

static long shim_read(void *fh, void *buf, unsigned long n)
{
    return tinycsvc_fs_ops.read(fh, buf, n);
}

static long shim_write(void *fh, const void *buf, unsigned long n)
{
    return tinycsvc_fs_ops.write(fh, buf, n);
}

static long long shim_seek(void *fh, long long off, int whence)
{
    return tinycsvc_fs_ops.seek(fh, off, whence);
}

static int shim_close(void *fh)
{
    return tinycsvc_fs_ops.close(fh);
}

static int shim_stat(const char *path,
                     struct tinycplat_stdio_stat *st)
{
    return tinycsvc_fs_ops.stat(path, st);
}

static int shim_fstat(void *fh, struct tinycplat_stdio_stat *st)
{
    return tinycsvc_fs_ops.fstat(fh, st);
}

static void *shim_opendir(const char *path, int *err)
{
    return tinycsvc_fs_ops.opendir(path, err);
}

static int shim_readdir(void *dh, struct tinycplat_stdio_dirent *de)
{
    return tinycsvc_fs_ops.readdir(dh, de);
}

static long shim_telldir(void *dh)
{
    return tinycsvc_fs_ops.telldir(dh);
}

static int shim_seekdir(void *dh, long cookie)
{
    return tinycsvc_fs_ops.seekdir(dh, cookie);
}

static void shim_closedir(void *dh)
{
    tinycsvc_fs_ops.closedir(dh);
}

const struct tinycplat_stdio_fs_ops testfs_ops = {
    shim_open, shim_read, shim_write, shim_seek, shim_close,
    shim_stat, shim_fstat, shim_opendir, shim_readdir,
    shim_telldir, shim_seekdir, shim_closedir
};
