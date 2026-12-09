/* dirent.h - directory enumeration for cpu-only (flat)
 * targets, over the filesystem bound to the stdio surface
 * (tinycplat-stdio.h).  A DIR is the enumeration ledger: the
 * binding handle plus the current entry, public in the
 * platform header like every other state object here. */
#ifndef TINYCPLAT_STDIO_DIRENT_H
#define TINYCPLAT_STDIO_DIRENT_H

#include "tinycplat-stdio.h"

typedef struct tinycplat_stdio_dir DIR;

struct dirent {
    unsigned long long d_ino;   /* 0 when the fs does not carry it */
    unsigned char d_type;       /* DT_* below */
    char d_name[TINYCPLAT_STDIO_NAME_MAX];
};

#define DT_UNKNOWN TINYCPLAT_STDIO_DT_UNKNOWN
#define DT_REG     TINYCPLAT_STDIO_DT_FILE
#define DT_DIR     TINYCPLAT_STDIO_DT_DIR

DIR *opendir(const char *path);
struct dirent *readdir(DIR *d);
int closedir(DIR *d);
void rewinddir(DIR *d);
long telldir(DIR *d);
void seekdir(DIR *d, long cookie);

#endif /* TINYCPLAT_STDIO_DIRENT_H */
