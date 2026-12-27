# Meizu 20 Pro (m2391) — Native Mainline Linux 7.4 + Debian 13

Native mainline **Linux 7.4.0+** and **Debian 13 (trixie)** ARM64 bring-up for the **Meizu 20 Pro (`m2391`, Qualcomm SM8550 / Kalama)**, featuring a custom native **Samsung E6 120Hz CMD-mode DSC** panel driver, **Adreno 740 GPU** hardware acceleration, calibrated **Goodix GT9916** touch, **Wi-Fi 7**, **Bluetooth**, and **Phosh** mobile shell.

> 🇨🇳 中文说明：[README.md](README.md)

> **Legal Notice**: This repository contains **NO proprietary firmware blobs, ROM images, or vendor binaries**. Users must extract any required signed firmware files from their own legally obtained Meizu 20 Pro firmware. This project is not affiliated with Meizu, Qualcomm, or Samsung. Flashing carries risk of data loss or bricking — always keep Slot A untouched as a fallback.

> **Warning**: Never run `qbootctl -s` on M2391 to switch slots (it only swaps 11 of 28 A/B GPT Type GUID pairs and breaks both slots with `ValidateSlotGuids` errors). Always use `fastboot set_active <a|b>`. `qbootctl -m` is safe.

## Verified Hardware Status

| Subsystem | Status | Notes |
|---|---|---|
| OS & Kernel | ✅ Working | `Debian GNU/Linux 13 (trixie)` + mainline `Linux 7.4.0+` (`aarch64`) |
| Display | ✅ Working | Native Samsung E6 AMOLED `1080×2400 @ 120Hz` (CMD-mode DSC 1.1), zero color bands, working backlight |
| GPU | ✅ Working | **Adreno 740** (`/dev/dri/renderD128`, Freedreno GLES2 + Turnip Vulkan ICD), smooth 120 FPS Phosh |
| Touchscreen | ✅ Working | **Goodix GT9916** (`1440×3200` coordinate range + `IRQ_TYPE_LEVEL_LOW`) |
| Wi-Fi 7 | ✅ Working | **WCN7850** (`ath12k_wifi7_pci` / `wlp1s0`), 2.4GHz / 5GHz, auto-reconnect |
| Bluetooth | ✅ Working | **WCN7850** (`hci0`), BlueZ `5.82` |
| USB Networking | ✅ Working | USB NCM gadget (`usb0`) for direct SSH |
| Battery / Thermals | ✅ Working | Charging/capacity reporting, ~22–24°C idle (~5% CPU for `phoc` on GPU) |
| Dev Stack | ✅ Working | `Node.js 20`, `Python 3.13`, `Git`, `Docker 26`, `OpenSSH`, `Phosh 0.46` (`scale = 2`) |
| Cameras (Main + Front) | ✅ Working | **50MP Main `S5KGN5SP`** (C-PHY, `4080×3060`) & **32MP Front `S5KGD2SP03`** (D-PHY, `3264×2448`) + dual `SY7808` flash LEDs verified with real captured photos (2× `JN1` auxiliary rear sensors WIP) |
| Cellular 4G/5G Data & SMS | ✅ Working | `remoteproc_mpss` (`qcom,autostart-off` delayed start) + `ipa` (`ipa-imem`) + `rmtfs` + `tqftpserv` + `ModemManager` + `NetworkManager`; auto-connects LTE/5G NR on cold boot (`qmapmux0.0`, Wi-Fi priority `metric 700`); fixed `m2391-cell-keeper` MM restart loop |
| Auto-Rotation | ✅ Working | `m2391-sensorproxy` (pure C + accel-only `libssc` + `GDBus`) exports `net.hadess.SensorProxy` for Plasma Mobile / KWin (`autoRotation: "Always"`) |
| Video HW Decode | ✅ Working | `qcom-iris` (`v4l2m2m-copy`) + `Haruna` / `mpv`, verified with `2560×1440 @ 60fps` H.264 |
| GPS / GNSS | 🚧 WIP | `m2391-gnssd` clears factory `engine lock: all` and passes AFW gate (`MHAL`); live SV signals verified indoors (XTRA3 C injector & outdoor 3D fix pending) |
| Fingerprint / Deep Suspend | 🚧 WIP | Contributions welcome! |

## Key Fixes Highlight

See [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) for full root-cause notes:

1. **Samsung E6 DSC noise bands**: Switched from hardcoded vendor PPS to `drm_dsc_pps_payload_pack(&pps, &ctx->dsc)` so PPS strictly matches `msm_dpu`'s encoder parameters.
2. **Adreno 740 init error `-22`**: Generic `a740_zap.mbn` fails device TZ signature verification; extract the device-signed `a740_zap.mbn` from your own `vendor.img`.
3. **Goodix GT9916 partial touch area & split drags**: M2391 (`goodix,brl-d`) reports coordinates in **`1440×3200`** (not `1080×2400` like M2381) and uses **`IRQ_TYPE_LEVEL_LOW`** (`0x2008` in vendor dtbo).
4. **WCN7850 PCIe link failure**: `pcie-qcom.c` expects `reset-gpios` (not `perst-gpios`) on child `&pcie0_port0` nodes.

## Documentation

- [docs/BUILD_AND_FLASH.md](docs/BUILD_AND_FLASH.md) — Build & Slot-B safe flashing guide
- [docs/FIRMWARE_EXTRACTION.md](docs/FIRMWARE_EXTRACTION.md) — Read-only firmware extraction from your own ROM
- [docs/HARDWARE_STATUS.md](docs/HARDWARE_STATUS.md) — Detailed subsystem status
- [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) — Root-cause writeups for every major hurdle

## Credits

Built on top of:
- [RiverKawa271828/linux-mobile-ports](https://github.com/RiverKawa271828/linux-mobile-ports) (Linux 7.4 & Meizu 20 `m2381` baseline)
- [RiverKawa271828/Mu-Silicium](https://github.com/RiverKawa271828/Mu-Silicium) (SM8550 UEFI chainloader)
- Linux Mainline, Debian, Phosh/wlroots, Mesa Freedreno & Turnip

## License

- `kernel/` — `GPL-2.0-only`
- `uefi/` — `BSD-2-Clause` (see `uefi/LICENSE`)
- `rootfs/`, `scripts/` — `MIT`
- `docs/` — `CC-BY-SA-4.0`
