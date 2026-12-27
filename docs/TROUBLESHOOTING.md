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
- **根因**：原 DTS 写了 `touchscreen-size-x = <1080>; touchscreen-size-y = <2400>;`，而 M2391 `dtbo-entry.9` `fragment@86`（`goodix,brl-d`）与 `goodix_cfg_group.bin` 均为 **`1440×3200`**（`0x5a0 × 0xc80`）；且供电轨误沿用了 `vreg_l14b_3p2`（M2391 实际为 **`vreg_l9b_2p9`** 2.96V）。
- **修复**：改为 `touchscreen-size-x = <1440>; touchscreen-size-y = <3200>;` 与 `avdd-supply = <&vreg_l9b_2p9>;`。（**中断触发方式最终确认必须使用 `IRQ_TYPE_EDGE_FALLING`**，见第 11 条。）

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

## 11. Goodix GT9916R 停顿后滑不动/变点击 & 2.3 秒总线超时卡顿（Phase 11–12）

- **现象**：
  1. 连续滑动正常，但停顿 >1 秒后再滑时约 50%–70% 变成单帧点击（`frames=1`，`6–9 ms`）或大跳点。
  2. 偶发整屏卡住约 `2.3 s`（`dmesg` 报 `geni_i2c a90000.i2c: geni_i2c_gpi_xfer:I2C timeout` 与 `gpi a00000.dma-controller: cmd: CH STOP completion timeout:0`）。
- **根因**（反编译原厂 `goodix_ts.ko` 并结合 `i2c-qcom-geni.c` 实测确认）：
  1. 原厂 `goodix_ts.ko` 的 `goodix_ts_stage2_init` 实际调用 `devm_request_threaded_irq(..., irq_flags | IRQF_ONESHOT)`，其中 `goodix,irq-flags = <0x02>` 即 **`IRQF_TRIGGER_FALLING`**（下降沿触发）；而 DTS 使用 `IRQ_TYPE_LEVEL_LOW` 导致唤醒首滑出现 `frames=1` 早抬起。
  2. M2391 `dtbo-entry.9` `fragment@86` 的触控模拟供电轨为 **`vreg_l9b_2p9`**（2.96V），而非 `vreg_l14b_3p2`。
  3. `a90000.i2c` 默认 `runtime autosuspend`（250 ms），需通过 `90-m2391-touch-pm.rules` 常开（`power/control=on`）。
  4. `a90000.i2c` 硬件熔丝置位 `FIFO_IF_DISABLE=1`（强制走 GPI DMA），且 `gcc_qupv3_wrap1_s4_clk = 19.2 MHz`；在此输入时钟下设置 `clock-frequency = <1000000>` 时，`i2c-qcom-geni.c` 分频表（`div=1, t_high=2, t_cycle=18`）实际输出 **1.067 MHz / `t_high=104 ns`**（超出 FM+ 规范上限），偶发触发 2.3 s GPI DMA 超时。
- **修复**：
  - DTS `&i2c4`：`clock-frequency = <400000>;`、`avdd-supply = <&vreg_l9b_2p9>;`、`interrupts = <25 IRQ_TYPE_EDGE_FALLING>;`。
  - 系统规则：部署 `rootfs/etc/udev/rules.d/90-m2391-touch-pm.rules`。
- **实测结果**：`EDGE_FALLING` 诊断阶段 79 笔触控（含 26 笔停顿 1–30 s 后首滑）`frames=1` 与 `ZERO_STA` 均为 **0**；刷入 Phase 12（`400 kHz` + `EDGE_FALLING`）后连续运行 >1 小时、7,583 次触控中断，**0 次总线超时、0 次校验错误**。
- **注（采样率）**：`ic_info` 显示 IC 支持 `60 / 120 / 180 / 240 Hz`（`0x9d` 命令）及游戏模式约 `400 Hz`（`0xC0` 命令）；当前默认运行在 **120 Hz**（匹配 OLED 刷新率），主线驱动暂未暴露动态调档接口。

## 12. Plasma Mobile 默认自动休眠导致 Wi-Fi 掉线

- **现象**：切换 Plasma Mobile 后闲置触发 `PM: suspend entry (deep)`，唤醒时 `qcom-pcie 1c00000.pcie: Timeout waiting for L2 entry! LTSSM: 0x12`，随后 `ath12k_wifi7_pci` 进入 `wmi command 16387 timeout` 循环导致 `wlp1s0` 不可用。
- **修复（临时止血）**：在深度休眠正式适配前执行 `sudo systemctl mask sleep.target suspend.target hibernate.target hybrid-sleep.target`；重启后 `wlp1s0` 恢复正常连接。

## 13. 音频功放总线与 UCM2 坑位（Phase 13–14）

- **坑 1（M2391 与 M2381 总线不同）**：按 M2381 启用 `&i2c10` (`0x888000`) 会报 `geni_i2c 888000.i2c: error -ENXIO: Invalid proto 1`（M2391 上 `0x888000` 是 SPI10 / UWB `sr100`）。核对 `m2391-dtbo9.dts` `fragment@62` 后确认，`cs35l45@30` (RCV) 与 `@31` (SPK) 必须挂在 **`&i2c_hub_2` (`0x988000`, `qupv3_hub_i2c2`)**，同时 `m2391-audio-bind.sh` 须探测 `988000.i2c`。
- **坑 2（UCM2 DMI 长名）**：M2391 的声卡长名为 `Meizu-MEIZU20Pro-m2391-meizu20pro`，需在 `/usr/share/alsa/ucm2/conf.d/sm8550/` 建立 `MEIZU20.conf` 与 `Meizu-MEIZU20Pro-m2391-meizu20pro.conf` 双符号链接，PipeWire 才能自动识别 profile。
- **坑 3（ALSA 控件名 44 字符截断）**：`numid=67` 实际名称为 `'stream0.vol_ctrl0 MultiMedia1 Playback Volu'`（末尾无 `me`）；写全名会导致 `alsaucm` 失败并中断后续 `Mic1` 初始化。
- **坑 4（`AMP Enable Switch` 默认关闭导致放音无声）**：直驱模式下若未在 `HiFi.conf` 打开 `'SPK AMP Enable Switch' 1` 和 `'RCV AMP Enable Switch' 1`，DAPM 中 `AMP/ASP_EN/DACPCM` 均保持 `Off`，播放完全静音（A/B 回采对比：`off` 时 `SNR=1.6×`，`on` 后 **`SNR=7665.7×`** 且无任何保护报错）。
- **音质说明**：当前为直驱模式（绕过原厂 Halo/Protect Lite DSP 调音），功能正常但偏干涩；后续可在 PipeWire 层叠加软件 EQ/动态压限改善。

## 14. 电源管理、`s2idle` 轻休眠与 80% 限充实测（Phase 15）

- **`systemd-backlight` 启动/唤醒报 `EINVAL`**：`ae94000.dsi.0` 在唤醒瞬间拒绝 `systemd-backlight` 写回亮度。因面板初始化自带安全默认亮度且 Plasma 接管调节，执行 `systemctl mask systemd-backlight@backlight:ae94000.dsi.0.service` 后系统失败项清零。
- **默认睡眠模式为 `deep` 导致断网**：通过 `/etc/tmpfiles.d/m2391-mem-sleep.conf` 将 `/sys/power/mem_sleep` 固定为 `s2idle`。
- **长睡 >3 分钟崩桌面**：`s2idle` 期间 `CLOCK_MONOTONIC` 照常计时，会导致 `systemd-udevd` / `systemd-logind` 的 3 分钟看门狗在醒来瞬间触发 SIGABRT。需部署 drop-in（`WatchdogSec=0`，其余内部服务放宽 `30min`）并重启生效。
- **WoWLAN 开启后 ~2 秒自动秒醒**：开启 `iw phy phy0 wowlan enable magic-packet` 后，实测 `irq 191`（`msmgpio 96`, `0000:00:00.0:wakeup`）会在入睡 ~2 秒后误唤醒整机。在 `m2391-wowlan.service` 中保持 EP WoWLAN 开启、同时将上游 `0000:00:00.0/power/wakeup` 设为 `disabled` 后，实测稳睡 `130 s` 零误唤醒且电源键 `0.496 s` 唤醒、Wi-Fi 全程稳连。
- **`qcom-battmgr` 80% 限充静默失效**：向 `charge_control_end_threshold` 写 `80` 返回 `0` 但回读恒为 `0`。源码 `qcom_battmgr.c` 显示驱动在 `BATTMGR_CHG_CTRL_LIMIT_EN (0x48)` 失败时仍返回 `0`（不更新缓存），即 M2391 当前 ADSP 固件不接受该通用限充指令。
- **当前策略**：保持 `sleep/suspend/hibernate/hybrid-sleep.target` 屏蔽（普通息屏**不抑制后台调度**，所有服务与 SSH 正常运行；只有进入 `s2idle` 才会冻结进程）。

## 15. Phase 16：`rtc1`、视频硬解 `iris` 与线性马达 `aw8697_rtp`

- **`rtc-pm8xxx` 报 `-34 (-ERANGE)`**：M2391 上 `pmk8550_sdam_2`（`spmi_sdam0`）实际仅 **128 字节**，原 `rtc-offset@bc`（`0xbc+4 = 192`）越界。改用 `allow-set-time;` 后 `rtc1` 及 `wakealarm` 正常注册；原始计数器写入被安全固件拦截，壁钟依赖 `timesyncd`。
- **`iris` 视频固件名**：需将本机 `vendor/firmware/vpu30_4v.mbn` 放至 `/usr/lib/firmware/qcom/vpu/vpu30_4v.mbn`（不要提交专有固件至开源仓）。
- **`aw8697` 手感像转子马达 / “咔咔”打底声**：内核默认 `CONT` 模式无升压、无短波形，起停拖尾明显；改用 `8.41V` 升压（原厂 `8.5V`，芯片上限 `10.5V`）+ 24 kHz 1 周期 RTP 短波形 + 主动反相刹车，并将增益收在 `0x4C..0x6C`（避免满幅顶到机械限位发出“咔咔”声）。寄存器经原厂 `haptic_hv.ko` 反汇编确认：`0x06 RTP_DATA`、`0x34 BSTCFG`、`0x39 DATDBG`、`0x3a BST_VOL`。

## 16. Phase 17：传感器中枢（SSC）、`libssc` 忙等与磁力计校准

- **`QMI_SERVICE_SSC (400)` 不上线**：对照魅族 20（`m2381`）`pmaports` 补丁方案，向 `hexagonrpcd 0.5.0` 补齐：
  1. `rpcd_builder.c` 映射 `sns_reg_version` 与可写 `temp.json` 兄弟节点；
  2. `apps_std.c` 支持路径归一化（`..`）、真实可读写 `temp.json`（`fd=250`）与 `apps_std_fwrite`（`method 5`），`listener.c` 扩容 `inbufs[8192]` 并放行 `method 33`（`rename`）；
  3. 移植最小白名单 `sns_registry` 接口（`interp4`，仅放行 `persist.vendor.sensors.enable.property{,1}` 并返回空值）。
  4. 由 udev 规则 `72-m2391-fastrpc-sensorspd.rules` 在 `/dev/fastrpc-adsp` 出现时自动拉起 `m2391-sensorspd.service`（前置只读挂载 `dsp_b` 到 `/mnt/dsp`）。冷启动 1 秒内 `QMI_SERVICE_SSC (400)` 稳定上线。
- **`libssc 0.4.4` 打开光线传感器（ALS）卡死且占满 100% CPU**：`stk_stk3a7x` `ambient_light` 为 `on-change` 模式，环境亮度不变时启用后仅返回 `Message 701` 而无测量值，而 `libssc` 的 `ssc_common_wait_sync_context()` 使用 `g_main_context_iteration(..., FALSE)` 非阻塞忙等。改用异步 `ssc_sensor_*_open()` API 后 6 路传感器 `<0.1 s` 并发打开、空闲自动关闭、CPU 占用清零。
- **指南针偏转 ~180°–200°**：未校准 `mmc56x3x` 存在较大硬铁偏置（`|B|` 达 `85 μT`）。在 `m2391-toolboxd` 中内置 8 字 3D 球面最小二乘拟合校准（保存到 `/etc/m2391-mag-cal.json`，`m2391-sensorsd` 热重载），校准后偏置 `(-2.79, -22.64, +24.57) μT`、拟合地磁场半径 **`52.72 μT`**，实测方位与参考手机一致。

## 17. Phase 18：后置双 `S5KJN1` 副摄、`libcamera` 绕过、`camss` 休眠卡死与前摄偏色修复

- **主线 `s5kjn1.c` 拒绝 `19.2 MHz` MCLK**：原厂 `dtbo9` 配置 `19.2 MHz`，而主线 `drivers/media/i2c/s5kjn1.c` 硬性要求 `24 MHz`（否则返回 `-EINVAL`）。SM8550 `camcc-sm8550.c` 原生支持 `24 MHz`，在 DTS 节点添加 `assigned-clock-rates = <24000000>;` 即可直接驱动两颗 `S5KJN1`（无需修改驱动源码）。
- **启用 `iris` 后 `/dev/video0` 索引偏移**：`video0`/`video1` 被 `qcom-iris-{decoder,encoder}` 占用，`msm_vfe0_video0` 变为 `/dev/video2`；`m2391-camerad` 通过 `/sys/class/video4linux/*/name` 动态解析节点避免硬编码。
- **`libcamera 0.4.0` `IPASoft` 未校准发散/黑屏/闪烁**：在无专属校准文件的 SM8550 传感器上，`uncalibrated.yaml` 的软 AE/AWB/LUT 会把曝光与增益拉满并造成紫绿闪烁，移除 AWB 后 LUT 会在首帧后输出纯黑，且 `StreamRole::Raw` 会静默退回 `ABGR8888`。最终改用直连 V4L2 RAW10 的独立服务 `m2391-camerad`（2×2 Bayer 超像素解码 + 黑电平 16 + 单循环灰度世界 AWB + 线性域限幅 AE + gamma `1/2.2` + `libjpeg`）配合 Qt6 双缓冲 `Image` 预览层彻底解决。
- **快速切镜头触发 `qcom-camss` RPMh 邮箱超时黑屏**：频繁启停相机时，`camss_runtime_resume` 偶发触发 `rpmh_write_batch` 超时（`reclaiming stuck TCS 0/1` / `-110`），严重时拖住 `kwin_wayland`。在 `m2391-camerad` 中改为出流期间固定 `/sys/bus/platform/devices/acb7000.isp/power/control` 为 `on`，停止或空闲（5 s TTL）后恢复 `auto`，彻底消除竞态。
- **前摄 `S5KGD2SP03` 画面类似红外/黑白无肤色**：驱动向 V4L2 声明 `MEDIA_BUS_FMT_SRGGB10_1X10`，但实测 4×4 像素均值证明绿色通道位于对角线，**真实传感器拜耳排列为 `GRBG`**。按 `BAYER_GRBG` 解码（并配置 `rot=90`、`mirror_x=true`）后肤色与环境色彩恢复正常。

## 18. Phase 20：桌面冻结根治、双槽 GPT 修复、视频硬解与自适应横屏旋转

- **`plasmashell` / `kscreenlocker_greet` 占满 100% CPU 与 ~1.6 GB 内存冻结**：
  - **根因**：`qcom-soc` 下 `ModemManager` 在卡槽 1 已联网 5G 时仍可能上报 `primary-sim-slot: "2"`；旧版 `m2391-cell-keeper` 误判槽位不一致并每 ~112 秒重启一次 `ModemManager`（累计 351 次），每次重启均在 `plasmashell` 与 `kscreenlocker_greet` 中触发 QML `NotificationCard.qml:172` 与 `ModemManager::Sim` 空指针异常并持续泄漏内存。
  - **修复**：
    1. 更新 `cellular/m2391-cell-keeper`：`state` 处于健康状态时**绝不**因 `primary-sim-slot` 不一致重启 `ModemManager`；引入指数退避（`90s → 180s → 360s → 600s`）与 `MAX_MM_RESTARTS = 5` 上限，并将 `ensure_mm_5g_preferred()` 改为解析 `mmcli -J` JSON。
    2. 部署 `rootfs/etc/systemd/system/m2391-plasma.service`、`rootfs/usr/local/sbin/m2391-plasma-stop` 与 `rootfs/etc/systemd/user/*.d/`（`MemoryHigh`/`MemoryMax` 保护 + `POWERDEVIL_NO_DDCUTIL=1`），并在 `~/.config/kscreenlockerrc` 关闭自动锁屏（`Autolock=false`、`LockOnResume=false`、`Timeout=0`）。
- **高危警告：严禁在 M2391 上执行 `qbootctl -s` 切槽**：
  - **现象**：运行 `qbootctl -s b` 后，关机冷启动或重启直接进入 Fastboot 并报 `fastboot-reason: avb`，A/B 双槽与 Recovery 均无法启动（UEFI `logfs` 提示 `ValidateSlotGuids: BootableSlot _a does not have valid guids`）。
  - **根因**：M2391 的 LUN 4（`/dev/sde`）共有 **28 对** A/B 分区，而 `qbootctl -s` 仅交换了其中 11 对的 Type GUID，导致另外 17 对仍指向旧槽并破坏 ABL 槽位校验。
  - **规避与修复**：切换活动槽位**统一使用 `fastboot set_active <a|b>`**（由魅族 ABL 完整同步全部 28 对 GUID 及 UFS Boot LUN）；`qbootctl -m`（仅标记 `successful=1`）可安全使用。若不慎触发，需在 EDL 9008 模式下备份并还原被交换的 11 对 Type GUID，启动进另一槽后再用 `fastboot set_active` 切回。
- **`qbootctl.service` 冷启动竞态报错**：
  - **现象**：冷启动时 `qbootctl.service` 报 `Failed to resolve path for boot_b`。
  - **修复**：部署 `rootfs/etc/systemd/system/qbootctl.service.d/10-wait-udev.conf` 等待 `systemd-udev-settle.service` 与 `/dev/disk/by-partlabel/boot_b` 就绪。
- **自适应横屏旋转（`net.hadess.SensorProxy` + KWin）**：
  - Debian 的 `iio-sensor-proxy` 不支持 Qualcomm `libssc`，且 KWin 6.3 与 `plasma-mobile` 的旋转插件均通过 `libQt6Sensors` 调用 `net.hadess.SensorProxy`。
  - 新增纯 C 轻量级守护进程 `sensors/sensorproxy/m2391-sensorproxy.c`（仅 ~7.6 MB 内存 / ~0.3% CPU）：通过 `libssc` 单独打开加速度计（实测与 `m2391-sensorsd` 并发无冲突），内置 EMA 低通滤波、350 ms 防抖、平放死区与默认关闭 180° 倒置竖屏（可通过 `/etc/m2391-sensorproxy.conf` 校准轴向与阈值）。
  - 注意：KWin 默认 `kwinoutputconfig.json` 中 `autoRotation` 为 `"InTabletMode"`，而 M2391 上 `tabletMode` 为 `false`；必须将其改为 **`"Always"`** 才会实际触发横竖屏旋转。
- **视频硬解播放（`Haruna` + `mpv`）**：
  - 安装 `haruna` 后，在 `~/.config/mpv/mpv.conf` 写入 `hwdec=v4l2m2m-copy`、`vo=gpu-next`，在 `~/.config/haruna/haruna.conf` `[Playback]` 写入 `UseHWDecoding=true` 与 `HWDecoding=v4l2m2m-copy`，实测 `qcom-iris` 可正常硬解播放 `2560×1440 @ 60fps` H.264。
