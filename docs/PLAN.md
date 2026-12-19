# esp-p2p-phone: Implementation Plan

Status: draft. Companion to [DESIGN.md](DESIGN.md).

## Goal

Two (later N) Espressif devices make a SIP voice call to each other with no
router, no SIP server and no internet. One device becomes the Wi-Fi AP
(leader), the others join it (followers). Everything is configured by Lua
files on a read-only filesystem, plus a watched runtime config directory.

## Decisions already made (from the idea)

1. Same hardware and firmware on every unit; AP and STA roles chosen at boot.
2. Leader runs the AP; follower runs the station (wpa_supplicant on Linux, ESP-IDF Wi-Fi on the chip).
3. Hidden SSID, known PSK, WPA2/WPA3.
4. AP subnet must not collide with the home router/AP.
5. All configuration is Lua.
6. Root filesystem read-only.
7. Runtime config in `/runtime/config/*.lua`, watched (inotify) and hot-applied.
8. Host tests use GoogleTest.
9. Everything runs first in containers (one leader, one follower).
10. Placeholder for more than one follower.
11. mDNS is explored.

## Decisions I am adding (please veto)

| # | Decision | Why |
|---|---|---|
| A | Portable C++ core behind a HAL; ESP-IDF and Linux are two ports | Makes 8 and 9 possible; matches `stun/docs/hal.md` |
| B | Do not reuse Sofia-SIP/oRTP from `stun` on the chip; write a small SIP UA ("sip-lite") and reuse `stun`'s SDP/Lua/test conventions | Sofia/oRTP/libevent/OpenSSL are too heavy for an ESP32 and need POSIX. Can be revisited once we measure |
| C | Target the ESP32-WROOM-32 you already have (no PSRAM, 520 KB SRAM); ESP32-S3 later if RAM runs out | Changed from S3: you have WROOM-32. Budget RAM per phase; see HARDWARE.md |
| D | G.711 (PCMU/PCMA) first, Opus later | No licensing or CPU worry; interoperates with `stun` softphone |
| E | Election by directed scan + MAC tiebreak, no extra radio | See DESIGN section 4 |
| F | `/runtime` is a separate writable partition; rootfs/`/etc` read-only | Item 6 and 7 can only both hold this way |
| H | v1 UI is a call button, an end button and a ringer (feature-phone style); conference is later | Decided by you |
| K | UI and core are separate components joined by a text line protocol over a `LineChannel` (pipes on Linux, queues on ESP32), as in soft-fone | Asked by you; DESIGN 9b |
| L | Protocol carries a version: core sends `HELLO <n>` on open; additive-only changes within a version (DESIGN 9b) | Decided by you |
| M | Microphone and speaker; the ringer is a tone through the speaker (no buzzer); volume via hold on CALL/END, ring and call volumes (DESIGN 9c) | Added by you |
| J | Hardware UI: green CALL button, red END button, small status screen, ringer; powered by a 5V toy battery (battery-level HAL). Voice only | Added by you |
| I | No home Wi-Fi uplink in v1; later an optional, config-gated feature for OTA and NTP | Decided by you; one radio would force the AP onto the home channel |
| G | The file watcher is an interface: inotify on Linux, a small poll/notify on ESP-IDF | ESP-IDF VFS has no inotify |

## Phases

Each phase ends green in the container before the next starts.

### Phase 0: Repo skeleton (0.5 day)
- CMake (host) + ESP-IDF component layout, `Dockerfile` (host build and tests), `Dockerfile.idf` (ESP-IDF toolchain), podman-first scripts.
- GoogleTest wired; one passing test; CI script.
- Exit: `podman build` runs the tests.

### Phase 1: HAL and fakes (1-2 days)
- Interfaces: `WifiHal`, `NetIf`, `FileWatcher`, `Clock` (`std::chrono`), `AudioIo`, `Storage`, `Identity`.
- Fakes: in-memory radio "air" shared by N fake nodes; fake clock you can advance.
- Exit: unit tests for each fake.

### Phase 2: Lua config (2 days)
- Embed Lua 5.4 (on ESP-IDF as a component, on host from the system or vendored).
- Schema + validation (`network`, `identity`, `sip`, `audio`, `roles`), defaults, error reporting that never crashes.
- Layering: `/etc/phone/*.lua` (RO, defaults) then `/runtime/config/*.lua` (sorted, later wins).
- Exit: gtest for good, bad, partial and overlapping configs.

### Phase 3: Runtime reload (1 day)
- `FileWatcher` (inotify impl + fake), debounce, config diff, a publish/subscribe `ConfigBus` so modules get only the sections they own.
- Exit: gtest: drop, edit, delete a file; module gets exactly one notification per change.

### Phase 4: Role election and Wi-Fi bring-up (3-4 days)
- State machine `Boot -> Scan -> {Follower | Backoff -> Scan -> Leader}`, tiebreak, leader-lost recovery.
- Subnet selector (collision avoidance).
- Pure state machine, driven by fake `WifiHal`; tests include simultaneous boot, staggered boot, leader death, split brain.
- Exit: gtest passes 1000 randomised boot-order runs with exactly one leader at the end.

### Phase 5: Container leader/follower (2 days)
- Two containers on a podman network. A `WifiHal` "emulated" impl: beacons/probes on UDP multicast, "association" is a handshake, then ordinary IP between containers.
- Optional on a Linux CI host: real `mac80211_hwsim` + hostapd + wpa_supplicant (does not work on macOS podman VM).
- Exit: `compose up` shows one leader, one follower, an IP, and mDNS names.

### Phase 6: SIP signalling (3-4 days)
- sip-lite UA: INVITE/ACK/BYE/CANCEL/OPTIONS, 180/200/4xx, SDP offer/answer, direct IP and `.local` names, no registrar.
- Interop test against the `stun` SIP client in a container (done: `scripts/interop-stun.sh`, both directions).
- Exit: gtest for parser/transactions; container test calls follower from leader and back.

### Phase 6b: Control protocol, UI module, buttons, ringer, screen and battery (4 days)
- `LineChannel` HAL (+ in-memory fake pair, Linux pipe/socket impl), line parser/formatter, `ControlServer` in the core that maps commands to the SIP call state and call events to lines (DESIGN 9b).
- The UI module talks only through `LineChannel`; the core never includes UI headers.
- `HELLO <n>` on channel open; UI waits for it; unknown commands answered `ERROR`; version-compat tests (old UI against new core and back).
- `VOLUME UP|DOWN` and `VOLUME <ring|call> <pct>`; hold detection (600 ms, 300 ms repeat) in the UI with fake clock tests; ring tone moved to the core audio module.
- `Input` HAL (green CALL, red END), `Ringer` HAL (start, stop), `Display` HAL (status lines/icons), `Power` HAL (battery percent, charging, low-battery) with fakes; `CallController` state machine: Idle, Ringing, Calling, InCall, Ending.
- Call button answers a ringing call or dials the configured peer; end button hangs up or rejects.
- `StatusModel`: pure function from (role, link state, peer count, call state, battery) to screen content, so the screen is tested without a display. Screen shows: Searching / Leader (waiting) / Connected / Ringing / In call + timer / Calling / Ended, plus battery.
- Low-battery policy (config): warn at N%, shut down radio cleanly at M%.
- Exit: gtest drives every transition with fake buttons, ringer, display, battery and SIP.

### Phase 7: Media (3 days, plus 1 for ring tone and volume)
- RTP send/receive, G.711, jitter buffer, `AudioIo` fake that plays a tone / records to a file.
- `AudioIo::setVolume`, ring-tone generator (cadence from config) through the speaker path; ring and call volume levels, mute at 0; ringing never overlaps call audio.
- Exit: gtest for RTP packetiser and jitter buffer, ring tone and volume steps; container call carries a tone with measured loss and latency.

### Phase 8: mDNS (1-2 days)
- Advertise `_sip._udp`, hostname from identity; browse for peers. ESP-IDF `mdns` component; `avahi` or a small responder on Linux.
- Exit: followers find the leader and each other by name.

### Phase 9: Multi-follower (placeholder, then 3-5 days)
- v1: interfaces only (`ConferenceBridge`, `PeerDirectory`), AP `max_connection` set from config, tests for 2 followers joining.
- Later: leader as audio mixer (N-1 mix) so followers send one stream.

### Phase 10: ESP32 (WROOM-32) port (5+ days)
- ESP-IDF HAL impls, I2S codec, flash layout (factory app, `rofs`, `runtime`), OTA slot optional.
- Board bring-up of I2S codec with mic, speaker and amplifier (ring tone and call audio), display (I2C OLED or SPI LCD, TBD), two buttons, buzzer, battery ADC/fuel gauge.
- Bring-up order: serial log -> Wi-Fi AP -> STA join -> mDNS -> call with tone -> real audio.
- Exit: two boards call each other.

### Phase 10b: Selectable LCD panel (ST7789 and ILI9341) (1-2 days)
Spec: DESIGN 9a.1. The existing ST7789 path must not change behaviour.
- **Gate (do first):** board bring-up per BUILD.md section 6, steps 1 to 7 (boot, provisioning, leader, follower, mDNS, UI over serial, a signalling call) pass on the real ESP32 boards, with the serial log of each step kept. Only then wire and try the LCD (step 8), and only then change the display code. Parts on the bench: 3 x ESP32-WROOM-32 devkit (USB-C, CP2102), 2.8" ILI9341 module, INMP441 microphone, MAX98357A amplifier.
- Add the port-internal `esp::Panel` interface and `PanelInfo`; move the ST7789 code behind `St7789Panel`; make `EspDisplay` a panel-independent text renderer that derives its layout from `PanelInfo` (the 240x240 constants go away).
- Add `Ili9341Panel` (240x320). Decide the driver source first (DESIGN 13, question 6) and prove it builds in `Dockerfile.idf`.
- Lua: `display.driver` enum (default `"st7789"`, plus `"ili9341"` and `"none"`), optional geometry overrides, `pending_restart`; update `phone-config-check` and the config tests.
- Host tests with a fake `Panel` for both geometries (DESIGN 9a.1, Tests).
- Status 2026-12-15: code done (Panel, TextScreen, both panels, `display.driver`, 11 new host tests, container build green). The 2.8" ILI9341 is checked on a real board (VERIFICATION.md, LCD section). Pending: the unchanged-screen check on an ST7789 board, if one is built. Geometry overrides were dropped (DESIGN 13, question 6).
- Touch (stylus on the XPT2046): code done 2026-12-15, off by default (`touch.enabled`). `ui/touch_input` turns taps into CALL (top half) and END (bottom half) edges, hold gives volume; `xpt2046` reads the chip on the shared SPI bus. 10 host tests. Pending: wiring and calibration on the board (the default calibration is a guess; the first sample of each touch logs the raw values).
- Exit: the host tests pass for both panels; the ST7789 board shows the same screen as before; the 2.8" ILI9341 board shows the three status rows with correct colours. Container build (`scripts/build-esp32.sh`) is green first; commit and push once it is.

### Phase 11: Hardening
- Secrets (see DESIGN section 11), watchdog, brown-out, soak test (24 h), Wi-Fi channel/coexistence tuning, power.

### Phase 12: GUI on a larger screen (later; evaluate first)
Not started and not committed to. The text UI of phases 6 and 10 stays the baseline. This phase starts with an evaluation, and only builds if the numbers justify it.

**Step 1: evaluation (decision gate)**
- **Cost.** Per unit and for two units: the larger panel (3.2" or 3.5" SPI, ILI9341 or ST7796, 320x480), a chip with PSRAM if needed (ESP32-S3 N16R8 board, or a WROVER, which costs GPIO16/17 and so the END button pin), a bigger enclosure and cut-outs, and the extra battery or charger parts below. Compare with the current text-UI bill of materials in HARDWARE.md.
- **Battery life.** Measure, do not guess (Phase 11 power measurements come first): backlight current at the brightness a graphical UI needs (a 3.5" panel is often 100 to 200 mA, against 20 to 60 mA for the 1.3" panel in DESIGN 9a); the idle, ring and in-call current with the panel on, dimmed and off; hours on 4xAA and on a Li-ion cell. Target: a stated number of hours of standby plus talk time, agreed before building.
- **Memory and chip.** Heap left on the classic ESP32 after Wi-Fi AP+STA, SIP and audio (about 300 KB, no PSRAM). Whether the planned GUI needs a framebuffer (320x480 at 16 bits is about 307 KB: it does not fit without PSRAM) or whether row or band drawing, as the text UI does today, is enough.
- **Decision.** One of: (a) stay with the text UI on a larger panel (bigger glyphs only, same chip, small driver change); (b) a graphical UI on the same chip with partial redraws; (c) an ESP32-S3 with PSRAM and a graphics library such as LVGL.

**Step 2: build, only if the gate says go**
- A new UI module behind the existing `hal::Display` and `hal::Input` ports and the same line protocol (DESIGN 9b), so the core does not change. Host build first (SDL or a fake display) with tests, then the board.
- If the chip changes (option c): a new `ports/esp32s3` HAL and build flavor; the portable core, the protocol and the UI logic carry over. It needs its own bring-up on a board.
- Candidate screens: status, a picker with names (the picker of DESIGN 9c exists as text), call history, a battery and signal readout, volume.
- Exit: the same call scenarios as the text UI pass on the host; on hardware, the battery-life target from step 1 is met.

### Phase 13: Echo cancellation (candidate; measure first)
Not started and not committed to. A speakerphone with the mic near the speaker echoes: the far end hears its own voice, and at high volume it can howl. The frozen front layout (HARDWARE.md, layout E) puts the mic about 83 mm from the speaker, against the 15 cm HARDWARE.md asks for. The phone never sends mic audio to its own speaker, so this is an acoustic echo only (the speaker's sound reaching the mic). This phase starts with a measurement, and only builds if the numbers justify it.

**Step 1: measurement (decision gate)**
- **Needs a working mic** (the bench mic is faulty, see VERIFICATION.md). A real call between the two boards, with someone listening at the far end for their own voice. Try several call volumes and the speaker and mic positions of the real case, and record the results in VERIFICATION.md.
- **Cheap fixes first:** a lower default call volume, the speaker facing away from the mic or down, more distance between them.
- **Decision.** One of: (a) the cheap fixes are enough; (b) a voice switch (half duplex: quiet the mic while the far end speaks), a small change with a cost in naturalness; (c) a real echo canceller.

**Step 2: build option (c), only if the gate says go**
- **A canceller behind a small interface in `core/media/`,** with a no-op default. `MediaSession::playout()` feeds it each speaker frame (the reference) and `MediaSession::captureAndSend()` passes each mic frame through it before the G.711 encode. Host tests use a fake audio device and a simulated echo path, so `core` stays portable.
- **Delay.** The I2S buffers are 4 x 20 ms (`dma_desc_num = 4`, `dma_frame_num = 160` at 8 kHz in `esp_audio.cpp`), so audio can lag by up to about 80 ms on each side. A canceller needs that delay known and steady. Smaller buffers cut it, at some risk of audio glitches: measure.
- **Candidates, none benchmarked here:** the esp-sr AEC (Espressif documents a classic ESP32 page; the CPU figures found were for the ESP32-S3 and P4 at 16 kHz), the WebRTC mobile canceller AECM (rates up to 16 kHz), and speexdsp. Licence and size are not reviewed. Benchmark one on the board at 8 kHz with Wi-Fi AP+STA, SIP and RTP running: CPU on both cores, and heap (no PSRAM, about 300 KB budget, see the risks below).
- **Exit:** in the same bench call as step 1, the echo is clearly reduced, with no new audio underruns, and the CPU and heap headroom is recorded.

### Phase 14: USB-C and Li-ion power option (proposed; decide first)
Not started and not committed to. Proposed 2026-12-19; the design notes are in HARDWARE.md, "Power option B". The 4xAA kit stays the default. This phase starts with your decision on its open questions (safety and approvals, cell type, one board or two variants), then the Phase 11 current measurements to size the cell.

- **Firmware:** Lua `power.source` (`aa` or `liion`) with a pack-voltage curve and thresholds for each; two charger status inputs; a "charging" indicator; host tests. Start the Li-ion curve from a guess (3.3 V = 0 %, 4.2 V = 100 %) and replace it with a measured discharge curve.
- **Carrier board:** headers for a Li-ion charger and boost module and the two status lines, plus a source selector; regenerate the Gerbers and rerun ERC and DRC.
- **Production board:** USB-C, power-path charger, cell protection and buck-boost on the custom ESP32-module PCB (not designed yet).
- **Exit:** on a bench unit, a measured number of hours of standby plus talk time on one cell; charging works while a call is in progress; the battery level and shutdown behave on the measured curve.

## Risks

| Risk | Mitigation |
|---|---|
| AP+STA on one ESP32 forces both onto one channel; scanning while AP is up disturbs clients | Leader scans only in short windows when no call is active; followers never scan once joined |
| Hidden SSID is not security, only less noise | Treat PSK as the only secret; per-pair provisioning later |
| Embedded PSK in a RO image is shared by every unit | Allow PSK override from `/runtime/config` and a factory-provision path |
| No inotify on ESP-IDF | Watcher interface; ESP impl is poll plus explicit notify from the config writer |
| WROOM-32 has no PSRAM: Wi-Fi AP+STA, SIP, jitter buffer and Lua must fit in about 300 KB of heap | Set the Lua memory limit to 64 KiB on the chip (the limit is a runtime parameter), free the Lua state after loading, small jitter buffer, measure heap in Phase 10, keep S3 as the fallback |
| Speakerphone echo (mic close to speaker) | Low volume, mic placement, headset for first tests; echo cancellation is a candidate, measure first (Phase 13) |
| Lua on the chip uses RAM | Budget in Phase 2, load/validate then free the VM, or run a persistent small VM |
| 5V toy battery: ESP32 Wi-Fi TX peaks (~300-500 mA) can brown out weak cells or boost converters; AP leader draws more than a follower | Bulk capacitor, 1A+ boost/LDO, brown-out detector, measure leader and follower current separately; power-save on followers |
| Container Wi-Fi is emulated, not real RF | Keep the election logic pure; hardware phase has its own checklist |
| Subnet choice can still collide with a network the unit later joins | Re-check on every boot, config can force a subnet |
