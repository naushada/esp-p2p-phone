#!/usr/bin/env bash
# Compile the ESP32 firmware in the ESP-IDF container (Podman first, Docker as fallback).
set -euo pipefail
cd "$(dirname "$0")/.."
if command -v podman >/dev/null 2>&1; then ENGINE=podman; else ENGINE=docker; fi
$ENGINE build -f Dockerfile.idf -t esp-p2p-phone:esp32 .
