#!/usr/bin/env bash
# ---------------------------------------------------------------------------
# Compile the ESP32 firmware in the ESP-IDF container (Podman first, Docker as fallback).
#   scripts/build-esp32.sh             plain flavor   -> image esp-p2p-phone:esp32
#   scripts/build-esp32.sh --carrier   GPIO map of the carrier board rev C -> tag ends -carrier
#   scripts/build-esp32.sh --secure    secure flavor (flash encryption, development mode)
#                                                    -> image esp-p2p-phone:esp32-secure
# Build id: <VERSION>-<flavor>.<commit count>+<short commit>[.dirty], e.g. 0.1.0-secure.151+8aa6bbc
# The same commit gives the same build number in both flavors, so the two can be compared.
# ---------------------------------------------------------------------------
set -euo pipefail
cd "$(dirname "$0")/.."
if command -v podman >/dev/null 2>&1; then ENGINE=podman; else ENGINE=docker; fi
FLAVOR=plain; BOARD=breadboard
for arg in "$@"; do
  case "$arg" in
    --secure) FLAVOR=secure ;;
    --carrier) BOARD=carrier ;;
    *) echo "usage: scripts/build-esp32.sh [--secure] [--carrier]"; exit 1 ;;
  esac
done
TAG=esp32
[[ $FLAVOR == secure ]] && TAG=$TAG-secure
[[ $BOARD == carrier ]] && TAG=$TAG-carrier
VER=$(tr -d '[:space:]' < VERSION)
N=$(git rev-list --count HEAD 2>/dev/null || echo 0)
SHA=$(git rev-parse --short=7 HEAD 2>/dev/null || echo unknown)
DIRTY=""; [[ -n $(git status --porcelain -- core hal ui config ports Dockerfile.idf VERSION 2>/dev/null) ]] && DIRTY=".dirty"
ID="$VER-$FLAVOR.$N+$SHA$DIRTY"
(( ${#ID} <= 31 )) || { echo "build id '$ID' is longer than the 31 characters ESP-IDF allows"; exit 1; }
echo "building $ID"
$ENGINE build -f Dockerfile.idf -t "esp-p2p-phone:$TAG" \
  --build-arg P2P_FLAVOR="$FLAVOR" --build-arg P2P_BUILD_ID="$ID" \
  --build-arg P2P_BOARD="$BOARD" .
echo "built esp-p2p-phone:$TAG  ($ID)"
