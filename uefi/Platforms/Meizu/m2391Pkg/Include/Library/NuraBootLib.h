/** @file
  nura boot loader library (m2381).

  Responsibilities:
   - locate the nura ESP (FAT volume that carries \nura\boot.conf)
   - parse boot.conf into NURA_BOOT_CONFIG
   - load a kernel entry with our cmdline and (optional) initrd via the
     EFI_LOAD_FILE2 protocol the Linux EFI stub looks for

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef NURA_BOOT_LIB_H_
#define NURA_BOOT_LIB_H_

#include <Uefi.h>
#include "../NuraBoot.h"

/**
  Locate the ESP and parse \nura\boot.conf.
  On success the caller owns Config->VolumeDevicePath (NuraBootConfigFree).
**/
EFI_STATUS
EFIAPI
NuraBootConfigLoad (
  OUT NURA_BOOT_CONFIG  *Config
  );

VOID
EFIAPI
NuraBootConfigFree (
  IN OUT NURA_BOOT_CONFIG  *Config
  );

/**
  Write a diagnostic ASCII marker to the NuraBootDiag EFI variable
  (DEBUG output is compiled out in RELEASE builds).
**/
VOID
EFIAPI
NuraBootDiag (
  IN CONST CHAR8  *Msg
  );

/**
  Load and start Config->Entries[Index] (kernel + cmdline + initrd).
  Returns only on failure (the kernel does not return).
**/
EFI_STATUS
EFIAPI
NuraBootStartEntry (
  IN NURA_BOOT_CONFIG  *Config,
  IN UINTN             Index
  );

#endif // NURA_BOOT_LIB_H_
