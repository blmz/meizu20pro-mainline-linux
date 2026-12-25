/** @file
  m2381 DeviceBootManagerLib override.

  Keeps the stock QcomPkg behaviour (SD card init event) and adds the nura
  config-driven boot: if the ESP carries \nura\boot.conf, load the default
  entry with our cmdline (and initrd), else fall through so BDS/MsBootPolicy
  boots \EFI\BOOT\BOOTAA64.EFI exactly as before.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Guid/GlobalVariable.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/DeviceBootManagerLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/RfsProtectionLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/LoadedImage.h>
#include "../../Include/Library/NuraBootLib.h"

#define NURA_OPTION_PREFIX  L"nura: "

#define NURA_OPTION_ATTRIBUTES  (EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS)

//
// Serialize one EFI_LOAD_OPTION by hand (UEFI spec 3.1.3), the way the
// UniXNU firmware does on this device: the variable store here is
// RAM-backed, so relying on UefiBootManagerLib's bookkeeping is fragile and
// the option is simply re-created on every boot.
//
STATIC
VOID *
NuraBuildLoadOption (
  IN  EFI_DEVICE_PATH_PROTOCOL  *Path,
  IN  CONST CHAR16              *Description,
  IN  CONST CHAR16              *OptionalData,
  OUT UINTN                     *Size
  )
{
  UINTN  PathSize;
  UINTN  DescSize;
  UINTN  DataSize;
  UINT8  *Buffer;
  UINT8  *P;

  PathSize = GetDevicePathSize (Path);
  DescSize = StrSize (Description);
  DataSize = (OptionalData != NULL) ? StrSize (OptionalData) : 0;
  *Size    = sizeof (UINT32) + sizeof (UINT16) + DescSize + PathSize + DataSize;

  Buffer = AllocateZeroPool (*Size);
  if (Buffer == NULL) {
    return NULL;
  }

  P = Buffer;
  WriteUnaligned32 ((UINT32 *)P, LOAD_OPTION_ACTIVE);
  P += sizeof (UINT32);
  WriteUnaligned16 ((UINT16 *)P, (UINT16)PathSize);
  P += sizeof (UINT16);
  CopyMem (P, Description, DescSize);
  P += DescSize;
  CopyMem (P, Path, PathSize);
  P += PathSize;
  if (DataSize != 0) {
    CopyMem (P, OptionalData, DataSize);
  }

  return Buffer;
}

STATIC
BOOLEAN
NuraVariableIsOurs (
  IN VOID   *Var,
  IN UINTN  Size
  )
{
  CHAR16  *Desc;
  UINTN   Chars;
  UINTN   i;

  if ((Var == NULL) || (Size < 8)) {
    return FALSE;
  }

  Desc  = (CHAR16 *)((UINT8 *)Var + sizeof (UINT32) + sizeof (UINT16));
  Chars = (Size - sizeof (UINT32) - sizeof (UINT16)) / sizeof (CHAR16);
  if (Chars < StrLen (NURA_OPTION_PREFIX)) {
    return FALSE;
  }

  for (i = 0; i < StrLen (NURA_OPTION_PREFIX); i++) {
    if (Desc[i] != NURA_OPTION_PREFIX[i]) {
      return FALSE;
    }
  }

  return TRUE;
}

STATIC
BOOLEAN
NuraInstallOneOption (
  IN  EFI_DEVICE_PATH_PROTOCOL  *FvDevicePath,
  IN  EFI_GUID                  *FileGuid,
  IN  CONST CHAR16              *Description,
  IN  CONST CHAR16              *OptionalData,
  IN  UINT16                    *Order,
  IN  UINTN                     OrderSize,
  OUT UINT16                    *NumberOut
  )
{
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH Node;
  EFI_DEVICE_PATH_PROTOCOL          *Path;
  VOID                              *Option;
  UINTN                             OptionSize;
  CHAR16                            Name[sizeof (L"Boot0000")];
  VOID                              *Existing;
  UINTN                             ExistingSize;
  UINT16                            Number = 0xFFFF;
  UINTN                             j;
  BOOLEAN                           Found = FALSE;
  EFI_STATUS                        Status;

  EfiInitializeFwVolDevicepathNode (&Node, FileGuid);
  Path = AppendDevicePathNode (FvDevicePath, (EFI_DEVICE_PATH_PROTOCOL *)&Node);
  if (Path == NULL) {
    return FALSE;
  }

  Option = NuraBuildLoadOption (Path, Description, OptionalData, &OptionSize);
  FreePool (Path);
  if (Option == NULL) {
    return FALSE;
  }

  for (j = 0; (Order != NULL) && (j < OrderSize / sizeof (UINT16)); j++) {
    UnicodeSPrint (Name, sizeof (Name), L"Boot%04x", Order[j]);
    Existing     = NULL;
    ExistingSize = 0;
    if (!EFI_ERROR (GetVariable2 (Name, &gEfiGlobalVariableGuid, &Existing, &ExistingSize))) {
      if ((ExistingSize == OptionSize) && (CompareMem (Existing, Option, OptionSize) == 0)) {
        Found  = TRUE;
        Number = Order[j];
      }

      FreePool (Existing);
    }

    if (Found) {
      break;
    }
  }

  if (!Found) {
    for (Number = 0; Number < 0xFFF; Number++) {
      UnicodeSPrint (Name, sizeof (Name), L"Boot%04x", Number);
      if (EFI_ERROR (GetVariable2 (Name, &gEfiGlobalVariableGuid, &Existing, &ExistingSize))) {
        break;
      }

      FreePool (Existing);
    }

    UnicodeSPrint (Name, sizeof (Name), L"Boot%04x", Number);
    Status = gRT->SetVariable (Name, &gEfiGlobalVariableGuid, NURA_OPTION_ATTRIBUTES, OptionSize, Option);
    FreePool (Option);
    if (EFI_ERROR (Status)) {
      CHAR8 Msg[64];
      AsciiSPrint (Msg, sizeof (Msg), "reg:set=%x", Status);
      NuraBootDiag (Msg);
      return FALSE;
    }
  } else {
    FreePool (Option);
  }

  *NumberOut = Number;
  return TRUE;
}

/**
  Register the standard UEFI Boot Manager as the FIRST boot option, plus one
  Boot#### option per boot.conf entry (the app receives the entry id as
  OptionalData).  Selecting an entry in the firmware menu boots it; on failure
  BDS continues down BootOrder (fallback).

  All variables are written by hand: this platform's variable store is
  RAM-backed and re-created on every boot.
**/
STATIC
EFI_STATUS
NuraRegisterBootOptions (
  IN NURA_BOOT_CONFIG  *Config
  )
{
  EFI_STATUS                        Status;
  EFI_LOADED_IMAGE_PROTOCOL         *ImageInfo = NULL;
  EFI_DEVICE_PATH_PROTOCOL          *FvDevicePath;
  EFI_GUID                          AppGuid = NURA_BOOT_APP_GUID;
  UINT16                            OurNumbers[NURA_BOOT_MAX_ENTRIES + 1];
  UINTN                             OurCount = 0;
  UINTN                             i;
  UINT16                            *Order = NULL;
  UINTN                             OrderSize = 0;
  UINT16                            NewOrder[NURA_BOOT_MAX_ENTRIES + 96];
  UINTN                             NewCount = 0;
  CHAR16                            Name[sizeof (L"Boot0000")];
  VOID                              *Existing;
  UINTN                             ExistingSize;

  Status = gBS->HandleProtocol (gImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&ImageInfo);
  if (EFI_ERROR (Status) || (ImageInfo == NULL)) {
    return Status;
  }

  FvDevicePath = DevicePathFromHandle (ImageInfo->DeviceHandle);
  if (FvDevicePath == NULL) {
    return EFI_NOT_FOUND;
  }

  GetVariable2 (L"BootOrder", &gEfiGlobalVariableGuid, (VOID **)&Order, &OrderSize);

  //
  // One option per boot.conf entry.
  //
  for (i = 0; i < Config->Count; i++) {
    CHAR16  Description[96];
    CHAR16  IdString[12];
    UINT16  Number;

    UnicodeSPrint (Description, sizeof (Description), NURA_OPTION_PREFIX L"%s", Config->Entries[i].Title);
    UnicodeSPrint (IdString, sizeof (IdString), L"%u", Config->Entries[i].Id);
    if (NuraInstallOneOption (FvDevicePath, &AppGuid, Description, IdString, Order, OrderSize, &Number)) {
      OurNumbers[OurCount++] = Number;
    }
  }

  if (OurCount == 0) {
    if (Order != NULL) {
      FreePool (Order);
    }

    return EFI_NOT_FOUND;
  }

  for (i = 0; i < OurCount; i++) {
    NewOrder[NewCount++] = OurNumbers[i];
  }

  if (Order != NULL) {
    for (i = 0; i < OrderSize / sizeof (UINT16); i++) {
      BOOLEAN IsOurs = FALSE;
      UINTN   j;

      for (j = 0; j < OurCount; j++) {
        if (OurNumbers[j] == Order[i]) {
          IsOurs = TRUE;
          break;
        }
      }

      if (IsOurs) {
        continue;
      }

      UnicodeSPrint (Name, sizeof (Name), L"Boot%04x", Order[i]);
      Existing     = NULL;
      ExistingSize = 0;
      if (!EFI_ERROR (GetVariable2 (Name, &gEfiGlobalVariableGuid, &Existing, &ExistingSize))) {
        if (NuraVariableIsOurs (Existing, ExistingSize)) {
          gRT->SetVariable (Name, &gEfiGlobalVariableGuid, 0, 0, NULL);
          FreePool (Existing);
          continue;
        }

        FreePool (Existing);
      }

      if (NewCount < ARRAY_SIZE (NewOrder)) {
        NewOrder[NewCount++] = Order[i];
      }
    }

    FreePool (Order);
  }

  Status = gRT->SetVariable (
                  L"BootOrder",
                  &gEfiGlobalVariableGuid,
                  NURA_OPTION_ATTRIBUTES,
                  NewCount * sizeof (UINT16),
                  NewOrder
                  );

  {
    CHAR8 Msg[64];
    AsciiSPrint (Msg, sizeof (Msg), "reg:ok n=%u s=%x", OurCount, Status);
    NuraBootDiag (Msg);
  }

  return EFI_SUCCESS;
}

STATIC
VOID
DummyNotify (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  return;
}

EFI_HANDLE
EFIAPI
DeviceBootManagerBeforeConsole (
  OUT EFI_DEVICE_PATH_PROTOCOL  **DevicePath,
  OUT BDS_CONSOLE_CONNECT_ENTRY **PlatformConsoles
  )
{
  return NULL;
}

EFI_DEVICE_PATH_PROTOCOL **
EFIAPI
DeviceBootManagerAfterConsole (
  VOID
  )
{
  EFI_STATUS         Status;
  EFI_EVENT          InitEvent;
  NURA_BOOT_CONFIG   Config;

  NuraBootDiag ("ac");

  //
  // Stock behaviour: signal the SD card init event.
  //
  Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, DummyNotify, NULL, &gSdCardInitGuid, &InitEvent);
  if (!EFI_ERROR (Status)) {
    gBS->SignalEvent (InitEvent);
    gBS->CloseEvent (InitEvent);
  }

  //
  // nura config boot (optional).  ConnectAll is required before the FAT
  // volume shows up; MsBootPolicy does the same later on.
  //
  EfiBootManagerConnectAll ();
  NuraBootDiag ("conn");

  Status = NuraBootConfigLoad (&Config);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_INFO, "NuraBoot: no boot.conf (%r), falling back to MsBootPolicy\n", Status));
    return NULL;
  }

  DEBUG ((DEBUG_INFO, "NuraBoot: %u entries, default %u\n", Config.Count, Config.DefaultIndex));

  //
  // Returns only on failure; then BDS continues with the stock options.
  //
  //
  // Multi-entry: register Boot#### options (menu + BDS fallback chain).
  // If that fails, fall back to booting the default entry directly.
  //
  Status = NuraRegisterBootOptions (&Config);
  if (!EFI_ERROR (Status)) {
    NuraBootDiag ("ac:options");
    NuraBootConfigFree (&Config);
    return NULL;
  }

  NuraBootDiag ("ac:noreg");

  Status = NuraBootStartEntry (&Config, Config.DefaultIndex);
  {
    CHAR8 Msg[96];
    AsciiSPrint (Msg, sizeof (Msg), "ac:fallback=%x", Status);
    NuraBootDiag (Msg);
  }
  DEBUG ((DEBUG_ERROR, "NuraBoot: default entry failed (%r), falling back\n", Status));

  NuraBootConfigFree (&Config);
  return NULL;
}

EFI_DEVICE_PATH_PROTOCOL **
EFIAPI
DeviceBootManagerOnDemandConInConnect (
  VOID
  )
{
  EFI_STATUS  Status;
  EFI_EVENT   InitEvent;

  Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, DummyNotify, NULL, &gUsbControllerInitGuid, &InitEvent);
  if (!EFI_ERROR (Status)) {
    gBS->SignalEvent (InitEvent);
    gBS->CloseEvent (InitEvent);
  }

  return NULL;
}

VOID
EFIAPI
DeviceBootManagerProcessBootCompletion (
  OUT EFI_BOOT_MANAGER_LOAD_OPTION  *BootOption
  )
{
  return;
}

EFI_STATUS
EFIAPI
DeviceBootManagerPriorityBoot (
  IN OUT EFI_BOOT_MANAGER_LOAD_OPTION  *BootOption
  )
{
  return EFI_SUCCESS;
}

VOID
EFIAPI
DeviceBootManagerUnableToBoot (
  VOID
  )
{
  return;
}

VOID
EFIAPI
DeviceBootManagerBdsEntry (
  VOID
  )
{
  //
  // Stock behaviour (QcomPkg PlatformBootManagerLib).
  //
  ProtectRfsSharedArea ();
}
