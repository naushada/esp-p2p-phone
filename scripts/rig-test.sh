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
  # unit a is provisioned with a name; unit b keeps the default phone-<mac> name
  name=$([ $n = a ] && echo "--name kitchen" || echo "")
  $ENGINE run -d --name rig-$n --network $NET --cap-add NET_ADMIN $IMG --mac $mac --auto-answer --cmd-fifo /tmp/phone.cmd $name >/dev/null \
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
      LEADER_IP=$lip; FOLLOWER_IP=$fip
      if [[ $la == *role=leader* ]]; then LEADER=a; FOLLOWER=b; else LEADER=b; FOLLOWER=a; fi
      break
    fi
  fi
  sleep 1
done
if [[ -z ${LEADER_IP:-} ]]; then
  echo "RIG FAIL: no stable leader+follower with an address after ${TIMEOUT}s"
  echo "--- a"; $ENGINE logs rig-a 2>&1 | tail -15; echo "--- b"; $ENGINE logs rig-b 2>&1 | tail -15
  exit 1
fi

# Phase 6/7: a call in each direction, each carrying a 440 Hz tone for 3 seconds.
cmd() { $ENGINE exec rig-$1 sh -c "echo '$2' > /tmp/phone.cmd"; }
wait_for() {  # container, pattern, count, seconds
  for ((j = 0; j < $4; j++)); do
    [[ $($ENGINE logs rig-$1 2>&1 | grep -c "$2") -ge $3 ]] && return 0
    sleep 1
  done
  return 1
}
check_end() {  # container, expected number of CALL_END lines so far
  local line; line=$($ENGINE logs rig-$1 2>&1 | grep '^CALL_END' | sed -n "$2p")
  echo "  $1: $line"
  local rx tone
  rx=$(sed -n 's/.* received=\([0-9]*\).*/\1/p' <<<"$line")
  tone=$(sed -n 's/.* tone_hz=\([0-9]*\).*/\1/p' <<<"$line")
  [[ -n $rx && $rx -ge 100 && -n $tone && $tone -ge 420 && $tone -le 460 ]]
}
fail() { echo "RIG FAIL: $1"; echo "--- a"; $ENGINE logs rig-a 2>&1 | tail -20; echo "--- b"; $ENGINE logs rig-b 2>&1 | tail -20; exit 1; }

echo "call 1: follower -> leader"
wait_for $FOLLOWER "SIP ready" 1 10 && wait_for $LEADER "SIP ready" 1 10 || fail "SIP did not start"
cmd $FOLLOWER "CALL sip:unit@$LEADER_IP:5060"
wait_for $FOLLOWER "CALL established" 1 10 || fail "call 1 not established"
sleep 3; cmd $FOLLOWER HANGUP
wait_for $FOLLOWER "CALL_END" 1 10 && wait_for $LEADER "CALL_END" 1 10 || fail "call 1 did not end"
check_end $FOLLOWER 1 && check_end $LEADER 1 || fail "call 1: media check (need >=100 packets and a 420-460 Hz tone)"

echo "call 2: leader -> follower"
cmd $LEADER "CALL sip:unit@$FOLLOWER_IP:5060"
wait_for $LEADER "CALL established" 2 10 || fail "call 2 not established"
sleep 3; cmd $LEADER HANGUP
wait_for $LEADER "CALL_END" 2 10 && wait_for $FOLLOWER "CALL_END" 2 10 || fail "call 2 did not end"
check_end $LEADER 2 && check_end $FOLLOWER 2 || fail "call 2: media check"
# Phase 8: each unit finds the other with mDNS, then calls by .local name and by "CALL -".
echo "mdns: discovery"
LEADER_NAME=phone-00000$LEADER.local; FOLLOWER_NAME=phone-00000$FOLLOWER.local
wait_for $LEADER "MDNS peer + name=$FOLLOWER_NAME ip=$FOLLOWER_IP port=5060 role=follower" 1 15 || fail "leader never found the follower by mDNS"
wait_for $FOLLOWER "MDNS peer + name=$LEADER_NAME ip=$LEADER_IP port=5060 role=leader" 1 15 || fail "follower never found the leader by mDNS"
echo "names: each unit advertises its own user, and callers show up under it"
unit_user() { [ $1 = a ] && echo kitchen || echo phone-00000b; }
wait_for $LEADER "MDNS peer + .* user=$(unit_user $FOLLOWER)\$" 1 15 || fail "the leader did not learn the follower's name ($(unit_user $FOLLOWER))"
wait_for $FOLLOWER "MDNS peer + .* user=$(unit_user $LEADER)\$" 1 15 || fail "the follower did not learn the leader's name ($(unit_user $LEADER))"
wait_for $LEADER "CALL incoming from=sip:$(unit_user $FOLLOWER)@" 1 5 || fail "the leader saw the call from the wrong user (want $(unit_user $FOLLOWER))"
wait_for $FOLLOWER "CALL incoming from=sip:$(unit_user $LEADER)@" 1 5 || fail "the follower saw the call from the wrong user (want $(unit_user $LEADER))"
echo "call 3: leader -> follower by name ($FOLLOWER_NAME)"
cmd $LEADER "CALL sip:unit@$FOLLOWER_NAME:5060"
wait_for $LEADER "CALL established" 3 10 || fail "call 3 (by .local name) not established"
sleep 3; cmd $LEADER HANGUP
wait_for $LEADER "CALL_END" 3 10 && wait_for $FOLLOWER "CALL_END" 3 10 || fail "call 3 did not end"
check_end $LEADER 3 && check_end $FOLLOWER 3 || fail "call 3: media check"
echo "call 4: follower -> default peer (CALL -)"
cmd $FOLLOWER "CALL -"
wait_for $FOLLOWER "CALL established" 4 10 || fail "call 4 (CALL -) not established"
sleep 3; cmd $FOLLOWER HANGUP
wait_for $FOLLOWER "CALL_END" 4 10 && wait_for $LEADER "CALL_END" 4 10 || fail "call 4 did not end"
check_end $FOLLOWER 4 && check_end $LEADER 4 || fail "call 4: media check"
for n in $LEADER $FOLLOWER; do  # the UI protocol must have carried the call events
  for ev in "UI HELLO 1" "UI CONNECTED" "UI ENDED"; do
    $ENGINE logs rig-$n 2>&1 | grep -q "^$ev" || fail "rig-$n never emitted '$ev'"
  done
done
echo "RIG PASS"
exit 0
