#!/usr/bin/env python3
"""Generate the shipped Windows import definitions (.def files).

The Windows sysroot's link surface is a set of .def files:
vendor-tinycc/win32/lib/{kernel32,user32,gdi32,msvcrt,ws2_32,
advapi32,version,winspool,opengl32}.def and
libs-config/windows/compat/bcrypt.def.  winspool and opengl32
cover functions the shipped headers declare in the GDI domain
(DeviceCapabilities, the wglUseFont* family) that live in those
DLLs, not in gdi32.dll.
Each lists the named exports of one Windows system DLL; TCC's PE
linker binds a program's imports from these lists, so a name the
real DLL exports but the .def omits is a link failure for an
ordinary program, and a name the .def lists but the real DLL does
not export is an import the Windows loader cannot resolve.

The lists are therefore derived, never hand-edited, from two
recorded sources that transcribe the real DLLs' export tables,
minus a recorded table of names the real DLLs do not export
(NOT_EXPORTED_BY_REAL_DLL below):

  * the mingw-w64 import libraries (lib<dll>.a) of the system
    mingw-w64 installation (MINGW_LIBDIR, default
    /usr/x86_64-w64-mingw32/lib).  The mingw-w64 project builds
    those libraries from .def files it generates from the real
    Windows DLLs' export tables; the archive symbol index of
    each library is the exact __imp_ surface it records.
  * the Wine builds of the same DLLs (WINE_DLLDIR, default
    /usr/lib/x86_64-linux-gnu/wine/x86_64-windows): real PE
    binaries whose export directories are read directly.

A name enters a shipped .def when either source records it as a
named export of that DLL (ordinal-only exports cannot be
imported by name and never appear).  Names the previous
hand-carried lists held that neither source records -- Windows
9x-era thunk and callback names, 32-bit C++ manglings, the
debug-CRT family that lives in the debug DLLs, not in
msvcrt.dll -- are not exports of the current DLLs and are
dropped; the per-DLL summary printed on a write run counts them.

Usage:
  gen_win32_import_defs.py            regenerate the .def files
  gen_win32_import_defs.py --check    fail if a shipped file
                                      differs from the generated
                                      form (the freshness gate,
                                      cf. vendor-darwin's check)
"""
import os
import struct
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(
    os.path.abspath(__file__)), ".."))
MINGW_LIBDIR = os.environ.get("MINGW_LIBDIR",
                              "/usr/x86_64-w64-mingw32/lib")
WINE_DLLDIR = os.environ.get(
    "WINE_DLLDIR", "/usr/lib/x86_64-linux-gnu/wine/x86_64-windows")

# dll name -> shipped .def path (relative to the repo root)
DLLS = {
    "kernel32": "vendor-tinycc/win32/lib/kernel32.def",
    "user32": "vendor-tinycc/win32/lib/user32.def",
    "gdi32": "vendor-tinycc/win32/lib/gdi32.def",
    "msvcrt": "vendor-tinycc/win32/lib/msvcrt.def",
    "ws2_32": "vendor-tinycc/win32/lib/ws2_32.def",
    "advapi32": "vendor-tinycc/win32/lib/advapi32.def",
    "version": "vendor-tinycc/win32/lib/version.def",
    "winspool": "vendor-tinycc/win32/lib/winspool.def",
    "opengl32": "vendor-tinycc/win32/lib/opengl32.def",
    "bcrypt": "libs-config/windows/compat/bcrypt.def",
}

# dll name -> the library name a PE import binds to, where it
# differs from "<dll>.dll" (winspool is a .drv); the Wine build
# of the DLL is stored under this same file name.
LIBNAME = {"winspool": "winspool.drv"}

# Names one of the two sources records for a DLL that the
# real DLL does not export, read from the export tables of
# the real System32 DLLs (Windows Server 2025).  The mingw-w64
# index carries alias symbols whose import name in the real
# DLL is a different spelling (the C-runtime POSIX family:
# the index records strdup, the real msvcrt.dll exports
# _strdup), and the Wine builds export compatibility aliases
# and internal helpers the real DLLs do not (for example
# wine_get_dos_file_name in kernel32 and the Get*Interface
# helpers in bcrypt).  These names are subtracted from the
# union: a shipped .def lists only names the real DLL
# exports, and a symbol the .def does not list under its
# unprefixed spelling still binds through the PE linker's
# underscore-prefixed form where the DLL exports that form.
NOT_EXPORTED_BY_REAL_DLL = {
    "kernel32": frozenset([
        "_DebugOut", "_DebugPrintf", "BaseAttachCompleteThunk",
        "BaseCheckRunApp", "BaseCleanupAppcompatCache",
        "BaseInitAppcompatCache", "BasepCheckBadapp",
        "BaseProcessInitPostImport", "BaseProcessStart", "BaseThreadStart",
        "BaseVerifyUnicodeString", "CalloutOnFiberStack",
        "CloseSystemHandle", "ConsoleIMERoutine", "ConsoleSubst",
        "ConvertToGlobalHandle", "CopyExtendedContext",
        "CreateKernelThread", "CreateNlsSecurityDescriptor",
        "CreateSocketHandle", "CreateVirtualBuffer", "dprintf",
        "ExtendVirtualBuffer", "FreeVirtualBuffer",
        "GetCPFileNameFromRegistry", "GetDaylightFlag",
        "GetDefaultSortkeySize",
        "GetDynamicTimeZoneInformationEffectiveYears",
        "GetEnabledExtendedFeatures", "GetExtendedContextLength",
        "GetExtendedFeaturesMask", "GetHandleContext",
        "GetLinguistLangSize", "GetNlsSectionName", "GetProcessFlags",
        "GetProductName", "HeapCreateTagsW", "HeapExtend", "HeapQueryTagW",
        "HeapSetFlags", "HeapUsage", "InitializeExtendedContext",
        "InvalidateNLSCache", "IsTimeZoneRedirectionEnabled",
        "IsValidUILanguage", "LocateExtendedFeature",
        "LocateLegacyContext", "MakeCriticalSectionGlobal",
        "NlsConvertIntegerToString", "NlsEventDataDescCreate",
        "NlsResetProcessLocale", "NlsWriteEtwEvent", "NotifyNLSUserCache",
        "OpenDataFile", "QueryNumberOfEventLogRecords",
        "QueryOldestEventLogRecord", "QueryWin31IniFilesMappedToRegistry",
        "RegisterServiceProcess", "RegisterSysMsgHandler",
        "RegKrnGetGlobalState", "RegKrnInitialize",
        "ReinitializeCriticalSection", "SetConsoleCommandHistoryMode",
        "SetCPGlobal", "SetDaylightFlag", "SetExtendedFeaturesMask",
        "SetHandleContext", "TlsAllocInternal", "TlsFreeInternal",
        "TrimVirtualBuffer", "UninitializeCriticalSection",
        "ValidateLCType", "ValidateLocale",
        "VirtualBufferExceptionHandler", "WerpCleanupMessageMapping",
        "WerpNotifyLoadStringResource", "WerpNotifyLoadStringResourceEx",
        "WerpNotifyUseStringResource", "WerpStringLookup",
        "wine_get_dos_file_name", "wine_get_unix_file_name",
    ]),
    "user32": frozenset([
        "CalcChildScroll", "CharNextExW", "CharPrevExW",
        "ClientThreadConnect", "DeviceEventWorker", "DwmStartRedirection",
        "DwmStopRedirection", "EnumDisplayDeviceModesA",
        "EnumDisplayDeviceModesW", "GetMenuIndex", "IsProcess16Bit",
        "IsQueueAttached", "KillSystemTimer", "PlaySoundEvent",
        "RegisterManipulationThread", "RegisterNetworkCapabilities",
        "ResetDisplay", "ServerSetFunctionPointers",
        "SetConsoleReserveKeys", "SetImmersiveBackgroundWindow",
        "SetLogonNotifyWindow", "SetManipulationInputTarget",
        "SetSystemTimer", "UpdateWindowTransform", "UserSignalProc",
        "Win32PoolAllocationStats", "WNDPROC_CALLBACK",
    ]),
    "gdi32": frozenset([
        "ByeByeGDI", "DeviceCapabilitiesEx", "DxTrimNotificationListHead",
        "FreeImageColorMatcher", "GdiAssociateObject",
        "GdiClearStockObjectCache", "GdiCreateLocalBitmap",
        "GdiCreateLocalBrush", "GdiCreateLocalFont",
        "GdiCreateLocalPalette", "GdiCreateLocalRegion",
        "GdiDciBeginAccess", "GdiDciCreateOffscreenSurface",
        "GdiDciCreateOverlaySurface", "GdiDciCreatePrimarySurface",
        "GdiDciDestroySurface", "GdiDciDrawSurface", "GdiDciEndAccess",
        "GdiDciEnumSurface", "GdiDciInitialize", "GdiDciSetClipList",
        "GdiDciSetDestination", "GdiDeleteLocalObject",
        "GdiGetLocalBitmap", "GdiIsTrackingEnabled", "GdiWinWatchClose",
        "GdiWinWatchDidStatusChange", "GdiWinWatchGetClipList",
        "GdiWinWatchOpen", "GetCharWidthWOW", "GetFontResourceInfo",
        "LoadImageColorMatcherA", "LoadImageColorMatcherW",
        "pfnRealizePalette", "pfnSelectPalette", "pstackConnect",
        "semDxTrimNotification", "SetObjectOwner", "UpdateICMRegKey",
    ]),
    "msvcrt": frozenset([
        "$I10_OUTPUT", "__acrt_iob_func", "__CxxDetectRethrow",
        "__CxxExceptionFilter", "__CxxQueryExceptionSize",
        "__CxxRegisterExceptionObject", "__CxxUnregisterExceptionObject",
        "__get_app_type", "__lc_collate", "__ms_fprintf", "__ms_fscanf",
        "__ms_fwprintf", "__ms_fwscanf", "__ms_printf", "__ms_scanf",
        "__ms_sprintf", "__ms_sscanf", "__ms_swprintf", "__ms_swscanf",
        "__ms_vfprintf", "__ms_vfwprintf", "__ms_vprintf", "__ms_vsprintf",
        "__ms_vswprintf", "__ms_vwprintf", "__ms_wprintf", "__ms_wscanf",
        "__p___argv", "__p__acmdln", "__p__commode", "__p__fmode",
        "__p__wcmdln", "_abnormal_termination", "_atoll_l",
        "_configthreadlocale", "_execute_onexit_table", "_findfirst32",
        "_findfirst64i32", "_findnext32", "_findnext64i32", "_fpieee_flt",
        "_fstat64i32", "_ftelli64", "_ftime_s",
        "_get_invalid_parameter_handler", "_get_tzname", "_getdllprocaddr",
        "_heapadd", "_heapused", "_initialize_onexit_table", "_loaddll",
        "_lock_file", "_register_onexit_function",
        "_register_thread_local_exe_atexit_callback",
        "_set_invalid_parameter_handler", "_set_purecall_handler",
        "_set_SSE2_enable", "_stat64i32", "_strtoimax_l", "_strtoll_l",
        "_strtoull_l", "_strtoumax_l", "_unloaddll", "_unlock_file",
        "_vscprintf_p", "_vscwprintf_p", "_vswprintf_p", "_wfindfirst32",
        "_wfindfirst64i32", "_wfindnext64i32", "_wstat64i32", "access",
        "atoll", "chdir", "chgsign", "chmod", "chsize", "close", "creat",
        "cwait", "daylight", "dup", "dup2", "ecvt", "eof", "execl",
        "execle", "execlp", "execlpe", "execv", "execve", "execvp",
        "execvpe", "fcvt", "fdopen", "fgetchar", "fgetwchar", "filelength",
        "fileno", "finite", "fpclass", "fputchar", "fputwchar", "frexpf",
        "gcvt", "getch", "getche", "getcwd", "getpid", "getw", "heapwalk",
        "hypot", "imaxabs", "imaxdiv", "isascii", "isatty", "iscsym",
        "iscsymf", "itoa", "j0", "j1", "jn", "kbhit", "lfind", "llabs",
        "lldiv", "lsearch", "lseek", "ltoa", "memccpy", "memicmp", "mkdir",
        "mktemp", "nextafter", "open", "pclose", "popen", "putch",
        "putenv", "putw", "read", "rmdir", "rmtmp", "searchenv", "setmode",
        "snwprintf", "sopen", "spawnl", "spawnle", "spawnlp", "spawnlpe",
        "spawnv", "spawnve", "spawnvp", "spawnvpe", "strcasecmp",
        "strcmpi", "strdup", "stricmp", "stricoll", "strlwr",
        "strncasecmp", "strnicmp", "strnset", "strrev", "strset",
        "strtoimax", "strtoll", "strtoull", "strtoumax", "strupr", "swab",
        "tell", "tempnam", "timezone", "toascii", "tzname", "tzset",
        "umask", "ungetch", "unlink", "vsnprintf_s", "vsnwprintf",
        "wcscmpi", "wcsdup", "wcsicmp", "wcsicoll", "wcslwr", "wcsnicmp",
        "wcsnset", "wcsrev", "wcsset", "wcsupr", "wmemcpy_s", "wmemmove_s",
        "wpopen", "write", "y0", "y1", "yn",
    ]),
    "ws2_32": frozenset([
        "WSCInstallProviderAndChains",
    ]),
    "advapi32": frozenset([
        "ElfBackupEventLogFileA", "ElfBackupEventLogFileW",
        "ElfChangeNotify", "ElfClearEventLogFileA",
        "ElfClearEventLogFileW", "ElfCloseEventLog",
        "ElfDeregisterEventSource", "ElfDeregisterEventSourceW",
        "ElfFlushEventLog", "ElfNumberOfRecords", "ElfOldestRecord",
        "ElfOpenBackupEventLogA", "ElfOpenBackupEventLogW",
        "ElfOpenEventLogA", "ElfOpenEventLogW", "ElfReadEventLogA",
        "ElfReadEventLogW", "ElfRegisterEventSourceA",
        "ElfRegisterEventSourceW", "ElfReportEventA",
        "ElfReportEventAndSourceW", "ElfReportEventW", "EnumServiceGroupA",
        "EtwLogSysConfigExtension", "GetMangledSiteSid",
        "GetSiteSidFromToken", "I_ScSetServiceBit", "IsProcessRestricted",
        "LookupAccountSidLocalA", "LookupAccountSidLocalW",
        "LsaRegisterPolicyChangeNotification",
        "LsaUnregisterPolicyChangeNotification", "ord_1000",
        "QueryWindows31FilesMigration", "RegRemapPreDefKey",
        "SaferiReplaceProcessThreadTokens",
        "SynchronizeWindows31FilesAndWindowsNTRegistry",
        "WdmWmiServiceMain", "WmiCloseTraceWithCursor",
        "WmiConvertTimestamp", "WmiGetFirstTraceOffset", "WmiGetNextEvent",
        "WmiGetTraceHeader", "WmiOpenTraceWithCursor",
        "WmiParseTraceEvent", "Wow64Win32ApiEntry",
    ]),
    "version": frozenset([
        "VerQueryValueIndexA", "VerQueryValueIndexW",
    ]),
    "winspool": frozenset([
        "ConvertAnsiDevModeToUnicodeDevMode",
        "ConvertUnicodeDevModeToAnsiDevMode", "SetAllocFailCount",
        "SpoolerInit",
    ]),
    "bcrypt": frozenset([
        "GetAsymmetricEncryptionInterface", "GetCipherInterface",
        "GetHashInterface", "GetRngInterface",
        "GetSecretAgreementInterface", "GetSignatureInterface",
    ]),
}

HEADER = ("; Import definition for {lib} -- generated by\n"
          "; tools/gen_win32_import_defs.py from the mingw-w64\n"
          "; import libraries and the Wine DLL export tables.\n"
          "; Do not edit by hand; regenerate instead.\n")


def mingw_exports(dll):
    """The __imp_ symbol set of lib<dll>.a, read from the ar
    symbol index (the archive's first member): the surface the
    mingw-w64 project records for the real DLL."""
    path = os.path.join(MINGW_LIBDIR, "lib%s.a" % dll)
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"!<arch>\n":
        raise SystemExit("%s: not an ar archive" % path)
    # first member header: 60 bytes from offset 8
    name = data[8:24].decode("ascii").strip()
    size = int(data[8 + 48:8 + 58].decode("ascii").strip())
    if name not in ("/", "/SYM64/"):
        raise SystemExit("%s: first member is %r, not the symbol "
                         "index" % (path, name))
    body = data[68:68 + size]
    if name == "/SYM64/":
        count = struct.unpack_from("<Q", body, 0)[0]
        strtab = body[8 + 8 * count:]
    else:
        count = struct.unpack_from(">I", body, 0)[0]
        strtab = body[4 + 4 * count:]
    names = set()
    for raw in strtab.split(b"\0"):
        if not raw:
            continue
        sym = raw.decode("ascii")
        if sym.startswith("__imp_"):
            names.add(sym[len("__imp_"):])
    if not names:
        raise SystemExit("%s: no __imp_ symbols in index" % path)
    return names


def wine_exports(dll):
    """The named exports of Wine's build of the DLL, read from
    the PE export directory's name pointer table."""
    path = os.path.join(WINE_DLLDIR,
                        LIBNAME.get(dll, "%s.dll" % dll))
    with open(path, "rb") as f:
        d = f.read()
    if d[:2] != b"MZ":
        raise SystemExit("%s: not a PE file" % path)
    pe = struct.unpack_from("<I", d, 0x3c)[0]
    if d[pe:pe + 4] != b"PE\0\0":
        raise SystemExit("%s: no PE signature" % path)
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    optsz = struct.unpack_from("<H", d, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", d, opt)[0]
    dd = opt + (112 if magic == 0x20b else 96)
    erva, _esz = struct.unpack_from("<II", d, dd)
    secs = []
    soff = opt + optsz
    for i in range(nsec):
        o = soff + 40 * i
        vsz, va, rsz, roff = struct.unpack_from("<IIII", d, o + 8)
        secs.append((va, max(vsz, rsz), roff))

    def r2o(rva):
        for va, sz, roff in secs:
            if va <= rva < va + sz:
                return roff + (rva - va)
        raise SystemExit("%s: RVA %#x outside sections" % (path, rva))

    eo = r2o(erva)
    (_flags, _ts, _maj, _minv, _name_rva, _base, _nfunc, nname,
     _funcs_rva, names_rva, _ords_rva) = struct.unpack_from(
        "<IIHHIIIIIII", d, eo)
    out = set()
    for i in range(nname):
        nrva = struct.unpack_from("<I", d, r2o(names_rva) + 4 * i)[0]
        no = r2o(nrva)
        end = d.index(b"\0", no)
        out.add(d[no:end].decode("ascii"))
    return out


def shipped_names(path):
    names = set()
    if not os.path.exists(path):
        return names
    on = False
    with open(path) as f:
        for line in f:
            line = line.strip()
            if line == "EXPORTS":
                on = True
                continue
            if on and line and not line.startswith(";"):
                names.add(line.split()[0])
    return names


def render(dll, names):
    lib = LIBNAME.get(dll, "%s.dll" % dll)
    lines = [HEADER.format(lib=lib),
             "LIBRARY %s" % lib, "", "EXPORTS"]
    lines += sorted(names, key=lambda n: (n.lower(), n))
    return "\n".join(lines) + "\n"


def main():
    check = "--check" in sys.argv[1:]
    drift = 0
    for dll, rel in sorted(DLLS.items()):
        path = os.path.join(ROOT, rel)
        m = mingw_exports(dll)
        w = wine_exports(dll)
        names = (m | w) - NOT_EXPORTED_BY_REAL_DLL.get(
            dll, frozenset())
        old = shipped_names(path)
        text = render(dll, names)
        if check:
            cur = ""
            if os.path.exists(path):
                with open(path) as f:
                    cur = f.read()
            if cur != text:
                drift += 1
                print("%s: DRIFT (shipped %d names, generated %d)"
                      % (rel, len(old), len(names)))
            else:
                print("%s: fresh (%d names)" % (rel, len(names)))
        else:
            with open(path, "w") as f:
                f.write(text)
            print("%s: %d names (mingw %d, wine %d, union %d, "
                  "not-real %d; added %d, dropped %d)"
                  % (rel, len(names), len(m), len(w), len(m | w),
                     len(m | w) - len(names),
                     len(names - old), len(old - names)))
    if check and drift:
        print("gen_win32_import_defs: %d file(s) differ from the "
              "generated form" % drift)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
