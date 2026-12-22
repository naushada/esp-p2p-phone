#!/usr/bin/env bash
# File: hardware/build-hw-dual.sh
# Created: 2026-12-22
# Description: Rebuilds the dual (ESP32-S3 or classic ESP32) carrier inside containers
#   (podman): KiCad places and exports a Specctra .dsn, Freerouting routes it, KiCad
#   imports the result, pours, checks and writes Gerbers. Nothing is installed on the
#   host. Output: hardware/out-dual/.
set -euo pipefail
cd "$(dirname "$0")"
KICAD="${KICAD_IMAGE:-docker.io/kicad/kicad:8.0}"
JAVA="${JAVA_IMAGE:-docker.io/library/eclipse-temurin:25-jre}"
FR_VER=2.6.0
FR=".cache/freerouting-$FR_VER.jar"
mkdir -p out-dual .cache
[ -f "$FR" ] || curl -fL -o "$FR" "https://github.com/freerouting/freerouting/releases/download/v$FR_VER/freerouting-$FR_VER.jar"
rm -f out-dual/gerbers/* out-dual/*.kicad_pcb out-dual/*.kicad_prl out-dual/*.dsn out-dual/*.ses
podman run --rm --userns=keep-id -v "$PWD:/work:Z" -w /work/carrier-dual "$KICAD" bash -euo pipefail /work/carrier-dual/stage1.sh
podman run --rm --userns=keep-id -v "$PWD:/work:Z" -w /work "$JAVA" java -jar "/work/$FR" \
  -de /work/out-dual/carrier-dual.dsn -do /work/out-dual/carrier-dual.ses -mp "${FR_PASSES:-40}" --gui.enabled=false
podman run --rm --userns=keep-id -v "$PWD:/work:Z" -w /work/carrier-dual "$KICAD" bash -euo pipefail /work/carrier-dual/stage3.sh
( cd out-dual/gerbers && rm -f ../carrier-dual-gerbers.zip && zip -q ../carrier-dual-gerbers.zip ./* )
python3 carrier-dual/gen_bom.py out-dual
echo "built: $(ls out-dual | tr '\n' ' ')"
