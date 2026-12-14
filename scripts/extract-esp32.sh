#!/usr/bin/env bash
# Copy the flashable files out of the ESP32 image built by scripts/build-esp32.sh into
# dist/esp32/ (same relative layout as the IDF build directory, so flash_args works as is).
set -euo pipefail
cd "$(dirname "$0")/.."
if command -v podman >/dev/null 2>&1; then ENGINE=podman; else ENGINE=docker; fi
IMAGE=localhost/esp-p2p-phone:esp32
OUT=dist/esp32
rm -rf "$OUT"; mkdir -p "$OUT/bootloader" "$OUT/partition_table"
CID=$($ENGINE create "$IMAGE")
trap '$ENGINE rm -f "$CID" >/dev/null' EXIT
B=/src/ports/esp32/build
for f in esp_p2p_phone.bin esp_p2p_phone.elf rofs.bin flash_args flasher_args.json \
         bootloader/bootloader.bin partition_table/partition-table.bin; do
  $ENGINE cp "$CID:$B/$f" "$OUT/$f"
done
echo "Flashable files are in $OUT:"; ls -l "$OUT" "$OUT/bootloader" "$OUT/partition_table"
