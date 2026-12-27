# Meizu 20 Pro (m2391) — Native Mainline Linux 7.4 + Debian 13

**让魅族 20 Pro（SM8550 / `m2391`）运行真正的原生主线 Linux 7.4 + Debian 13（trixie），配备原生三星 E6 120Hz 屏幕驱动、Adreno 740 GPU 硬件加速、全屏精准触控、Wi-Fi 7、蓝牙和 Phosh 手机桌面。**

> 🇬🇧 English documentation: [README_EN.md](README_EN.md)

> **合规声明 / Legal Notice**：本仓库**不包含任何官方 ROM、闭源驱动或专有二进制固件**。所有闭源固件均需用户从自己合法获取的官方设备固件中只读提取。本项目与星纪魅族、高通、三星无任何关联；刷机存在数据丢失与变砖风险，请仅在个人研究设备上谨慎操作。

---

## 实机已验证功能一览

| 模块 | 状态 | 实机说明 |
|---|---|---|
| 系统与内核 | ✅ 已验证 | `Debian 13 (trixie)` + 主线 `Linux 7.4.0+` (`aarch64`) |
| 屏幕直驱 | ✅ 已验证 | 原生三星 E6 AMOLED `1080×2400 @ 120Hz`（CMD-mode DSC 1.1），零花屏/零色带，背光可控 |
| GPU 硬件加速 | ✅ 已验证 | **Adreno 740**（`/dev/dri/renderD128` Freedreno GLES2 + Turnip Vulkan ICD），Phosh 桌面丝滑 120 帧 |
| 触控 | ✅ 已验证 | **Goodix GT9916**（`1440×3200` 坐标校准 + `IRQ_TYPE_LEVEL_LOW`），全屏精准跟手 |
| Wi-Fi 7 | ✅ 已验证 | **WCN7850** (`ath12k_wifi7_pci` / `wlp1s0`)，支持 2.4GHz / 5GHz，开机自动重连 |
| 蓝牙 | ✅ 已验证 | **WCN7850** (`hci0`)，BlueZ `5.82` 正常开启 |
| USB 网络 | ✅ 已验证 | USB NCM Gadget (`usb0`)，免 Wi-Fi 直连 SSH |
| 电源与温控 | ✅ 已验证 | 电量/充电读取正常，空闲温度约 `22–24°C`（GPU 渲染 `phoc` 仅 ~5% CPU） |
| 开发环境 | ✅ 已验证 | `Node.js 20`、`Python 3.13`、`Git`、`Docker 26`、`OpenSSH`、`Phosh 0.46`（`scale = 2`） |
| 摄像头（主摄 + 前摄） | ✅ 已验证 | **50MP 主摄 `S5KGN5SP`**（C-PHY，`4080×3060`）与 **32MP 前摄 `S5KGD2SP03`**（D-PHY，`3264×2448`）及双闪光灯 `SY7808` 均已实拍出清晰样张（两颗副摄 `JN1` 待适配） |
| 蜂窝 4G/5G 数据 & SMS | ✅ 已验证 | `remoteproc_mpss`（`qcom,autostart-off` 延时启动）+ `ipa`（`ipa-imem` 映射）+ `rmtfs` + `tqftpserv` + `ModemManager` + `NetworkManager`；冷启动自动注册并连上 LTE/5G NR（`qmapmux0.0`，Wi-Fi 优先 `metric 700`），已修复 `m2391-cell-keeper` 误重启 `ModemManager` 循环 |
| 自适应横屏旋转 | ✅ 已验证 | `m2391-sensorproxy`（纯 C + `libssc` 加速度计 + `GDBus`）导出 `net.hadess.SensorProxy`，配合 Plasma Mobile / KWin `autoRotation: "Always"` 流畅横竖屏切换 |
| 视频硬解播放 | ✅ 已验证 | `qcom-iris`（`v4l2m2m-copy`）+ `Haruna` / `mpv`，实测硬解 `2560×1440 @ 60fps` H.264 |
| GPS / GNSS | 🚧 进行中 | `m2391-gnssd` 已解锁 `engine lock: all` 并通过 AFW 门控，室内已收到真实卫星信号（待补 XTRA3 C 注入工具与户外 3D 定位验证） |
| 指纹 / 深度休眠 | 🚧 待适配 | 欢迎提 PR 一起完善 |

## 仓库结构

```text
meizu20pro-mainline-linux/
├── kernel/
│   ├── drivers/gpu/drm/panel/panel-samsung-meizu20pro.c  # 原生三星 E6 120Hz DSC 面板驱动 (GPL-2.0-only)
│   ├── arch/arm64/boot/dts/qcom/sm8550-meizu-20-pro.dts  # M2391 设备树（基于 m2381 基线改造）
│   ├── patches/0001-wire-m2391-dts-and-panel.patch       # Kconfig / Makefile 挂载补丁
│   └── config/m2391-delta.config                         # 关键内核增量配置
├── uefi/
│   ├── Platforms/Meizu/m2391Pkg/                         # Mu-Silicium M2391 引导包 (BSD-2-Clause)
│   ├── Resources/Configs/m2391.toml
│   └── LICENSE                                           # 上游 Mu-Silicium 许可证
├── rootfs/
│   ├── etc/phosh/phoc.ini                                # 2x 手机桌面缩放配置
│   ├── etc/systemd/logind.conf.d/m2391-powerkey.conf     # 短按电源键防误关机（交由 Phosh 控屏）
│   └── etc/systemd/system/m2391-phosh.service            # Freedreno GPU 加速桌面服务
├── scripts/
│   └── extract-firmware.sh                               # 从用户自己的 vendor.img 只读提取固件
└── docs/
    ├── HARDWARE_STATUS.md                                # 详细硬件状态
    ├── BUILD_AND_FLASH.md                                # 编译与 B 槽安全刷写指南
    ├── FIRMWARE_EXTRACTION.md                            # 固件提取说明
    └── TROUBLESHOOTING.md                                # 关键踩坑与修复实录
```

## 快速开始

1. 阅读 [docs/BUILD_AND_FLASH.md](docs/BUILD_AND_FLASH.md)，在 Linux / WSL2 中拉取上游 `linux-mobile-ports` 与 `Mu-Silicium` 并应用本仓库补丁与源码。
2. 阅读 [docs/FIRMWARE_EXTRACTION.md](docs/FIRMWARE_EXTRACTION.md)，使用 `scripts/extract-firmware.sh` 从**你自己的**魅族 20 Pro 官方 ROM 中只读提取签名固件（尤其是 `a740_zap.mbn`）。
3. **只刷写 B 槽（`boot_b` / `recovery_b`）**，保留 A 槽原厂/Android 系统作为随时可退回的救命槽。**切勿在 M2391 上执行 `qbootctl -s` 切槽**（详见 [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) 第 18 节），切槽统一使用 `fastboot set_active`。
4. 安装 Debian 13 ARM64 与 Phosh 桌面，套用 `rootfs/` 下的服务配置即可进入 120Hz GPU 加速手机桌面。

## 踩过的 4 个核心大坑（精华速览）

完整分析见 [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md)：

1. **三星 E6 屏右侧花屏块**：`msm_dpu` 的 DSC 编码参数与硬编码原厂 PPS 不一致，改用 `drm_dsc_pps_payload_pack()` 自动对齐后彻底干净无色带。
2. **Adreno 740 GPU 初始化报 `-22`**：通用 `linux-firmware` 的 `a740_zap.mbn` 无法通过魅族本机 TZ 验签，必须使用从本机 `vendor.img` 提取的签名版 `a740_zap.mbn`。
3. **触控“只有左上角部分区域能点” + 拖动碎点击**：魅族 20 Pro 的 Goodix GT9916（`brl-d`）出厂坐标是 **`1440×3200`**（而非 20 标准版的 `1080×2400`），且原厂使用 **`IRQ_TYPE_LEVEL_LOW`**。
4. **Wi-Fi 7（WCN7850）PCIe 找不到设备**：`pcie-qcom.c` 在子端口 `&pcie0_port0` 上只认 `reset-gpios`，写 `perst-gpios` 会导致 `gpio94` 卡在低电平复位态。

## 致谢 / Credits

本项目基于以下优秀开源项目构建，衷心感谢上游作者与社区：

- [RiverKawa271828/linux-mobile-ports](https://github.com/RiverKawa271828/linux-mobile-ports)（Linux 7.4 与 Meizu 20 `m2381` 设备树基线）
- [RiverKawa271828/Mu-Silicium](https://github.com/RiverKawa271828/Mu-Silicium)（SM8550 UEFI 引导链）
- Linux Mainline、Debian Project、Phosh / wlroots、Mesa Freedreno & Turnip

## 许可证 / License

- `kernel/`：`GPL-2.0-only`
- `uefi/`：`BSD-2-Clause`（见 `uefi/LICENSE`）
- `rootfs/`、`scripts/`：`MIT`
- `docs/`：`CC-BY-SA-4.0`
