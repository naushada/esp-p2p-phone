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

### ESP32 task layout

`app_main` runs the boot work (restart-loop guard, NVS, network stack, storage mount), starts three
FreeRTOS tasks with `xTaskCreate` and returns. None of the three is pinned to a CPU, so the scheduler
may run them on either core; nothing has been measured on hardware yet.

| Task | Priority, stack | Task watchdog | What it owns |
|---|---|---|---|
| `core` | 5, 20 KB | yes (10 s) | Everything that is not the UI: Wi-Fi HAL and the role controller (scan, leader or follower), the network interface and DHCP, the config manager (Lua, file watcher), and per local address a `CallStack`: SIP user agent, call manager and **audio** (`MediaSession`, ring tone, I2S), mDNS and the control server. One loop: handle events, tick, then `select()` on the SIP, RTP and mDNS sockets for at most 20 ms. |
| `ui` | 4, 8 KB | yes (10 s) | Buttons, ST7789 LCD, battery ADC, and the `UiController`. It also mirrors the screen and the core's events to the serial line. A 5 ms loop. It starts after `core` has loaded the config (`gConfigReady`). |
| `provision` | 3, 4 KB | no | The **only reader of the console UART's receive side**, line by line. The name is historic: it is really the serial input task. `P2P-PSK-*` and `P2P-NAME-*` lines go to the secret store in encrypted NVS (docs/SECURITY.md). `UI-KEY`, `UI-CMD` and `UI-SYNC` lines from `scripts/phone_ui.py` are passed to the UI (below). A `restart` reply reboots the chip after 0.5 s. |

Tasks that ESP-IDF itself creates also take part: the Wi-Fi driver task, the default event-loop task
(it runs our Wi-Fi callback), the lwIP `tcpip` task, one idle task per core and the timer service.

```
                  Wi-Fi driver / event-loop task
                              | WifiEvent (queue_ + mutex, EspWifi::pump)
                              v
 console UART RX         +---------+   text lines (ThreadLinePair)    +--------+
 (phone_ui.py, P2P-*) -> |  core   | <------------------------------> |   ui   | -> LCD, buttons, ADC
        |                +---------+   HELLO LINK PEERS INCOMING ...   +--------+      ^   |
        v                     ^        CALL ANSWER HANGUP VOLUME ...        ^           |   | UI-SCREEN, UI-EVT
  +------------+              |  UI settings (gUiMutex + gUiVersion)        |           |   v   (console UART TX)
  | provision  |--------------+--------------------------------------------+     gRemoteInput
  +------------+   P2P-* to NVS; UI-CMD -> core line; UI-KEY -> RemoteInput; UI-SYNC -> gUiResync
```

How they talk (no task calls into another task's objects):

| From to | Mechanism | Notes |
|---|---|---|
| Wi-Fi event task to `core` | `EspWifi::push` appends to `queue_` under a mutex (at most 64 events); `core` calls `pump()` each loop and the controller runs on the `core` task | The role controller is single-threaded and never sees the driver's thread. |
| `core` to `ui` and back | `hal::ThreadLinePair`: a send is queued under a mutex and delivered to the other end's handler when that end's own task calls `dispatch()` | This is the text line protocol of docs/DESIGN.md 9b. Each side's handlers run only on its own task. The UI cannot call into the core, and the core knows nothing about buttons or the LCD. |
| `core` to `ui`, settings | `gUiConfig` and `gPowerConfig` under `gUiMutex`, with `gUiVersion` (atomic) as the "changed" flag the `ui` task polls | Written when the Lua config reloads. |
| `provision` to `ui` | `RemoteInput::inject` (a key from the host), `gLines.ui().send` (a `UI-CMD` line), and the atomic `gUiResync` | `gRemoteInput` is published by the `ui` task once it exists. |
| `provision` to NVS | `EspSecretStore` | Replies never contain the key. |
| Any task to the console | `printf` and `ESP_LOG*` on UART0 | The UI lines are printed with a leading and trailing newline so a log line cannot glue onto them. |

Boot order: `core` loads the config and sets `gConfigReady`; the `ui` task waits for it, then starts the
hardware; the core sends `HELLO` and the UI sends nothing before it sees it.

Known risks: audio runs inside `core`, so a slow step in that loop can make a gap in a call, and
nothing is pinned to a CPU (docs/DESIGN.md, "Known risk: audio shares the core task").
