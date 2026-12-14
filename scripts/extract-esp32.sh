#!/usr/bin/env bash
# Copy the flashable files out of the ESP32 image built by scripts/build-esp32.sh into
# dist/esp32/ (same relative layout as the IDF build directory, so flash_args works as is).
set -euo pipefail
cd "$(dirname "$0")/.."
# usage: scripts/extract-esp32.sh [--secure]   (plain -> dist/esp32, secure -> dist/esp32-secure)
SUFFIX=""
case "${1:-}" in "") ;; --secure) SUFFIX="-secure" ;; *) echo "usage: $0 [--secure]"; exit 1 ;; esac
if command -v podman >/dev/null 2>&1; then ENGINE=podman; else ENGINE=docker; fi
IMAGE=localhost/esp-p2p-phone:esp32$SUFFIX
OUT=dist/esp32$SUFFIX
rm -rf "$OUT"; mkdir -p "$OUT/bootloader" "$OUT/partition_table"
CID=$($ENGINE create "$IMAGE")
trap '$ENGINE rm -f "$CID" >/dev/null' EXIT
B=/src/ports/esp32/build
for f in esp_p2p_phone.bin esp_p2p_phone.elf rofs.bin flash_args flasher_args.json \
         bootloader/bootloader.bin partition_table/partition-table.bin; do
  $ENGINE cp "$CID:$B/$f" "$OUT/$f"
done
echo "Flashable files are in $OUT:"; ls -l "$OUT" "$OUT/bootloader" "$OUT/partition_table"
