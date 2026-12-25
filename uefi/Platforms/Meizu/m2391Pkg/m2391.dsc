##
#  Copyright (c) 2011 - 2022, ARM Limited. All rights reserved.
#  Copyright (c) 2014, Linaro Limited. All rights reserved.
#  Copyright (c) 2015 - 2020, Intel Corporation. All rights reserved.
#  Copyright (c) 2018, Bingxing Wang. All rights reserved.
#  Copyright (c) Microsoft Corporation.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

################################################################################
#
# Defines Section - statements that will be processed to create a Makefile.
#
################################################################################
[Defines]
  PLATFORM_NAME                  = m2391
  PLATFORM_GUID                  = A71E2391-5F2B-4C9E-9A1D-239100000001
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/m2391Pkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = RELEASE|DEBUG
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = m2391Pkg/m2391.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 0

  #
  # 0 = SM8550-AB
  # 1 = SM8550-AC
  #
  SOC_TYPE                       = 0

!include KailuaPkg/KailuaPkg.dsc.inc

[PcdsFixedAtBuild]
  #
  # DDR Memory
  #
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x80000000

  #
  # UEFI Stack
  #
  gArmPlatformTokenSpaceGuid.PcdCPUCoresStackBase|0xA760D000
  gArmPlatformTokenSpaceGuid.PcdCPUCorePrimaryStackSize|0x40000

  #
  # SMBIOS
  #
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"Meizu"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"MEIZU 20 Pro"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"m2391"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"M2391"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"meizu20pro"

  #
  # Simple Frame Buffer
  #
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1080
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|2400
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferColorDepth|32
  # m2391 port: fb DEBUG console on screen (crawl 200ms/line), INFO level
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferDelay|0
  # T10 fix: actually drop DEBUG_BLKIO (0x400); 0x80001446 had dropped 0x800 (GCD) by mistake
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0x80001846

  #
  # Platform PEI
  #
  gQcomPkgTokenSpaceGuid.PcdPlatformType|"LA"

[LibraryClasses]
  SerialPortLib|Silicon/Silicium/SiliciumPkg/Library/FrameBufferSerialPortLib/FrameBufferSerialPortLib.inf

  #
  # Memory Libraries
  #
  MemoryMapLib|m2391Pkg/Library/MemoryMapLib/MemoryMapLib.inf

  #
  # QCOM Libraries
  #
  ConfigurationMapLib|m2391Pkg/Library/ConfigurationMapLib/ConfigurationMapLib.inf

  #
  # nura boot chain: config-driven kernel/initrd loader
  #
  NuraBootLib|m2391Pkg/Library/NuraBootLib/NuraBootLib.inf
  DeviceBootManagerLib|m2391Pkg/Library/NuraDeviceBootManagerLib/NuraDeviceBootManagerLib.inf

[Components]
  #
  # nura boot application (FV file, launched by Boot#### options)
  #
  m2391Pkg/Applications/NuraBoot/NuraBoot.inf

  #
  # ACPI Tables
  #
  #mars/AcpiTables.inf
