/*
 * findstat.c - the find/stat width variants for the win32
 * target that msvcrt.dll does not export: the 64i32 forms
 * _wfindfirst64i32, _wfindnext64i32 and _wstat64i32, and
 * the 32-bit-time forms _findfirst32, _findnext32,
 * _findfirst32i64, _findnext32i64, _wfindfirst32,
 * _wfindnext32, _wfindfirst32i64, _wfindnext32i64,
 * _fstat32, _fstat32i64, _stat32, _stat32i64, _wstat32
 * and _wstat32i64.  The headers declare them, but the
 * runtime exports only the 64-bit forms (_findfirst64,
 * _wfindfirst64, _stat64, _fstat64 and their kin).  The
 * variants are therefore implemented here over those
 * forms, converting the result struct field by field
 * (the fields the variant's struct carries narrower -
 * the time fields, the size field, or both - are
 * narrowed from the 64-bit values).  build.sh compiles
 * this file with the win32 cross compiler and merges
 * the object into libtcc1.a, which every program links.
 */
#include <io.h>
#include <sys/stat.h>
#include <string.h>

intptr_t __cdecl _wfindfirst64i32(const wchar_t *_Filename,
    struct _wfinddata64i32_t *_FindData)
{
    struct _wfinddata64_t fd;
    intptr_t ret = _wfindfirst64(_Filename, &fd);
    if (ret != -1) {
        _FindData->attrib = fd.attrib;
        _FindData->time_create = fd.time_create;
        _FindData->time_access = fd.time_access;
        _FindData->time_write = fd.time_write;
        _FindData->size = (_fsize_t) fd.size;
        wcsncpy(_FindData->name, fd.name, 260);
    }
    return ret;
}

int __cdecl _wfindnext64i32(intptr_t _FindHandle,
    struct _wfinddata64i32_t *_FindData)
{
    struct _wfinddata64_t fd;
    int ret = _wfindnext64(_FindHandle, &fd);
    if (ret == 0) {
        _FindData->attrib = fd.attrib;
        _FindData->time_create = fd.time_create;
        _FindData->time_access = fd.time_access;
        _FindData->time_write = fd.time_write;
        _FindData->size = (_fsize_t) fd.size;
        wcsncpy(_FindData->name, fd.name, 260);
    }
    return ret;
}

int __cdecl _wstat64i32(const wchar_t *_Name,
    struct _stat64i32 *_Stat)
{
    struct _stat64 st;
    int ret = _wstat64(_Name, &st);
    if (ret == 0) {
        _Stat->st_dev = st.st_dev;
        _Stat->st_ino = st.st_ino;
        _Stat->st_mode = st.st_mode;
        _Stat->st_nlink = st.st_nlink;
        _Stat->st_uid = st.st_uid;
        _Stat->st_gid = st.st_gid;
        _Stat->st_rdev = st.st_rdev;
        _Stat->st_size = (_off_t) st.st_size;
        _Stat->st_atime = st.st_atime;
        _Stat->st_mtime = st.st_mtime;
        _Stat->st_ctime = st.st_ctime;
    }
    return ret;
}

/* The 32-bit-time find forms: the result structs carry
 * __time32_t time fields; the 32 forms also carry a
 * 32-bit size, the 32i64 forms a 64-bit size. */

intptr_t __cdecl _findfirst32(const char *_Filename,
    struct _finddata32_t *_FindData)
{
    struct __finddata64_t fd;
    intptr_t ret = _findfirst64(_Filename, &fd);
    if (ret != -1) {
        _FindData->attrib = fd.attrib;
        _FindData->time_create = (__time32_t) fd.time_create;
        _FindData->time_access = (__time32_t) fd.time_access;
        _FindData->time_write = (__time32_t) fd.time_write;
        _FindData->size = (_fsize_t) fd.size;
        strncpy(_FindData->name, fd.name, 260);
    }
    return ret;
}

int __cdecl _findnext32(intptr_t _FindHandle,
    struct _finddata32_t *_FindData)
{
    struct __finddata64_t fd;
    int ret = _findnext64(_FindHandle, &fd);
    if (ret == 0) {
        _FindData->attrib = fd.attrib;
        _FindData->time_create = (__time32_t) fd.time_create;
        _FindData->time_access = (__time32_t) fd.time_access;
        _FindData->time_write = (__time32_t) fd.time_write;
        _FindData->size = (_fsize_t) fd.size;
        strncpy(_FindData->name, fd.name, 260);
    }
    return ret;
}

intptr_t __cdecl _findfirst32i64(const char *_Filename,
    struct _finddata32i64_t *_FindData)
{
    struct __finddata64_t fd;
    intptr_t ret = _findfirst64(_Filename, &fd);
    if (ret != -1) {
        _FindData->attrib = fd.attrib;
        _FindData->time_create = (__time32_t) fd.time_create;
        _FindData->time_access = (__time32_t) fd.time_access;
        _FindData->time_write = (__time32_t) fd.time_write;
        _FindData->size = fd.size;
        strncpy(_FindData->name, fd.name, 260);
    }
    return ret;
}

int __cdecl _findnext32i64(intptr_t _FindHandle,
    struct _finddata32i64_t *_FindData)
{
    struct __finddata64_t fd;
    int ret = _findnext64(_FindHandle, &fd);
    if (ret == 0) {
        _FindData->attrib = fd.attrib;
        _FindData->time_create = (__time32_t) fd.time_create;
        _FindData->time_access = (__time32_t) fd.time_access;
        _FindData->time_write = (__time32_t) fd.time_write;
        _FindData->size = fd.size;
        strncpy(_FindData->name, fd.name, 260);
    }
    return ret;
}

intptr_t __cdecl _wfindfirst32(const wchar_t *_Filename,
    struct _wfinddata32_t *_FindData)
{
    struct _wfinddata64_t fd;
    intptr_t ret = _wfindfirst64(_Filename, &fd);
    if (ret != -1) {
        _FindData->attrib = fd.attrib;
        _FindData->time_create = (__time32_t) fd.time_create;
        _FindData->time_access = (__time32_t) fd.time_access;
        _FindData->time_write = (__time32_t) fd.time_write;
        _FindData->size = (_fsize_t) fd.size;
        wcsncpy(_FindData->name, fd.name, 260);
    }
    return ret;
}

int __cdecl _wfindnext32(intptr_t _FindHandle,
    struct _wfinddata32_t *_FindData)
{
    struct _wfinddata64_t fd;
    int ret = _wfindnext64(_FindHandle, &fd);
    if (ret == 0) {
        _FindData->attrib = fd.attrib;
        _FindData->time_create = (__time32_t) fd.time_create;
        _FindData->time_access = (__time32_t) fd.time_access;
        _FindData->time_write = (__time32_t) fd.time_write;
        _FindData->size = (_fsize_t) fd.size;
        wcsncpy(_FindData->name, fd.name, 260);
    }
    return ret;
}

intptr_t __cdecl _wfindfirst32i64(const wchar_t *_Filename,
    struct _wfinddata32i64_t *_FindData)
{
    struct _wfinddata64_t fd;
    intptr_t ret = _wfindfirst64(_Filename, &fd);
    if (ret != -1) {
        _FindData->attrib = fd.attrib;
        _FindData->time_create = (__time32_t) fd.time_create;
        _FindData->time_access = (__time32_t) fd.time_access;
        _FindData->time_write = (__time32_t) fd.time_write;
        _FindData->size = fd.size;
        wcsncpy(_FindData->name, fd.name, 260);
    }
    return ret;
}

int __cdecl _wfindnext32i64(intptr_t _FindHandle,
    struct _wfinddata32i64_t *_FindData)
{
    struct _wfinddata64_t fd;
    int ret = _wfindnext64(_FindHandle, &fd);
    if (ret == 0) {
        _FindData->attrib = fd.attrib;
        _FindData->time_create = (__time32_t) fd.time_create;
        _FindData->time_access = (__time32_t) fd.time_access;
        _FindData->time_write = (__time32_t) fd.time_write;
        _FindData->size = fd.size;
        wcsncpy(_FindData->name, fd.name, 260);
    }
    return ret;
}

/* The 32-bit-time stat forms, over the 64-bit forms. */

int __cdecl _fstat32(int _FileDes, struct _stat32 *_Stat)
{
    struct _stat64 st;
    int ret = _fstat64(_FileDes, &st);
    if (ret == 0) {
        _Stat->st_dev = st.st_dev;
        _Stat->st_ino = st.st_ino;
        _Stat->st_mode = st.st_mode;
        _Stat->st_nlink = st.st_nlink;
        _Stat->st_uid = st.st_uid;
        _Stat->st_gid = st.st_gid;
        _Stat->st_rdev = st.st_rdev;
        _Stat->st_size = (_off_t) st.st_size;
        _Stat->st_atime = (__time32_t) st.st_atime;
        _Stat->st_mtime = (__time32_t) st.st_mtime;
        _Stat->st_ctime = (__time32_t) st.st_ctime;
    }
    return ret;
}

int __cdecl _fstat32i64(int _FileDes, struct _stat32i64 *_Stat)
{
    struct _stat64 st;
    int ret = _fstat64(_FileDes, &st);
    if (ret == 0) {
        _Stat->st_dev = st.st_dev;
        _Stat->st_ino = st.st_ino;
        _Stat->st_mode = st.st_mode;
        _Stat->st_nlink = st.st_nlink;
        _Stat->st_uid = st.st_uid;
        _Stat->st_gid = st.st_gid;
        _Stat->st_rdev = st.st_rdev;
        _Stat->st_size = st.st_size;
        _Stat->st_atime = (__time32_t) st.st_atime;
        _Stat->st_mtime = (__time32_t) st.st_mtime;
        _Stat->st_ctime = (__time32_t) st.st_ctime;
    }
    return ret;
}

int __cdecl _stat32(const char *_Name, struct _stat32 *_Stat)
{
    struct _stat64 st;
    int ret = _stat64(_Name, &st);
    if (ret == 0) {
        _Stat->st_dev = st.st_dev;
        _Stat->st_ino = st.st_ino;
        _Stat->st_mode = st.st_mode;
        _Stat->st_nlink = st.st_nlink;
        _Stat->st_uid = st.st_uid;
        _Stat->st_gid = st.st_gid;
        _Stat->st_rdev = st.st_rdev;
        _Stat->st_size = (_off_t) st.st_size;
        _Stat->st_atime = (__time32_t) st.st_atime;
        _Stat->st_mtime = (__time32_t) st.st_mtime;
        _Stat->st_ctime = (__time32_t) st.st_ctime;
    }
    return ret;
}

int __cdecl _stat32i64(const char *_Name, struct _stat32i64 *_Stat)
{
    struct _stat64 st;
    int ret = _stat64(_Name, &st);
    if (ret == 0) {
        _Stat->st_dev = st.st_dev;
        _Stat->st_ino = st.st_ino;
        _Stat->st_mode = st.st_mode;
        _Stat->st_nlink = st.st_nlink;
        _Stat->st_uid = st.st_uid;
        _Stat->st_gid = st.st_gid;
        _Stat->st_rdev = st.st_rdev;
        _Stat->st_size = st.st_size;
        _Stat->st_atime = (__time32_t) st.st_atime;
        _Stat->st_mtime = (__time32_t) st.st_mtime;
        _Stat->st_ctime = (__time32_t) st.st_ctime;
    }
    return ret;
}

int __cdecl _wstat32(const wchar_t *_Name, struct _stat32 *_Stat)
{
    struct _stat64 st;
    int ret = _wstat64(_Name, &st);
    if (ret == 0) {
        _Stat->st_dev = st.st_dev;
        _Stat->st_ino = st.st_ino;
        _Stat->st_mode = st.st_mode;
        _Stat->st_nlink = st.st_nlink;
        _Stat->st_uid = st.st_uid;
        _Stat->st_gid = st.st_gid;
        _Stat->st_rdev = st.st_rdev;
        _Stat->st_size = (_off_t) st.st_size;
        _Stat->st_atime = (__time32_t) st.st_atime;
        _Stat->st_mtime = (__time32_t) st.st_mtime;
        _Stat->st_ctime = (__time32_t) st.st_ctime;
    }
    return ret;
}

int __cdecl _wstat32i64(const wchar_t *_Name, struct _stat32i64 *_Stat)
{
    struct _stat64 st;
    int ret = _wstat64(_Name, &st);
    if (ret == 0) {
        _Stat->st_dev = st.st_dev;
        _Stat->st_ino = st.st_ino;
        _Stat->st_mode = st.st_mode;
        _Stat->st_nlink = st.st_nlink;
        _Stat->st_uid = st.st_uid;
        _Stat->st_gid = st.st_gid;
        _Stat->st_rdev = st.st_rdev;
        _Stat->st_size = st.st_size;
        _Stat->st_atime = (__time32_t) st.st_atime;
        _Stat->st_mtime = (__time32_t) st.st_mtime;
        _Stat->st_ctime = (__time32_t) st.st_ctime;
    }
    return ret;
}
