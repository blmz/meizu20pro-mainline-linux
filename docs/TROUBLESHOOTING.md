# 踩坑与根因实录 / Troubleshooting & Root Causes

本文记录 M2391 主线 Linux 适配过程中遇到的核心问题与最终修复方案，供后续开发者参考。

## 1. 三星 E6 面板 `efifb`/`efidrm` 卡色带 / 右侧 DSC 噪点矩形

- **现象**：早期 `efifb`/`efidrm` 启动后不久屏幕出现花屏色带并冻结；初版原生驱动 `p8` 黑屏、`p9` 右半屏出现两个 `540×80` 噪点矩形。
- **根因**：
  1. M2391 三星 E6 为 **CMD-mode（GRAM 自刷新）** 面板，SM8550 上 `arm-smmu` 与 `mdss_gdsc` 接管后，静态 UEFI framebuffer 无法持续刷新。
  2. `slice_height` 必须为 **`80`**（而非 `40`），且 DCS `0x05`/`0x11`/`0x29`/`0x28`/`0x10`/`0x9d` 需匹配 0 参数/压缩命令 API。
  3. `msm_dpu` 编码器计算出的 DSC RC 参数（`fl_bpg=12, nfl=312`）与硬编码原厂 PPS（`fl_bpg=15, nfl=389`）不一致，导致右半屏 slice 解码花块。
- **修复**：在 `panel-samsung-meizu20pro.c` 中改用 `drm_dsc_pps_payload_pack(&pps, &ctx->dsc)` 自动生成与 DPU 严格对齐的 PPS，最终 `1080×2400 @ 120Hz` **零花屏/零色带**。

## 2. Adreno 740 GPU 初始化失败（`error -22 initializing firmware qcom/sm8550/a740_zap.mbn`）

- **现象**：`adreno`、`gmu`、`a740_sqe.fw`、`gmu_gen70200.bin`（v4.1.9）均正常加载，但 `a740_zap.mbn` 报 `-22`。
- **根因**：Qualcomm TrustZone 校验证书签名，通用的 `linux-firmware` 版 `a740_zap.mbn` 无法通过魅族 M2391 验签。
- **修复**：用 `erofs-utils` 从本机官方 `vendor.img` 只读提取签名版 `/firmware/a740_zap.mbn` 放入 `/usr/lib/firmware/qcom/sm8550/a740_zap.mbn`，随后 `/dev/dri/renderD128` 零报错就绪，Phosh 切 `WLR_RENDERER=gles2` 硬件渲染流畅运行。

## 3. Goodix GT9916 触控“只有左上角部分区域能点”且拖动拆成碎点击

- **现象**：触控有中断响应，但只有局部区域有效，滑动被拆成连续 `DOWN -> UP`，且曾捕获越界坐标 `ABS_X = 1155 / 1183`（超过 `1079`）。
- **根因**：
  1. 原 DTS（继承自 M2381）写了 `IRQ_TYPE_EDGE_FALLING`；M2391 `dtbo-entry.9` 实际使用 `0x2008`（**`IRQ_TYPE_LEVEL_LOW`**）。
  2. 原 DTS 写了 `touchscreen-size-x = <1080>; touchscreen-size-y = <2400>;`，而 M2391 `dtbo-entry.9` `fragment@86`（`goodix,brl-d`）与 `goodix_cfg_group.bin` 均为 **`1440×3200`**（`0x5a0 × 0xc80`）。
- **修复**：同时改为 `IRQ_TYPE_LEVEL_LOW` 与 `touchscreen-size-x = <1440>; touchscreen-size-y = <3200>;`，全屏触控精准跟手。

## 4. Wi-Fi 7（WCN7850）PCIe 链路起不来

- **现象**：`qcom-pcie` 报错找不到设备，`gpio94`（`PERST#`）长期处于 `in low`。
- **根因**：`drivers/pci/controller/dwc/pcie-qcom.c` 在子端口节点 `&pcie0_port0` 上只解析 **`reset-gpios`**，而原 DTS 误写了 `perst-gpios`。
- **修复**：在 `&pcie0_port0` 中改为 `reset-gpios = <&tlmm 94 GPIO_ACTIVE_LOW>;`，PCIe Gen.2 x2 链路正常拉起。

## 5. 开机 31 秒后屏幕自动断电

- **根因**：`display_panel_vdd` / `display_panel_vddio` / `display_panel_vci` 缺少 `regulator-always-on;`，内核清理未使用稳压器时将其关闭。
- **修复**：为三路节点补上 `regulator-always-on;`。

## 6. `CPU vectors region not present in cfg file !`

- **根因**：在 Linux 下直接通过 `mount` + `losetup` 修改 4K 扇区 UFS 上的 FAT32 `recovery_b` ESP 分区导致文件系统损坏。
- **修复**：始终在主机端使用 **`mtools`** 编辑 ESP 镜像后整块刷入。

## 7. Debian 13 usrmerge 损坏无法启动

- **根因**：向 rootfs 解包包含顶层 `lib/` 的 tar 包，覆盖了 Debian 13 的 `/lib -> usr/lib` 符号链接。
- **修复**：一切固件和库文件始终放入 `usr/lib/`，打包叠加层前检查不含顶层 `bin/`、`lib/`、`sbin/`。

## 8. 多次重启后自动回落 A 槽 / 卡 Logo 循环

- **现象**：在 B 槽运行正常，但重启数次后突然卡 Logo 或自动跳回 A 槽 Recovery，Fastboot 显示 `slot-unbootable:b:yes`、`slot-successful:b:no`。
- **根因**：Linux 侧默认未向高通 GPT 写入“当前槽位启动成功”（`successful=1`），ABL 每次启动都会扣减 `slot-retry-count:b`（初始 7），耗尽或异常掉电后回退 A 槽。
- **修复**：安装并启用 Debian 自带的 `qbootctl`（`sudo apt install qbootctl && sudo systemctl enable --now qbootctl.service`），确认 `boot_b` 被标记为 `successful=1`。若已被切回 A 槽，在 Fastboot 中执行 `fastboot set_active b`（必要时重刷 `boot_b` / `recovery_b`）后再启动并执行 `qbootctl -m`。

## 9. 短按电源键直接关机

- **根因**：Debian 默认 `systemd-logind` 配置为 `HandlePowerKey=poweroff`。
- **修复**：部署 `rootfs/etc/systemd/logind.conf.d/m2391-powerkey.conf`（`HandlePowerKey=ignore` + `HandlePowerKeyLongPress=poweroff`），执行 `sudo systemctl reload systemd-logind`，将短按交由 Phosh 桌面管理熄屏/亮屏，长按才真正关机。

## 10. 摄像头移植：M2391 与 M2381 的 PM8008 总线与电压差异

- **根因 1（I2C 总线不同）**：M2381 将 `pm8008i`/`pm8008j` 与闪光灯接在 `i2c_hub_2`/`i2c_hub_3`，而 **M2391 官方 `dtbo-entry.9` 实际接在 `i2c15` (`0x89c000`) 与 `i2c_hub_8` (`0x9a0000`)**；挂错总线会报 `failed to read step rate: -6` 和 `sy7808: -ENXIO`。
- **根因 2（LDO 电压映射不同）**：`pm8008i_l3` 在 M2391 上为 **`2.2V`（GN5 `VANA`）**，`pm8008i_l4` 为 **`2.8V`（GD2 `VANA`）**，`pm8008i_l6` 为 **`1.8V`（GD2 `VIO`）**，`pm8008i_l7` 为 **`2.8V`**，`pm8008j_l1` 为 **`1.056V`**。切勿直接沿用 M2381 映射！
- **根因 3（`v4l2-async` 阻塞）**：必须从 `&camss/ports` 移除未启用的 `m2381` 端口（`port@1`/`port@2`）及对应 `remote-endpoint`，否则 `qcom-camss` 会一直等待从而不注册 `/dev/v4l-subdev*`。
- **抓图格式**：`qcom-camss` RDI 输出打包 RAW10：`pRAA`（GD2 `3264×2448`）与 `pGAA`（GN5 `4080×3060`）。
