/** @file
  nura boot config / loader shared definitions (m2381).

  ESP layout:
    \nura\boot.conf
    \nura\kernels\<name>.efi
    \nura\initramfs-<name>.img

  boot.conf (INI, ASCII, '#' or ';' comments):
    default=0
    [0]
    title=Mainline
    kernel=\nura\kernels\vmlinuz.efi
    initrd=\nura\initramfs.img
    cmdline=root=UUID=... rootwait rw ...

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef NURA_BOOT_H_
#define NURA_BOOT_H_

#include <Uefi.h>

#define NURA_BOOT_MAX_ENTRIES   8
#define NURA_BOOT_TITLE_MAX     64
#define NURA_BOOT_PATH_MAX      160
#define NURA_BOOT_CMDLINE_MAX   1024
#define NURA_BOOT_CONF_PATH     L"\\nura\\boot.conf"

//
// EFI variables (nura namespace): boot-ok marker + release-build diagnostics.
//
#define NURA_BOOT_OK_VAR        L"NuraBootOk"
#define NURA_BOOT_DIAG_VAR      L"NuraBootDiag"
#define NURA_BOOT_GUID \
  { 0x6e757261, 0x626f, 0x6f74, { 0x9a, 0x11, 0x00, 0x6d, 0x65, 0x69, 0x7a, 0x75 } }

//
// FV file GUID of the NuraBoot.efi application (keep in sync with its INF).
//
#define NURA_BOOT_APP_GUID \
  { 0x8f3c6a52, 0x1d47, 0x4e0b, { 0x9c, 0x2a, 0x5b, 0x71, 0x3d, 0x08, 0x6e, 0xf4 } }

typedef struct {
  UINTN     Id;
  CHAR16    Title[NURA_BOOT_TITLE_MAX];
  CHAR16    KernelPath[NURA_BOOT_PATH_MAX];
  CHAR16    InitrdPath[NURA_BOOT_PATH_MAX];   // empty = no initrd
  CHAR8     Cmdline[NURA_BOOT_CMDLINE_MAX];
} NURA_BOOT_ENTRY;

typedef struct {
  NURA_BOOT_ENTRY           Entries[NURA_BOOT_MAX_ENTRIES];
  UINTN                     Count;
  UINTN                     DefaultIndex;
  EFI_DEVICE_PATH_PROTOCOL  *VolumeDevicePath;  // copied, caller frees
  EFI_HANDLE                VolumeHandle;
} NURA_BOOT_CONFIG;

#endif // NURA_BOOT_H_
