#!/usr/bin/env bash
# File: hardware/build-hw-s3.sh
# Created: 2026-12-21
# Description: Rebuilds the ESP32-S3 carrier (schematic, PCB, Gerbers) inside the KiCad
#   container (podman). Nothing is installed on the host. Output: hardware/out-s3/.
set -euo pipefail
cd "$(dirname "$0")"
IMG="${KICAD_IMAGE:-docker.io/kicad/kicad:8.0}"
mkdir -p out-s3
rm -f out-s3/gerbers/* out-s3/*.kicad_pcb out-s3/*.kicad_prl
podman run --rm --userns=keep-id -v "$PWD:/work:Z" -w /work/carrier-s3 "$IMG" bash -euo pipefail /work/carrier-s3/in-container.sh
( cd out-s3/gerbers && rm -f ../carrier-s3-gerbers.zip && zip -q ../carrier-s3-gerbers.zip ./* )
echo "built: $(ls out-s3 | tr '\n' ' ')"
