/*
 * SPDX-License-Identifier: MIT
 * WPO First-Party Bootloader Core — ARM32 UEFI 2.3+ & USBFnIo HAL
 * Shared across all Windows Phone 8 / 8.1 / 10 Mobile ARM32 UEFI devices.
 */
#ifndef WPO_UEFI_H
#define WPO_UEFI_H

#include "wpo_boot_types.h"

typedef u32   UINTN;
typedef u32   EFI_STATUS;
typedef void *EFI_HANDLE;
typedef void *EFI_EVENT;
typedef u64   EFI_PHYSICAL_ADDRESS;
typedef u64   EFI_VIRTUAL_ADDRESS;
typedef u64   EFI_LBA;

#define EFI_SUCCESS            0U
#define EFI_ERROR_BIT          0x80000000U
#define EFI_ERROR(s)           (((s) & EFI_ERROR_BIT) != 0U)
#define EFI_BUFFER_TOO_SMALL   (EFI_ERROR_BIT | 5U)
#define EFI_NOT_READY          (EFI_ERROR_BIT | 6U)
#define EFI_NOT_FOUND          (EFI_ERROR_BIT | 14U)

#define EFI_SYSTEM_TABLE_SIGNATURE 0x5453595320494249ULL

typedef struct {
    u32 Data1;
    u16 Data2;
    u16 Data3;
    u8  Data4[8];
} EFI_GUID;

typedef struct {
    u64 Signature;
    u32 Revision;
    u32 HeaderSize;
    u32 CRC32;
    u32 Reserved;
} EFI_TABLE_HEADER;

typedef struct {
    u32 Type;
    u32 Pad;
    EFI_PHYSICAL_ADDRESS PhysicalStart;
    EFI_VIRTUAL_ADDRESS  VirtualStart;
    u64 NumberOfPages;
    u64 Attribute;
} EFI_MEMORY_DESCRIPTOR;

typedef enum {
    AllocateAnyPages = 0,
    AllocateMaxAddress = 1,
    AllocateAddress = 2
} EFI_ALLOCATE_TYPE;

typedef enum {
    EfiReservedMemoryType = 0,
    EfiLoaderCode = 1,
    EfiLoaderData = 2,
    EfiBootServicesCode = 3,
    EfiBootServicesData = 4,
    EfiRuntimeServicesCode = 5,
    EfiRuntimeServicesData = 6,
    EfiConventionalMemory = 7
} EFI_MEMORY_TYPE;

typedef enum {
    AllHandles = 0,
    ByRegisterNotify = 1,
    ByProtocol = 2
} EFI_LOCATE_SEARCH_TYPE;

typedef enum {
    EfiResetCold = 0,
    EfiResetWarm = 1,
    EfiResetShutdown = 2
} EFI_RESET_TYPE;

typedef struct {
    u16 ScanCode;
    u16 UnicodeChar;
} EFI_INPUT_KEY;

typedef struct _EFI_SIMPLE_TEXT_INPUT_PROTOCOL EFI_SIMPLE_TEXT_INPUT_PROTOCOL;
struct _EFI_SIMPLE_TEXT_INPUT_PROTOCOL {
    EFI_STATUS (*Reset)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This, u8 ExtendedVerification);
    EFI_STATUS (*ReadKeyStroke)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This, EFI_INPUT_KEY *Key);
    EFI_EVENT   WaitForKey;
};

typedef struct {
    u32 Version;
    u32 HorizontalResolution;
    u32 VerticalResolution;
    u32 PixelFormat;
    u32 RedMask;
    u32 GreenMask;
    u32 BlueMask;
    u32 ReservedMask;
    u32 PixelsPerScanLine;
} EFI_GRAPHICS_OUTPUT_MODE_INFORMATION;

typedef struct {
    u32 MaxMode;
    u32 Mode;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info;
    UINTN SizeOfInfo;
    EFI_PHYSICAL_ADDRESS FrameBufferBase;
    UINTN FrameBufferSize;
} EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE;

typedef struct {
    u8 Blue;
    u8 Green;
    u8 Red;
    u8 Reserved;
} EFI_GRAPHICS_OUTPUT_BLT_PIXEL;

typedef enum {
    EfiBltVideoFill = 0,
    EfiBltVideoToBltBuffer = 1,
    EfiBltBufferToVideo = 2,
    EfiBltVideoToVideo = 3
} EFI_GRAPHICS_OUTPUT_BLT_OPERATION;

typedef struct _EFI_GRAPHICS_OUTPUT_PROTOCOL EFI_GRAPHICS_OUTPUT_PROTOCOL;
struct _EFI_GRAPHICS_OUTPUT_PROTOCOL {
    void *QueryMode;
    void *SetMode;
    EFI_STATUS (*Blt)(
        EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
        EFI_GRAPHICS_OUTPUT_BLT_PIXEL *BltBuffer,
        EFI_GRAPHICS_OUTPUT_BLT_OPERATION BltOperation,
        UINTN SourceX,
        UINTN SourceY,
        UINTN DestinationX,
        UINTN DestinationY,
        UINTN Width,
        UINTN Height,
        UINTN Delta);
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE *Mode;
};

typedef struct {
    u32 MediaId;
    u8  RemovableMedia;
    u8  MediaPresent;
    u8  LogicalPartition;
    u8  ReadOnly;
    u8  WriteCaching;
    u8  _pad0[3];
    u32 BlockSize;
    u32 IoAlign;
    u32 _pad1;
    EFI_LBA LastBlock;
} EFI_BLOCK_IO_MEDIA;

typedef struct _EFI_BLOCK_IO_PROTOCOL EFI_BLOCK_IO_PROTOCOL;
struct _EFI_BLOCK_IO_PROTOCOL {
    u64 Revision;
    EFI_BLOCK_IO_MEDIA *Media;
    EFI_STATUS (*Reset)(EFI_BLOCK_IO_PROTOCOL *This, u8 ExtendedVerification);
    EFI_STATUS (*ReadBlocks)(EFI_BLOCK_IO_PROTOCOL *This, u32 MediaId, EFI_LBA Lba, UINTN BufferSize, void *Buffer);
    EFI_STATUS (*WriteBlocks)(EFI_BLOCK_IO_PROTOCOL *This, u32 MediaId, EFI_LBA Lba, UINTN BufferSize, void *Buffer);
    EFI_STATUS (*FlushBlocks)(EFI_BLOCK_IO_PROTOCOL *This);
};

typedef struct __attribute__((packed)) {
    u8  Length;
    u8  DescriptorType;
    u16 BcdUSB;
    u8  DeviceClass;
    u8  DeviceSubClass;
    u8  DeviceProtocol;
    u8  MaxPacketSize0;
    u16 IdVendor;
    u16 IdProduct;
    u16 BcdDevice;
    u8  StrManufacturer;
    u8  StrProduct;
    u8  StrSerialNumber;
    u8  NumConfigurations;
} EFI_USB_DEVICE_DESCRIPTOR;

typedef struct __attribute__((packed)) {
    u8  Length;
    u8  DescriptorType;
    u16 TotalLength;
    u8  NumInterfaces;
    u8  ConfigurationValue;
    u8  Configuration;
    u8  Attributes;
    u8  MaxPower;
} EFI_USB_CONFIG_DESCRIPTOR;

typedef struct __attribute__((packed)) {
    u8  Length;
    u8  DescriptorType;
    u8  InterfaceNumber;
    u8  AlternateSetting;
    u8  NumEndpoints;
    u8  InterfaceClass;
    u8  InterfaceSubClass;
    u8  InterfaceProtocol;
    u8  Interface;
} EFI_USB_INTERFACE_DESCRIPTOR;

typedef struct __attribute__((packed)) {
    u8  Length;
    u8  DescriptorType;
    u8  EndpointAddress;
    u8  Attributes;
    u16 MaxPacketSize;
    u8  Interval;
} EFI_USB_ENDPOINT_DESCRIPTOR;

typedef struct __attribute__((packed)) {
    u8  RequestType;
    u8  Request;
    u16 Value;
    u16 Index;
    u16 Length;
} EFI_USB_DEVICE_REQUEST;

typedef struct {
    EFI_USB_INTERFACE_DESCRIPTOR *InterfaceDescriptor;
    EFI_USB_ENDPOINT_DESCRIPTOR **EndpointDescriptorTable;
} EFI_USB_INTERFACE_INFO;

typedef struct {
    EFI_USB_CONFIG_DESCRIPTOR *ConfigDescriptor;
    EFI_USB_INTERFACE_INFO   **InterfaceInfoTable;
} EFI_USB_CONFIG_INFO;

typedef struct {
    EFI_USB_DEVICE_DESCRIPTOR *DeviceDescriptor;
    EFI_USB_CONFIG_INFO      **ConfigInfoTable;
} EFI_USB_DEVICE_INFO;

typedef enum {
    EfiUsbMsgNone = 0,
    EfiUsbMsgSetupPacket = 1,
    EfiUsbMsgEndpointStatusChangedRx = 2,
    EfiUsbMsgEndpointStatusChangedTx = 3,
    EfiUsbMsgBusEventDetach = 4,
    EfiUsbMsgBusEventAttach = 5,
    EfiUsbMsgBusEventReset = 6,
    EfiUsbMsgBusEventSuspend = 7,
    EfiUsbMsgBusEventResume = 8,
    EfiUsbMsgBusEventSpeed = 9
} EFI_USBFN_MESSAGE;

typedef enum {
    EfiUsbEndpointDirectionHostOut = 0,
    EfiUsbEndpointDirectionHostIn  = 1
} EFI_USBFN_ENDPOINT_DIRECTION;

typedef enum {
    UsbTransferStatusUnknown = 0,
    UsbTransferStatusComplete = 1,
    UsbTransferStatusAborted = 2,
    UsbTransferStatusActive = 3,
    UsbTransferStatusNone = 4
} EFI_USBFN_TRANSFER_STATUS;

typedef struct {
    UINTN BytesTransferred;
    u32   TransferStatus;
    u8    EndpointIndex;
    u8    _pad[3];
    u32   Direction;
    void *Buffer;
} EFI_USBFN_TRANSFER_RESULT;

typedef union {
    EFI_USB_DEVICE_REQUEST    udr;
    EFI_USBFN_TRANSFER_RESULT utr;
    u32                       ubs;
} EFI_USBFN_MESSAGE_PAYLOAD;

typedef struct _EFI_USBFN_IO_PROTOCOL EFI_USBFN_IO_PROTOCOL;
struct _EFI_USBFN_IO_PROTOCOL {
    u32 Revision;
    EFI_STATUS (*DetectPort)(EFI_USBFN_IO_PROTOCOL *This, u32 *PortType);
    EFI_STATUS (*ConfigureEnableEndpoints)(EFI_USBFN_IO_PROTOCOL *This, EFI_USB_DEVICE_INFO *DeviceInfo);
    EFI_STATUS (*GetEndpointMaxPacketSize)(EFI_USBFN_IO_PROTOCOL *This, u32 EndpointType, u32 BusSpeed, u16 *MaxPacketSize);
    EFI_STATUS (*GetDeviceInfo)(EFI_USBFN_IO_PROTOCOL *This, u32 Id, UINTN *BufferSize, void *Buffer);
    EFI_STATUS (*GetVendorIdProductId)(EFI_USBFN_IO_PROTOCOL *This, u16 *Vid, u16 *Pid);
    EFI_STATUS (*AbortTransfer)(EFI_USBFN_IO_PROTOCOL *This, u8 EndpointIndex, u32 Direction);
    EFI_STATUS (*GetEndpointStallState)(EFI_USBFN_IO_PROTOCOL *This, u8 EndpointIndex, u32 Direction, u8 *State);
    EFI_STATUS (*SetEndpointStallState)(EFI_USBFN_IO_PROTOCOL *This, u8 EndpointIndex, u32 Direction, u8 State);
    EFI_STATUS (*EventHandler)(EFI_USBFN_IO_PROTOCOL *This, u32 *Message, UINTN *PayloadSize, EFI_USBFN_MESSAGE_PAYLOAD *Payload);
    EFI_STATUS (*Transfer)(EFI_USBFN_IO_PROTOCOL *This, u8 EndpointIndex, u32 Direction, UINTN *BufferSize, void *Buffer);
    EFI_STATUS (*GetMaxTransferSize)(EFI_USBFN_IO_PROTOCOL *This, UINTN *MaxTransferSize);
    EFI_STATUS (*AllocateTransferBuffer)(EFI_USBFN_IO_PROTOCOL *This, UINTN Size, void **Buffer);
    EFI_STATUS (*FreeTransferBuffer)(EFI_USBFN_IO_PROTOCOL *This, void *Buffer);
    EFI_STATUS (*StartController)(EFI_USBFN_IO_PROTOCOL *This);
    EFI_STATUS (*StopController)(EFI_USBFN_IO_PROTOCOL *This);
    EFI_STATUS (*SetEndpointPolicy)(EFI_USBFN_IO_PROTOCOL *This, u8 EndpointIndex, u32 Direction, u32 PolicyType, UINTN BufferSize, void *Buffer);
    EFI_STATUS (*GetEndpointPolicy)(EFI_USBFN_IO_PROTOCOL *This, u8 EndpointIndex, u32 Direction, u32 PolicyType, UINTN *BufferSize, void *Buffer);
};

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *GetTime;
    void *SetTime;
    void *GetWakeupTime;
    void *SetWakeupTime;
    void *SetVirtualAddressMap;
    void *ConvertPointer;
    void *GetVariable;
    void *GetNextVariableName;
    void *SetVariable;
    void *GetNextHighMonotonicCount;
    void (*ResetSystem)(EFI_RESET_TYPE ResetType, EFI_STATUS ResetStatus, UINTN DataSize, void *ResetData);
} EFI_RUNTIME_SERVICES;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *RaiseTPL;
    void *RestoreTPL;
    EFI_STATUS (*AllocatePages)(EFI_ALLOCATE_TYPE Type, EFI_MEMORY_TYPE MemoryType, UINTN Pages, EFI_PHYSICAL_ADDRESS *Memory);
    EFI_STATUS (*FreePages)(EFI_PHYSICAL_ADDRESS Memory, UINTN Pages);
    EFI_STATUS (*GetMemoryMap)(UINTN *MemoryMapSize, EFI_MEMORY_DESCRIPTOR *MemoryMap, UINTN *MapKey, UINTN *DescriptorSize, u32 *DescriptorVersion);
    EFI_STATUS (*AllocatePool)(EFI_MEMORY_TYPE PoolType, UINTN Size, void **Buffer);
    EFI_STATUS (*FreePool)(void *Buffer);
    void *CreateEvent;
    void *SetTimer;
    void *WaitForEvent;
    void *SignalEvent;
    void *CloseEvent;
    void *CheckEvent;
    void *InstallProtocolInterface;
    void *ReinstallProtocolInterface;
    void *UninstallProtocolInterface;
    EFI_STATUS (*HandleProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocol, void **Interface);
    void *Reserved;
    void *RegisterProtocolNotify;
    void *LocateHandle;
    void *LocateDevicePath;
    void *InstallConfigurationTable;
    void *LoadImage;
    void *StartImage;
    void *Exit;
    void *UnloadImage;
    EFI_STATUS (*ExitBootServices)(EFI_HANDLE ImageHandle, UINTN MapKey);
    void *GetNextMonotonicCount;
    EFI_STATUS (*Stall)(UINTN Microseconds);
    EFI_STATUS (*SetWatchdogTimer)(UINTN Timeout, u64 WatchdogCode, UINTN DataSize, u16 *WatchdogData);
    void *ConnectController;
    void *DisconnectController;
    void *OpenProtocol;
    void *CloseProtocol;
    void *OpenProtocolInformation;
    void *ProtocolsPerHandle;
    EFI_STATUS (*LocateHandleBuffer)(EFI_LOCATE_SEARCH_TYPE SearchType, EFI_GUID *Protocol, void *SearchKey, UINTN *NoHandles, EFI_HANDLE **Buffer);
    EFI_STATUS (*LocateProtocol)(EFI_GUID *Protocol, void *Registration, void **Interface);
    void *InstallMultipleProtocolInterfaces;
    void *UninstallMultipleProtocolInterfaces;
    void *CalculateCrc32;
    void (*CopyMem)(void *Destination, void *Source, UINTN Length);
    void (*SetMem)(void *Buffer, UINTN Size, u8 Value);
    void *CreateEventEx;
} EFI_BOOT_SERVICES;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    u16 *FirmwareVendor;
    u32  FirmwareRevision;
    EFI_HANDLE ConsoleInHandle;
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL *ConIn;
    EFI_HANDLE ConsoleOutHandle;
    void *ConOut;
    EFI_HANDLE StandardErrorHandle;
    void *StdErr;
    EFI_RUNTIME_SERVICES *RuntimeServices;
    EFI_BOOT_SERVICES    *BootServices;
    UINTN NumberOfTableEntries;
    void *ConfigurationTable;
} EFI_SYSTEM_TABLE;

static const EFI_GUID gEfiGraphicsOutputProtocolGuid =
    { 0x9042A9DE, 0x23DC, 0x4A38, { 0x96, 0xFB, 0x7A, 0xDE, 0xD0, 0x80, 0x51, 0x6A } };
static const EFI_GUID gEfiBlockIoProtocolGuid =
    { 0x964E5B21, 0x6459, 0x11D2, { 0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } };
static const EFI_GUID gEfiUsbFnIoProtocolGuid =
    { 0x32D2963A, 0xFE5D, 0x4F30, { 0xB6, 0x33, 0x6E, 0x5D, 0xC5, 0x58, 0x03, 0xCC } };

#endif /* WPO_UEFI_H */
