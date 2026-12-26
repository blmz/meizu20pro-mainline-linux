# Cellular & GNSS Userspace Tools (Phase 19)

Sanitized, carrier-agnostic userspace helpers for bringing up **4G/5G cellular data**, **single-active-slot SIM switching**, **SMS readiness**, and **on-demand QMI LOC GNSS** on Meizu 20 Pro (`m2391`, SM8550 / mainline Linux `7.4.0+`).

> **Note**: Always back up your own EFS partitions (`modemst1`, `modemst2`, `fsg`, `fsc`, `persist`) read-only before starting the modem subsystem, and never write to them. No proprietary modem firmware is included in this repository — extract `modem.mbn`, `modem_dtb.mbn`, `ipa_fws.mbn`, and `modem_pr/` from your own official `modem` partition.

## Files

- `m2391-cell-keeper` / `m2391-cell-keeper.service` — Delayed `remoteproc` `modem` start (avoids the 14 s IPA init handshake crash window), single-active-slot guard, dynamic USIM AID provisioning (works across carriers without hardcoding AID), DMS `low-power -> online` self-healing, automatic GNSS `engine lock: all -> none` unlock, and `ModemManager` rescan recovery on `qcom-soc` slot mismatch.
- `m2391-cell-switch` — Helper to switch active physical SIM slot (`1` or `2`).
- `m2391-gnssd` / `m2391-gnssd.service` — On-demand `QMI_LOC` (`service 16`) AFW-gated GNSS daemon (lease file `/run/m2391-gnss.lease`, output `/run/m2391-gnss.json` mode `0600`).
- `rmtfs-unlimited-retry.conf` — Drop-in for `/etc/systemd/system/rmtfs.service.d/10-unlimited-retry.conf` (`StartLimitIntervalSec=0`).

## NetworkManager Profile Example

```bash
nmcli con add type gsm ifname qrtr0 con-name mobile-data apn <YOUR_APN> \
  connection.autoconnect yes ipv4.route-metric 700 ipv6.method disabled
```

Setting `ipv4.route-metric 700` keeps Wi-Fi (`metric 600`) preferred while allowing automatic failover to cellular data.

## Current Limitations

- **XTRA3 assisted-orbit injection**: Raw `0x34` TLV framing currently returns `MalformedMsg` (`(1, 1)`); prefer a small C helper calling `libqmi-glib`'s `qmi_client_loc_inject_predicted_orbits_data()` for fast outdoor 3D fix.
- **VoLTE / IMS voice audio**: SM8550 uses AudioReach (`GPR`/`Q6APM`/`Q6PRM`) instead of legacy `q6voice`; native call audio is not yet supported.
- **Ultrasonic fingerprint (`QBT`)**: Relies on proprietary `qbt_handler.ko`, `smcinvoke_dlkm.ko`, and signed TrustZone TA; not yet supported on mainline Linux.
