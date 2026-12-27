# 详细硬件支持状态 / Hardware Status

Tested on **Meizu 20 Pro (`m2391`, SM8550 / Kalama)** running `Linux 7.4.0+` + `Debian GNU/Linux 13 (trixie)`.

| Subsystem | Driver / Node | Status | Notes |
|---|---|---|---|
| SoC / CPU | Qualcomm SM8550 (8 cores) | ✅ | All 8 cores online |
| RAM | LPDDR5X | ✅ | ~10 GiB visible |
| Storage | UFS 4.0 (`/dev/sda22`) | ✅ | Expanded ext4 rootfs (~222 GiB usable) |
| Display | `panel-samsung-meizu20pro.c` + `msm_dpu` | ✅ | `1080×2400 @ 120Hz`, CMD-mode DSC 1.1, zero color bands |
| Backlight | `/sys/class/backlight/ae94000.dsi.0/` | ✅ | `6..4095` hardware control managed by Plasma; `systemd-backlight@backlight:ae94000.dsi.0.service` masked to avoid wake-time `EINVAL` (`0` failed units) |
| GPU | Adreno 740 (`3d00000.gpu` + GMU v4.1.9) | ✅ | `/dev/dri/renderD128`, Freedreno GLES2 & Turnip Vulkan ICD; requires device-signed `a740_zap.mbn` |
| Touchscreen | `goodix_berlin_i2c` (`goodix,gt9916` / `brl-d`) | ✅ | `1440×3200`, `IRQ_TYPE_EDGE_FALLING`, `vreg_l9b_2p9` (2.96V), `i2c4` 400 kHz + `90-m2391-touch-pm.rules` (runtime PM `on`); default 120 Hz scan (IC supports 60/120/180/240 Hz + ~400 Hz game boost) |
| Wi-Fi 7 | `ath12k_wifi7_pci` (WCN7850 hw2.0) | ✅ | `&pcie0_port0` requires `reset-gpios`; hold `firmware-atheros` if using newer `WCN7850` blobs; mask `sleep/suspend.target` until deep suspend is fixed |
| Bluetooth | `btqca` / `hci_uart` (WCN7850) | ✅ | BlueZ `5.82`, `Powered: yes` |
| USB Gadget | USB NCM (`usb0`) | ✅ | Direct SSH over USB |
| Buttons | `pmic_pwrkey`, `pmic_resin`, `gpio-keys` | ✅ | Power & volume buttons registered |
| Battery / Charging | `qcom-battmgr-bat` | ✅ | Capacity, voltage, current, charging status (`charge_control_end_threshold` silently rejected by M2391 ADSP firmware; reads back `0`) |
| Thermals | 37 thermal zones | ✅ | ~22–24°C idle with GPU-accelerated Phosh |
| Containers | cgroups v2, namespaces, `dockerd` | ✅ | Docker `26.1.5` verified |
| Audio | `cs35l45` (`@30/@31` on `i2c_hub_2`) + `lpass_vamacro` + `snd_soc_sc8280xp` | ✅ | Dual speaker + dual DMIC verified via PipeWire (`MEIZU20`); direct-drive mode (no DSP EQ tuning yet, requires device-specific `cs35l45-*.{wmfw,bin}` extracted from stock vendor image) |
| Cameras (Main + Front) | `qcom-camss` + `s5kgn5sp` + `s5kgd2sp03` | ✅ | Live preview & JPEG capture via `M2391 相机` (`m2391-camerad`, direct V4L2 RAW10); `S5KGN5SP` (`4080×3060`, C-PHY 3-trio) & `S5KGD2SP03` (`3264×2448`, D-PHY 4-lane, silicon Bayer `GRBG` fix); dual `SY7808` flash LEDs (`white:flash`) |
| Cameras (Aux 2× `JN1`) | `s5kjn1` (out-of-tree `.ko`, `24 MHz` MCLK) | ✅ | `0.5×` ultrawide (`s5kjn1sq03` `@56`, `csiphy2`) & `2×` telephoto (`s5kjn1sq05` `@2d`, `csiphy5`), `4080×3072` RAW10 live switching & capture; `camss` runtime PM held `on` while streaming |
| Camera PMICs | `pm8008i` (`i2c15`) + `pm8008j` (`i2c_hub_8`) | ✅ | M2391-specific I2C buses and LDO voltage map verified against vendor dtbo |
| Video Encode/Decode | `qcom-iris` (`video0`/`video1`, `v4l2m2m-copy`) | ✅ | H.264/HEVC/VP9/AV1 HW decode (`NV12/Q08C/P010/Q10C`) & H.264/HEVC encode; requires device-extracted `qcom/vpu/vpu30_4v.mbn`. Verified with `Haruna` / `mpv` (`hwdec=v4l2m2m-copy`, `vo=gpu-next`) playing `2560×1440 @ 60fps` H.264 |
| Auto-Rotation | `m2391-sensorproxy` (`libssc` + `GDBus`) + KWin | ✅ | Exposes `net.hadess.SensorProxy` using accel-only `libssc` (runs concurrently with `m2391-sensorsd`); EMA + 350 ms debounce + flat deadband + upside-down disabled by default; requires `autoRotation: "Always"` in `kwinoutputconfig.json` |
| Cellular / Modem (4G/5G Data & SMS) | `remoteproc_mpss` (`qcom,autostart-off`) + `ipa` (`ipa-imem`) + `rmtfs` + `tqftpserv` + `ModemManager` + `NetworkManager` | ✅ | Data plane verified on LTE & 5G NR (`qmapmux0.0@rmnet_ipa0`, NM `route-metric=700` Wi-Fi priority, auto-connect on cold boot with delayed `mpss` start & dynamic USIM provisioning); SMS storages (`sm`/`me`) and 6 WMS routes ready; single-active-slot switching supported; VoLTE/IMS audio remains pending (AudioReach) |
| GPS / GNSS | `QMI_LOC` (`service 16`, `m2391-gnssd`) | 🚧 | Factory `engine lock: all` cleared to `none`; AFW-gated (`TLV 0x10="MHAL"`, `TLV 0x11=1`) session active with live SV table (`GLONASS` up to `38–40 dBHz` verified indoors) & position indications; XTRA3 orbit injection wire format & outdoor 3D fix pending |
| Haptics (Linear Motor) | `aw8697_rtp` (`@5a` on `i2c_hub_5`) | ✅ | 170 Hz X-axis LRA with 8.41V boost + 24 kHz 1-cycle RTP crisp waveforms (`tick/click/double/heavy`, tuned below knock limit); stock `aw8697` CONT mode feels soft/buzzy |
| Hardware RTC / Wake Alarm | `rtc-pm8xxx` (`rtc1`) | ✅ | Registered with `wakealarm` (`allow-set-time;` avoids M2391 `spmi_sdam0` 128B `-ERANGE`); raw counter write locked by TZ (`EPERM`), wall clock synced via `timesyncd` |
| Sensors (IMU / Mag / ALS / PS) | `hexagonrpcd 0.5.0` + `libssc 0.4.4` (`m2391-sensorsd`) | ✅ | All 6 core sensors verified live (`ICM4x6xx` accel/gyro, `MMC56x3x` mag/compass, `STK3A7x` ALS/PS); on-demand async reader (0% idle CPU) + figure-8 hard-iron sphere calibration in Hardware Toolbox |
| Power / Suspend (`s2idle`) | `mem_sleep=s2idle` + `WoWLAN` + watchdog drop-ins | ✅ | `s2idle` verified (`130 s`, zero spurious wakes, power-key wake, `0.28 s` suspend / `0.50 s` resume, Wi-Fi stays connected); `RP wakeup` disabled to prevent `gpio96` 2 s auto-wake; auto-suspend targets kept masked by choice (screen-off keeps background tasks running) |
