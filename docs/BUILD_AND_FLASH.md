# 编译与 B 槽安全刷写指南 / Build & Safe Slot-B Flashing Guide

> ⚠️ **安全原则 / Safety First**
> - **绝不触碰 A 槽**（`boot_a`、`recovery_a`）或受保护分区（`xbl`、`abl`、`tz`、`modem`、`dtbo`、`super`、`persist`、`misc`）。
> - 只操作 **B 槽**（`boot_b`、`recovery_b`）以及存放 Debian 根文件系统的 `userdata`。
> - 每次 `dd` 写入原始分区前务必核对 `/sys/class/block/<dev>/uevent` 中的 `PARTNAME`，写完后读回校验 SHA-256。
> - **不要**在 Linux 下直接 `mount` 修改 4K 扇区 UFS FAT32 ESP 分区；始终在主机端使用 **`mtools`**（`mdel` / `mcopy`）编辑 ESP 镜像后整块刷入。

## 1. 获取上游源码 / Clone Upstream Repositories

```bash
git clone https://github.com/RiverKawa271828/linux-mobile-ports.git
cd linux-mobile-ports
git checkout 5d8c9f2b9
cd ..

git clone https://github.com/RiverKawa271828/Mu-Silicium.git
cd Mu-Silicium
git checkout c0a72b6
cd ..
```

## 2. 应用本仓库补丁与源码 / Apply Patches & Sources

```bash
# Kernel
cp kernel/drivers/gpu/drm/panel/panel-samsung-meizu20pro.c linux-mobile-ports/drivers/gpu/drm/panel/
cp kernel/arch/arm64/boot/dts/qcom/sm8550-meizu-20-pro.dts linux-mobile-ports/arch/arm64/boot/dts/qcom/
git -C linux-mobile-ports apply "$(pwd)/kernel/patches/0001-wire-m2391-dts-and-panel.patch"

# Merge kernel/config/m2391-delta.config into your .config (enable CONFIG_DRM_EFIDRM=y, disable CONFIG_FB_EFI)
# Then build Image + DTB:
cd linux-mobile-ports
make ARCH=arm64 LLVM=1 -j$(nproc) Image qcom/sm8550-meizu-20-pro.dtb
```

```bash
# UEFI (Mu-Silicium)
cp -r uefi/Platforms/Meizu/m2391Pkg Mu-Silicium/Platforms/Meizu/
cp uefi/Resources/Configs/m2391.toml Mu-Silicium/Resources/Configs/
cp linux-mobile-ports/arch/arm64/boot/dts/qcom/sm8550-meizu-20-pro.dtb \
   Mu-Silicium/Platforms/Meizu/m2391Pkg/FdtBlob/sm8550-meizu-20-pro.dtb

cd Mu-Silicium
export EDK_TOOLS_BIN="$(pwd)/Mu_Basecore/BaseTools/Source/C/bin"
rm -f Build/m2391Pkg/RELEASE_CLANGPDB/FV/Ffs/*Fdt*
./.venv/bin/python3 build_uefi.py -d m2391 -r RELEASE
```

## 3. 刷写 B 槽引导 / Flash Slot B

在 Fastboot 模式下（先确认 `fastboot getvar current-slot` 并切到 B 槽）：

```bash
fastboot set_active b
fastboot flash boot_b Mu-m2391.img
fastboot flash recovery_b esp-recovery-m2391.img
fastboot reboot
```

> 提示：若使用 `dd` 在线更新 `boot_b`，请先通过 `grep PARTNAME /sys/class/block/sde43/uevent` 核实目标确实是 `boot_b`，写完后读回比对 SHA-256。

## 4. 部署 Debian 13 与 GPU 加速 Phosh 桌面

1. 将编译好的内核 `Image` 放入 `recovery_b` 的 ESP 分区（用 `mtools` 编辑镜像），将 Debian 13 ARM64 ext4 根文件系统写入 `userdata` 并 `resize2fs` 扩容。
2. 确保**不要**破坏 Debian 13 的 usrmerge 符号链接（`/bin -> usr/bin`、`/lib -> usr/lib`、`/sbin -> usr/sbin`）；所有固件必须放进 `/usr/lib/firmware/` 而不是顶层 `/lib/firmware/`。
3. 按 [FIRMWARE_EXTRACTION.md](FIRMWARE_EXTRACTION.md) 放入必要固件（GPU、Wi-Fi 7、蓝牙）。
4. 安装桌面包：
   ```bash
   sudo apt install phosh phoc squeekboard gnome-console gnome-session-bin \
     gnome-settings-daemon libglib2.0-bin librsvg2-common adwaita-icon-theme-legacy \
     gnome-themes-extra seatd mesa-vulkan-drivers libgl1-mesa-dri fonts-noto-cjk-extra
   ```
5. 将本仓库 `rootfs/etc/phosh/phoc.ini` 与 `rootfs/etc/systemd/system/m2391-phosh.service` 部署到对应路径，确认普通用户加入 `video,input,render,docker,netdev,plugdev` 组，然后：
   ```bash
   sudo systemctl daemon-reload
   sudo systemctl enable --now m2391-phosh.service
   ```

6. 部署电源键行为（防止短按电源键直接关机）：将 `rootfs/etc/systemd/system/...` 与 `rootfs/etc/systemd/logind.conf.d/m2391-powerkey.conf` 放到 `/etc/systemd/logind.conf.d/`，并执行 `sudo systemctl reload systemd-logind`。
7. **标记 B 槽启动成功（强烈建议！）**：避免高通 A/B 重试计数耗尽后自动回落到 A 槽：
   ```bash
   sudo apt install qbootctl
   sudo systemctl enable --now qbootctl.service
   # 确认输出：SLOT _b: Marked boot successful
   ```

## 5. 退回原系统 / Rollback to Slot A

```bash
fastboot set_active a
fastboot reboot
```
*(注意：若 `userdata` 已格式化为 Debian ext4，返回 Android 前需重新格式化 `userdata`。)*
