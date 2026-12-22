#!/usr/bin/env bash
# File: hardware/build-hw.sh
# Created: 2026-12-16
# Description: Rebuilds the carrier board (schematic, PCB, Gerbers) inside the KiCad
#   container (podman). Nothing is installed on the host. Output: hardware/out/.
set -euo pipefail
cd "$(dirname "$0")"
IMG="${KICAD_IMAGE:-docker.io/kicad/kicad:8.0}"
mkdir -p out
rm -f out/gerbers/* out/*.kicad_pcb out/*.kicad_prl
podman run --rm --userns=keep-id -v "$PWD:/work:Z" -w /work/carrier "$IMG" bash -euo pipefail /work/carrier/in-container.sh
( cd out/gerbers && rm -f ../carrier-gerbers.zip && zip -q ../carrier-gerbers.zip ./* )
echo "built: $(ls out | tr '\n' ' ')"
