#!/usr/bin/env bash
# Read-only helper script to extract required proprietary firmware blobs
# from YOUR OWN official Meizu 20 Pro (m2391) ROM images.
#
# Dependencies: erofs-utils (dump.erofs / fsck.erofs), mtools or debugfs (if needed)
# Usage:
#   ./scripts/extract-firmware.sh /path/to/vendor.img /path/to/output_dir

set -euo pipefail

if [[ $# -lt 2 ]]; then
    echo "Usage: $0 <path-to-vendor.img> <output-dir>"
    exit 1
fi

VENDOR_IMG="$1"
OUT_DIR="$2"

if [[ ! -f "$VENDOR_IMG" ]]; then
    echo "Error: vendor image not found: $VENDOR_IMG"
    exit 1
fi

if ! command -v dump.erofs >/dev/null 2>&1; then
    echo "Error: dump.erofs not found. Install erofs-utils first."
    exit 1
fi

mkdir -p "$OUT_DIR/qcom/sm8550"

echo "[1/2] Extracting device-signed Adreno 740 zap shader (a740_zap.mbn)..."
dump.erofs --cat --path=/firmware/a740_zap.mbn "$VENDOR_IMG" > "$OUT_DIR/qcom/sm8550/a740_zap.mbn"

echo "[2/2] Extracting Adreno 740 SQE & GMU firmware (optional; also in linux-firmware)..."
dump.erofs --cat --path=/firmware/a740_sqe.fw "$VENDOR_IMG" > "$OUT_DIR/qcom/a740_sqe.fw"
dump.erofs --cat --path=/firmware/gmu_gen70200.bin "$VENDOR_IMG" > "$OUT_DIR/qcom/gmu_gen70200.bin"

echo "Done! Extracted firmware files:"
ls -lh "$OUT_DIR/qcom/sm8550/a740_zap.mbn" "$OUT_DIR/qcom/a740_sqe.fw" "$OUT_DIR/qcom/gmu_gen70200.bin"
echo
echo "Notes:"
echo "  - Copy $OUT_DIR/qcom/* into /usr/lib/firmware/qcom/ on your Debian 13 rootfs."
echo "  - Wi-Fi 7 (WCN7850 hw2.0) firmware (amss.bin, board-2.bin, m3.bin) goes into"
echo "    /usr/lib/firmware/ath12k/WCN7850/hw2.0/."
echo "  - Bluetooth (WCN7850) firmware (hmtbtfw20.tlv, hmtnv20.*) can be extracted from"
echo "    your official bluetooth.img and placed into /usr/lib/firmware/qca/."
