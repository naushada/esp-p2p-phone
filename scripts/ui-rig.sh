#!/usr/bin/env bash
# ---------------------------------------------------------------------------
# File:        scripts/ui-rig.sh
# Created:     2026-12-14
# Description: Try the phone UI on the Mac with no board: starts two emulated units in containers (a
#              peer that auto-answers, and one whose UI you drive) and opens scripts/phone_ui.py on
#              the second. Press c to call the peer, e to hang up, q to quit (everything is cleaned up).
#              Needs only Python 3 on the Mac (the terminal screen uses the built-in curses).
#   scripts/ui-rig.sh            interactive terminal screen
#   scripts/ui-rig.sh --plain    the same as text lines on stdin/stdout
# ---------------------------------------------------------------------------
set -u
cd "$(dirname "$0")/.."
if command -v podman >/dev/null 2>&1; then ENGINE=podman; else ENGINE=docker; fi
IMG=esp-p2p-phone:rig
NET=p2p-ui-rig
cleanup() { $ENGINE rm -f ui-peer ui-me >/dev/null 2>&1; $ENGINE network rm $NET >/dev/null 2>&1; }
trap cleanup EXIT
cleanup

$ENGINE build -f Dockerfile.rig -t $IMG . >/dev/null || { echo "image build failed"; exit 1; }
$ENGINE network create $NET >/dev/null || { echo "network failed"; exit 1; }
echo "starting the peer unit ..."
$ENGINE run -d --name ui-peer --network $NET --cap-add NET_ADMIN $IMG --mac 02:00:00:00:00:0a --auto-answer >/dev/null \
  || { echo "could not start the peer"; exit 1; }
for ((i = 0; i < 60; i++)); do
  $ENGINE logs ui-peer 2>&1 | grep -q "SIP ready" && break
  sleep 1
done
echo "starting your unit (it joins the peer's network; this takes up to 20 s) ..."
python3 scripts/phone_ui.py --cmd "$ENGINE run -i --name ui-me --network $NET --cap-add NET_ADMIN $IMG --mac 02:00:00:00:00:0b --serial-ui" "$@"
