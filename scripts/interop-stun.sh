#!/usr/bin/env bash
# ---------------------------------------------------------------------------
# File:        scripts/interop-stun.sh
# Created:     2026-12-14
# Description: Phase 6 interop check against the stun project's SIP client
#              (sofia-sip + oRTP). One phone-node unit becomes leader on an
#              emulated subnet; a stun-client container joins that subnet and
#              (A) calls the phone, (B) is called by the phone. Passes when both
#              calls set up, carry a 440 Hz tone in both directions and end
#              cleanly. Needs the image stun-sip:interop (see docs/BUILD.md).
# ---------------------------------------------------------------------------
set -u
cd "$(dirname "$0")/.."
if command -v podman >/dev/null 2>&1; then ENGINE=podman; else ENGINE=docker; fi
NET=p2p-interop-net
PHONE=interop-phone
STUN=interop-stun
OUT=$(mktemp -d)

cleanup() { $ENGINE rm -f $PHONE $STUN >/dev/null 2>&1; $ENGINE network rm $NET >/dev/null 2>&1; rm -rf "$OUT"; }
trap cleanup EXIT
cleanup
mkdir -p "$OUT"
fail() { echo "INTEROP FAIL: $1"; echo "--- phone"; $ENGINE logs $PHONE 2>&1 | tail -25; echo "--- stun"; $ENGINE logs $STUN 2>&1 | tail -25; exit 1; }

$ENGINE image exists stun-sip:interop 2>/dev/null || $ENGINE image inspect stun-sip:interop >/dev/null 2>&1 \
  || { echo "INTEROP FAIL: image stun-sip:interop missing; build it: (cd ../stun && $ENGINE build -t stun-sip:interop .)"; exit 1; }
$ENGINE build -f Dockerfile.rig -t esp-p2p-phone:rig . >/dev/null || { echo "INTEROP FAIL: rig image"; exit 1; }
$ENGINE build -f Dockerfile.interop -t esp-p2p-phone:interop . >/dev/null || { echo "INTEROP FAIL: interop image"; exit 1; }
$ENGINE network create $NET >/dev/null || { echo "INTEROP FAIL: network"; exit 1; }

echo "starting the phone (alone, so it becomes leader)"
$ENGINE run -d --name $PHONE --network $NET --cap-add NET_ADMIN esp-p2p-phone:rig \
  --mac 02:00:00:00:00:0a --auto-answer --cmd-fifo /tmp/phone.cmd >/dev/null || fail "start phone"
waitlog() {  # container pattern count seconds
  for ((j = 0; j < $4; j++)); do
    [[ $($ENGINE logs $1 2>&1 | grep -c "$2") -ge $3 ]] && return 0
    sleep 1
  done
  return 1
}
waitlog $PHONE "SIP ready" 1 60 || fail "phone never got an address"
PHONE_IP=$($ENGINE logs $PHONE 2>&1 | sed -n 's/.*SIP ready ip=\([0-9.]*\).*/\1/p' | tail -1)
STUN_IP="${PHONE_IP%.*}.50"
echo "phone is at $PHONE_IP; the stun client will use $STUN_IP"

run_stun() {  # action extra-args...
  local action=$1; shift
  $ENGINE rm -f $STUN >/dev/null 2>&1
  $ENGINE run -d --name $STUN --network $NET --cap-add NET_ADMIN -e PHONE_IP=$PHONE_IP -e STUN_IP=$STUN_IP \
    -v "$PWD/test/interop/stun-sip.lua:/app/sip.lua:ro" esp-p2p-phone:interop \
    sh -c "mkdir -p /rec && ip addr add $STUN_IP/24 dev eth0 && ./build/sip-client -c /app/sip.lua -a $action $*" >/dev/null
}
tone_ok() {  # wav file: dominant frequency 420-460 Hz and at least 1.5 s of audio
  python3 -I - "$1" <<'PY'
import sys, wave, struct
w = wave.open(sys.argv[1]); n = w.getnframes(); r = w.getframerate()
d = struct.unpack("<%dh" % n, w.readframes(n))[n // 2:]
cross = sum(1 for i in range(1, len(d)) if (d[i-1] < 0) != (d[i] < 0))
hz = cross / 2 / (len(d) / r)
print("  stun heard %.0f Hz over %.1f s" % (hz, n / r))
sys.exit(0 if 420 <= hz <= 460 and n / r >= 1.5 else 1)
PY
}
phone_end() {  # which CALL_END (1-based): packets and tone the phone measured
  local line; line=$($ENGINE logs $PHONE 2>&1 | grep '^CALL_END' | sed -n "$1p")
  echo "  phone: $line"
  local rx tone
  rx=$(sed -n 's/.* received=\([0-9]*\).*/\1/p' <<<"$line")
  tone=$(sed -n 's/.* tone_hz=\([0-9]*\).*/\1/p' <<<"$line")
  [[ -n $rx && $rx -ge 100 && -n $tone && $tone -ge 420 && $tone -le 460 ]]
}

echo "A: the stun client calls the phone"
run_stun call -t sip:unit@$PHONE_IP:5060 || fail "start stun (A)"
waitlog $PHONE "CALL established" 1 20 || fail "A: phone never saw the call established"
waitlog $PHONE "CALL_END" 1 20 || fail "A: call did not end"
$ENGINE wait $STUN >/dev/null 2>&1
phone_end 1 || fail "A: phone media check"
$ENGINE cp $STUN:/rec/sip.wav "$OUT/a.wav" 2>/dev/null || fail "A: no recording from the stun client"
tone_ok "$OUT/a.wav" || fail "A: the stun client did not hear the phone's 440 Hz tone"

echo "B: the phone calls the stun client"
run_stun answer || fail "start stun (B)"
# the new container has a new MAC for the same address: drop the phone's stale ARP entry from test A
$ENGINE exec $PHONE ip neigh flush dev eth0 >/dev/null 2>&1
sleep 3
$ENGINE exec $PHONE sh -c "echo 'CALL sip:alice@$STUN_IP:5090' > /tmp/phone.cmd"
waitlog $PHONE "CALL established" 2 20 || fail "B: call not established"
sleep 4
$ENGINE exec $PHONE sh -c "echo HANGUP > /tmp/phone.cmd"
waitlog $PHONE "CALL_END" 2 20 || fail "B: call did not end"
phone_end 2 || fail "B: phone media check"
sleep 2
$ENGINE cp $STUN:/rec/sip.wav "$OUT/b.wav" 2>/dev/null || fail "B: no recording from the stun client"
tone_ok "$OUT/b.wav" || fail "B: the stun client did not hear the phone's 440 Hz tone"

echo "INTEROP PASS"
exit 0
