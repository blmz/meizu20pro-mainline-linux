/** @file
  nura boot loader library (m2381) — config parser + kernel/initrd loader.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Guid/FileInfo.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include "../../Include/Library/NuraBootLib.h"
#include <Protocol/DevicePath.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/LoadFile2.h>
#include <Protocol/SimpleFileSystem.h>

//
// GUID the Linux EFI stub uses to ask the loader for an initrd:
//   LINUX_EFI_INITRD_MEDIA_GUID
//
#define NURA_LINUX_INITRD_GUID \
  { 0x5568e427, 0x68fc, 0x4f3d, { 0xac, 0x74, 0xca, 0x55, 0x52, 0x31, 0xcc, 0x68 } }

typedef struct {
  EFI_LOAD_FILE2_PROTOCOL    LoadFile2;
  UINT8                      *Data;
  UINTN                      Size;
} NURA_INITRD_PROTOCOL;

//
// ---- small string helpers (ASCII/Unicode, no libc) ----
//

STATIC
CHAR8 *
NuraSkipSpace (
  IN CHAR8  *S
  )
{
  while ((*S == ' ') || (*S == '\t')) {
    S++;
  }

  return S;
}

STATIC
VOID
NuraTrimRight (
  IN OUT CHAR8  *S
  )
{
  UINTN  Len = AsciiStrLen (S);

  while ((Len > 0) &&
         ((S[Len - 1] == ' ') || (S[Len - 1] == '\t') || (S[Len - 1] == '\r'))) {
    S[--Len] = '\0';
  }
}

STATIC
UINTN
NuraParseUint (
  IN CHAR8  *S,
  OUT BOOLEAN *Ok
  )
{
  UINTN    Value = 0;
  BOOLEAN  Any   = FALSE;

  S = NuraSkipSpace (S);
  while ((*S >= '0') && (*S <= '9')) {
    Value = Value * 10 + (UINTN)(*S - '0');
    Any   = TRUE;
    S++;
  }

  *Ok = Any;
  return Value;
}

STATIC
VOID
NuraAsciiToUnicode (
  IN  CHAR8   *Src,
  OUT CHAR16  *Dst,
  IN  UINTN   DstChars
  )
{
  UINTN  i;

  for (i = 0; (i + 1 < DstChars) && (Src[i] != '\0'); i++) {
    Dst[i] = (CHAR16)(UINT8)Src[i];
  }

  Dst[i] = L'\0';
}

STATIC
CHAR16 *
NuraPathForOpen (
  IN CONST CHAR16  *Path
  )
{
  //
  // EFI_FILE_PROTOCOL->Open is relative to the volume root; drop the
  // leading backslash that device paths use.
  //
  return (CHAR16 *)Path + ((Path[0] == L'\\') ? 1 : 0);
}

//
// ---- file I/O ----
//

STATIC
EFI_STATUS
NuraReadWholeFile (
  IN  EFI_FILE_PROTOCOL  *Root,
  IN  CONST CHAR16       *Path,
  OUT VOID               **Buffer,
  OUT UINTN              *Size
  )
{
  EFI_STATUS     Status;
  EFI_FILE_HANDLE File;
  EFI_FILE_INFO  *Info;
  UINTN          InfoSize;
  UINTN          ReadSize;
  VOID           *Data;

  *Buffer = NULL;
  *Size   = 0;

  Status = Root->Open (Root, &File, NuraPathForOpen (Path), EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  InfoSize = 0;
  Status   = File->GetInfo (File, &gEfiFileInfoGuid, &InfoSize, NULL);
  if (Status != EFI_BUFFER_TOO_SMALL) {
    File->Close (File);
    return EFI_DEVICE_ERROR;
  }

  Info = AllocatePool (InfoSize);
  if (Info == NULL) {
    File->Close (File);
    return EFI_OUT_OF_RESOURCES;
  }

  Status = File->GetInfo (File, &gEfiFileInfoGuid, &InfoSize, Info);
  if (EFI_ERROR (Status)) {
    FreePool (Info);
    File->Close (File);
    return Status;
  }

  ReadSize = (UINTN)Info->FileSize;
  Data     = AllocatePool ((ReadSize == 0) ? 1 : ReadSize);
  FreePool (Info);
  if (Data == NULL) {
    File->Close (File);
    return EFI_OUT_OF_RESOURCES;
  }

  Status = File->Read (File, &ReadSize, Data);
  File->Close (File);
  if (EFI_ERROR (Status)) {
    FreePool (Data);
    return Status;
  }

  *Buffer = Data;
  *Size   = ReadSize;
  return EFI_SUCCESS;
}

//
// ---- config parsing ----
//

STATIC
VOID
NuraParseConfBuffer (
  IN  CHAR8             *Text,
  IN  UINTN             Len,
  OUT NURA_BOOT_CONFIG  *Config
  )
{
  CHAR8    *Line;
  CHAR8    *Next;
  CHAR8    *P;
  UINTN    Current = (UINTN)-1;
  UINTN    DefaultId = 0;
  UINTN    i;

  Config->Count        = 0;
  Config->DefaultIndex = 0;

  for (Line = Text; Line < Text + Len; Line = Next) {
    Next = Line;
    while ((Next < Text + Len) && (*Next != '\n')) {
      Next++;
    }

    if (Next < Text + Len) {
      *Next = '\0';
      Next++;
    }

    NuraTrimRight (Line);
    P = NuraSkipSpace (Line);

    if ((*P == '\0') || (*P == '#') || (*P == ';')) {
      continue;
    }

    if (*P == '[') {
      BOOLEAN Ok;
      UINTN   Id;

      P++;
      Id = NuraParseUint (P, &Ok);
      if (!Ok) {
        Current = (UINTN)-1;
        continue;
      }

      if (Config->Count >= NURA_BOOT_MAX_ENTRIES) {
        Current = (UINTN)-1;
        continue;
      }

      Current = Config->Count++;
      ZeroMem (&Config->Entries[Current], sizeof (NURA_BOOT_ENTRY));
      Config->Entries[Current].Id = Id;
      continue;
    }

    if (AsciiStrnCmp (P, "default", 7) == 0) {
      P = NuraSkipSpace (P + 7);
      if (*P == '=') {
        BOOLEAN Ok;
        P = NuraSkipSpace (P + 1);
        DefaultId = NuraParseUint (P, &Ok);
      }

      continue;
    }

    if (Current == (UINTN)-1) {
      continue;
    }

    if (AsciiStrnCmp (P, "title", 5) == 0) {
      P = NuraSkipSpace (P + 5);
      if (*P == '=') {
        P = NuraSkipSpace (P + 1);
        NuraAsciiToUnicode (P, Config->Entries[Current].Title, NURA_BOOT_TITLE_MAX);
      }
    } else if (AsciiStrnCmp (P, "kernel", 6) == 0) {
      P = NuraSkipSpace (P + 6);
      if (*P == '=') {
        P = NuraSkipSpace (P + 1);
        NuraAsciiToUnicode (P, Config->Entries[Current].KernelPath, NURA_BOOT_PATH_MAX);
      }
    } else if (AsciiStrnCmp (P, "initrd", 6) == 0) {
      P = NuraSkipSpace (P + 6);
      if (*P == '=') {
        P = NuraSkipSpace (P + 1);
        NuraAsciiToUnicode (P, Config->Entries[Current].InitrdPath, NURA_BOOT_PATH_MAX);
      }
    } else if (AsciiStrnCmp (P, "cmdline", 7) == 0) {
      P = NuraSkipSpace (P + 7);
      if (*P == '=') {
        P = NuraSkipSpace (P + 1);
        AsciiStrnCpyS (Config->Entries[Current].Cmdline, NURA_BOOT_CMDLINE_MAX, P,
                       MIN (NURA_BOOT_CMDLINE_MAX - 1, AsciiStrLen (P)));
      }
    }
  }

  //
  // Drop entries without a kernel and resolve the default id.
  //
  {
    UINTN Out = 0;

    for (i = 0; i < Config->Count; i++) {
      if (Config->Entries[i].KernelPath[0] == L'\0') {
        continue;
      }

      if (Out != i) {
        CopyMem (&Config->Entries[Out], &Config->Entries[i], sizeof (NURA_BOOT_ENTRY));
      }

      if ((Config->Entries[i].Id == DefaultId) && (Config->DefaultIndex == 0)) {
        Config->DefaultIndex = Out;
      }

      Out++;
    }

    Config->Count = Out;
  }
}

//
// ---- diagnostics (RELEASE builds compile DEBUG out) ----
//

VOID
EFIAPI
NuraBootDiag (
  IN CONST CHAR8  *Msg
  )
{
  CHAR16   Buf[256];
  CHAR16   *Old = NULL;
  UINTN    OldSize = 0;
  UINTN    i;
  UINTN    Pos = 0;
  EFI_GUID Guid = NURA_BOOT_GUID;

  //
  // Append to the variable (release builds have no log); keep the newest
  // ~240 chars so the whole boot sequence is visible from Linux.
  //
  OldSize = 0;
  gRT->GetVariable (NURA_BOOT_DIAG_VAR, &Guid, NULL, &OldSize, NULL);
  if (OldSize > 0 && OldSize < sizeof (Buf)) {
    Old = AllocatePool (OldSize);
    if (Old != NULL) {
      if (EFI_ERROR (gRT->GetVariable (NURA_BOOT_DIAG_VAR, &Guid, NULL, &OldSize, Old))) {
        OldSize = 0;
      }
    }
  }

  for (i = 0; (i + 2 < ARRAY_SIZE (Buf)) && (Old != NULL) && (i * sizeof (CHAR16) < OldSize) && (Old[i] != L'\0'); i++) {
    Buf[Pos++] = Old[i];
  }

  if (Pos > 0 && Pos < ARRAY_SIZE (Buf) - 2) {
    Buf[Pos++] = L'|';
  }

  for (i = 0; (Pos < ARRAY_SIZE (Buf) - 2) && (Msg[i] != '\0'); i++) {
    Buf[Pos++] = (CHAR16)(UINT8)Msg[i];
  }

  Buf[Pos] = L'\0';

  //
  // Keep the newest 240 chars.
  //
  if (Pos > 240) {
    CopyMem (Buf, &Buf[Pos - 240], 240 * sizeof (CHAR16));
    Buf[240] = L'\0';
    Pos = 240;
  }

  gRT->SetVariable (
         NURA_BOOT_DIAG_VAR,
         &Guid,
         EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
         (Pos + 1) * sizeof (CHAR16),
         Buf
         );

  if (Old != NULL) {
    FreePool (Old);
  }
}

//
// ---- public API ----
//

EFI_STATUS
EFIAPI
NuraBootConfigLoad (
  OUT NURA_BOOT_CONFIG  *Config
  )
{
  EFI_STATUS            Status;
  EFI_HANDLE            *Handles = NULL;
  UINTN                 HandleCount = 0;
  UINTN                 i;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL     *Root;
  EFI_DEVICE_PATH_PROTOCOL  *DevicePath;
  VOID                  *Text;
  UINTN                 TextSize;

  ZeroMem (Config, sizeof (*Config));
  NuraBootDiag ("cfg:start");

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiSimpleFileSystemProtocolGuid,
                  NULL,
                  &HandleCount,
                  &Handles
                  );
  if (EFI_ERROR (Status)) {
    NuraBootDiag ("cfg:nohandles");
    return Status;
  }

  for (i = 0; i < HandleCount; i++) {
    Status = gBS->HandleProtocol (Handles[i], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
    if (EFI_ERROR (Status)) {
      continue;
    }

    Status = Fs->OpenVolume (Fs, &Root);
    if (EFI_ERROR (Status)) {
      continue;
    }

    Status = NuraReadWholeFile (Root, NURA_BOOT_CONF_PATH, &Text, &TextSize);
    Root->Close (Root);
    if (EFI_ERROR (Status)) {
      continue;
    }

    Status = gBS->HandleProtocol (Handles[i], &gEfiDevicePathProtocolGuid, (VOID **)&DevicePath);
    if (!EFI_ERROR (Status)) {
      Config->VolumeDevicePath = DuplicateDevicePath (DevicePath);
      Config->VolumeHandle     = Handles[i];
      NuraParseConfBuffer ((CHAR8 *)Text, TextSize, Config);
    }

    FreePool (Text);

    if (Config->Count > 0) {
      break;
    }
  }

  {
    CHAR8 Msg[96];
    AsciiSPrint (Msg, sizeof (Msg), "cfg:n=%u d=%u", Config->Count, Config->DefaultIndex);
    NuraBootDiag (Msg);
  }

  FreePool (Handles);

  if (Config->Count == 0) {
    NuraBootConfigFree (Config);
    return EFI_NOT_FOUND;
  }

  return EFI_SUCCESS;
}

VOID
EFIAPI
NuraBootConfigFree (
  IN OUT NURA_BOOT_CONFIG  *Config
  )
{
  if (Config->VolumeDevicePath != NULL) {
    FreePool (Config->VolumeDevicePath);
    Config->VolumeDevicePath = NULL;
  }

  Config->Count = 0;
}

STATIC
EFI_STATUS
EFIAPI
NuraInitrdLoadFile (
  IN EFI_LOAD_FILE2_PROTOCOL  *This,
  IN EFI_DEVICE_PATH_PROTOCOL *FilePath,
  IN BOOLEAN                  BootPolicy,
  IN OUT UINTN                *BufferSize,
  IN VOID                     *Buffer OPTIONAL
  )
{
  NURA_INITRD_PROTOCOL  *Initrd;

  Initrd = (NURA_INITRD_PROTOCOL *)This;

  if (BootPolicy) {
    return EFI_UNSUPPORTED;
  }

  if (BufferSize == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  //
  // The Linux EFI stub's size query requires EFI_BUFFER_TOO_SMALL here
  // (it treats anything else as "no initrd").  UEFI spec wording says
  // EFI_SUCCESS for a NULL buffer, so this is stub-specific on purpose.
  //
  if (Buffer == NULL) {
    *BufferSize = Initrd->Size;
    return EFI_BUFFER_TOO_SMALL;
  }

  if (*BufferSize < Initrd->Size) {
    *BufferSize = Initrd->Size;
    return EFI_BUFFER_TOO_SMALL;
  }

  CopyMem (Buffer, Initrd->Data, Initrd->Size);
  *BufferSize = Initrd->Size;
  return EFI_SUCCESS;
}

STATIC
EFI_DEVICE_PATH_PROTOCOL *
NuraInitrdDevicePath (
  VOID
  )
{
  UINT8                *Buf;
  VENDOR_DEVICE_PATH   *Vdp;
  EFI_DEVICE_PATH_PROTOCOL *End;
  EFI_GUID             Guid = NURA_LINUX_INITRD_GUID;

  //
  // LINUX_EFI_INITRD_MEDIA_GUID vendor media node + end node, byte-identical
  // to the device path the Linux EFI stub passes to LocateDevicePath().
  //
  Buf = AllocateZeroPool (sizeof (VENDOR_DEVICE_PATH) + sizeof (EFI_DEVICE_PATH_PROTOCOL));
  if (Buf == NULL) {
    return NULL;
  }

  Vdp                    = (VENDOR_DEVICE_PATH *)Buf;
  Vdp->Header.Type       = MEDIA_DEVICE_PATH;
  Vdp->Header.SubType    = MEDIA_VENDOR_DP;
  Vdp->Header.Length[0]  = sizeof (VENDOR_DEVICE_PATH);
  CopyMem (&Vdp->Guid, &Guid, sizeof (Guid));

  End           = (EFI_DEVICE_PATH_PROTOCOL *)(Buf + sizeof (VENDOR_DEVICE_PATH));
  End->Type     = END_DEVICE_PATH_TYPE;
  End->SubType  = END_ENTIRE_DEVICE_PATH_SUBTYPE;
  End->Length[0] = sizeof (EFI_DEVICE_PATH_PROTOCOL);

  return (EFI_DEVICE_PATH_PROTOCOL *)Buf;
}

EFI_STATUS
EFIAPI
NuraBootStartEntry (
  IN NURA_BOOT_CONFIG  *Config,
  IN UINTN             Index
  )
{
  EFI_STATUS                Status;
  NURA_BOOT_ENTRY           *Entry;
  EFI_DEVICE_PATH_PROTOCOL  *KernelPath;
  EFI_HANDLE                ImageHandle = NULL;
  CHAR16                    *LoadOptions = NULL;
  UINTN                     LoadOptionsSize;
  UINTN                     i;
  NURA_INITRD_PROTOCOL      *Initrd = NULL;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs = NULL;
  EFI_FILE_PROTOCOL         *Root = NULL;
  VOID                      *InitrdData = NULL;
  UINTN                     InitrdSize = 0;
  EFI_LOADED_IMAGE_PROTOCOL *ImageInfo = NULL;
  EFI_DEVICE_PATH_PROTOCOL  *InitrdDp = NULL;
  EFI_HANDLE                InitrdHandle = NULL;
  VOID                      *KernelData = NULL;
  UINTN                     KernelSize = 0;

  if ((Config == NULL) || (Index >= Config->Count) || (Config->VolumeDevicePath == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  Entry = &Config->Entries[Index];

  //
  // Kernel: read the PE into memory and hand it to LoadImage as a source
  // buffer, exactly like EfiBootManagerBoot does (BootPolicy = TRUE).
  // Loading straight from the device path made the Linux EFI stub bail
  // with EFI_UNSUPPORTED on this chain.
  //
  Status = gBS->HandleProtocol (Config->VolumeHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = Fs->OpenVolume (Fs, &Root);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = NuraReadWholeFile (Root, Entry->KernelPath, &KernelData, &KernelSize);
  Root->Close (Root);
  if (EFI_ERROR (Status) || (KernelSize == 0)) {
    NuraBootDiag ("boot:nokernel");
    return EFI_NOT_FOUND;
  }

  KernelPath = FileDevicePath (Config->VolumeDevicePath, Entry->KernelPath);
  if (KernelPath == NULL) {
    FreePool (KernelData);
    return EFI_OUT_OF_RESOURCES;
  }

  //
  // LoadOptions for the Linux EFI stub must be UTF-16.
  //
  LoadOptionsSize = AsciiStrLen (Entry->Cmdline);
  LoadOptions     = AllocatePool ((LoadOptionsSize + 1) * sizeof (CHAR16));
  if (LoadOptions == NULL) {
    FreePool (KernelPath);
    return EFI_OUT_OF_RESOURCES;
  }

  for (i = 0; i < LoadOptionsSize; i++) {
    LoadOptions[i] = (CHAR16)(UINT8)Entry->Cmdline[i];
  }

  LoadOptions[LoadOptionsSize] = L'\0';

  DEBUG ((DEBUG_INFO, "NuraBoot: entry %u (id %u)\n", Index, Entry->Id));
  NuraBootDiag ("boot:loading");

  Status = gBS->LoadImage (TRUE, gImageHandle, KernelPath, KernelData, KernelSize, &ImageHandle);
  FreePool (KernelPath);
  FreePool (KernelData);
  if (EFI_ERROR (Status)) {
    FreePool (LoadOptions);
    CHAR8 Msg[96];
    AsciiSPrint (Msg, sizeof (Msg), "boot:load=%x", Status);
    NuraBootDiag (Msg);
    DEBUG ((DEBUG_ERROR, "NuraBoot: LoadImage failed: %r\n", Status));
    return Status;
  }

  NuraBootDiag ("boot:loaded");

  //
  // Provide the load options the same way the firmware boot manager does.
  //
  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&ImageInfo);
  if (EFI_ERROR (Status) || (ImageInfo == NULL)) {
    FreePool (LoadOptions);
    gBS->UnloadImage (ImageHandle);
    NuraBootDiag ("boot:noimg");
    return Status;
  }

  ImageInfo->LoadOptions     = LoadOptions;
  ImageInfo->LoadOptionsSize = (UINT32)((LoadOptionsSize + 1) * sizeof (CHAR16));
  ImageInfo->ParentHandle    = NULL;

  //
  // Optional initrd: read it and install LOAD_FILE2 on the image handle.
  //
  if (Entry->InitrdPath[0] != L'\0') {
    Status = gBS->HandleProtocol (Config->VolumeHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
    if (!EFI_ERROR (Status)) {
      Status = Fs->OpenVolume (Fs, &Root);
    }

    if (!EFI_ERROR (Status)) {
      Status = NuraReadWholeFile (Root, Entry->InitrdPath, &InitrdData, &InitrdSize);
      Root->Close (Root);
    }

    if (!EFI_ERROR (Status) && (InitrdSize > 0)) {
      Initrd = AllocateZeroPool (sizeof (*Initrd));
      if (Initrd != NULL) {
        Initrd->LoadFile2.LoadFile = NuraInitrdLoadFile;
        Initrd->Data               = InitrdData;
        Initrd->Size               = InitrdSize;

        //
        // The stub does LocateDevicePath(LoadFile2, LINUX_EFI_INITRD_MEDIA_GUID
        // vendor-media dp), so the protocol must live on a handle whose device
        // path *is* that vendor media node (not on the kernel image handle).
        //
        InitrdDp = NuraInitrdDevicePath ();
        if (InitrdDp != NULL) {
          Status = gBS->InstallMultipleProtocolInterfaces (
                          &InitrdHandle,
                          &gEfiDevicePathProtocolGuid, InitrdDp,
                          &gEfiLoadFile2ProtocolGuid, &Initrd->LoadFile2,
                          NULL
                          );
          if (EFI_ERROR (Status)) {
            DEBUG ((DEBUG_ERROR, "NuraBoot: install initrd protocols failed: %r\n", Status));
          } else {
            NuraBootDiag ("boot:initrd");
          }
        }
      }
    } else {
      DEBUG ((DEBUG_WARN, "NuraBoot: initrd not loaded: %r (booting without)\n", Status));
    }
  }

  //
  // Install file path (empty) is not needed; StartImage consumes LOAD_FILE2.
  //
  Status = gBS->StartImage (ImageHandle, NULL, NULL);
  FreePool (LoadOptions);
  {
    CHAR8 Msg[96];
    AsciiSPrint (Msg, sizeof (Msg), "boot:start=%x", Status);
    NuraBootDiag (Msg);
  }
  DEBUG ((DEBUG_ERROR, "NuraBoot: kernel returned: %r\n", Status));

  if (InitrdHandle != NULL) {
    gBS->UninstallMultipleProtocolInterfaces (
          InitrdHandle,
          &gEfiDevicePathProtocolGuid, InitrdDp,
          &gEfiLoadFile2ProtocolGuid, &Initrd->LoadFile2,
          NULL
          );
  }

  if (InitrdDp != NULL) {
    FreePool (InitrdDp);
  }

  if (Initrd != NULL) {
    FreePool (Initrd);
  }

  if (InitrdData != NULL) {
    FreePool (InitrdData);
  }

  gBS->UnloadImage (ImageHandle);
  return Status;
}
