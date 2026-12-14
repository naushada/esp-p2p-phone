# esp-p2p-phone

Serverless peer-to-peer SIP phone for Espressif devices. One unit becomes a
hidden Wi-Fi AP (leader); the others join it (followers). See
[docs/PLAN.md](docs/PLAN.md) and [docs/DESIGN.md](docs/DESIGN.md).

## Build and test

Everything runs in a container (Podman first, Docker as fallback); do not run
compilers or CMake on the macOS host.

    ./scripts/build-test.sh

The image build fails if any GoogleTest test fails.

## Conventions

- Every header starts with a block giving its file name, the date it was created and a short description of what it does and what data it holds. New headers must have one.
- All time uses `std::chrono`; no raw integer timestamps.
- Builds and tests run in a container (Podman first, Docker as fallback), never on the host.

## Two-container rig (Phase 5)

`./scripts/rig-test.sh` builds `Dockerfile.rig`, starts two `phone-node` containers on one
bridge network (the emulated Wi-Fi "air" is UDP multicast) and passes when one becomes the
leader, the other a follower, and the follower holds an address in the leader's subnet.
It then places a call in each direction (SIP over real UDP, RTP carrying a 440 Hz tone through
G.711 and the jitter buffer) and checks packets received and the tone frequency on both sides.
`phone-node` takes `--auto-answer` and `--cmd-fifo <path>` (lines `CALL <uri>`, `ANSWER`, `HANGUP`).

### UI on the Mac without an LCD

`scripts/phone_ui.py <port>` shows the phone's screen in the terminal and sends the two buttons and
dial commands over the board's USB serial line (docs/BUILD.md, 5.6b). `scripts/ui-rig.sh` runs the same
screen against two emulated units in containers, so you can try it with no board.

### Unit names

Each unit calls itself by a stable name, used in SIP From and shown on the other phone's screen:
a name stored by `scripts/provision-pair.sh <name> <port>=<unit-name>`, else `sip.user`, else `phone-<mac>`.
Not leader-assigned, so it does not change when the leader does (docs/BUILD.md, 2a).

### Security and hardening

Per-pair Wi-Fi keys (`scripts/provision-pair.sh`, sent over USB into NVS, encrypted in the secure flavor), watchdogs, restart-loop protection, the plain and
secure (flash-encrypted) firmware flavors and the build id convention `<version>-<flavor>.<build>+<commit>`
(`scripts/build-esp32.sh [--secure]`), and `scripts/flash-esp32.sh` to flash either flavor onto a board in
any state: docs/SECURITY.md.

### Interop with the stun SIP client

`scripts/interop-stun.sh` has the independent `sip-client` from the sibling `stun` project call the
phone and be called by it (both directions, 440 Hz tone each way, clean BYE). See docs/BUILD.md, 2b.

### mDNS (Phase 8)

Each unit advertises `_sip._udp` (SRV, TXT `role=`/`user=`) and `phone-<last 3 MAC bytes>.local`
(A) on 224.0.0.251:5353, browses for the other unit, and resolves `.local` names from a TTL
cache. The rig checks that both units find each other (`MDNS peer + name=...` lines), then calls
by name and with `CALL -` (configured peer, else the first mDNS peer, else the leader at `.1`).
mDNS is best effort: a call to a literal IP or to the leader's fixed `.1` never depends on it.

### ESP32 port (Phase 10)

Full step-by-step (tests, rig, firmware build, flashing, bring-up): [docs/BUILD.md](docs/BUILD.md).

`scripts/build-esp32.sh` compiles and links the ESP32-WROOM-32 firmware in the ESP-IDF container
(`Dockerfile.idf`). See `ports/esp32/README.md` for the HAL map, pins and what is not yet verified
on hardware.
