/** @file
  NuraBoot — boot one nura entry selected from the UEFI Boot Manager.

  Launched by a Boot#### option whose OptionalData is the decimal entry id
  ("0", "1", ...).  Reads \\nura\\boot.conf from the ESP and starts that entry
  (kernel + cmdline + initrd).  Returns the failure status so BDS moves on to
  the next Boot#### option.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/LoadedImage.h>
#include "../../Include/Library/NuraBootLib.h"

EFI_STATUS
EFIAPI
NuraBootEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS                 Status;
  EFI_LOADED_IMAGE_PROTOCOL  *ImageInfo = NULL;
  NURA_BOOT_CONFIG           Config;
  UINTN                      Id = 0;
  UINTN                      Index;
  UINTN                      Found = (UINTN)-1;

  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&ImageInfo);
  if (EFI_ERROR (Status) || (ImageInfo == NULL)) {
    return EFI_NOT_FOUND;
  }

  if ((ImageInfo->LoadOptions != NULL) && (ImageInfo->LoadOptionsSize >= sizeof (CHAR16))) {
    CHAR16  *Opt = (CHAR16 *)ImageInfo->LoadOptions;
    UINTN   Max   = ImageInfo->LoadOptionsSize / sizeof (CHAR16);

    while ((Max > 0) && (*Opt >= L'0') && (*Opt <= L'9')) {
      Id = Id * 10 + (UINTN)(*Opt - L'0');
      Opt++;
      Max--;
    }
  }

  Status = NuraBootConfigLoad (&Config);
  if (EFI_ERROR (Status)) {
    NuraBootDiag ("app:noconf");
    return Status;
  }

  for (Index = 0; Index < Config.Count; Index++) {
    if (Config.Entries[Index].Id == Id) {
      Found = Index;
      break;
    }
  }

  if (Found == (UINTN)-1) {
    Found = Config.DefaultIndex;
  }

  {
    CHAR8 Msg[64];
    AsciiSPrint (Msg, sizeof (Msg), "app:id=%u idx=%u", Id, Found);
    NuraBootDiag (Msg);
  }

  Status = NuraBootStartEntry (&Config, Found);
  NuraBootConfigFree (&Config);

  {
    CHAR8 Msg[64];
    AsciiSPrint (Msg, sizeof (Msg), "app:fail=%x", Status);
    NuraBootDiag (Msg);
  }

  return Status;
}
