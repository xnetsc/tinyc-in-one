/* UEFI entry stub for the tinycplat flat payloads - the UEFI
 * variant of the boot stub family (round 148).
 *
 * The other variants are hand assembly because they run
 * before any C environment exists: the BIOS stub climbs the
 * CPU modes itself, the -kernel stubs drop an exception level.
 * This variant runs inside a mode the firmware has already
 * established - a UEFI application is entered in exactly the
 * mode the flat contract assumes (x86_64: long mode;
 * aarch64: EL1) with a stack and a C calling convention - so
 * the stub is C, and only the final stack switch is assembly
 * (uefi-trampoline-*.S), the same place the family's assembly
 * always lived: the boundary compiled code cannot cross.
 *
 * What the stub does, in order:
 *   1. finds the payload file next to itself on the boot
 *      volume (see "payload location" below) and places its
 *      bytes at the architecture's flat link base with
 *      AllocatePages(AllocateAddress, EfiLoaderCode);
 *   1a. if a service image ("svcimg.bin") sits next to the
 *      payload, loads it whole into loader data pages and
 *      records its address and size in the handoff's
 *      svc_image fields - the payload itself never carries
 *      the service image; an absent file leaves the fields
 *      zero, it is not an error;
 *   2. records the GOP framebuffer (base, geometry, pitch,
 *      pixel format) and the ACPI RSDP from the configuration
 *      table;
 *   3. takes the final memory map and ExitBootServices with
 *      its key, converting the map into the platform
 *      library's normalised handoff entries as it goes;
 *   4. packs everything into the one struct tinycplat_bootinfo
 *      every entry variant fills, switches to its own stack,
 *      masks interrupts and enters the payload base the way a
 *      function is called, the bootinfo pointer as the first
 *      argument - the same entry contract as every variant.
 *
 * Payload location (the named choice): the payload is the
 * file "payload.bin" in the stub's own directory on the
 * volume the stub itself was loaded from - the directory is
 * recovered from the stub's LoadedImage FilePath, the volume
 * from its DeviceHandle.  A boot volume therefore carries
 * BOOTX64.EFI / BOOTAA64.EFI under \EFI\BOOT and payload.bin
 * beside it; no sectors, no embedding, no second image format.
 * If the FilePath carries no file-path node, the stub falls
 * back to \payload.bin at the volume root.
 *
 * Return disposition: the payload may return.  Boot services
 * are gone by then, so the stub reports the result the way
 * the rest of the stub family does in the environments it
 * runs in - x86_64: the isa-debug-exit port the BIOS stub
 * uses; aarch64: the semihosting SYS_EXIT the -kernel stub
 * uses - and powers the machine off through RuntimeServices
 * when neither applies.
 *
 * Built once with the host clang/lld as a PE32+ EFI
 * application (see run_tests.sh for the recipe); the binary
 * is a prebuilt member of the stub family, not something a
 * payload build produces.
 */
#include <stdint.h>
#include <stddef.h>
/* The handoff structure comes from the platform library's own
 * header, by relative path - deliberately NOT through an
 * include path that also carries the freestanding <stdint.h>:
 * that header is written for the LP64 flat targets, and this
 * stub is compiled for the LLP64 PE target, where its
 * uint64_t (unsigned long) would silently shrink to 32 bits.
 * Here <stdint.h> is the compiler's, and the structure below
 * is filled field by field from it. */
#include "../../../freestanding-include/tinycplat.h"
#include "../../../freestanding-include/tinycsvc-peer.h"
#include "../../../freestanding-include/tinycsvc-pipe.h"

/* ---------------------------------------------------------------- */
/* UEFI surface (own definitions; layouts are the spec's)            */

typedef uint64_t UINTN;
typedef uint64_t EFI_STATUS;
typedef void *EFI_HANDLE;
typedef uint16_t CHAR16;

#define EFI_SUCCESS 0
#define EFI_ERR(n) (0x8000000000000000ull | (uint64_t)(n))
#define EFI_INVALID_PARAMETER EFI_ERR(2)
#define EFI_BUFFER_TOO_SMALL EFI_ERR(5)
#define EFI_NOT_FOUND EFI_ERR(14)

typedef struct {
    uint32_t Data1;
    uint16_t Data2, Data3;
    uint8_t Data4[8];
} EFI_GUID;

typedef struct {
    uint64_t Signature;
    uint32_t Revision, HeaderSize, CRC32, Reserved;
} EFI_TABLE_HEADER;

typedef struct {
    uint32_t Type;
    uint32_t Pad;
    uint64_t PhysicalStart, VirtualStart, NumberOfPages, Attribute;
} EFI_MEMORY_DESCRIPTOR;

typedef enum {
    AllocateAnyPages, AllocateMaxAddress, AllocateAddress, MaxAllocateType
} EFI_ALLOCATE_TYPE;

typedef enum {
    EfiReservedMemoryType, EfiLoaderCode, EfiLoaderData,
    EfiBootServicesCode, EfiBootServicesData, EfiRuntimeServicesCode,
    EfiRuntimeServicesData, EfiConventionalMemory, EfiUnusableMemory,
    EfiACPIReclaimMemory, EfiACPIMemoryNVS, EfiMemoryMappedIO,
    EfiMemoryMappedIOPortSpace, EfiPalCode, EfiPersistentMemory,
    EfiUnacceptedMemoryType, EfiMaxMemoryType
} EFI_MEMORY_TYPE;

struct EFI_BOOT_SERVICES;
struct EFI_SYSTEM_TABLE;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *RaiseTPL, *RestoreTPL;
    EFI_STATUS (*AllocatePages)(EFI_ALLOCATE_TYPE, EFI_MEMORY_TYPE,
                                UINTN, uint64_t *);
    EFI_STATUS (*FreePages)(uint64_t, UINTN);
    EFI_STATUS (*GetMemoryMap)(UINTN *, EFI_MEMORY_DESCRIPTOR *,
                               UINTN *, UINTN *, uint32_t *);
    EFI_STATUS (*AllocatePool)(EFI_MEMORY_TYPE, UINTN, void **);
    EFI_STATUS (*FreePool)(void *);
    void *CreateEvent, *SetTimer, *WaitForEvent, *SignalEvent,
         *CloseEvent, *CheckEvent;
    EFI_STATUS (*InstallProtocolInterface)(void);
    void *ReinstallProtocolInterface;
    EFI_STATUS (*UninstallProtocolInterface)(void);
    EFI_STATUS (*HandleProtocol)(EFI_HANDLE, EFI_GUID *, void **);
    void *Reserved;
    void *RegisterProtocolNotify, *LocateHandle, *LocateDevicePath,
         *InstallConfigurationTable;
    void *LoadImage, *StartImage, *Exit, *UnloadImage;
    EFI_STATUS (*ExitBootServices)(EFI_HANDLE, UINTN);
    void *GetNextMonotonicCount;
    EFI_STATUS (*Stall)(UINTN);
    EFI_STATUS (*SetWatchdogTimer)(UINTN, uint64_t, UINTN, CHAR16 *);
    EFI_STATUS (*ConnectController)(EFI_HANDLE, void *, void *, uint8_t);
    void *DisconnectController;
    EFI_STATUS (*OpenProtocol)(void);
    void *CloseProtocol, *OpenProtocolInformation, *ProtocolsPerHandle;
    EFI_STATUS (*LocateHandleBuffer)(int, EFI_GUID *, void *, UINTN *,
                                     EFI_HANDLE **);
    EFI_STATUS (*LocateProtocol)(EFI_GUID *, void *, void **);
    void *InstallMultipleProtocolInterfaces,
         *UninstallMultipleProtocolInterfaces, *CalculateCrc32,
         *CopyMem, *SetMem, *CreateEventEx;
} EFI_BOOT_SERVICES;

typedef enum {
    EfiResetCold, EfiResetWarm, EfiResetShutdown, EfiResetPlatformSpecific
} EFI_RESET_TYPE;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *GetTime, *SetTime, *GetWakeupTime, *SetWakeupTime,
         *SetVirtualAddressMap, *ConvertPointer, *GetVariable,
         *GetNextVariableName, *SetVariable, *GetNextHighMonotonicCount;
    void (*ResetSystem)(EFI_RESET_TYPE, EFI_STATUS, UINTN, void *);
    void *UpdateCapsule, *QueryCapsuleCapabilities, *QueryVariableInfo;
} EFI_RUNTIME_SERVICES;

typedef struct {
    EFI_GUID VendorGuid;
    void *VendorTable;
} EFI_CONFIGURATION_TABLE;

typedef struct EFI_SYSTEM_TABLE {
    EFI_TABLE_HEADER Hdr;
    CHAR16 *FirmwareVendor;
    uint32_t FirmwareRevision, _pad;
    EFI_HANDLE ConsoleInHandle;
    void *ConIn;
    EFI_HANDLE ConsoleOutHandle;
    struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;
    EFI_HANDLE StandardErrorHandle;
    struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *StdErr;
    EFI_RUNTIME_SERVICES *RuntimeServices;
    EFI_BOOT_SERVICES *BootServices;
    UINTN NumberOfTableEntries;
    EFI_CONFIGURATION_TABLE *ConfigurationTable;
} EFI_SYSTEM_TABLE;

typedef struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    EFI_STATUS (*Reset)(struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *, int);
    EFI_STATUS (*OutputString)(struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *,
                               const CHAR16 *);
    void *TestString, *QueryMode, *SetMode, *SetAttribute, *ClearScreen,
         *SetCursorPosition, *EnableCursor, *Mode;
} EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;

typedef struct {
    uint8_t Type, SubType;
    uint16_t Length;
} EFI_DEVICE_PATH_PROTOCOL;

typedef struct {
    uint32_t Revision, _pad0;
    EFI_HANDLE ParentHandle;
    EFI_SYSTEM_TABLE *SystemTable;
    EFI_HANDLE DeviceHandle;
    EFI_DEVICE_PATH_PROTOCOL *FilePath;
    void *Reserved;
    uint32_t LoadOptionsSize, _pad1;
    void *LoadOptions;
    uint64_t ImageBase;
    UINTN ImageSize;
    EFI_MEMORY_TYPE ImageCodeType, ImageDataType;
    void *Unload;
} EFI_LOADED_IMAGE_PROTOCOL;

typedef struct EFI_FILE_PROTOCOL EFI_FILE_PROTOCOL;
typedef struct {
    uint64_t Revision;
    EFI_STATUS (*OpenVolume)(void *, EFI_FILE_PROTOCOL **);
} EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;

#define EFI_FILE_MODE_READ 0x0000000000000001ull

struct EFI_FILE_PROTOCOL {
    uint64_t Revision;
    EFI_STATUS (*Open)(EFI_FILE_PROTOCOL *, EFI_FILE_PROTOCOL **,
                       CHAR16 *, uint64_t, uint64_t);
    EFI_STATUS (*Close)(EFI_FILE_PROTOCOL *);
    EFI_STATUS (*Delete)(EFI_FILE_PROTOCOL *);
    EFI_STATUS (*Read)(EFI_FILE_PROTOCOL *, UINTN *, void *);
    EFI_STATUS (*Write)(EFI_FILE_PROTOCOL *, UINTN *, const void *);
    EFI_STATUS (*GetPosition)(EFI_FILE_PROTOCOL *, uint64_t *);
    EFI_STATUS (*SetPosition)(EFI_FILE_PROTOCOL *, uint64_t);
    EFI_STATUS (*GetInfo)(EFI_FILE_PROTOCOL *, EFI_GUID *, UINTN *, void *);
    EFI_STATUS (*SetInfo)(EFI_FILE_PROTOCOL *, EFI_GUID *, UINTN *,
                          const void *);
    EFI_STATUS (*Flush)(EFI_FILE_PROTOCOL *);
};

typedef struct {
    uint64_t Size, FileSize, PhysicalSize;
    char CreateTime[16], LastAccessTime[16], ModificationTime[16];
    uint64_t Attribute;
    CHAR16 FileName[64];
} EFI_FILE_INFO;

typedef struct {
    uint32_t Version, HorizontalResolution, VerticalResolution,
             PixelFormat;
    uint32_t RedMask, GreenMask, BlueMask, ReservedMask;
    uint32_t PixelsPerScanLine;
} EFI_GRAPHICS_OUTPUT_MODE_INFORMATION;

typedef struct {
    uint32_t MaxMode, Mode;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;
    UINTN SizeOfInfo;
    uint64_t FrameBufferBase;
    UINTN FrameBufferSize;
} EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE;

typedef struct s_gop EFI_GRAPHICS_OUTPUT_PROTOCOL;
struct s_gop {
    void *QueryMode;
    EFI_STATUS (*SetMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL *, uint32_t);
    void *Blt;
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE *Mode;
};

static const EFI_GUID guid_loaded_image =
    { 0x5B1B31A1, 0x9562, 0x11D2, { 0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } };
static const EFI_GUID guid_sfs =
    { 0x964E5B22, 0x6459, 0x11D2, { 0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } };
static const EFI_GUID guid_file_info =
    { 0x09576E92, 0x6D3F, 0x11D2, { 0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } };
static const EFI_GUID guid_gop =
    { 0x9042A9DE, 0x23DC, 0x4A38, { 0x96, 0xFB, 0x7A, 0xDE, 0xD0, 0x80, 0x51, 0x6A } };
static const EFI_GUID guid_acpi2 =
    { 0x8868E871, 0xE4F1, 0x11D3, { 0xBC, 0x22, 0x00, 0x80, 0xC7, 0x3C, 0x88, 0x81 } };
static const EFI_GUID guid_acpi1 =
    { 0xEB9D2D30, 0x2D88, 0x11D3, { 0x9A, 0x16, 0x00, 0x90, 0x27, 0x3F, 0xC1, 0x4D } };

/* ---------------------------------------------------------------- */
/* the stub proper                                                   */

#if defined(__x86_64__)
# define PAYLOAD_BASE 0x100000ull
#elif defined(__aarch64__)
# define PAYLOAD_BASE 0x40100000ull
#else
# error "uefi-stub: no payload base for this architecture"
#endif

static EFI_SYSTEM_TABLE *gST;
static EFI_BOOT_SERVICES *gBS;

static void print(const CHAR16 *s)
{
    if (gST && gST->ConOut)
        gST->ConOut->OutputString(gST->ConOut, s);
}

/* the peer sequence's report lines: the boot facts the
 * flat side verifies from this stub's own mouth.  On
 * x86_64 they go to the serial port directly, not through
 * the firmware console: the console's serial terminal
 * drops burst output when its timed UART writes expire
 * under load - measured on the peer harness, whole lines
 * of this sequence missing from the serial transcript
 * while the same console stream reached the virtio
 * console whole and the flat payload's own UART writes,
 * which poll without a timeout, never lost a byte.  The
 * direct writer below polls the UART the same way, so a
 * report line is on the wire whatever the host's load.
 * The serial port is the operator console this design
 * hands to the flat side; the report belongs on it.  On
 * aarch64 there is no direct writer in this stub and the
 * firmware console has not been seen to drop these
 * lines, so the report is the console print there. */
#if defined(__x86_64__)
static void stub_serial_print(const char *s);
static void report(const CHAR16 *s)
{
    char buf[128];
    int i = 0;

    while (s[i] && i < (int)sizeof(buf) - 1) {
        buf[i] = (char)s[i];
        i++;
    }
    buf[i] = 0;
    stub_serial_print(buf);
}
#else
static void report(const CHAR16 *s)
{
    print(s);
}
#endif

static void print_hex(uint64_t v)
{
    CHAR16 buf[19];
    int i = 18;
    buf[i] = 0;
    if (!v)
        buf[--i] = '0';
    while (v) {
        unsigned d = (unsigned)(v & 0xf);
        buf[--i] = (CHAR16)(d < 10 ? '0' + d : 'a' + d - 10);
        v >>= 4;
    }
    print(L"0x");
    print(buf + i);
}

/* failure before ExitBootServices: report and hand the code
 * back to the firmware as the image's exit status */
static EFI_STATUS fail(int code, EFI_STATUS st)
{
    print(L"tinycplat uefi stub: FAIL ");
    print_hex((uint64_t)code);
    print(L" status ");
    print_hex(st);
    print(L"\r\n");
    return EFI_ERR(100 + code);
}

static int guid_eq(const EFI_GUID *a, const EFI_GUID *b)
{
    const uint64_t *x = (const uint64_t *)a, *y = (const uint64_t *)b;
    return x[0] == y[0] && x[1] == y[1];
}

static void mem_set(void *p, int v, UINTN n)
{
    uint8_t *b = (uint8_t *)p;
    while (n--)
        *b++ = (uint8_t)v;
}

#if defined(__x86_64__)
static void mem_cpy(void *dst, const void *src, UINTN n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--)
        *d++ = *s++;
}
#endif

/* sibling path: the stub's own directory + the given name
 * (the payload is "payload.bin", the service image is
 * "svcimg.bin"); without a file-path node, the volume root */
static void sibling_path(EFI_DEVICE_PATH_PROTOCOL *dp,
                         const CHAR16 *name, CHAR16 *out)
{
    const CHAR16 *dir = 0;
    UINTN dirlen = 0;
    if (dp) {
        EFI_DEVICE_PATH_PROTOCOL *node = dp;
        while (node->Type != 0x7F) {
            if (node->Type == 4 && node->SubType == 4) {
                const CHAR16 *path = (const CHAR16 *)((uint8_t *)node + 4);
                const CHAR16 *last = path;
                const CHAR16 *p;
                for (p = path; *p; p++)
                    if (*p == L'\\')
                        last = p;
                dir = path;
                dirlen = (UINTN)(last - path) + 1; /* keep the backslash */
            }
            node = (EFI_DEVICE_PATH_PROTOCOL *)
                ((uint8_t *)node + node->Length);
        }
    }
    if (!dir) {
        UINTN i;
        out[0] = L'\\';
        for (i = 0; name[i]; i++)
            out[1 + i] = name[i];
        out[1 + i] = 0;
        return;
    }
    {
        UINTN i;
        for (i = 0; i < dirlen; i++)
            out[i] = dir[i];
        for (i = 0; name[i]; i++)
            out[dirlen + i] = name[i];
        out[dirlen + i] = 0;
    }
}

static uint32_t convert_type(uint32_t t)
{
    switch (t) {
    case EfiConventionalMemory: return TINYCPLAT_MEM_USABLE;
    case EfiBootServicesCode:
    case EfiBootServicesData:   return TINYCPLAT_MEM_USABLE;
    case EfiLoaderCode:
    case EfiLoaderData:         return TINYCPLAT_MEM_LOADER;
    case EfiACPIReclaimMemory:  return TINYCPLAT_MEM_ACPI_RECLAIM;
    case EfiACPIMemoryNVS:      return TINYCPLAT_MEM_ACPI_NVS;
    case EfiMemoryMappedIO:
    case EfiMemoryMappedIOPortSpace: return TINYCPLAT_MEM_MMIO;
    case EfiRuntimeServicesCode:
    case EfiRuntimeServicesData: return TINYCPLAT_MEM_RUNTIME;
    default:                    return TINYCPLAT_MEM_RESERVED;
    }
}

/* the trampoline: switches to the stub's own stack, masks
 * interrupts, calls the payload base with the bootinfo as the
 * first argument, returns the payload's result */
extern int uefi_enter(void *stack_top, uint64_t entry,
                      struct tinycplat_bootinfo *bi);

static uint8_t stub_stack[64 * 1024];

static void exit_disposition(int rc)
{
#if defined(__x86_64__)
    /* the BIOS stub's exit path: isa-debug-exit at 0x501 */
    __asm__ volatile("outl %0, %w1" :: "a"(rc),
                     "d"((unsigned short)0x501));
#elif defined(__aarch64__)
    /* the -kernel stub's exit path: semihosting SYS_EXIT */
    static uint64_t params[2];
    register uint64_t x0 __asm__("x0") = 0x18;
    register uint64_t x1 __asm__("x1") = (uint64_t)params;
    params[0] = 0x20026; /* ADP_Stopped_ApplicationExit */
    params[1] = (uint64_t)rc;
    __asm__ volatile("hlt 0xf000" : "+r"(x0) : "r"(x1) : "memory");
#endif
    gST->RuntimeServices->ResetSystem(EfiResetShutdown, EFI_SUCCESS,
                                      0, 0);
    for (;;)
        __asm__ volatile(
#if defined(__x86_64__)
            "hlt"
#else
            "wfi"
#endif
        );
}

/* ---------------------------------------------------------------- */
/* the peer partition (round 162, aarch64; round 180,               */
/* x86_64): when a partition plan ("peerplan.bin", struct           */
/* tinycsvc_peer_plan) sits beside the payload, this stub is the    */
/* partitioner.  It reserves the plan's shared regions before       */
/* anything can be handed them, places the service image's parts    */
/* at the plan's addresses, zeroes the channel window and the       */
/* resource ledger, publishes the peer descriptor in the            */
/* handoff, and starts the service kernel on its own CPU (PSCI      */
/* on aarch64, an INIT/SIPI startup page on x86_64) - two           */
/* operating systems side by side, neither one the other's loader   */
/* after this point.  Without a plan file the stub behaves          */
/* exactly as it always has.  The plan reading and the region       */
/* reservation below are one code for both architectures;           */
/* only the service kernel's own boot contract differs, and         */
/* that is the launch function at the end of the section.           */
/* ---------------------------------------------------------------- */

/* set only by the partitioner below; read by the
 * shared GOP bring-up (a peer plan means the firmware's
 * device management must not be woken a second time), so
 * the flag itself lives outside the architecture blocks -
 * on an architecture without a partitioner it simply
 * stays 0 */
static int peer_plan_ok;

static struct tinycsvc_peer_plan peer_plan;

#if defined(__aarch64__) || defined(__x86_64__)

#if defined(__x86_64__)
# define PEER_SCRIPT_W L"build-peer-image-x86_64.sh"
#else
# define PEER_SCRIPT_W L"build-peer-image.sh"
#endif

#if defined(__aarch64__)
static uint64_t read_mpidr(void)
{
    uint64_t v;
    __asm__ volatile("mrs %0, mpidr_el1" : "=r"(v));
    return v;
}

static long psci_cpu_on(uint64_t mpidr, uint64_t entry, uint64_t ctx)
{
    register uint64_t x0 __asm__("x0") = 0xC4000003ull;
    register uint64_t x1 __asm__("x1") = mpidr;
    register uint64_t x2 __asm__("x2") = entry;
    register uint64_t x3 __asm__("x3") = ctx;
    uint64_t pfr0;

    /* the conduit belongs to the machine: SMC when EL3
     * is implemented, HVC when it is not (an SMC with no
     * EL3 behind it is an undefined instruction here) */
    __asm__ volatile("mrs %0, id_aa64pfr0_el1" : "=r"(pfr0));
    if ((pfr0 >> 12 & 0xF) != 0)
        __asm__ volatile("smc #0" : "+r"(x0)
                         : "r"(x1), "r"(x2), "r"(x3) : "memory");
    else
        __asm__ volatile("hvc #0" : "+r"(x0)
                         : "r"(x1), "r"(x2), "r"(x3) : "memory");
    return (long)x0;
}
#endif /* __aarch64__ */

static EFI_STATUS alloc_at(uint64_t addr, uint64_t pages,
                           EFI_MEMORY_TYPE type)
{
    uint64_t a = addr;
    return gBS->AllocatePages(AllocateAddress, type, pages, &a);
}

/* read peerplan.bin beside the stub into the static plan.
 * The plan is the user's own input - the initial partition
 * is theirs to choose, the stub does not invent one - so
 * the two cases are kept apart: no file at all is a legal
 * unpartitioned boot and stays silent, but a file that is
 * present and wrong is the user's to fix, and the stub
 * says exactly what it expected, what it found, and what
 * to change, in the plan file's own terms, then stops:
 * booting in some other shape than the plan asks for
 * would be deciding for the user.  Returns -1 when a
 * present plan is unusable. */
static int plan_range_bad(const CHAR16 *na, uint64_t a,
                          uint64_t asz, const CHAR16 *nb,
                          uint64_t b, uint64_t bsz)
{
    if (a < b + bsz && b < a + asz) {
        print(L"tinycplat uefi stub: peerplan.bin: the ");
        print(na);
        print(L" range ");
        print_hex(a);
        print(L"..");
        print_hex(a + asz);
        print(L" overlaps the ");
        print(nb);
        print(L" range ");
        print_hex(b);
        print(L"..");
        print_hex(b + bsz);
        print(L".  Partition regions must not overlap: "
              L"move one of the two in the plan's layout "
              L"constants and rebuild the plan ("
              PEER_SCRIPT_W
              L" writes peerplan.bin).\r\n");
        return 1;
    }
    return 0;
}

static int load_peerplan(EFI_FILE_PROTOCOL *root,
                         EFI_DEVICE_PATH_PROTOCOL *dp)
{
    CHAR16 path[260];
    EFI_FILE_PROTOCOL *f = 0;
    EFI_STATUS st;
    UINTN want;

    peer_plan_ok = 0;
    sibling_path(dp, L"peerplan.bin", path);
    st = root->Open(root, &f, path, EFI_FILE_MODE_READ, 0);
    if (st)
        st = root->Open(root, &f, L"\\peerplan.bin",
                        EFI_FILE_MODE_READ, 0);
    if (st || !f)
        return 0;               /* no plan: unpartitioned */
    want = sizeof(peer_plan);
    st = f->Read(f, &want, &peer_plan);
    f->Close(f);
    if (st || want != sizeof(peer_plan)) {
        print(L"tinycplat uefi stub: peerplan.bin: expected "
              L"a partition plan file of ");
        print_hex(sizeof(peer_plan));
        print(L" bytes, but the file beside the stub holds ");
        print_hex(want);
        print(L" bytes.  The file is truncated, or it is "
              L"not a partition plan.  Rebuild it with "
              PEER_SCRIPT_W
              L" and copy the fresh "
              L"peerplan.bin next to the stub.\r\n");
        return -1;
    }
    if (peer_plan.magic != TINYCSVC_PEER_PLAN_MAGIC) {
        print(L"tinycplat uefi stub: peerplan.bin: expected "
              L"plan magic ");
        print_hex(TINYCSVC_PEER_PLAN_MAGIC);
        print(L", found ");
        print_hex(peer_plan.magic);
        print(L".  The file is not a partition plan in the "
              L"format this stub reads (or it is damaged).  "
              L"Rebuild it with "
              PEER_SCRIPT_W
              L" and copy "
              L"the fresh peerplan.bin next to the stub.\r\n");
        return -1;
    }
    if (peer_plan.version != TINYCSVC_PEER_PLAN_VERSION) {
        print(L"tinycplat uefi stub: peerplan.bin: this stub "
              L"reads plan format version ");
        print_hex(TINYCSVC_PEER_PLAN_VERSION);
        print(L", but the file is version ");
        print_hex(peer_plan.version);
        print(L".  The plan and the stub come from "
              L"different builds: rebuild both from the "
              L"same tree ("
              PEER_SCRIPT_W
              L" writes "
              L"peerplan.bin) and copy them together.\r\n");
        return -1;
    }
    if (plan_range_bad(L"service partition",
                       peer_plan.svc_mem_base,
                       peer_plan.svc_mem_size,
                       L"flat partition",
                       peer_plan.flat_mem_base,
                       peer_plan.flat_mem_size)
        || plan_range_bad(L"channel window",
                          peer_plan.window_pa, 0x200000,
                          L"service partition",
                          peer_plan.svc_mem_base,
                          peer_plan.svc_mem_size)
        || plan_range_bad(L"channel window",
                          peer_plan.window_pa, 0x200000,
                          L"flat partition",
                          peer_plan.flat_mem_base,
                          peer_plan.flat_mem_size)
        || plan_range_bad(L"resource ledger",
                          peer_plan.ledger_pa,
                          peer_plan.ledger_size,
                          L"channel window",
                          peer_plan.window_pa, 0x200000)
        || plan_range_bad(L"frame pool",
                          peer_plan.pool_pa,
                          peer_plan.pool_size,
                          L"service partition",
                          peer_plan.svc_mem_base,
                          peer_plan.svc_mem_size)
        || plan_range_bad(L"frame pool",
                          peer_plan.pool_pa,
                          peer_plan.pool_size,
                          L"flat partition",
                          peer_plan.flat_mem_base,
                          peer_plan.flat_mem_size))
        return -1;
    if (!(peer_plan.flags & TINYCSVC_PEER_PLAN_F_PEER1)
        && (peer_plan.flat_cpu_mask & peer_plan.svc_cpu_mask)) {
        print(L"tinycplat uefi stub: peerplan.bin: CPU ");
        print_hex(peer_plan.flat_cpu_mask
                  & peer_plan.svc_cpu_mask);
        print(L" (bit mask of the shared CPUs) is given to "
              L"both sides: flat_cpu_mask ");
        print_hex(peer_plan.flat_cpu_mask);
        print(L", svc_cpu_mask ");
        print_hex(peer_plan.svc_cpu_mask);
        print(L".  A CPU starts on exactly one side; it "
              L"can migrate later, but the initial masks "
              L"must be disjoint.  Fix the masks in the "
              L"plan's layout constants and rebuild.\r\n");
        return -1;
    }
    if (peer_plan.svc_kernel_pa < peer_plan.svc_mem_base
        || peer_plan.svc_kernel_pa >= peer_plan.svc_mem_base
           + peer_plan.svc_mem_size) {
        print(L"tinycplat uefi stub: peerplan.bin: the "
              L"service kernel address ");
        print_hex(peer_plan.svc_kernel_pa);
        print(L" lies outside the service partition ");
        print_hex(peer_plan.svc_mem_base);
        print(L"..");
        print_hex(peer_plan.svc_mem_base
                  + peer_plan.svc_mem_size);
        print(L".  The kernel is loaded inside its own "
              L"partition: move the kernel address or the "
              L"partition in the plan's layout constants "
              L"and rebuild.\r\n");
        return -1;
    }
    peer_plan_ok = 1;
    report(L"tinycplat uefi stub: peer plan found\r\n");
    return 0;
}

/* reserve the plan's shared regions before the service
 * image is staged anywhere: the window, the ledger and the
 * descriptor page must never be handed out as staging.
 * The frame pool is reserved on a best-effort basis too -
 * it is two operating systems' shared memory, not the
 * firmware's to hand out - but a failure there narrows
 * nothing the boot depends on, so it does not stop it. */
static EFI_STATUS reserve_peer_regions(void)
{
    EFI_STATUS st;

    st = alloc_at(peer_plan.desc_pa, 1, EfiLoaderData);
    if (st)
        return st;
    st = alloc_at(peer_plan.window_pa, 512, EfiLoaderData);
    if (st)
        return st;
    st = alloc_at(peer_plan.ledger_pa,
                  (peer_plan.ledger_size + 0xFFF) >> 12,
                  EfiLoaderData);
    if (st)
        return st;
#if defined(__x86_64__)
    /* the two startup trampoline pages: 0x70000 starts the
     * service kernel's boot CPU (launch_peer_x86 writes it),
     * 0x9000 is the flat side's, for the CPUs it onlines
     * later.  The service page is not the traditional
     * 0x8000: the firmware's own AP machinery wakes its
     * parked CPUs with SIPIs to that page and rewrites it
     * (measured on OVMF: MpInitLib issues SIPI vector 8
     * while the stub runs), so a startup page there is
     * shared with the firmware whether the memory map says
     * so or not.  0x70000 is ordinary memory the map hands
     * out.  Both pages are reserved like the plan's own
     * regions, and a failure here is not best-effort: both
     * startups climb through these pages. */
    st = alloc_at(0x70000, 1, EfiLoaderData);
    if (st)
        return st;
    st = alloc_at(0x9000, 1, EfiLoaderData);
    if (st)
        return st;
#endif
    (void)alloc_at(peer_plan.pool_pa,
                   peer_plan.pool_size >> 12, EfiLoaderData);
    return EFI_SUCCESS;
}

/* the service image header's layout (tinycvirt-svc.h),
 * read field by field like the handoff itself */
struct svc_image_hdr_local {
    uint32_t magic;
    uint32_t version;
    uint64_t kernel_off, kernel_size;
    uint64_t initrd_off, initrd_size;
    uint64_t dtb_off,    dtb_size;
};

#if defined(__aarch64__)
/* clean a range to the point of coherence: the service CPU
 * starts with its caches off, so what this CPU wrote
 * through the firmware's cacheable mappings must be in
 * memory before that CPU fetches it */
static void clean_range(uint64_t base, uint64_t size)
{
    uint64_t a, end = base + size;
    for (a = base & ~63ull; a < end; a += 64)
        __asm__ volatile("dc cvac, %0" :: "r"(a) : "memory");
}

/* one doorbell line's initial distributor state (see the
 * call site in launch_peer): disabled, pending clear,
 * edge-triggered, plan priority, targeted at the
 * receiving side's boot CPU */
static void peer_bell_init(uint64_t gicd, uint32_t id,
                           uint32_t target)
{
    volatile uint32_t *d = (volatile uint32_t *)(uintptr_t)gicd;
    volatile uint8_t *bytes = (volatile uint8_t *)(uintptr_t)gicd;
    uint32_t v;

    d[(0x180 / 4) + id / 32] = 1u << (id % 32);   /* ICENABLER */
    d[(0x280 / 4) + id / 32] = 1u << (id % 32);   /* ICPENDR */
    v = d[(0xC00 / 4) + id / 16];                 /* ICFGR */
    v = (v & ~(3u << (2 * (id % 16))))
        | (2u << (2 * (id % 16)));
    d[(0xC00 / 4) + id / 16] = v;
    bytes[0x400 + id] = 0xA0;                     /* IPRIORITYR */
    bytes[0x800 + id] = (uint8_t)target;          /* ITARGETSR */
}

#ifdef TINYCPLAT_STUB_PIPE
/* the pipe's switch core and its tail blob, assembled
 * from the library's single source (tinycpipe-core.s)
 * and linked into this stub only in the co-kernel
 * seat's build */
extern void tinycpipe_switch(void *page, unsigned self,
                             uint64_t trans_ttbr0,
                             uint64_t page_pa);
extern const uint8_t tinycpipe_tail[];
extern const uint8_t tinycpipe_tail_end[];
#endif

/* the co-kernel seat's launch (plan flag PEER1): the
 * service kernel is entered on THIS CPU, through the
 * pipe's switch core, with a boot-protocol context -
 * the flat domain's first context is this stub's own,
 * saved by the switch, so when the service kernel
 * first hands the processor back (its channel module
 * arms the pipe and rings the flat doorbell) execution
 * resumes right here and the stub finishes its ordinary
 * work and enters the payload.  From the payload's
 * first yield on, the two domains take turns. */
static EFI_STATUS launch_peer1(void)
{
#ifndef TINYCPLAT_STUB_PIPE
    print(L"tinycplat uefi stub: peerplan.bin: the plan "
          L"asks for the single-CPU co-kernel seat (flags "
          L"0x1), but this stub was built without the "
          L"pipe switch core, so it cannot enter the "
          L"service kernel.  Rebuild the stub the way "
          L"tests/peer1 builds it (uefi-stub.c with "
          L"TINYCPLAT_STUB_PIPE and tinycpipe-core.s) "
          L"and copy the fresh BOOTAA64.EFI beside the "
          L"plan.\r\n");
    return EFI_INVALID_PARAMETER;
#else
    struct tinycpipe_page *pg =
        (struct tinycpipe_page *)(uintptr_t)
        (peer_plan.ledger_pa + TINYCPIPE_PAGE_OFF);
    struct tinycpipe_ctx *kc;
    const uint8_t *t;
    uint8_t *dst;
    uint64_t sctlr, daif;

    /* the pipe page: header, the tail blob, and the
     * service kernel's boot-protocol context */
    mem_set(pg, 0, TINYCPIPE_PAGE_SIZE);
    pg->magic = TINYCPIPE_MAGIC;
    pg->version = TINYCPIPE_VERSION;
    pg->generation = 1;
    pg->state = TINYCPIPE_ST_IDLE;
    dst = (uint8_t *)pg + TINYCPIPE_TAIL_OFF;
    for (t = tinycpipe_tail; t < tinycpipe_tail_end; t++, dst++)
        *dst = *t;
    kc = &pg->ctx[TINYCPIPE_CTX_KERN];
    kc->x[0] = peer_plan.svc_boot_data_pa;  /* the DTB */
    /* the kernel's first stack: just below its device
     * tree, in its own partition, clear of the kernel
     * image's footprint */
    kc->sp_el1 = peer_plan.svc_boot_data_pa;
    kc->elr_el1 = peer_plan.svc_kernel_pa;
    kc->spsr_el1 = 0x3C5;                   /* EL1h, DAIF set */
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
    kc->sctlr_el1 = sctlr & ~0x1005ull;     /* MMU/caches off:
        the kernel's entry contract; it installs its own
        regime from here */
    pg->kern_valid = 1;
    /* this side's GIC interface words ride in the page
     * from the start: the firmware's own settings are
     * the flat domain's first set */
    pg->gicc_ctlr[TINYCPIPE_CTX_FLAT] =
        *(volatile uint32_t *)(uintptr_t)0x08010000;
    pg->gicc_pmr[TINYCPIPE_CTX_FLAT] =
        *(volatile uint32_t *)(uintptr_t)0x08010004;
    pg->gicc_bpr[TINYCPIPE_CTX_FLAT] =
        *(volatile uint32_t *)(uintptr_t)0x08010008;
    pg->gicc_abpr[TINYCPIPE_CTX_FLAT] =
        *(volatile uint32_t *)(uintptr_t)0x0801001C;
    /* one word of the firmware's set does not carry
     * over: its binary point.  The firmware groups
     * priorities at bit 7 (BPR 7), under which a line
     * at priority 0x80 or 0xa0 - every line the service
     * kernel owns, and this side's own doorbells and
     * wake line - compares equal to the idle running
     * priority's group and is never signalled: a domain
     * resumed with it takes no interrupts at all.  The
     * reset value (0) is what a kernel booting on a
     * virgin interface runs with, so both domains run
     * with it in this seat: the flat set saved here
     * carries it, and the live register is set to it
     * below before the first switch, for the service
     * kernel to inherit and keep as its own set. */
    pg->gicc_bpr[TINYCPIPE_CTX_FLAT] = 0;
    /* the distributor's enable words ride along too:
     * the service kernel's distributor initialisation
     * will disable the lines this firmware still needs
     * once it resumes (its boot volume's completion
     * line first of all), and the kernel module writes
     * this snapshot back when it arms the pipe, just
     * before the first hand-over */
    {
        int i;
        for (i = 0; i < 4; i++)
            pg->gicd_enable[i] =
                *(volatile uint32_t *)(uintptr_t)
                    (0x08000000 + 0x100 + 4 * i);
    }
    clean_range(peer_plan.ledger_pa, peer_plan.ledger_size);
    __asm__ volatile("dsb sy\n\tic iallu\n\tdsb sy\n\tisb"
                     ::: "memory");
    print(L"tinycplat uefi stub: peer1 pipe placed, "
          L"entering the service kernel\r\n");
    /* the switch itself: interrupts masked across it,
     * the mask restored on return, the interface words
     * restored from the page.  The live binary point is
     * set to the flat set's value first (see the save
     * above): the service kernel enters on this
     * interface as it stands, and this is the one word
     * its own initialisation leaves alone. */
    *(volatile uint32_t *)(uintptr_t)0x08010008 =
        pg->gicc_bpr[TINYCPIPE_CTX_FLAT];
    __asm__ volatile("mrs %0, daif" : "=r"(daif));
    __asm__ volatile("msr daifset, #0xf" ::: "memory");
    tinycpipe_switch(pg, TINYCPIPE_CTX_FLAT, 0,
                     peer_plan.ledger_pa + TINYCPIPE_PAGE_OFF);
    *(volatile uint32_t *)(uintptr_t)0x08010000 =
        pg->gicc_ctlr[TINYCPIPE_CTX_FLAT];
    *(volatile uint32_t *)(uintptr_t)0x08010004 =
        pg->gicc_pmr[TINYCPIPE_CTX_FLAT];
    *(volatile uint32_t *)(uintptr_t)0x08010008 =
        pg->gicc_bpr[TINYCPIPE_CTX_FLAT];
    *(volatile uint32_t *)(uintptr_t)0x0801001C =
        pg->gicc_abpr[TINYCPIPE_CTX_FLAT];
    __asm__ volatile("msr daif, %0" :: "r"(daif) : "memory");
    print(L"tinycplat uefi stub: peer1 service kernel "
          L"up, pipe live\r\n");
    return EFI_SUCCESS;
#endif
}

/* place the service parts out of the staged image, publish
 * the descriptor and start the service kernel on its CPU */
static EFI_STATUS launch_peer(const uint8_t *img,
                              struct tinycplat_bootinfo *bi)
{
    const struct svc_image_hdr_local *h =
        (const struct svc_image_hdr_local *)img;
    struct tinycplat_peer_desc *d;
    EFI_STATUS st;
    long rc;

    if (h->magic != 0x49565354u || h->version != 1u) {
        /* the service image is the user's own file too:
         * say what it should be, what it is, and how to
         * get a good one, in the image's own terms */
        print(L"tinycplat uefi stub: svcimg.bin: expected a "
              L"service image (magic ");
        print_hex(0x49565354u);
        print(L", format version ");
        print_hex(1);
        print(L"), but the file beside the stub has magic ");
        print_hex(h->magic);
        print(L" and version ");
        print_hex(h->version);
        print(L".  It is not a service image built by "
              L"build-peer-image.sh, or it is damaged.  "
              L"Rebuild the service image and copy the fresh "
              L"svcimg.bin next to the stub.\r\n");
        return EFI_INVALID_PARAMETER;
    }
    if (peer_plan.svc_kernel_mem_size < h->kernel_size) {
        print(L"tinycplat uefi stub: the partition plan "
              L"allows the service kernel ");
        print_hex(peer_plan.svc_kernel_mem_size);
        print(L" bytes of memory, but the service image's "
              L"kernel file alone is ");
        print_hex(h->kernel_size);
        print(L" bytes.  The plan and the image come from "
              L"different builds: rebuild both with "
              L"build-peer-image.sh from the same tree and "
              L"copy peerplan.bin and svcimg.bin together.\r\n");
        return EFI_INVALID_PARAMETER;
    }
    /* reserve the kernel's full runtime footprint, not
     * just its file bytes: the span past the file image is
     * the kernel's zero-initialised memory (its early page
     * tables live there), and it must be both reserved and
     * zeroed before the kernel starts - the loader's half
     * of the kernel boot contract */
    st = alloc_at(peer_plan.svc_kernel_pa,
                  (peer_plan.svc_kernel_mem_size + 0xFFF) >> 12,
                  EfiLoaderData);
    if (st) {
        print(L"tinycplat uefi stub: peer kernel alloc_at "
              L"failed\r\n");
        return st;
    }
    st = alloc_at(peer_plan.svc_initrd_pa,
                  (h->initrd_size + 0xFFF) >> 12, EfiLoaderData);
    if (st) {
        print(L"tinycplat uefi stub: peer initrd alloc_at "
              L"failed\r\n");
        return st;
    }
    st = alloc_at(peer_plan.svc_boot_data_pa,
                  (h->dtb_size + 0xFFF) >> 12, EfiLoaderData);
    if (st) {
        print(L"tinycplat uefi stub: peer dtb alloc_at "
              L"failed\r\n");
        return st;
    }
    {
        uint64_t i;
        const uint8_t *src;
        uint8_t *dst;
        src = img + h->kernel_off;
        dst = (uint8_t *)peer_plan.svc_kernel_pa;
        for (i = 0; i < h->kernel_size; i++)
            dst[i] = src[i];
        if (peer_plan.svc_kernel_mem_size > h->kernel_size)
            mem_set(dst + h->kernel_size, 0,
                    (UINTN)(peer_plan.svc_kernel_mem_size
                            - h->kernel_size));
        src = img + h->initrd_off;
        dst = (uint8_t *)peer_plan.svc_initrd_pa;
        for (i = 0; i < h->initrd_size; i++)
            dst[i] = src[i];
        src = img + h->dtb_off;
        dst = (uint8_t *)peer_plan.svc_boot_data_pa;
        for (i = 0; i < h->dtb_size; i++)
            dst[i] = src[i];
    }
    report(L"tinycplat uefi stub: peer parts placed\r\n");
    /* the shared regions start empty: the window's rings
     * and the ledger's words are born zero, and each side
     * writes its own from there */
    mem_set((void *)peer_plan.window_pa, 0, 0x200000);
    mem_set((void *)peer_plan.ledger_pa, 0,
            (UINTN)peer_plan.ledger_size);

    d = (struct tinycplat_peer_desc *)peer_plan.desc_pa;
    mem_set(d, 0, sizeof(*d));
    d->magic = TINYCPLAT_PEER_DESC_MAGIC;
    d->version = TINYCPLAT_PEER_DESC_VERSION;
    d->window_pa = peer_plan.window_pa;
    d->ledger_pa = peer_plan.ledger_pa;
    d->ledger_size = peer_plan.ledger_size;
    d->pool_pa = peer_plan.pool_pa;
    d->pool_size = peer_plan.pool_size;
    d->pool_block_size = peer_plan.pool_block_size;
    d->bell_to_svc_irq = peer_plan.bell_to_svc_irq;
    d->bell_to_flat_irq = peer_plan.bell_to_flat_irq;
    d->rsrc_to_flat_irq = peer_plan.rsrc_to_flat_irq;
    d->flat_cpu_mask = peer_plan.flat_cpu_mask;
    d->svc_cpu_mask = peer_plan.svc_cpu_mask;
    d->migratable_idx = peer_plan.migratable_idx;
    d->svc_boot_cpu_id = peer_plan.svc_boot_cpu_id;
    d->own_cpu_id = read_mpidr();
    d->svc_mem_base = peer_plan.svc_mem_base;
    d->svc_mem_size = peer_plan.svc_mem_size;
    d->flat_mem_base = peer_plan.flat_mem_base;
    d->flat_mem_size = peer_plan.flat_mem_size;
    bi->peer_desc = peer_plan.desc_pa;
    bi->peer_desc_size = sizeof(*d);

    report(L"tinycplat uefi stub: peer descriptor published\r\n");
    /* clean everything the other side will touch to the
     * point of coherence before its CPU starts */
    clean_range(peer_plan.svc_kernel_pa,
                peer_plan.svc_kernel_mem_size);
    clean_range(peer_plan.svc_initrd_pa, h->initrd_size);
    clean_range(peer_plan.svc_boot_data_pa, h->dtb_size);
    clean_range(peer_plan.desc_pa, sizeof(*d));
    clean_range(peer_plan.window_pa, 0x200000);
    clean_range(peer_plan.ledger_pa, peer_plan.ledger_size);
    __asm__ volatile("dsb sy\n\tic iallu\n\tdsb sy\n\tisb"
                     ::: "memory");
    report(L"tinycplat uefi stub: peer caches cleaned\r\n");

    /* the partition's initial interrupt state.  The
     * distributor is one machine-wide state shared by
     * both OSes; the plan assigns each doorbell line to
     * the side that receives it, and the partitioner
     * establishes the lines' initial state - disabled,
     * pending clear, edge-triggered, plan priority,
     * targeted at the receiving side's boot CPU - before
     * either OS runs.  From then on a line is programmed
     * only by its owner; the sending side only ever pends
     * it.  (The distributor base is the seat's, the same
     * address the service device tree declares and the
     * platform library defaults to.) */
    {
        static const uint64_t gicd = 0x08000000ull;
        uint32_t svc_tgt = 1u << (peer_plan.svc_boot_cpu_id
                                  & 0xFF);
        /* the distributor's global enable is part of the
         * same initial state (established once, here;
         * neither OS toggles it afterwards) */
        *(volatile uint32_t *)(uintptr_t)gicd = 1;
        uint32_t flat_tgt = 1u << (read_mpidr() & 0xFF);
        peer_bell_init(gicd, peer_plan.bell_to_svc_irq,
                       svc_tgt);
        peer_bell_init(gicd, peer_plan.bell_to_flat_irq,
                       flat_tgt);
        peer_bell_init(gicd, peer_plan.rsrc_to_flat_irq,
                       flat_tgt);
        __asm__ volatile("dsb sy" ::: "memory");
    }
    report(L"tinycplat uefi stub: peer bells initialised\r\n");

    if (peer_plan.flags & TINYCSVC_PEER_PLAN_F_PEER1) {
        /* the co-kernel seat: no second CPU is started;
         * the service kernel is entered on this CPU
         * through the pipe, and this stub is resumed
         * when the service first hands the processor
         * back */
        EFI_STATUS pst = launch_peer1();
        if (pst)
            return pst;
        (void)bi;
        return EFI_SUCCESS;
    }

    /* PSCI addresses the CPU by its affinity fields;
     * the plan carries the MPIDR as read (bit 31 set),
     * which the conduit rejects - mask to affinity */
    rc = psci_cpu_on(peer_plan.svc_boot_cpu_id
                         & 0xFF00FFFFFFull,
                     peer_plan.svc_kernel_pa,
                     peer_plan.svc_boot_data_pa);
    print(L"tinycplat uefi stub: peer service cpu_on rc ");
    print_hex((uint64_t)rc);
    print(L"\r\n");
    return rc == 0 ? EFI_SUCCESS : EFI_INVALID_PARAMETER;
}
#endif /* __aarch64__ */

#if defined(__x86_64__)
/* ---------------------------------------------------------------- */
/* the x86_64 launch: the same partitioner's other half.  The       */
/* service kernel is a bzImage, and its boot contract is the x86    */
/* one: a boot_params page whose setup header is the image's own,   */
/* the command line and the initramfs named in it, an e820 map      */
/* that describes the partition, and an ACPI root pointer that      */
/* describes every CPU except the one this stub is running on -     */
/* the flat side's boot CPU is not the service kernel's to start,   */
/* and the firmware's tables say it is, so the tables the service   */
/* sees are a shadow set with that one entry disabled.  The CPU     */
/* itself is started the architectural way: an INIT/SIPI into a     */
/* startup page (the image shared with the flat side's own CPU      */
/* starts; its source is                                        */
/* tests/tinycplat/stubs/peer-trampoline-x86_64.S, its bytes        */
/* are below) which climbs to the kernel's 64-bit entry with        */
/* RSI at the boot_params page.                                     */
/* ---------------------------------------------------------------- */

/* the startup page image (see the header comment of
 * tinycsvc-peer-x86_64.c in the platform library: the same
 * bytes, one source) */
static const uint8_t peer_trampoline_page_x86[0x230] = {
    0xfa,0x8c,0xc8,0x8e,0xd8,0x89,0xc3,0x0f,0x01,0x16,0xf0,0x02,
    0x0f,0x20,0xc0,0x66,0x83,0xc8,0x01,0x66,0x25,0xff,0xff,0xff,
    0x9f,0x0f,0x22,0xc0,0x66,0xff,0x2e,0xe0,0x02,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x66,0xb8,0x10,0x00,0x8e,0xd8,0x8e,0xc0,
    0x8e,0xd0,0x0f,0xb7,0xdb,0xc1,0xe3,0x04,0x8d,0xa3,0x00,0x0f,
    0x00,0x00,0xb8,0x20,0x06,0x00,0x00,0x0f,0x22,0xe0,0x8b,0x83,
    0x20,0x0f,0x00,0x00,0x0f,0x22,0xd8,0xb9,0x80,0x00,0x00,0xc0,
    0x0f,0x32,0x0d,0x00,0x01,0x00,0x00,0x0f,0x30,0x0f,0x20,0xc0,
    0x0d,0x01,0x00,0x00,0x80,0x0f,0x22,0xc0,0x6a,0x18,0x8d,0x83,
    0xc0,0x00,0x00,0x00,0x50,0xcb,0x90,0x90,0x90,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,
    0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,
    0x66,0xb8,0x20,0x00,0x8e,0xd8,0x8e,0xc0,0x8e,0xd0,0x48,0x8b,
    0xa3,0x08,0x0f,0x00,0x00,0x48,0x8b,0xbb,0x10,0x0f,0x00,0x00,
    0x48,0x8b,0xb3,0x18,0x0f,0x00,0x00,0x48,0x8b,0x83,0x00,0x0f,
    0x00,0x00,0xff,0xe0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0xff,0xff,0x00,0x00,0x00,0x9a,0xcf,0x00,
    0xff,0xff,0x00,0x00,0x00,0x92,0xcf,0x00,0xff,0xff,0x00,0x00,
    0x00,0x9a,0xaf,0x00,0xff,0xff,0x00,0x00,0x00,0x92,0xcf,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
};

#define PEER_TRAMP_SVC_PA 0x70000ull
#define ACPI_WS_OFF       0x10000ull
#define ACPI_WS_SIZE      0x100000ull

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8
         | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t rd64(const uint8_t *p)
{
    return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32;
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static void wr64(uint8_t *p, uint64_t v)
{
    wr32(p, (uint32_t)v);
    wr32(p + 4, (uint32_t)(v >> 32));
}

static uint32_t stub_apic_id(void)
{
    uint32_t ebx = 0;

    __asm__ volatile("cpuid" : "=b"(ebx)
                     : "a"(1) : "ecx", "edx");
    return ebx >> 24;
}

static uint64_t stub_cr3(void)
{
    uint64_t v;
    __asm__ volatile("mov %%cr3, %0" : "=r"(v));
    return v;
}

static volatile uint32_t *stub_lapic(void)
{
    uint32_t lo, hi;

    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0x1B));
    return (volatile uint32_t *)(uintptr_t)
        (((uint64_t)hi << 32 | lo) & 0xFFFFF000u);
}

static void stub_icr(volatile uint32_t *lapic, uint32_t apic,
                     uint32_t lo)
{
    lapic[0x310 / 4] = apic << 24;
    lapic[0x300 / 4] = lo;
    while (lapic[0x300 / 4] & (1u << 12))
        ;
}

static uint64_t stub_tsc(void)
{
    uint32_t lo, hi;

    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

/* a wait with no boot services under it (the service CPU
 * is started after ExitBootServices, see peer_kick_x86):
 * the timestamp counter, with counts generous enough that
 * the architectural minimum spacings hold at any
 * plausible counter frequency */
static void stub_delay(uint64_t cycles)
{
    uint64_t from = stub_tsc();

    while (stub_tsc() - from < cycles)
        __asm__ volatile("pause");
}

static uint8_t stub_inb(uint16_t port)
{
    uint8_t v;

    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static void stub_outb(uint16_t port, uint8_t v)
{
    __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(port));
}

/* the one output channel that survives ExitBootServices:
 * the first serial port, written the way the flat side's
 * own console writes it */
static void stub_serial_print(const char *s)
{
    for (; *s; s++) {
        while (!(stub_inb(0x3FD) & 0x20))
            ;
        stub_outb(0x3F8, (uint8_t)*s);
    }
}

/* copy one ACPI table into the shadow workspace; returns
 * the shadow address, or 0 when it does not fit */
static uint64_t acpi_shadow_copy(uint8_t *ws, uint64_t *cursor,
                                 uint64_t src_pa)
{
    const uint8_t *src = (const uint8_t *)(uintptr_t)src_pa;
    uint32_t len = rd32(src + 4);
    uint64_t dst;

    if (len < 36 || *cursor + len > ACPI_WS_SIZE)
        return 0;
    dst = *cursor;
    mem_cpy(ws + dst, src, len);
    *cursor += (len + 15) & ~15ull;
    return peer_plan.svc_boot_data_pa + ACPI_WS_OFF + dst;
}

static uint8_t acpi_checksum(const uint8_t *p, uint32_t n)
{
    uint32_t i;
    uint8_t s = 0;

    for (i = 0; i < n; i++)
        s = (uint8_t)(s + p[i]);
    return s;
}

/* build the service kernel's ACPI root in the boot data's
 * shadow workspace: a verbatim copy of the firmware's
 * table set (the MADT included - see the note at its copy
 * for why no entry is edited), relocated into the service
 * partition's own memory so the kernel's map of the
 * machine survives in its own partition.  Returns the
 * shadow RSDP's address, or 0 on failure (with the reason
 * printed: the workspace is the image's own size, and the
 * table set is the machine's - both are the boot files'
 * contract, so the message speaks in those terms). */
static uint64_t acpi_shadow_build(void)
{
    uint8_t *ws = (uint8_t *)(uintptr_t)
        (peer_plan.svc_boot_data_pa + ACPI_WS_OFF);
    const uint8_t *rsdp = 0;
    uint64_t cursor = 0;
    uint32_t i, nent, is64;
    uint64_t sdt_pa;
    const uint8_t *sdt;
    uint64_t new_sdt_pa, new_rsdp_pa;

    for (i = 0; i < gST->NumberOfTableEntries; i++) {
        if (guid_eq(&gST->ConfigurationTable[i].VendorGuid,
                    &guid_acpi2)) {
            rsdp = (const uint8_t *)
                gST->ConfigurationTable[i].VendorTable;
            break;
        }
    }
    if (!rsdp) {
        print(L"tinycplat uefi stub: peer: the firmware "
              L"offers no ACPI 2.0 table set, and the "
              L"service kernel reads its CPU and device "
              L"map from ACPI on this architecture.  Boot "
              L"the partitioned seat on a machine whose "
              L"firmware provides ACPI.\r\n");
        return 0;
    }
    is64 = rsdp[15] >= 2;       /* RSDP revision */
    sdt_pa = is64 ? rd64(rsdp + 24) : rd32(rsdp + 16);
    sdt = (const uint8_t *)(uintptr_t)sdt_pa;
    nent = (rd32(sdt + 4) - 36) / (is64 ? 8 : 4);

    /* copy every table; patch the two that point at
     * further tables (FADT) or name CPUs (MADT) as they
     * land */
    {
        uint64_t addrs[64];
        uint32_t n = 0, j;

        if (nent > 64) {
            print(L"tinycplat uefi stub: peer: the "
                  L"firmware's ACPI set has more tables "
                  L"than the shadow holds.\r\n");
            return 0;
        }
        for (i = 0; i < nent; i++) {
            uint64_t pa = is64 ? rd64(sdt + 36 + 8 * i)
                               : rd32(sdt + 36 + 4 * i);
            const uint8_t *t =
                (const uint8_t *)(uintptr_t)pa;
            uint64_t na = acpi_shadow_copy(ws, &cursor, pa);

            if (!na)
                goto nofit;
            if (t[0] == 'A' && t[1] == 'P' && t[2] == 'I'
                && t[3] == 'C') {
                /* MADT: copied verbatim, this stub's own
                 * CPU included and enabled.  The kernel
                 * numbers its logical CPUs in table scan
                 * order (the boot CPU first); an entry
                 * marked disabled is numbered after all
                 * enabled ones instead, which would move
                 * the flat side's CPU into the slot the
                 * ledger calls by the migratable CPU's
                 * number, and the service would start the
                 * wrong processor when asked to online it
                 * (measured: the kernel announced the
                 * migratable slot as "APIC 0x0" and reset
                 * the machine onlining it).  Enabled and
                 * scanned in place, every CPU the service
                 * operates keeps the machine's numbering;
                 * the boot command line's maxcpus=1 is what
                 * keeps the flat side's CPU unstarted, and
                 * nothing in the service onlines a CPU it
                 * was not asked for. */
            }
            if (t[0] == 'F' && t[1] == 'A' && t[2] == 'C'
                && t[3] == 'P') {
                /* FADT: its DSDT and FACS come along, and
                 * the pointers are rewritten to the
                 * shadow copies */
                uint8_t *f = ws + (na - peer_plan
                    .svc_boot_data_pa - ACPI_WS_OFF);
                uint32_t flen = rd32(f + 4);
                uint64_t sub;

                sub = acpi_shadow_copy(ws, &cursor,
                                       rd32(f + 36));
                if (!sub)
                    goto nofit;
                wr32(f + 36, (uint32_t)sub);   /* FIRMWARE_CTRL */
                if (flen >= 148)
                    wr64(f + 132, sub);        /* X_FIRMWARE_CTRL */
                sub = acpi_shadow_copy(ws, &cursor,
                                       rd32(f + 40));
                if (!sub)
                    goto nofit;
                wr32(f + 40, (uint32_t)sub);   /* DSDT */
                if (flen >= 148)
                    wr64(f + 140, sub);        /* X_DSDT */
                f[9] = 0;
                f[9] = (uint8_t)(0 - acpi_checksum(f, flen));
            }
            addrs[n++] = na;
        }
        /* the new root table, then the new RSDP */
        {
            uint32_t slen = 36 + n * (is64 ? 8 : 4);
            uint8_t *s;

            if (cursor + slen + 36 > ACPI_WS_SIZE)
                goto nofit;
            new_sdt_pa = peer_plan.svc_boot_data_pa
                       + ACPI_WS_OFF + cursor;
            s = ws + cursor;
            mem_set(s, 0, slen);
            mem_cpy(s, is64 ? "XSDT" : "RSDT", 4);
            wr32(s + 4, slen);
            mem_cpy(s + 10, rsdp + 9, 6);      /* OEMID */
            for (j = 0; j < n; j++) {
                if (is64)
                    wr64(s + 36 + 8 * j, addrs[j]);
                else
                    wr32(s + 36 + 4 * j, (uint32_t)addrs[j]);
            }
            s[9] = (uint8_t)(0 - acpi_checksum(s, slen));
            cursor += (slen + 15) & ~15ull;
        }
        {
            uint8_t *r;

            new_rsdp_pa = peer_plan.svc_boot_data_pa
                        + ACPI_WS_OFF + cursor;
            r = ws + cursor;
            mem_cpy(r, rsdp, is64 ? 36 : 20);
            if (is64) {
                wr64(r + 24, new_sdt_pa);
                wr32(r + 16, (uint32_t)new_sdt_pa);
                wr32(r + 20, 36);
                r[32] = 0;
                r[32] = (uint8_t)(0 - acpi_checksum(r, 36));
            } else {
                wr32(r + 16, (uint32_t)new_sdt_pa);
            }
            r[8] = 0;
            r[8] = (uint8_t)(0 - acpi_checksum(r, 20));
        }
    }
    return new_rsdp_pa;
nofit:
    print(L"tinycplat uefi stub: peer: the firmware's ACPI "
          L"table set does not fit the service boot "
          L"data's shadow workspace.  The boot data is "
          L"part of the service image: rebuild it with "
          PEER_SCRIPT_W
          L" (its boot-data size is the workspace size) "
          L"and copy the fresh svcimg.bin next to the "
          L"stub.\r\n");
    return 0;
}

/* one e820 entry into the boot_params page */
static void e820_add(uint8_t *bp, uint32_t *n, uint64_t addr,
                     uint64_t size, uint32_t type)
{
    uint8_t *e = bp + 0x2D0 + 20 * (*n);

    wr64(e, addr);
    wr64(e + 8, size);
    wr32(e + 16, type);
    (*n)++;
}

/* the firmware's own ranges inside the service span.
 *
 * The flat side keeps running on the firmware's machinery
 * after the exit: the descriptor table its interrupts are
 * delivered through, the page tables under it and the
 * stack the payload runs on all sit in pages the firmware
 * memory map calls its own, and on this machine those
 * pages lie inside the service partition.  Handed to the
 * service kernel as memory, the kernel's allocator gives
 * them out as ordinary pages, and a write into the
 * descriptor table's page leaves the flat CPU unable to
 * take an interrupt: the delivery reads the code-segment
 * slot back as the kernel's own data, raises a general
 * protection fault, and delivering that fault needs the
 * same slot, so the machine triple-faults and stops
 * before the service kernel prints anything (measured on
 * the 1 GiB partition; the 256 MiB partition never reached
 * the firmware's pages and never failed this way).  The
 * e820 in launch_peer_x86 therefore cuts every range the
 * firmware map does not call conventional out of the
 * service span and names it reserved, the same treatment
 * the shared regions get.  The list is built before the
 * service placements below are allocated, so the plan's
 * own kernel, initrd and boot-data pages - placed in free
 * memory by those allocations - are never carved.
 *
 * The list is collapsed before use to the single span
 * from the first kept range to the top of the window (the
 * collapse at the end of fw_carves_build carries the
 * measured reason): above the first kept range the
 * firmware's arena interleaves kept ranges with
 * conventional leftovers whose addresses are allocation
 * history, and the service kernel's memory map is
 * recorded in the snapshot image's header checksum, which
 * a restore in a later boot compares against its own map
 * whole.  The emitted map must therefore not transcribe
 * the arena's interior.  The service loses the leftovers
 * as memory, which is the safe direction: a firmware
 * range handed over as memory is the failure this list
 * exists to prevent. */
static uint64_t fw_carve_addr[56];
static uint64_t fw_carve_size[56];
static uint32_t fw_ncarve;

static EFI_STATUS fw_carves_build(void)
{
    UINTN msize = 0, mkey = 0, dsize = 0;
    uint32_t dver = 0;
    EFI_MEMORY_DESCRIPTOR *map = 0;
    EFI_STATUS st;
    uint64_t lo = peer_plan.svc_mem_base;
    uint64_t hi = lo + peer_plan.svc_mem_size;
    UINTN n, i;

    fw_ncarve = 0;
    gBS->GetMemoryMap(&msize, 0, &mkey, &dsize, &dver);
    st = gBS->AllocatePool(EfiLoaderData, msize + 16 * dsize,
                           (void **)&map);
    if (st)
        return st;
    msize += 16 * dsize;
    st = gBS->GetMemoryMap(&msize, map, &mkey, &dsize, &dver);
    if (st) {
        gBS->FreePool(map);
        return st;
    }
    n = msize / dsize;
    for (i = 0; i < n; i++) {
        EFI_MEMORY_DESCRIPTOR *d =
            (EFI_MEMORY_DESCRIPTOR *)((uint8_t *)map
                                      + i * dsize);
        uint64_t a, b;

        if (d->Type == EfiConventionalMemory)
            continue;
        a = d->PhysicalStart;
        b = a + (d->NumberOfPages << 12);
        if (a < lo)
            a = lo;
        if (b > hi)
            b = hi;
        if (a >= b)
            continue;
        if (fw_ncarve
            && a <= fw_carve_addr[fw_ncarve - 1]
                  + fw_carve_size[fw_ncarve - 1]) {
            /* overlapping or touching the previous carve:
             * extend it instead of spending another entry */
            uint64_t e = fw_carve_addr[fw_ncarve - 1]
                       + fw_carve_size[fw_ncarve - 1];

            if (b > e)
                fw_carve_size[fw_ncarve - 1] =
                    b - fw_carve_addr[fw_ncarve - 1];
            continue;
        }
        if (fw_ncarve == 56) {
            /* out of carve slots: fold this range into the
             * previous carve across the gap.  The service
             * loses the gap as memory, which is safe; a
             * firmware range handed over as memory is
             * not. */
            fw_carve_size[fw_ncarve - 1] =
                b - fw_carve_addr[fw_ncarve - 1];
            continue;
        }
        fw_carve_addr[fw_ncarve] = a;
        fw_carve_size[fw_ncarve] = b - a;
        fw_ncarve++;
    }
    if (fw_ncarve > 1) {
        /* collapse the list to the single span from the
         * first kept range to the top of the window.  The
         * ranges above the first kept one are the firmware's
         * own arena: kept ranges and conventional leftovers
         * interleave there, and the leftovers' addresses are
         * firmware allocation history, not layout - measured
         * on this seat, a one-page conventional island sat
         * at 0x7e560000 under one firmware-variable state and
         * at 0x7e635000 under another, inside the same pair
         * of kept ranges.  A per-range carve writes that
         * history into the service kernel's memory map, and
         * the hibernation image header carries a CRC of the
         * creating kernel's firmware map: a restore in a
         * later boot is then refused ("Hibernate
         * inconsistent memory map detected") whenever the
         * history moved.  The prefix cut makes the emitted
         * map a function of the first kept range alone,
         * which was the same address in every measured boot.
         * The cost is the arena's usable leftovers (about
         * 34 MB of the 1 GiB window on this seat); every
         * range the per-range list carved stays carved. */
        fw_carve_size[0] = hi - fw_carve_addr[0];
        fw_ncarve = 1;
    }
    gBS->FreePool(map);
    return EFI_SUCCESS;
}

static EFI_STATUS launch_peer_x86(const uint8_t *img,
                                  struct tinycplat_bootinfo *bi)
{
    const struct svc_image_hdr_local *h =
        (const struct svc_image_hdr_local *)img;
    struct tinycplat_peer_desc *d;
    EFI_STATUS st;
    uint8_t *bp;
    uint64_t rsdp_shadow;
    uint32_t n820 = 0;
    volatile uint32_t *lapic;
    volatile uint8_t *page;
    volatile uint64_t *data;
    uint64_t peer_pm_base = 0;
    unsigned i;

    if (h->magic != 0x49565354u || h->version != 1u) {
        print(L"tinycplat uefi stub: svcimg.bin: expected a "
              L"service image (magic ");
        print_hex(0x49565354u);
        print(L", format version ");
        print_hex(1);
        print(L"), but the file beside the stub has magic ");
        print_hex(h->magic);
        print(L" and version ");
        print_hex(h->version);
        print(L".  It is not a service image built by "
              PEER_SCRIPT_W
              L", or it is damaged.  "
              L"Rebuild the service image and copy the fresh "
              L"svcimg.bin next to the stub.\r\n");
        return EFI_INVALID_PARAMETER;
    }
    if (peer_plan.svc_kernel_mem_size < h->kernel_size) {
        print(L"tinycplat uefi stub: the partition plan "
              L"allows the service kernel ");
        print_hex(peer_plan.svc_kernel_mem_size);
        print(L" bytes of memory, but the service image's "
              L"kernel file alone is ");
        print_hex(h->kernel_size);
        print(L" bytes.  The plan and the image come from "
              L"different builds: rebuild both with "
              PEER_SCRIPT_W
              L" from the same tree and "
              L"copy peerplan.bin and svcimg.bin together.\r\n");
        return EFI_INVALID_PARAMETER;
    }
    st = fw_carves_build();
    if (st) {
        print(L"tinycplat uefi stub: peer: reading the "
              L"firmware memory map failed, so the ranges "
              L"the firmware keeps for itself inside the "
              L"service partition cannot be named reserved "
              L"in the service kernel's map, and the flat "
              L"side's descriptor table and page tables "
              L"would be handed to that kernel as ordinary "
              L"memory.  The stub stops here rather than "
              L"build that map.\r\n");
        return st;
    }
    st = alloc_at(peer_plan.svc_kernel_pa,
                  (peer_plan.svc_kernel_mem_size + 0xFFF) >> 12,
                  EfiLoaderData);
    if (st) {
        print(L"tinycplat uefi stub: peer kernel alloc_at "
              L"failed\r\n");
        return st;
    }
    st = alloc_at(peer_plan.svc_initrd_pa,
                  (h->initrd_size + 0xFFF) >> 12, EfiLoaderData);
    if (st) {
        print(L"tinycplat uefi stub: peer initrd alloc_at "
              L"failed\r\n");
        return st;
    }
    st = alloc_at(peer_plan.svc_boot_data_pa,
                  (h->dtb_size + 0xFFF) >> 12, EfiLoaderData);
    if (st) {
        print(L"tinycplat uefi stub: peer boot data "
              L"alloc_at failed\r\n");
        return st;
    }
    {
        const uint8_t *src;
        uint8_t *dst;
        src = img + h->kernel_off;
        dst = (uint8_t *)peer_plan.svc_kernel_pa;
        mem_cpy(dst, src, (UINTN)h->kernel_size);
        if (peer_plan.svc_kernel_mem_size > h->kernel_size)
            mem_set(dst + h->kernel_size, 0,
                    (UINTN)(peer_plan.svc_kernel_mem_size
                            - h->kernel_size));
        src = img + h->initrd_off;
        dst = (uint8_t *)peer_plan.svc_initrd_pa;
        mem_cpy(dst, src, (UINTN)h->initrd_size);
        src = img + h->dtb_off;
        dst = (uint8_t *)peer_plan.svc_boot_data_pa;
        mem_cpy(dst, src, (UINTN)h->dtb_size);
    }
    report(L"tinycplat uefi stub: peer parts placed\r\n");
    mem_set((void *)peer_plan.window_pa, 0, 0x200000);
    mem_set((void *)peer_plan.ledger_pa, 0,
            (UINTN)peer_plan.ledger_size);

    /* the descriptor, the same words the aarch64 seat
     * publishes */
    d = (struct tinycplat_peer_desc *)peer_plan.desc_pa;
    mem_set(d, 0, sizeof(*d));
    d->magic = TINYCPLAT_PEER_DESC_MAGIC;
    d->version = TINYCPLAT_PEER_DESC_VERSION;
    d->window_pa = peer_plan.window_pa;
    d->ledger_pa = peer_plan.ledger_pa;
    d->ledger_size = peer_plan.ledger_size;
    d->pool_pa = peer_plan.pool_pa;
    d->pool_size = peer_plan.pool_size;
    d->pool_block_size = peer_plan.pool_block_size;
    d->bell_to_svc_irq = peer_plan.bell_to_svc_irq;
    d->bell_to_flat_irq = peer_plan.bell_to_flat_irq;
    d->rsrc_to_flat_irq = peer_plan.rsrc_to_flat_irq;
    d->flat_cpu_mask = peer_plan.flat_cpu_mask;
    d->svc_cpu_mask = peer_plan.svc_cpu_mask;
    d->migratable_idx = peer_plan.migratable_idx;
    d->svc_boot_cpu_id = peer_plan.svc_boot_cpu_id;
    d->own_cpu_id = stub_apic_id();
    d->svc_mem_base = peer_plan.svc_mem_base;
    d->svc_mem_size = peer_plan.svc_mem_size;
    d->flat_mem_base = peer_plan.flat_mem_base;
    d->flat_mem_size = peer_plan.flat_mem_size;
    bi->peer_desc = peer_plan.desc_pa;
    bi->peer_desc_size = sizeof(*d);
    report(L"tinycplat uefi stub: peer descriptor published\r\n");

    /* the boot_params page: the staged template's first
     * page is zero; the setup header is the bzImage's own
     * (file offsets 0x1F1..0x26C), and the fields a loader
     * owns are filled from the plan */
    bp = (uint8_t *)peer_plan.svc_boot_data_pa;
    mem_set(bp, 0, 4096);
    mem_cpy(bp + 0x1F1,
            (const uint8_t *)peer_plan.svc_kernel_pa + 0x1F1,
            0x26C - 0x1F1);
    /* the sentinel byte at 0x1EF stays zero, as the boot
     * protocol requires: the page was cleared whole and
     * only the setup_header portion copied in.  A nonzero
     * sentinel tells the kernel the loader copied the
     * setup sector sloppily, and its decompressor then
     * sanitizes the page in place - preserving the header
     * and the e820 table but zeroing fields outside its
     * list, acpi_rsdp_addr among them, which would leave
     * the service kernel without its ACPI tables. */
    bp[0x210] = 0xFF;                        /* type_of_loader */
    bp[0x211] |= 1;                          /* LOADED_HIGH */
    /* the protected-mode image does not start at the file's
     * first byte: (setup_sects + 1) 512-byte setup sectors
     * precede it (a zero setup_sects means four), and
     * code32_start names the protected-mode base, the
     * address the entry computation below starts from */
    {
        uint32_t ssects = ((const uint8_t *)
                           peer_plan.svc_kernel_pa)[0x1F1];
        if (!ssects)
            ssects = 4;
        peer_pm_base = peer_plan.svc_kernel_pa
                     + ((uint64_t)(ssects + 1) << 9);
    }
    wr32(bp + 0x214, (uint32_t)peer_pm_base);
    wr32(bp + 0x218, (uint32_t)peer_plan.svc_initrd_pa);
    wr32(bp + 0x21C, (uint32_t)h->initrd_size);
    wr32(bp + 0x228, (uint32_t)
         (peer_plan.svc_boot_data_pa + 0x1000));

    rsdp_shadow = acpi_shadow_build();
    if (!rsdp_shadow)
        return EFI_INVALID_PARAMETER;
    wr64(bp + 0x070, rsdp_shadow);           /* acpi_rsdp_addr */

    /* the partition as an e820 map: the low pages the
     * kernel's own startup needs, the service partition
     * as memory with the firmware's own ranges inside it
     * cut out as reserved (see fw_carves_build), and the
     * shared regions as reserved islands inside it - the
     * frame pool is claimed through the ledger, never
     * through the page allocator, exactly as on the
     * aarch64 seat */
    e820_add(bp, &n820, 0x1000, 0x7000, 1);
    e820_add(bp, &n820, 0xA000, 0x95000, 1);
    {
        uint64_t cur = peer_plan.svc_mem_base;
        uint64_t end = cur + peer_plan.svc_mem_size;
        uint32_t ci;

        for (ci = 0; ci < fw_ncarve; ci++) {
            if (fw_carve_addr[ci] > cur)
                e820_add(bp, &n820, cur,
                         fw_carve_addr[ci] - cur, 1);
            e820_add(bp, &n820, fw_carve_addr[ci],
                     fw_carve_size[ci], 2);
            cur = fw_carve_addr[ci] + fw_carve_size[ci];
        }
        if (cur < end)
            e820_add(bp, &n820, cur, end - cur, 1);
    }
    e820_add(bp, &n820, peer_plan.window_pa, 0x200000, 2);
    e820_add(bp, &n820, peer_plan.ledger_pa,
             peer_plan.ledger_size, 2);
    e820_add(bp, &n820, peer_plan.pool_pa,
             peer_plan.pool_size, 2);
    e820_add(bp, &n820, peer_plan.svc_boot_data_pa,
             h->dtb_size, 2);
    bp[0x1E8] = (uint8_t)n820;
    report(L"tinycplat uefi stub: peer boot params built\r\n");
    (void)page;
    (void)data;
    (void)lapic;
    (void)i;
    return EFI_SUCCESS;
}

/* start the service boot CPU, after ExitBootServices.
 *
 * Everything above is placement and paperwork; the start
 * itself waits until the firmware is out, because on this
 * architecture the firmware keeps its own machinery for
 * the parked CPUs alive until then: its multiprocessor
 * library wakes them with SIPIs to a low page it treats
 * as its own and rewrites as it goes (measured on OVMF:
 * SIPIs to the very page a pre-exit start had prepared,
 * issued while the stub ran, and the prepared page's
 * contents replaced under the starting CPU).  After the
 * exit nothing else starts CPUs or writes low pages, and
 * an INIT/SIPI start is the plain architectural one -
 * the same reason operating systems start their secondary
 * CPUs only once boot services are gone. */
static void peer_kick_x86(void)
{
    volatile uint8_t *page;
    volatile uint64_t *data;
    volatile uint32_t *lapic;
    uint32_t ssects;
    unsigned i;

    /* the startup page for the service boot CPU: the
     * shared climb, entered by SIPI at this page, landing
     * on the bzImage's 64-bit entry (0x200 bytes into the
     * protected-mode image) with RSI at the boot_params
     * page and the page tables this CPU already runs -
     * the firmware's identity map covers the whole
     * machine, and the kernel's decompressor builds its
     * own tables from there */
    page = (volatile uint8_t *)(uintptr_t)PEER_TRAMP_SVC_PA;
    for (i = 0; i < 4096; i++)
        page[i] = 0;
    mem_cpy((void *)page, peer_trampoline_page_x86,
            sizeof(peer_trampoline_page_x86));
    *(volatile uint32_t *)(page + 0x2E0) =
        (uint32_t)(PEER_TRAMP_SVC_PA + 0x40);
    *(volatile uint16_t *)(page + 0x2E0 + 4) = 0x08;
    *(volatile uint16_t *)(page + 0x2F0) = 0x2F;
    *(volatile uint32_t *)(page + 0x2F0 + 2) =
        (uint32_t)(PEER_TRAMP_SVC_PA + 0x200);
    ssects = ((const uint8_t *)peer_plan.svc_kernel_pa)[0x1F1];
    if (!ssects)
        ssects = 4;
    data = (volatile uint64_t *)(page + 0xF00);
    data[0] = peer_plan.svc_kernel_pa
            + ((uint64_t)(ssects + 1) << 9) + 0x200;
    data[1] = PEER_TRAMP_SVC_PA + 0xF00;
    data[2] = 0;
    data[3] = peer_plan.svc_boot_data_pa;
    data[4] = stub_cr3();

    /* the partition's initial interrupt state on this
     * architecture is simpler than the aarch64 seat's:
     * there is no shared distributor state to establish.
     * The doorbell lines' receivers program their own
     * controllers (the service kernel its IOAPIC pin when
     * it takes the interrupt, the flat side its local
     * APIC), and the senders only ever send.  What the
     * partitioner establishes is only that nothing of the
     * firmware's targets the service CPU: its local APIC
     * is reset by the INIT below, which is the
     * architecture's own blank state. */
    lapic = stub_lapic();
    lapic[0xF0 / 4] |= 0x1FF;   /* own APIC, software on */
    stub_icr(lapic, (uint32_t)peer_plan.svc_boot_cpu_id,
             0xC500);                            /* INIT assert */
    stub_delay(30000000);
    stub_icr(lapic, (uint32_t)peer_plan.svc_boot_cpu_id,
             0x8500);                            /* INIT deassert */
    stub_delay(3000000);
    stub_icr(lapic, (uint32_t)peer_plan.svc_boot_cpu_id,
             0x4600 | (PEER_TRAMP_SVC_PA >> 12));   /* SIPI */
    stub_delay(3000000);
    stub_icr(lapic, (uint32_t)peer_plan.svc_boot_cpu_id,
             0x4600 | (PEER_TRAMP_SVC_PA >> 12));   /* SIPI */
    stub_serial_print("tinycplat uefi stub: peer service "
                      "cpu started\r\n");
}
#endif /* __x86_64__ */

#endif /* __aarch64__ || __x86_64__ */

EFI_STATUS efi_main(EFI_HANDLE Image, EFI_SYSTEM_TABLE *ST)
{
    EFI_STATUS st;
    EFI_LOADED_IMAGE_PROTOCOL *li = 0;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = 0;
    EFI_FILE_PROTOCOL *root = 0, *file = 0;
    EFI_FILE_INFO *finfo = 0;
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop = 0;
    struct tinycplat_bootinfo *bi = 0;
    struct tinycplat_boot_mem *norm = 0;
    EFI_MEMORY_DESCRIPTOR *raw = 0;
    uint64_t base = PAYLOAD_BASE;
    uint64_t fsize = 0, pages;
    UINTN rawcap = 0, normcap = 0;
    int tries;

    gST = ST;
    gBS = ST->BootServices;
    gBS->SetWatchdogTimer(0, 0, 0, 0);
    print(L"tinycplat uefi stub\r\n");

    st = gBS->HandleProtocol(Image, (EFI_GUID *)&guid_loaded_image,
                             (void **)&li);
    if (st)
        return fail(1, st);
    st = gBS->HandleProtocol(li->DeviceHandle, (EFI_GUID *)&guid_sfs,
                             (void **)&fs);
    if (st)
        return fail(2, st);
    st = fs->OpenVolume(fs, &root);
    if (st)
        return fail(3, st);
#if defined(__aarch64__) || defined(__x86_64__)
    if (load_peerplan(root, li->FilePath) < 0)
        return fail(13, EFI_INVALID_PARAMETER);
    if (peer_plan_ok) {
        base = peer_plan.flat_payload_base;
        st = reserve_peer_regions();
        if (st)
            return fail(11, st);
        report(L"tinycplat uefi stub: peer regions reserved\r\n");
    }
#endif
    {
        CHAR16 path[260];
        sibling_path(li->FilePath, L"payload.bin", path);
        st = root->Open(root, &file, path, EFI_FILE_MODE_READ, 0);
        if (st) {
            st = root->Open(root, &file, L"\\payload.bin",
                            EFI_FILE_MODE_READ, 0);
            if (st)
                return fail(4, st);
        }
    }
    {
        UINTN isz = 0;
        st = gBS->AllocatePool(EfiLoaderData, 1024, (void **)&finfo);
        if (st)
            return fail(5, st);
        isz = 1024;
        st = file->GetInfo(file, (EFI_GUID *)&guid_file_info, &isz,
                           finfo);
        if (st)
            return fail(5, st);
        fsize = finfo->FileSize;
        gBS->FreePool(finfo);
    }
    pages = (fsize + 0xFFF) >> 12;
    st = gBS->AllocatePages(AllocateAddress, EfiLoaderCode, pages,
                            &base);
    if (st)
        return fail(6, st);
    {
        uint64_t off = 0;
        while (off < fsize) {
            UINTN want = fsize - off;
            st = file->Read(file, &want, (void *)(base + off));
            if (st || want == 0)
                return fail(7, st);
            off += want;
        }
    }
    file->Close(file);
    file = 0;

    st = gBS->AllocatePool(EfiLoaderData, sizeof(*bi), (void **)&bi);
    if (st)
        return fail(8, st);
    mem_set(bi, 0, sizeof(*bi));
    bi->magic = TINYCPLAT_BOOTINFO_MAGIC;
    bi->version = TINYCPLAT_BOOTINFO_VERSION;
    bi->variant = TINYCPLAT_BOOT_UEFI;
    bi->image_base = base;
    bi->image_size = fsize;

    {
        /* the service image, when one sits next to the
         * payload: loaded whole, described in the handoff,
         * never an error when absent */
        CHAR16 path[260];
        EFI_FILE_PROTOCOL *sf = 0;
        sibling_path(li->FilePath, L"svcimg.bin", path);
        st = root->Open(root, &sf, path, EFI_FILE_MODE_READ, 0);
        if (st)
            st = root->Open(root, &sf, L"\\svcimg.bin",
                            EFI_FILE_MODE_READ, 0);
        if (!st && sf) {
            UINTN isz = 1024;
            st = gBS->AllocatePool(EfiLoaderData, 1024,
                                   (void **)&finfo);
            if (!st) {
                st = sf->GetInfo(sf,
                                 (EFI_GUID *)&guid_file_info,
                                 &isz, finfo);
                if (!st && finfo->FileSize) {
                    uint64_t ssize = finfo->FileSize;
                    uint64_t spages = (ssize + 0xFFF) >> 12;
                    uint64_t sbase = 0;
#if defined(__aarch64__) || defined(__x86_64__)
                    if (peer_plan_ok) {
                        /* the staged image's pinned home:
                         * the gap between the frame pool
                         * and the flat partition, in no
                         * operating system's way (the
                         * service kernel will treat its
                         * whole partition as its own, so
                         * the staged copy must not sit in
                         * it - the flat side still reads
                         * the image header from here at
                         * its first enable) */
                        sbase = peer_plan.pool_pa
                              + peer_plan.pool_size;
                        st = alloc_at(sbase, spages,
                                      EfiLoaderData);
                        if (st)
                            sbase = 0;
                    }
                    if (!sbase)
#endif
                    st = gBS->AllocatePages(AllocateAnyPages,
                                            EfiLoaderData,
                                            spages, &sbase);
                    if (!st) {
                        uint64_t off = 0;
                        while (off < ssize) {
                            UINTN want = ssize - off;
                            st = sf->Read(sf, &want,
                                          (void *)(sbase + off));
                            if (st || want == 0)
                                break;
                            off += want;
                        }
                        if (!st && off == ssize) {
                            bi->svc_image_base = sbase;
                            bi->svc_image_size = ssize;
                        }
                    }
                }
                gBS->FreePool(finfo);
                finfo = 0;
            }
            sf->Close(sf);
        }
    }
    /* every file this stub needs is read by now, in
     * every seat: close the boot volume here, before any
     * service launch.  In the co-kernel seat the service
     * kernel boots while this firmware is frozen
     * mid-flow, and its bus enumeration claims the boot
     * device for itself - a firmware call left
     * straddling the first switch that waits on that
     * device (the volume close's flush, above all)
     * waits for a completion the device, now in the
     * service kernel's hands, never signals back. */
    root->Close(root);
#if defined(__aarch64__)
    if (peer_plan_ok && bi->svc_image_base) {
        report(L"tinycplat uefi stub: launching peer service\r\n");
        st = launch_peer((const uint8_t *)bi->svc_image_base,
                         bi);
        if (st)
            return fail(12, st);
    }
#endif
#if defined(__x86_64__)
    if (peer_plan_ok && bi->svc_image_base) {
        report(L"tinycplat uefi stub: launching peer service\r\n");
        st = launch_peer_x86((const uint8_t *)bi->svc_image_base,
                             bi);
        if (st)
            return fail(12, st);
    }
#endif

    {
        /* a firmware is free to leave devices it did not need
         * for its own console unconnected - on AAVMF the PCI
         * display is one of them, and its GOP only exists once
         * the controller is connected.  Connecting every handle
         * is the standard way to ask for the full device set
         * before looking protocols up. */
        EFI_HANDLE *handles = 0;
        UINTN nhandles = 0, hi;
        /* in the partitioned seat the service kernel is
         * already running on its own CPUs and probing
         * the devices the plan assigns to it.  Connecting
         * every handle here would have the firmware's
         * drivers start those same devices (resets and
         * config cycles) in parallel with the kernel's
         * own probes - the two sides' device management
         * would contend for one device state, against
         * the seat's ownership split.  The connect-all
         * below exists to materialise the display's GOP;
         * in the peer seat the firmware's own console
         * setup has already connected the display before
         * this stub was loaded, so the lookup that
         * follows finds it without the loop. */
        if (!peer_plan_ok
            && !gBS->LocateHandleBuffer(0, 0, 0, &nhandles,
                                     &handles)) {
            for (hi = 0; hi < nhandles; hi++)
                gBS->ConnectController(handles[hi], 0, 0, 1);
            gBS->FreePool(handles);
        }
    }
    if (!gBS->LocateProtocol((EFI_GUID *)&guid_gop, 0, (void **)&gop)
        && gop && gop->Mode && gop->Mode->Info) {
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info;
        /* a firmware that never had a reason to set the mode
         * (serial-first console policy) leaves the current mode
         * with no framebuffer; setting the mode it already
         * reports is what materializes it */
        if (gop->Mode->FrameBufferBase == 0 && gop->SetMode)
            gop->SetMode(gop, gop->Mode->Mode);
        info = gop->Mode->Info;
        bi->fb_base = gop->Mode->FrameBufferBase;
        bi->fb_width = info->HorizontalResolution;
        bi->fb_height = info->VerticalResolution;
        bi->fb_pitch = (uint64_t)info->PixelsPerScanLine * 4;
        bi->fb_format = info->PixelFormat == 0 ? TINYCPLAT_FB_RGBX8888
                      : info->PixelFormat == 1 ? TINYCPLAT_FB_BGRX8888
                      : info->PixelFormat == 2 ? TINYCPLAT_FB_BITMASK
                                               : TINYCPLAT_FB_BLT_ONLY;
        if (bi->fb_format == TINYCPLAT_FB_RGBX8888
            || bi->fb_format == TINYCPLAT_FB_BGRX8888)
            bi->flags |= TINYCPLAT_BOOT_F_FB;
    }
    {
        UINTN i;
        for (i = 0; i < ST->NumberOfTableEntries; i++) {
            if (guid_eq(&ST->ConfigurationTable[i].VendorGuid,
                        &guid_acpi2)
                || guid_eq(&ST->ConfigurationTable[i].VendorGuid,
                           &guid_acpi1)) {
                bi->acpi_rsdp =
                    (uint64_t)ST->ConfigurationTable[i].VendorTable;
                bi->flags |= TINYCPLAT_BOOT_F_ACPI;
                break;
            }
        }
    }

    /* the exit loop: the map is only final at the successful
     * ExitBootServices call, so size, fetch, convert and exit
     * are one retry unit */
    for (tries = 0; tries < 8; tries++) {
        UINTN msize = 0, mkey = 0, dsize = 0;
        uint32_t dver = 0;
        UINTN n, i;
        gBS->GetMemoryMap(&msize, 0, &mkey, &dsize, &dver);
        if (msize + 16 * dsize > rawcap) {
            if (raw)
                gBS->FreePool(raw);
            rawcap = msize + 16 * dsize;
            st = gBS->AllocatePool(EfiLoaderData, rawcap,
                                   (void **)&raw);
            if (st)
                return fail(9, st);
        }
        if (msize / dsize + 16 > normcap) {
            if (norm)
                gBS->FreePool(norm);
            normcap = msize / dsize + 16;
            st = gBS->AllocatePool(EfiLoaderData,
                                   normcap * sizeof(*norm),
                                   (void **)&norm);
            if (st)
                return fail(9, st);
        }
        msize = rawcap;
        st = gBS->GetMemoryMap(&msize, raw, &mkey, &dsize, &dver);
        if (st)
            continue; /* map grew past the slack: resize, retry */
        n = msize / dsize;
        for (i = 0; i < n; i++) {
            EFI_MEMORY_DESCRIPTOR *d =
                (EFI_MEMORY_DESCRIPTOR *)((uint8_t *)raw + i * dsize);
            norm[i].base = d->PhysicalStart;
            norm[i].length = d->NumberOfPages << 12;
            norm[i].type = convert_type(d->Type);
            norm[i].reserved = 0;
        }
        bi->memmap = (uint64_t)norm;
        bi->memmap_count = n;
        bi->flags |= TINYCPLAT_BOOT_F_MEMMAP;
        st = gBS->ExitBootServices(Image, mkey);
        if (!st)
            break;
    }
    if (st)
        return fail(10, st);

#if defined(__x86_64__)
    /* the service CPU starts only now: before the exit the
     * firmware's own multiprocessor machinery still owns
     * the parked CPUs (see peer_kick_x86) */
    if (peer_plan_ok && bi->svc_image_base)
        peer_kick_x86();
#endif

#if defined(__aarch64__)
    if (peer_plan_ok
        && (peer_plan.flags & TINYCSVC_PEER_PLAN_F_PEER1)) {
        /* the co-kernel seat: the firmware's exit path
         * has just shut the shared interrupt
         * distributor's global enable off, as it does
         * for any OS it hands the machine to - but in
         * this seat the service OS sharing that
         * distributor is already booted and live on the
         * other side of the pipe, and by the pipe's
         * design it does not initialise the distributor
         * again when it resumes (it only ever exchanges
         * CPU-interface state around a switch).  Hand
         * the machine over with the shared distributor
         * enabled, the state both domains were running
         * with before the exit.  (The exit path also
         * disabled the service kernel's interrupt
         * sources; those are the kernel domain's own
         * state, and its side of the pipe restores them
         * when it resumes - see the hook in the service
         * kernel.) */
        *(volatile uint32_t *)(uintptr_t)0x08000000 = 1;
        __asm__ volatile("dsb sy" ::: "memory");
    }
#endif


    {
        void *top = (void *)(((uintptr_t)stub_stack
                             + sizeof(stub_stack)) & ~(uintptr_t)15);
        int rc = uefi_enter(top, base, bi);
        exit_disposition(rc);
    }
    return EFI_SUCCESS; /* not reached */
}
