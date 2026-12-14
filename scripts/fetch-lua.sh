#!/usr/bin/env bash
# Fetch Lua 5.4.7 into the ESP32 lua component (not checked in) for a build outside the Dockerfile.
set -euo pipefail
DEST="$(dirname "$0")/../ports/esp32/components/lua/src"
mkdir -p "$DEST"
curl -fsSL https://www.lua.org/ftp/lua-5.4.7.tar.gz | tar -xz -C /tmp
cp /tmp/lua-5.4.7/src/*.c /tmp/lua-5.4.7/src/*.h "$DEST/"
sed -i.bak 's/^#define LUA_32BITS.*/#define LUA_32BITS 1/' "$DEST/luaconf.h" && rm -f "$DEST/luaconf.h.bak"
