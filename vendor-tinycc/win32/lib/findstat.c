/*
 * findstat.c - the 64i32 find/stat variants for the win32
 * target: _wfindfirst64i32, _wfindnext64i32 and
 * _wstat64i32.  The headers declare them, but the target
 * runtime (msvcrt.dll) exports no entry point under these
 * names; it exports the 64-bit-size forms _wfindfirst64,
 * _wfindnext64 and _wstat64.  The variants are therefore
 * implemented here over those forms, converting the
 * result struct field by field (the file size narrows
 * from 64 to 32 bits, the form the 64i32 structs carry).
 * build.sh compiles this file with the win32 cross
 * compiler and merges the object into libtcc1.a, which
 * every program links.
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
