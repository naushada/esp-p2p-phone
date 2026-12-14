#!/usr/bin/env bash
# ---------------------------------------------------------------------------
# File:        scripts/rig-test.sh
# Created:     2026-12-14
# Description: Phase 5 exit check. Builds the rig image, starts two phone-node
#              containers on one bridge network (the emulated "air"), and
#              passes when exactly one becomes leader, the other a follower,
#              and the follower holds an address inside the leader's subnet.
# ---------------------------------------------------------------------------
set -u
cd "$(dirname "$0")/.."
if command -v podman >/dev/null 2>&1; then ENGINE=podman; else ENGINE=docker; fi
IMG=esp-p2p-phone:rig
NET=p2p-phone-air
TIMEOUT=${RIG_TIMEOUT:-60}

cleanup() { $ENGINE rm -f rig-a rig-b >/dev/null 2>&1; $ENGINE network rm $NET >/dev/null 2>&1; }
trap cleanup EXIT
cleanup

$ENGINE build -f Dockerfile.rig -t $IMG . || { echo "RIG FAIL: image build"; exit 1; }
$ENGINE network create $NET >/dev/null || { echo "RIG FAIL: network"; exit 1; }
for n in a b; do
  mac=$([ $n = a ] && echo 02:00:00:00:00:0a || echo 02:00:00:00:00:0b)
  $ENGINE run -d --name rig-$n --network $NET --cap-add NET_ADMIN $IMG --mac $mac >/dev/null \
    || { echo "RIG FAIL: start $n"; exit 1; }
done

last() { $ENGINE logs rig-$1 2>&1 | grep '^STATUS' | tail -1; }
for ((i = 0; i < TIMEOUT; i++)); do
  la=$(last a); lb=$(last b)
  roles="$la $lb"
  if [[ $roles == *role=leader* && $roles == *role=follower* ]]; then
    fl=$(echo "$la
$lb" | grep 'role=follower')
    ld=$(echo "$la
$lb" | grep 'role=leader')
    fip=$(sed -n 's/.* ip=\([0-9.]*\).*/\1/p' <<<"$fl")
    lip=$(sed -n 's/.* ip=\([0-9.]*\).*/\1/p' <<<"$ld")
    if [[ -n $fip && -n $lip && ${fip%.*} == "${lip%.*}" ]]; then
      echo "leader:   $ld"; echo "follower: $fl"
      echo "RIG PASS"; exit 0
    fi
  fi
  sleep 1
done
echo "RIG FAIL: no stable leader+follower with an address after ${TIMEOUT}s"
echo "--- a"; $ENGINE logs rig-a 2>&1 | tail -15; echo "--- b"; $ENGINE logs rig-b 2>&1 | tail -15
exit 1
