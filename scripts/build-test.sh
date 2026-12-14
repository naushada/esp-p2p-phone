#!/bin/sh
# Build and run all host tests in a container. Podman first, Docker as fallback.
set -eu
cd "$(dirname "$0")/.."
if command -v podman >/dev/null 2>&1; then CE=podman
elif command -v docker >/dev/null 2>&1; then CE=docker
else echo "need podman or docker" >&2; exit 1; fi
exec "$CE" build -f Dockerfile -t esp-p2p-phone:test .
