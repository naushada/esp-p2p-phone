#!/usr/bin/env bash
# ---------------------------------------------------------------------------
# File:        scripts/provision-pair.sh
# Created:     2026-12-14
# Description: Gives the units of ONE pair (or group) their own Wi-Fi key. Both units must get the
#              same key: the leader's AP and the follower's station share it. The key is generated
#              here (40 random characters), kept in dist/provision/<name>/psk.txt (git-ignored, mode
#              600) and sent to each unit over its serial port; the unit stores it in NVS, which is
#              encrypted in the secure firmware flavor, and restarts.
#
#   scripts/provision-pair.sh <name> <port> [<port> ...]   generate (or reuse) the key, send it
#   scripts/provision-pair.sh <name>                       only generate the key file
#
# Run it again with the same <name> and another port to add a unit to an existing pair.
# ---------------------------------------------------------------------------
set -euo pipefail
cd "$(dirname "$0")/.."
NAME=${1:?usage: scripts/provision-pair.sh <name> [<port> ...]   (name: letters, digits, - and _)}
shift
[[ $NAME =~ ^[A-Za-z0-9_-]+$ ]] || { echo "name: letters, digits, - and _ only"; exit 1; }

OUT=dist/provision/$NAME
umask 077
mkdir -p "$OUT"
if [[ -s $OUT/psk.txt ]]; then
  echo "reusing the key in $OUT/psk.txt (the same pair)"
else
  # 40 random characters from a safe alphabet (WPA2 allows 8-63)
  python3 -I -c 'import secrets,string; a=string.ascii_letters+string.digits; print("".join(secrets.choice(a) for _ in range(40)))' > "$OUT/psk.txt"
  chmod 600 "$OUT/psk.txt"
  echo "generated a new key: $OUT/psk.txt (keep it secret)"
fi

for PORT in "$@"; do
  echo "--- $PORT"
  python3 scripts/provision_psk.py "$PORT" "$OUT/psk.txt"
done
[[ $# -gt 0 ]] || echo "no port given: nothing sent. Plug the unit in and run: scripts/provision-pair.sh $NAME /dev/cu.usbserial-XXXX"
