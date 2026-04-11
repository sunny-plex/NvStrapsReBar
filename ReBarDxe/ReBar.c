/*
Copyright (c) 2022-2023 xCuri0 <zkqri0@gmail.com>
SPDX-License-Identifier: MIT
*/

#include <stdint.h>

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <IndustryStandard/Pci22.h>
#include <IndustryStandard/PciExpress21.h>
#include <Protocol/PciHostBridgeResourceAllocation.h>
#include <Protocol/PciRootBridgeIo.h>
#include <Library/MemoryAllocationLib.h>

#if defined(_ASSERT)
# undef _ASSERT
#endif

#include <Library/DebugLib.h>

#include "pciRegs.h"
#include "LocalAppConfig.h"
#include "StatusVar.h"
#include "PciConfig.h"
#include "S3ResumeScript.h"
#include "NvStrapsConfig.h"
#include "SetupNvStraps.h"
#include "CheckSetupVar.h"

#include "ReBar.h"

// if system time is before this year then CMOS reset will be detected and rebar will be disabled.
static unsigned const BUILD_YEAR = 2024u;

// for quirk
static uint_least16_t const
    PCI_VENDOR_ID_AMD			 = 0x1002u,
    PCI_DEVICE_Sapphire_RX_5600_XT_Pulse = 0x731Fu;

// 0: disabled
// >0: maximum BAR size (2^x) set to value. 32 for unlimited, 64 for selected GPU only
static uint_least8_t nPciBarSizeSelector = TARGET_PCI_BAR_SIZE_DISABLED;

enum
{
    ROOT_BRIDGE_IO_HOOK_MAX = 16u,
    HOST_BRIDGE_RESOURCE_HOOK_MAX = 8u
};

typedef struct RootBridgeIoHook
{
    EFI_HANDLE handle;
    EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *protocol;
    EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL_IO_MEM originalRead;
}
    RootBridgeIoHook;

typedef struct HostBridgeResourceHook
{
    EFI_HANDLE handle;
    EFI_PCI_HOST_BRIDGE_RESOURCE_ALLOCATION_PROTOCOL *protocol;
    EFI_PCI_HOST_BRIDGE_RESOURCE_ALLOCATION_PROTOCOL_PREPROCESS_CONTROLLER originalPreprocessController;
}
    HostBridgeResourceHook;

static RootBridgeIoHook rootBridgeIoHooks[ROOT_BRIDGE_IO_HOOK_MAX];
static UINTN rootBridgeIoHookCount = 0u;
static HostBridgeResourceHook hostBridgeResourceHooks[HOST_BRIDGE_RESOURCE_HOOK_MAX];
static UINTN hostBridgeResourceHookCount = 0u;
static EFI_EVENT rootBridgeIoNotifyEvent = NULL;
static VOID *rootBridgeIoNotifyRegistration = NULL;
static EFI_EVENT hostBridgeResourceNotifyEvent = NULL;
static VOID *hostBridgeResourceNotifyRegistration = NULL;

EFI_HANDLE reBarImageHandle = NULL;
NvStrapsConfig *config = NULL;

// find highest-order bit set and return the bit index
static inline uint_least8_t highestBitIndex(uint_least32_t val)
{
    uint_least8_t bitIndex = (uint_least8_t)(sizeof val * BYTE_BITSIZE - 1u);
    uint_least32_t checkBit = (uint_least32_t)1u  << bitIndex;

    while (bitIndex && (val & checkBit) == 0u)
        bitIndex--, checkBit >>= 1u;

    return bitIndex;
}

static inline uint_least8_t min(uint_least8_t val1, uint_least8_t val2)
{
    return val1 < val2 ? val1 : val2;
}

static RootBridgeIoHook *findRootBridgeIoHook(IN EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *protocol)
{
    for (UINTN i = 0u; i < rootBridgeIoHookCount; i++)
        if (rootBridgeIoHooks[i].protocol == protocol)
            return &rootBridgeIoHooks[i];

    return NULL;
}

static HostBridgeResourceHook *findHostBridgeResourceHook(IN EFI_PCI_HOST_BRIDGE_RESOURCE_ALLOCATION_PROTOCOL *protocol)
{
    for (UINTN i = 0u; i < hostBridgeResourceHookCount; i++)
        if (hostBridgeResourceHooks[i].protocol == protocol)
            return &hostBridgeResourceHooks[i];

    return NULL;
}

static inline uint_least32_t max32(uint_least32_t val1, uint_least32_t val2)
{
    return val1 > val2 ? val1 : val2;
}

static inline uint_least32_t min32(uint_least32_t val1, uint_least32_t val2)
{
    return val1 < val2 ? val1 : val2;
}

static inline uint_least32_t pciRootBridgeAddressRegister(UINT64 address)
{
    return (uint_least32_t)((address >> DWORD_BITSIZE) != 0u ? address >> DWORD_BITSIZE : address & BYTE_BITMASK);
}

static inline void pciRootBridgeUnpackAddress(UINT64 address, uint_least8_t *bus, uint_least8_t *device, uint_least8_t *function)
{
    *bus = (uint_least8_t)(address >> 24u & BYTE_BITMASK);
    *device = (uint_least8_t)(address >> 16u & BYTE_BITMASK);
    *function = (uint_least8_t)(address >> 8u & BYTE_BITMASK);
}

static UINTN pciRootBridgeWidthSize(IN EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL_WIDTH width)
{
    switch (width)
    {
    case EfiPciWidthUint8:
        return 1u;

    case EfiPciWidthUint16:
        return 2u;

    case EfiPciWidthUint32:
        return 4u;

    case EfiPciWidthUint64:
        return 8u;

    default:
        return 0u;
    }
}

static EFI_STATUS rootBridgeIoReadConfig32(
    IN RootBridgeIoHook *hook,
    IN uint_least8_t bus,
    IN uint_least8_t device,
    IN uint_least8_t function,
    IN uint_least32_t registerOffset,
    OUT UINT32 *value)
{
    return hook->originalRead(
        hook->protocol,
        EfiPciWidthUint32,
        EFI_PCI_ADDRESS(bus, device, function, registerOffset),
        1u,
        value);
}

static uint_least16_t rootBridgeIoFindExtCapability(
    IN RootBridgeIoHook *hook,
    IN uint_least8_t bus,
    IN uint_least8_t device,
    IN uint_least8_t function,
    IN uint_least16_t capID)
{
    UINT32 header = 0u;
    uint_least16_t capabilityOffset = 0x100u;
    EFI_STATUS status = rootBridgeIoReadConfig32(hook, bus, device, function, capabilityOffset, &header);

    while (!EFI_ERROR(status) && capabilityOffset && capabilityOffset != WORD_BITMASK)
    {
        if ((header & WORD_BITMASK) == capID)
            return capabilityOffset;

        capabilityOffset = (uint_least16_t)(header >> 20u & 0x0FFFu);

        if (capabilityOffset)
            status = rootBridgeIoReadConfig32(hook, bus, device, function, capabilityOffset, &header);
    }

    return 0u;
}

static uint_least16_t rootBridgeIoFindResizableBarEntry(
    IN RootBridgeIoHook *hook,
    IN uint_least8_t bus,
    IN uint_least8_t device,
    IN uint_least8_t function,
    IN uint_least16_t capabilityOffset,
    IN uint_least8_t barIndex)
{
    UINT32 control = 0u;

    if (EFI_ERROR(rootBridgeIoReadConfig32(hook, bus, device, function, capabilityOffset + PCI_REBAR_CTRL, &control)))
        return 0u;

    uint_least8_t const nBars = (uint_least8_t)(control & PCI_REBAR_CTRL_NBAR_MASK) >> PCI_REBAR_CTRL_NBAR_SHIFT;

    for (uint_least8_t i = 0u; i < nBars; i++, capabilityOffset += sizeof(UINT64))
        if (!EFI_ERROR(rootBridgeIoReadConfig32(hook, bus, device, function, capabilityOffset + PCI_REBAR_CTRL, &control)) && (control & PCI_REBAR_CTRL_BAR_IDX) == barIndex)
            return capabilityOffset;

    return 0u;
}

static bool rootBridgeIoLookupResizableBarOverride(
    IN EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *protocol,
    IN uint_least8_t bus,
    IN uint_least8_t device,
    IN uint_least8_t function,
    OUT uint_least32_t *capabilityRegisterOffset,
    OUT uint_least32_t *controlRegisterOffset,
    OUT UINT64 *virtualCapabilityMask)
{
    UINT32 pciID = 0u, classCode = 0u, subsystemID = 0u;
    uint_least16_t capabilityOffset;
    uint_least16_t subsystemVendorID, subsystemDeviceID;
    RootBridgeIoHook *hook = findRootBridgeIoHook(protocol);

    if (hook == NULL || config == NULL || nPciBarSizeSelector != TARGET_PCI_BAR_SIZE_GPU_ONLY)
        return false;

    if (EFI_ERROR(rootBridgeIoReadConfig32(hook, bus, device, function, PCI_VENDOR_ID_OFFSET, &pciID)))
        return false;

    if ((pciID & WORD_BITMASK) == WORD_BITMASK || (pciID & WORD_BITMASK) != TARGET_GPU_VENDOR_ID)
        return false;

    if (EFI_ERROR(rootBridgeIoReadConfig32(hook, bus, device, function, PCI_REVISION_ID_OFFSET, &classCode)) || !pciIsVgaController(classCode & 0xFFFFFF00u))
        return false;

    if (EFI_ERROR(rootBridgeIoReadConfig32(hook, bus, device, function, PCI_SUBSYSTEM_VENDOR_ID_OFFSET, &subsystemID)))
        return false;

    subsystemVendorID = (uint_least16_t)(subsystemID & WORD_BITMASK);
    subsystemDeviceID = (uint_least16_t)(subsystemID >> WORD_BITSIZE & WORD_BITMASK);

    NvStraps_BarSize barSizeSelector = NvStrapsConfig_LookupBarSize(
        config,
        (uint_least16_t)(pciID >> WORD_BITSIZE),
        subsystemVendorID,
        subsystemDeviceID,
        bus,
        device,
        function);

    if (barSizeSelector.priority == UNCONFIGURED || barSizeSelector.barSizeSelector == BarSizeSelector_None || barSizeSelector.barSizeSelector == BarSizeSelector_Excluded)
        return false;

    capabilityOffset = rootBridgeIoFindExtCapability(hook, bus, device, function, PCI_EXPRESS_EXTENDED_CAPABILITY_RESIZABLE_BAR_ID);
    if (capabilityOffset == 0u)
        return false;

    capabilityOffset = rootBridgeIoFindResizableBarEntry(hook, bus, device, function, capabilityOffset, PCI_BAR_IDX1);
    if (capabilityOffset == 0u || barSizeSelector.barSizeSelector > 31u)
        return false;

    *capabilityRegisterOffset = capabilityOffset + PCI_REBAR_CAP;
    *controlRegisterOffset = capabilityOffset + PCI_REBAR_CTRL;
    *virtualCapabilityMask = (UINT64)1u << (barSizeSelector.barSizeSelector + 6u);

    return true;
}

static void patchOverlappedRegister(
    IN OUT uint_least8_t *buffer,
    IN uint_least32_t readOffset,
    IN UINTN totalBytes,
    IN uint_least32_t registerOffset,
    IN UINT32 registerValue)
{
    uint_least32_t const overlapStart = max32(readOffset, registerOffset);
    uint_least32_t const overlapEnd = min32(readOffset + (uint_least32_t)totalBytes, registerOffset + sizeof registerValue);

    for (uint_least32_t offset = overlapStart; offset < overlapEnd; offset++)
        buffer[offset - readOffset] = (uint_least8_t)(registerValue >> BYTE_BITSIZE * (offset - registerOffset));
}

static EFI_STATUS EFIAPI RootBridgeIoPciReadOverride(
    IN EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *This,
    IN EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL_WIDTH Width,
    IN UINT64 Address,
    IN UINTN Count,
    IN OUT VOID *Buffer)
{
    RootBridgeIoHook *hook = findRootBridgeIoHook(This);

    if (hook == NULL)
        return EFI_UNSUPPORTED;

    EFI_STATUS status = hook->originalRead(This, Width, Address, Count, Buffer);
    UINTN const widthBytes = pciRootBridgeWidthSize(Width);

    if (EFI_ERROR(status) || widthBytes == 0u || Count == 0u)
        return status;

    uint_least8_t bus, device, function;
    uint_least32_t capabilityRegisterOffset = 0u, controlRegisterOffset = 0u;
    UINT64 virtualCapabilityMask = 0u;
    uint_least32_t const readOffset = pciRootBridgeAddressRegister(Address);
    UINTN const totalBytes = widthBytes * Count;

    if (readOffset < 0x100u)
        return status;

    pciRootBridgeUnpackAddress(Address, &bus, &device, &function);
    if (!rootBridgeIoLookupResizableBarOverride(This, bus, device, function, &capabilityRegisterOffset, &controlRegisterOffset, &virtualCapabilityMask))
        return status;

    if (readOffset < capabilityRegisterOffset + sizeof(UINT32) && capabilityRegisterOffset < readOffset + totalBytes)
        patchOverlappedRegister((uint_least8_t *)Buffer, readOffset, totalBytes, capabilityRegisterOffset, (UINT32)(virtualCapabilityMask & 0x0FFFFFFFu));

    if (readOffset < controlRegisterOffset + sizeof(UINT32) && controlRegisterOffset < readOffset + totalBytes)
    {
        UINT32 controlValue = 0u;
        uint_least16_t const highCapabilityMask = (uint_least16_t)(virtualCapabilityMask >> 28u & WORD_BITMASK);

        if (!EFI_ERROR(rootBridgeIoReadConfig32(hook, bus, device, function, controlRegisterOffset, &controlValue)))
            patchOverlappedRegister((uint_least8_t *)Buffer, readOffset, totalBytes, controlRegisterOffset, (controlValue & ~0xFFFF0000u) | (UINT32)highCapabilityMask << 16u);
    }

    return status;
}

uint_least32_t getReBarSizeMask(UINTN pciAddress, uint_least16_t capabilityOffset, uint_least16_t vid, uint_least16_t did, uint_least16_t subsysVenID, uint_least16_t subsysDevID, uint_least8_t barIndex)
{
    uint_least32_t barSizeMask = pciRebarGetPossibleSizes(pciAddress, capabilityOffset, vid, did, barIndex);

    /* Sapphire RX 5600 XT Pulse has an invalid cap dword for BAR 0 */
    if (vid == PCI_VENDOR_ID_AMD && did == PCI_DEVICE_Sapphire_RX_5600_XT_Pulse && barIndex == PCI_BAR_IDX0 && barSizeMask == 0x7000u)
        barSizeMask = 0x3'F000u;
    else
        if (NvStraps_CheckBARSizeListAdjust(pciAddress, vid, did, subsysVenID, subsysDevID, barIndex))
            barSizeMask = NvStraps_AdjustBARSizeList(pciAddress, vid, did, subsysVenID, subsysDevID, barIndex, barSizeMask);

    return barSizeMask;
}

static void reBarSetupDevice(EFI_HANDLE handle, EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL_PCI_ADDRESS addrInfo)
{
    uint_least16_t vid, did;
    uint_least8_t headerType;
    UINTN pciAddress = pciLocateDevice(handle, addrInfo, &vid, &did, &headerType);

    if (vid == WORD_BITMASK)
        return;

    DEBUG((DEBUG_INFO, "ReBarDXE: Device vid:%x did:%x\n", vid, did));

    NvStraps_EnumDevice(pciAddress, vid, did, headerType);

    uint_least16_t subsysVenID = WORD_BITMASK, subsysDevID = WORD_BITMASK;
    bool isSelectedGpu = NvStraps_CheckDevice(pciAddress, vid, did, &subsysVenID, &subsysDevID);

    if (isSelectedGpu)
        NvStraps_Setup(pciAddress, vid, did, subsysVenID, subsysDevID, nPciBarSizeSelector);

    if (TARGET_PCI_BAR_SIZE_MIN <= nPciBarSizeSelector && nPciBarSizeSelector <= TARGET_PCI_BAR_SIZE_MAX)
    {
        uint_least16_t const capOffset = pciFindExtCapability(pciAddress, PCI_EXPRESS_EXTENDED_CAPABILITY_RESIZABLE_BAR_ID);

        if (capOffset)
            for (uint_least8_t barIndex = 0u; barIndex < PCI_MAX_BAR; barIndex++)
            {
                uint_least32_t nBarSizeMask = getReBarSizeMask(pciAddress, capOffset, vid, did, subsysVenID, subsysDevID, barIndex);

                if (nBarSizeMask)
                    for (uint_least8_t barSizeBitIndex = min(highestBitIndex(nBarSizeMask), nPciBarSizeSelector); barSizeBitIndex > 0u; barSizeBitIndex--)
                        if (nBarSizeMask & 1u << barSizeBitIndex)
                        {
                            bool resized = pciRebarSetSize(pciAddress, capOffset, barIndex, barSizeBitIndex);

                            if (isSelectedGpu && resized)
                                SetDeviceStatusVar(pciAddress, StatusVar_GpuReBarConfigured);

                            break;
                        }
            }
    }
}

static EFI_STATUS EFIAPI PreprocessControllerOverride
    (
        IN  EFI_PCI_HOST_BRIDGE_RESOURCE_ALLOCATION_PROTOCOL *This,
        IN  EFI_HANDLE                                        RootBridgeHandle,
        IN  EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL_PCI_ADDRESS       PciAddress,
        IN  EFI_PCI_CONTROLLER_RESOURCE_ALLOCATION_PHASE      Phase
    )
{
    HostBridgeResourceHook *hook = findHostBridgeResourceHook(This);
    if (hook == NULL)
        return EFI_UNSUPPORTED;

    // call the original method
    EFI_STATUS status = hook->originalPreprocessController(This, RootBridgeHandle, PciAddress, Phase);

    DEBUG((DEBUG_INFO, "ReBarDXE: Hooked PreprocessController called %d\n", Phase));

    // EDK2 PciBusDxe setups Resizable BAR twice so we will do same
    if (Phase <= EfiPciBeforeResourceCollection)
        reBarSetupDevice(RootBridgeHandle, PciAddress);

    return status;
}

static void pciHostBridgeResourceAllocationProtocolHook()
{
    EFI_STATUS status;
    UINTN handleCount;
    EFI_HANDLE *handleBuffer = NULL;

    status = gBS->LocateHandleBuffer(
        ByProtocol,
        &gEfiPciHostBridgeResourceAllocationProtocolGuid,
        NULL,
        &handleCount,
        &handleBuffer);

    if (EFI_ERROR(status))
    {
        SetEFIError(EFIError_LocateBridgeProtocol, status);
        goto free;
    }

    for (UINTN handleIndex = 0u; handleIndex < handleCount; handleIndex++)
    {
        EFI_PCI_HOST_BRIDGE_RESOURCE_ALLOCATION_PROTOCOL *pciResAlloc = NULL;

        status = gBS->OpenProtocol
	    (
		handleBuffer[handleIndex],
		&gEfiPciHostBridgeResourceAllocationProtocolGuid,
		(VOID **)&pciResAlloc,
		gImageHandle,
		NULL,
		EFI_OPEN_PROTOCOL_GET_PROTOCOL
	    );

        if (EFI_ERROR(status))
        {
            SetEFIError(EFIError_LoadBridgeProtocol, status);
            continue;
        }

        if (findHostBridgeResourceHook(pciResAlloc) != NULL || pciResAlloc->PreprocessController == &PreprocessControllerOverride)
            continue;

        if (hostBridgeResourceHookCount >= HOST_BRIDGE_RESOURCE_HOOK_MAX)
        {
            DEBUG((DEBUG_WARN, "ReBarDXE: Host bridge hook table full, skipping extra protocol instances\n"));
            break;
        }

        DEBUG((DEBUG_INFO, "ReBarDXE: Hooking EfiPciHostBridgeResourceAllocationProtocol->PreprocessController\n"));

        hostBridgeResourceHooks[hostBridgeResourceHookCount] = (HostBridgeResourceHook){
            .handle = handleBuffer[handleIndex],
            .protocol = pciResAlloc,
            .originalPreprocessController = pciResAlloc->PreprocessController
        };
        hostBridgeResourceHookCount++;
        pciResAlloc->PreprocessController = &PreprocessControllerOverride;
    }

free:
    if (handleBuffer)
        FreePool(handleBuffer), handleBuffer = NULL;
}

static void pciRootBridgeIoProtocolHook()
{
    EFI_STATUS status;
    UINTN handleCount;
    EFI_HANDLE *handleBuffer = NULL;

    status = gBS->LocateHandleBuffer(
        ByProtocol,
        &gEfiPciRootBridgeIoProtocolGuid,
        NULL,
        &handleCount,
        &handleBuffer);

    if (EFI_ERROR(status))
        goto free;

    for (UINTN handleIndex = 0u; handleIndex < handleCount; handleIndex++)
    {
        EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *rootBridgeIo = NULL;

        status = gBS->OpenProtocol(
            handleBuffer[handleIndex],
            &gEfiPciRootBridgeIoProtocolGuid,
            (VOID **)&rootBridgeIo,
            gImageHandle,
            NULL,
            EFI_OPEN_PROTOCOL_GET_PROTOCOL);

        if (EFI_ERROR(status) || rootBridgeIo == NULL)
            continue;

        if (findRootBridgeIoHook(rootBridgeIo) != NULL || rootBridgeIo->Pci.Read == &RootBridgeIoPciReadOverride)
            continue;

        if (rootBridgeIoHookCount >= ROOT_BRIDGE_IO_HOOK_MAX)
        {
            DEBUG((DEBUG_WARN, "ReBarDXE: Root bridge hook table full, skipping extra protocol instances\n"));
            break;
        }

        DEBUG((DEBUG_INFO, "ReBarDXE: Hooking EfiPciRootBridgeIoProtocol->Pci.Read\n"));

        rootBridgeIoHooks[rootBridgeIoHookCount] = (RootBridgeIoHook){
            .handle = handleBuffer[handleIndex],
            .protocol = rootBridgeIo,
            .originalRead = rootBridgeIo->Pci.Read
        };
        rootBridgeIoHookCount++;
        rootBridgeIo->Pci.Read = &RootBridgeIoPciReadOverride;
    }

free:
    if (handleBuffer)
        FreePool(handleBuffer), handleBuffer = NULL;
}

static VOID EFIAPI pciHostBridgeProtocolNotify(IN EFI_EVENT event, IN VOID *context)
{
    pciHostBridgeResourceAllocationProtocolHook();
}

static VOID EFIAPI pciRootBridgeIoProtocolNotify(IN EFI_EVENT event, IN VOID *context)
{
    pciRootBridgeIoProtocolHook();
}

static void pciInstallProtocolNotifies()
{
    EFI_STATUS status;

    if (hostBridgeResourceNotifyEvent == NULL)
    {
        status = gBS->CreateEvent(EVT_NOTIFY_SIGNAL, TPL_CALLBACK, pciHostBridgeProtocolNotify, NULL, &hostBridgeResourceNotifyEvent);
        if (EFI_ERROR(status))
            SetEFIError(EFIError_CreateEvent, status);
        else
        {
            status = gBS->RegisterProtocolNotify(&gEfiPciHostBridgeResourceAllocationProtocolGuid, hostBridgeResourceNotifyEvent, &hostBridgeResourceNotifyRegistration);
            if (EFI_ERROR(status))
                SetEFIError(EFIError_LoadBridgeProtocol, status);
        }
    }

    if (nPciBarSizeSelector == TARGET_PCI_BAR_SIZE_GPU_ONLY && rootBridgeIoNotifyEvent == NULL)
    {
        status = gBS->CreateEvent(EVT_NOTIFY_SIGNAL, TPL_CALLBACK, pciRootBridgeIoProtocolNotify, NULL, &rootBridgeIoNotifyEvent);
        if (EFI_ERROR(status))
            SetEFIError(EFIError_CreateEvent, status);
        else
            if (EFI_ERROR((status = gBS->RegisterProtocolNotify(&gEfiPciRootBridgeIoProtocolGuid, rootBridgeIoNotifyEvent, &rootBridgeIoNotifyRegistration))))
                SetEFIError(EFIError_LoadBridgeProtocol, status);
    }

    pciHostBridgeResourceAllocationProtocolHook();
    if (nPciBarSizeSelector == TARGET_PCI_BAR_SIZE_GPU_ONLY)
        pciRootBridgeIoProtocolHook();
}

static bool IsCMOSClear()
{
    // Detect CMOS reset by checking if year before BUILD_YEAR
    EFI_STATUS status;
    EFI_TIME time = { .Year = 0u };

    if (EFI_ERROR((status = gRT->GetTime(&time, NULL))))
        SetEFIError(EFIError_CMOSTime, status);

    return time.Year < BUILD_YEAR;
}

EFI_STATUS EFIAPI rebarInit(IN EFI_HANDLE imageHandle, IN EFI_SYSTEM_TABLE *systemTable)
{
    DEBUG((DEBUG_INFO, "ReBarDXE: Loaded\n"));

    reBarImageHandle = imageHandle;
    config = GetNvStrapsConfig(false, NULL);    // attempts to overflow EFI variable data should result in EFI_BUFFER_TOO_SMALL
    nPciBarSizeSelector = NvStrapsConfig_TargetPciBarSizeSelector(config);

    if (nPciBarSizeSelector == TARGET_PCI_BAR_SIZE_DISABLED && NvStrapsConfig_IsGpuConfigured(config))
        nPciBarSizeSelector = TARGET_PCI_BAR_SIZE_GPU_STRAPS_ONLY;
    else
        if (NvStrapsConfig_IsDriverConfigured(config) && !NvStrapsConfig_IsGpuConfigured(config))
            SetStatusVar(StatusVar_GPU_Unconfigured);

    if (nPciBarSizeSelector != TARGET_PCI_BAR_SIZE_DISABLED)
    {
        DEBUG((DEBUG_INFO, "ReBarDXE: Enabled, maximum BAR size 2^%u MiB\n", nPciBarSizeSelector));

	bool isSetupVarChanged = NvStrapsConfig_EnableSetupVarCRC(config) && IsSetupVariableChanged();

        if (isSetupVarChanged || IsCMOSClear())
        {
            NvStrapsConfig_Clear(config);
	    NvStrapsConfig_SetIsDirty(config, true);

	    if (!isSetupVarChanged)
		SaveNvStrapsConfig(NULL);

            SetStatusVar(StatusVar_Cleared);

            return EFI_SUCCESS;
        }

        SetStatusVar(StatusVar_Configured);

	S3ResumeScript_Init(NvStrapsConfig_IsGpuConfigured(config));
		pciInstallProtocolNotifies();
    }
    else
        SetStatusVar(StatusVar_Unconfigured);

    return EFI_SUCCESS;
}

// vim:ft=cpp
