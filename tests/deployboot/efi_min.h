/* efi_min.h - the least UEFI surface the seed and
 * marker applications use: the runtime services'
 * variable calls and ResetSystem, reached through the
 * system table.  Layouts are the specification's.
 * Compiled for the PE target (LLP64): uint64_t here is
 * the compiler's own. */
#ifndef DEPLOYBOOT_EFI_MIN_H
#define DEPLOYBOOT_EFI_MIN_H

#include <stdint.h>
#include <stddef.h>

typedef uint64_t UINTN;
typedef uint64_t EFI_STATUS;
typedef void *EFI_HANDLE;
typedef uint16_t CHAR16;

typedef struct {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t Data4[8];
} EFI_GUID;

typedef struct {
    uint64_t Signature;
    uint32_t Revision;
    uint32_t HeaderSize;
    uint32_t CRC32;
    uint32_t Reserved;
} EFI_TABLE_HEADER;

typedef struct EFI_RUNTIME_SERVICES {
    EFI_TABLE_HEADER Hdr;
    void *GetTime, *SetTime, *GetWakeupTime,
        *SetWakeupTime, *SetVirtualAddressMap,
        *ConvertPointer;
    EFI_STATUS (*GetVariable)(CHAR16 *, EFI_GUID *,
                              uint32_t *, UINTN *,
                              void *);
    EFI_STATUS (*GetNextVariableName)(UINTN *,
                                      CHAR16 *,
                                      EFI_GUID *);
    EFI_STATUS (*SetVariable)(CHAR16 *, EFI_GUID *,
                              uint32_t, UINTN, void *);
    EFI_STATUS (*GetNextHighMonotonicCount)(uint32_t *);
    void (*ResetSystem)(int, EFI_STATUS, UINTN, void *);
} EFI_RUNTIME_SERVICES;

typedef struct EFI_SYSTEM_TABLE {
    EFI_TABLE_HEADER Hdr;
    CHAR16 *FirmwareVendor;
    uint32_t FirmwareRevision;
    EFI_HANDLE ConsoleInHandle;
    void *ConIn;
    EFI_HANDLE ConsoleOutHandle;
    void *ConOut;
    EFI_HANDLE StandardErrorHandle;
    void *StdErr;
    EFI_RUNTIME_SERVICES *RuntimeServices;
    void *BootServices;
    UINTN NumberOfTableEntries;
    void *ConfigurationTable;
} EFI_SYSTEM_TABLE;

/* EFI_VARIABLE_NON_VOLATILE | BOOTSERVICE_ACCESS |
 * RUNTIME_ACCESS: the attributes every boot entry
 * variable carries */
#define EFI_VAR_ATTRS 0x7

static const EFI_GUID EFI_GLOBAL_GUID = {
    0x8BE4DF61, 0x93CA, 0x11D2,
    { 0xAA, 0x0D, 0x00, 0xE0, 0x98, 0x03, 0x2B, 0x8C }
};

void serial_puts(const char *s);

#endif
