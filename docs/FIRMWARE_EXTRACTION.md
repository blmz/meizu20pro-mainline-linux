# 固件提取说明 / Firmware Extraction Guide

本仓库**不包含任何专有固件**。请从**你自己合法获取的魅族 20 Pro（`m2391`）官方 ROM** 中只读提取所需文件，并放到 Debian 根文件系统的 `/usr/lib/firmware/` 下。

## 1. Adreno 740 GPU 固件（必需）

使用本仓库脚本从你的官方 `vendor.img`（EROFS）只读提取：

```bash
sudo apt install erofs-utils
./scripts/extract-firmware.sh /path/to/vendor.img ./extracted-fw
```

将以下文件复制到手机：

- `qcom/sm8550/a740_zap.mbn` → `/usr/lib/firmware/qcom/sm8550/a740_zap.mbn`（**必须使用本机官方签名版**，通用 `linux-firmware` 版本会因 TZ 验签失败返回 `-22`）
- `qcom/a740_sqe.fw` → `/usr/lib/firmware/qcom/a740_sqe.fw`
- `qcom/gmu_gen70200.bin` → `/usr/lib/firmware/qcom/gmu_gen70200.bin`（GMU v4.1.9，亦可在 `linux-firmware` 中获取）

## 2. Wi-Fi 7（WCN7850 hw2.0）固件

放置于 `/usr/lib/firmware/ath12k/WCN7850/hw2.0/`：
- `amss.bin`
- `board-2.bin`
- `m3.bin`

> **提示**：如使用了较新的 `WCN7850` 固件（例如 2026-03 版），建议执行：
> ```bash
> sudo apt-mark hold firmware-atheros
> ```
> 避免 `apt upgrade` 用旧版本覆盖导致 `qmi failed to load board data file:-2`。

## 3. 蓝牙（WCN7850）固件

从你自己的官方 `bluetooth.img` 提取并放置于 `/usr/lib/firmware/qca/`：
- `hmtbtfw20.tlv`
- `hmtnv20.*`
