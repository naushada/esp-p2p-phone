# esp-p2p-phone at a glance

Read this first. It is the one-page map of the repo: what it does, how it is built, where things are, what
works and what does not. Details live in [DESIGN.md](DESIGN.md), [PLAN.md](PLAN.md), [BUILD.md](BUILD.md),
[HARDWARE.md](HARDWARE.md), [SECURITY.md](SECURITY.md) and [VERIFICATION.md](VERIFICATION.md).
Last updated 2026-12-16. The "Guard rails" section lists the rules to follow and the protections built in.

## What it is

A serverless, peer-to-peer **SIP voice phone** for ESP32. Two or more units call each other with no router,
no SIP server and no internet:

- On boot each unit scans for a hidden Wi-Fi network. If none is found it becomes the **leader** (soft-AP, DHCP
  server, SIP on `10.x.y.1:5060`); otherwise it joins as a **follower** (station). Same firmware on every unit.
- Calls use a small in-tree SIP stack ("sip-lite") and RTP with G.711 (PCMU/PCMA). Units find each other by
  **mDNS** (`_sip._udp`, `phone-<mac>.local`).
- UI is feature-phone style: a CALL button, an END button, a ringer (a tone through the speaker), a text screen
  on a small SPI LCD, optional stylus touch, and a battery level. It also runs over the USB serial line.
- Everything is configured by **Lua** files (`config/etc/*.lua`, read-only) plus a watched runtime directory,
  hot-applied except a few restart-only keys.

## How it is built

**A portable C++ core behind a HAL, with two ports.** All logic is in `core/` and `ui/` and talks only to the
interfaces in `hal/`. `ports/linux/` and `ports/esp32/` implement them.

| Layer | Path | What |
|---|---|---|
| Core | `core/` | `sip/` (parser, SDP, UA, trace), `call/` (call manager, media session, conference bridge), `media/` (G.711, jitter buffer, RTP, ring tone, volume), `role/` (leader/follower election), `net/` (subnet selection, peers, channels), `mdns/`, `config/` (Lua loader, parse, diff, hot reload), `control/` (text line protocol server), `system/` (boot guard, identity, secrets) |
| UI | `ui/` | `ui_controller` (buttons and volume gestures), `status_model` (what the screen says), `remote_ui`, `touch_input` (touch zones to CALL/END) |
| HAL | `hal/` | Pure interfaces (audio, wifi, net, datagram, storage, input, display, power, clock...) and `hal/fakes/` for tests |
| Linux port | `ports/linux/` | Emulated Wi-Fi "air" over UDP multicast, `phone-node` and `phone_config_check` tools; this runs the two-container rig |
| ESP32 port | `ports/esp32/` | ESP-IDF component `phone/esp/`: Wi-Fi, I2S audio, ILI9341/ST7789 panels, XPT2046 touch, buttons, battery ADC, NVS; `main/main.cpp` wires it all |

The core and the UI are separate: they talk over a **text line protocol** (`HELLO LINK PEERS INCOMING CALL
ANSWER HANGUP VOLUME ...`, DESIGN 9b) on a `LineChannel`, so the UI can be a screen, a serial terminal
(`scripts/phone_ui.py`) or a test.

**ESP32 runtime:** three FreeRTOS tasks (`core` 20 KB stack, `ui` 8 KB, `serial` 4 KB), nothing calling into
another task's objects; details and a diagram are in the README ("ESP32 task layout"). Pin map:
`ports/esp32/components/phone/esp/pins.h` (mirrored in HARDWARE.md and the carrier board).

## How to build, test and run

**Everything runs in containers (Podman first); never run compilers or CMake on the host.**

| Goal | Command |
|---|---|
| Host unit tests (GoogleTest, about 540 tests) | `scripts/build-test.sh` (the image build fails on a failing test) |
| Two emulated units call each other, check RTP tone | `scripts/rig-test.sh` |
| Terminal UI on emulated units | `scripts/ui-rig.sh`; on a board: `scripts/phone_ui.py <port>` |
| Interop with the independent `stun` SIP client | `scripts/interop-stun.sh` |
| ESP32 firmware | `scripts/build-esp32.sh [--secure]` then `scripts/extract-esp32.sh` |
| Flash a board (host, Homebrew esptool) | `scripts/flash-esp32.sh <port> plain` |
| Pair key and unit name over USB | `scripts/provision-pair.sh`, `provision_psk.py`, `provision_name.py` |
| SIP trace tooling (replay, NDJSON) | `scripts/sip-trace.py` |
| Carrier PCB (schematic, Gerbers) | `hardware/build-hw.sh` (KiCad container) |

Serial and flashing run on the macOS host; builds do not. The build id is `<version>-<flavor>.<build>+<commit>`
(flavors: `plain`, `secure`, the latter with flash encryption).

## Configuration keys worth knowing

`network.channel/country`, `sip.*`, `audio.*`, `ui.*` (including `ui.backlight_s`), `display.driver`
(`st7789 | ili9341 | none`, restart-only), `touch.enabled` (default false, restart-only), `log.sip` (one-line
SIP trace). An unknown key in `display.*` or `touch.*` rejects the file.

## Conventions

- Every `.h` starts with a block: file name, created date, short description.
- Timestamps use `std::chrono`, never raw integers.
- The pair key is never printed or committed (`dist/provision/bench/psk.txt` is git-ignored).
- Docs and code stay in step; commit and push each finished phase once the container build is green.

## Guard rails

**Rules for whoever works on the repo (people and agents):**

- Operate only inside this repo (`/Users/naushada/repo/esp-p2p-phone`); sibling folders are separate repos. Never scan parent directories or network volumes.
- Build, test and dependency work happens **in containers only** (Podman first, Docker as fallback, using this repo's own `Dockerfile`s). Never run compilers, CMake or npm on the macOS host. Serial, flashing and `esptool` are host work, because a container cannot see the USB port.
- Commit and push a finished phase or doc change only after the container build exits 0 and all tests pass. Never commit on a red build. End commit messages with the `Co-Authored-By` line the session gives.
- Never commit secrets (the pair key, `dist/`, `.env`-style files) or bench-only config overrides (`config/etc/ui.lua` with `ili9341` or touch on). Add files by name or directory, not `git add -A`.
- Do not claim hardware behaviour that was not seen on a board. Anything unverified is listed as unverified, here and in `VERIFICATION.md`.
- Keep third-party binaries out of the repo; a downloaded tool runs only if you can say what it is, and `.cache/` is git-ignored.
- Wires and pins: never use the flash pins (6-11) or the strapping pins (0, 2, 12, 15) for new signals, use ADC1 only (ADC2 stops working while Wi-Fi is on), and do not guess an unlabelled GPIO. Unplug USB before moving a wire.

**Guards built into the product:**

| Guard | Where |
|---|---|
| The pair key never appears in logs, config dumps (`psk=***`) or the command line; the stored key beats any Lua file; a factory-key warning is logged at boot | `docs/SECURITY.md`, `core/system/secrets.*` |
| Per-pair Wi-Fi key stored in NVS (encrypted in the secure flavor) | `scripts/provision-pair.sh` |
| 10 s task watchdog on the `core` and `ui` tasks, interrupt watchdog, brown-out detector | `ports/esp32/main/main.cpp`, `sdkconfig.defaults` |
| Restart-loop backoff (free, then 5, 10, 20 ... up to 300 s) so a weak battery cannot reboot-loop the radio | `core/system/boot_guard.*` |
| Config validation: an unknown key or a wrong type rejects the whole file and keeps the old config; restart-only keys (`display.driver`, `touch.enabled`) are ignored by a hot reload | `core/config/config.cpp`, `config_diff.cpp` |
| A dead or floating touch data line is never read as a touch (needs a plausible position and pressure) | `ui/touch_input.*`, `xpt2046.cpp` |
| Core and UI never call each other directly; every cross-task hand-off is a queue, a mutex or an atomic, and all SPI users run in the single `ui` task | README "ESP32 task layout" |
| The firmware build fails if a host test fails | `scripts/build-test.sh` (the image build runs the tests) |

## Hardware

ESP32-WROOM-32 DevKit (30-pin, USB-C, CP2102) with a 2.8" ILI9341 + XPT2046 module, INMP441 mic, MAX98357A
amp, two buttons. Pin map, wiring tables and the BOM: [HARDWARE.md](HARDWARE.md). A plug-in carrier PCB
(schematic, Gerbers, breakout headers) is generated in [`hardware/`](../hardware/README.md).

## Status (2026-12-16)

| Area | State |
|---|---|
| Core, SIP, media, mDNS, config, rig, interop | Done and tested on the host and in the two-container rig |
| ESP32 bring-up steps 1 to 7 (boot, key, leader, follower, mDNS, serial UI, signalling call) | Passed on two real boards ([VERIFICATION.md](VERIFICATION.md)) |
| ILI9341 text screen | Verified on a real board (landscape 320 x 240) |
| ST7789 screen | Implemented, not seen on hardware |
| Stylus touch (XPT2046) | Firmware done and unit-tested; **the chip did not answer on the bench** (all-zero reads), wiring to be redone; calibration unmeasured |
| Buttons, battery divider, mic, speaker, soak | Not tested on hardware yet (parts waiting for soldering) |
| Carrier PCB | Generated and checked in software only (KiCad ERC/DRC clean); vendor quotes pending, nothing fabricated |

## Gotchas for the next person

- Opening the serial port resets the board (DTR/RTS): the LCD shows white for about a second. Not a fault.
- `ui.backlight_s` is 10: the backlight turns off after 10 s without a key; the board's buttons being unwired,
  wake it by sending a key over serial.
- `config/etc/ui.lua` in a working tree may carry bench overrides (`ili9341`, touch on). Do not commit them;
  committed defaults are `st7789` and touch off.
- GPIO 17 is printed `TX2` and GPIO 16 `RX2` on the devkit; GPIO 34 and 35 are input-only.
- Two ESP32 boards both show `0001` as USB serial; macOS numbers the second one `-3`.
- The repo sits inside a larger workspace; each sibling folder is its own git repo (`stun` is the SIP client
  used for interop).

## Where to look for what

| Question | File |
|---|---|
| Why is it designed this way? | `docs/DESIGN.md`, `docs/PLAN.md` (decision tables) |
| How do I build, flash, bring up a board? | `docs/BUILD.md` (section 6 is the bring-up order) |
| What was actually verified on hardware? | `docs/VERIFICATION.md` |
| Wiring, pins, parts | `docs/HARDWARE.md`, `ports/esp32/components/phone/esp/pins.h` |
| Keys, secure boot, flash encryption | `docs/SECURITY.md` |
| The core/UI protocol | `docs/DESIGN.md` section 9b, `core/control/line_protocol.*` |
| Config schema | `core/config/config.{h,cpp}`, `config/etc/*.lua` |
| The PCB | `hardware/README.md`, `hardware/ORDER-CHECKLIST.md` |
