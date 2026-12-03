/*
 * dirent.c - the POSIX directory functions for the
 * win32 target: opendir, readdir, closedir, rewinddir,
 * seekdir, telldir and the wide _wopendir family.  The
 * headers declare them, but msvcrt.dll has no directory
 * stream surface; the runtime's find functions
 * (_findfirst64i32 and its kin, themselves implemented
 * in findstat.c over the exported 64-bit forms) are the
 * foundation, in the shape the header's DIR structure
 * prescribes: dd_dta holds the current entry, dd_stat
 * is the index of the next entry (0 = not started,
 * -1 = off the end) and dd_name holds the search
 * pattern.  dd_handle is a long, narrower than the
 * find handle, so the handle itself is kept in a slot
 * table and dd_handle carries the slot number plus one
 * (zero = no search in progress).  build.sh compiles
 * this file with the win32 cross compiler and merges
 * the object into libtcc1.a, which every program links.
 */
#include <dirent.h>
#include <io.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#define DIRENT_SLOTS 32

static intptr_t dirent_handles[DIRENT_SLOTS];
static intptr_t wdirent_handles[DIRENT_SLOTS];

static long slot_alloc(intptr_t *table, intptr_t handle)
{
    int i;
    for (i = 0; i < DIRENT_SLOTS; i++) {
        if (table[i] == 0) {
            table[i] = handle;
            return i + 1;
        }
    }
    return 0;
}

static intptr_t slot_handle(intptr_t *table, long slot)
{
    if (slot <= 0 || slot > DIRENT_SLOTS)
        return 0;
    return table[slot - 1];
}

static void slot_free(intptr_t *table, long slot)
{
    if (slot > 0 && slot <= DIRENT_SLOTS)
        table[slot - 1] = 0;
}

DIR *__cdecl opendir(const char *_Filename)
{
    DIR *dir;
    size_t len;
    DWORD attr;

    if (_Filename == NULL || _Filename[0] == '\0') {
        errno = ENOENT;
        return NULL;
    }
    attr = GetFileAttributesA(_Filename);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        errno = ENOENT;
        return NULL;
    }
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        errno = ENOTDIR;
        return NULL;
    }
    len = strlen(_Filename);
    dir = (DIR *) malloc(sizeof(DIR) + len + 3);
    if (dir == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    strcpy(dir->dd_name, _Filename);
    /* Append the search pattern, with a separator
     * unless the name already ends in one. */
    if (len > 0 && dir->dd_name[len - 1] != '\\'
        && dir->dd_name[len - 1] != '/') {
        dir->dd_name[len] = '\\';
        len++;
    }
    dir->dd_name[len] = '*';
    dir->dd_name[len + 1] = '\0';
    dir->dd_handle = 0;
    dir->dd_stat = 0;
    dir->dd_dir.d_name = dir->dd_dta.name;
    return dir;
}

struct dirent *__cdecl readdir(DIR *_Dir)
{
    intptr_t handle;

    if (_Dir == NULL) {
        errno = EINVAL;
        return NULL;
    }
    if (_Dir->dd_stat == -1)
        return NULL;
    if (_Dir->dd_stat == 0) {
        struct _finddata64i32_t *dta =
            (struct _finddata64i32_t *) &_Dir->dd_dta;
        intptr_t h = _findfirst64i32(_Dir->dd_name, dta);
        long slot;
        if (h == -1) {
            _Dir->dd_stat = -1;
            return NULL;
        }
        slot = slot_alloc(dirent_handles, h);
        if (slot == 0) {
            _findclose(h);
            _Dir->dd_stat = -1;
            errno = ENOMEM;
            return NULL;
        }
        _Dir->dd_handle = slot;
    } else {
        struct _finddata64i32_t *dta =
            (struct _finddata64i32_t *) &_Dir->dd_dta;
        handle = slot_handle(dirent_handles, _Dir->dd_handle);
        if (handle == 0 || _findnext64i32(handle, dta) != 0) {
            _Dir->dd_stat = -1;
            return NULL;
        }
    }
    _Dir->dd_stat++;
    _Dir->dd_dir.d_ino = 0;
    _Dir->dd_dir.d_reclen = 0;
    _Dir->dd_dir.d_namlen = (unsigned short) strlen(_Dir->dd_dta.name);
    _Dir->dd_dir.d_name = _Dir->dd_dta.name;
    return &_Dir->dd_dir;
}

int __cdecl closedir(DIR *_Dir)
{
    intptr_t handle;

    if (_Dir == NULL) {
        errno = EINVAL;
        return -1;
    }
    handle = slot_handle(dirent_handles, _Dir->dd_handle);
    if (handle != 0)
        _findclose(handle);
    slot_free(dirent_handles, _Dir->dd_handle);
    free(_Dir);
    return 0;
}

void __cdecl rewinddir(DIR *_Dir)
{
    intptr_t handle;

    if (_Dir == NULL)
        return;
    handle = slot_handle(dirent_handles, _Dir->dd_handle);
    if (handle != 0)
        _findclose(handle);
    slot_free(dirent_handles, _Dir->dd_handle);
    _Dir->dd_handle = 0;
    _Dir->dd_stat = 0;
}

long __cdecl telldir(DIR *_Dir)
{
    if (_Dir == NULL)
        return -1;
    return _Dir->dd_stat;
}

void __cdecl seekdir(DIR *_Dir, long _Pos)
{
    if (_Dir == NULL || _Pos < 0)
        return;
    if (_Pos == 0) {
        rewinddir(_Dir);
        return;
    }
    if (_Dir->dd_stat > _Pos || _Dir->dd_stat == -1)
        rewinddir(_Dir);
    while (_Dir->dd_stat != -1 && _Dir->dd_stat < _Pos) {
        if (readdir(_Dir) == NULL)
            break;
    }
}

/* The wide forms, over the wide find functions. */

_WDIR *__cdecl _wopendir(const wchar_t *_Filename)
{
    _WDIR *dir;
    size_t len;
    DWORD attr;

    if (_Filename == NULL || _Filename[0] == L'\0') {
        errno = ENOENT;
        return NULL;
    }
    attr = GetFileAttributesW(_Filename);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        errno = ENOENT;
        return NULL;
    }
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        errno = ENOTDIR;
        return NULL;
    }
    len = wcslen(_Filename);
    dir = (_WDIR *) malloc(sizeof(_WDIR)
        + (len + 3) * sizeof(wchar_t));
    if (dir == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    wcscpy(dir->dd_name, _Filename);
    if (len > 0 && dir->dd_name[len - 1] != L'\\'
        && dir->dd_name[len - 1] != L'/') {
        dir->dd_name[len] = L'\\';
        len++;
    }
    dir->dd_name[len] = L'*';
    dir->dd_name[len + 1] = L'\0';
    dir->dd_handle = 0;
    dir->dd_stat = 0;
    dir->dd_dir.d_name = dir->dd_dta.name;
    return dir;
}

struct _wdirent *__cdecl _wreaddir(_WDIR *_Dir)
{
    intptr_t handle;

    if (_Dir == NULL) {
        errno = EINVAL;
        return NULL;
    }
    if (_Dir->dd_stat == -1)
        return NULL;
    if (_Dir->dd_stat == 0) {
        struct _wfinddata64i32_t *dta =
            (struct _wfinddata64i32_t *) &_Dir->dd_dta;
        intptr_t h = _wfindfirst64i32(_Dir->dd_name, dta);
        long slot;
        if (h == -1) {
            _Dir->dd_stat = -1;
            return NULL;
        }
        slot = slot_alloc(wdirent_handles, h);
        if (slot == 0) {
            _findclose(h);
            _Dir->dd_stat = -1;
            errno = ENOMEM;
            return NULL;
        }
        _Dir->dd_handle = slot;
    } else {
        struct _wfinddata64i32_t *dta =
            (struct _wfinddata64i32_t *) &_Dir->dd_dta;
        handle = slot_handle(wdirent_handles, _Dir->dd_handle);
        if (handle == 0 || _wfindnext64i32(handle, dta) != 0) {
            _Dir->dd_stat = -1;
            return NULL;
        }
    }
    _Dir->dd_stat++;
    _Dir->dd_dir.d_ino = 0;
    _Dir->dd_dir.d_reclen = 0;
    _Dir->dd_dir.d_namlen = (unsigned short) wcslen(_Dir->dd_dta.name);
    _Dir->dd_dir.d_name = _Dir->dd_dta.name;
    return &_Dir->dd_dir;
}

int __cdecl _wclosedir(_WDIR *_Dir)
{
    intptr_t handle;

    if (_Dir == NULL) {
        errno = EINVAL;
        return -1;
    }
    handle = slot_handle(wdirent_handles, _Dir->dd_handle);
    if (handle != 0)
        _findclose(handle);
    slot_free(wdirent_handles, _Dir->dd_handle);
    free(_Dir);
    return 0;
}

void __cdecl _wrewinddir(_WDIR *_Dir)
{
    intptr_t handle;

    if (_Dir == NULL)
        return;
    handle = slot_handle(wdirent_handles, _Dir->dd_handle);
    if (handle != 0)
        _findclose(handle);
    slot_free(wdirent_handles, _Dir->dd_handle);
    _Dir->dd_handle = 0;
    _Dir->dd_stat = 0;
}

long __cdecl _wtelldir(_WDIR *_Dir)
{
    if (_Dir == NULL)
        return -1;
    return _Dir->dd_stat;
}

void __cdecl _wseekdir(_WDIR *_Dir, long _Pos)
{
    if (_Dir == NULL || _Pos < 0)
        return;
    if (_Pos == 0) {
        _wrewinddir(_Dir);
        return;
    }
    if (_Dir->dd_stat > _Pos || _Dir->dd_stat == -1)
        _wrewinddir(_Dir);
    while (_Dir->dd_stat != -1 && _Dir->dd_stat < _Pos) {
        if (_wreaddir(_Dir) == NULL)
            break;
    }
}
