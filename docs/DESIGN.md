# esp-p2p-phone: Design Spec

Status: draft. See [PLAN.md](PLAN.md) for phases.

## 1. Goals and non-goals

Goals: voice-only (no video) feature-phone behaviour: green CALL button places/answers a call, red END button ends/rejects it, a small screen shows status, a 5V toy battery powers the unit; serverless SIP voice between 2 devices over a private hidden Wi-Fi network created by one of them; Lua configuration; read-only root; hot-reload of runtime config; everything testable on a laptop and in containers.

Non-goals (for now): home Wi-Fi uplink (later, optional and config-gated, for OTA and NTP; the ESP32 has one radio, so it would pin the AP to the home channel), internet calling, NAT traversal (no NAT inside the private net), video, roaming between leaders, encryption of media (SRTP is a later item).

## 2. Architecture

```
+---------------------------------------------------------------+
| UI module (buttons, ringer, LCD, battery) <-LineChannel-> core |
+----------+-----------+------------+-------------+-------------+
| sip-lite | media     | role/net   | discovery   | config      |
| UA       | RTP+G.711 | manager    | (mDNS)      | (Lua+watch) |
+----------+-----------+------------+-------------+-------------+
| HAL: AudioIo | WifiHal | NetIf | FileWatcher | Storage | Clock |
+---------------------------------------------------------------+
| Port: ESP-IDF (esp_wifi, lwip, i2s, mdns)  |  Port: Linux     |
|                                            |  (container,     |
|                                            |  wpa_supplicant) |
+---------------------------------------------------------------+
```

Rules:
- Modules talk through small interfaces and a `ConfigBus`; no module reads files itself.
- One event loop per process (an `EventLoop` abstraction: FreeRTOS queue on ESP, epoll on Linux). Modules are active objects that own their state.
- All time is `std::chrono` (`steady_clock` for timers, `system_clock` only for display). No raw `uint64_t` timestamps.
- No hardware names above the HAL.

## 2a. High-level diagrams

Each diagram is shown as a pre-rendered image (for viewers without Mermaid support, such as Xcode). The Mermaid sources are in `docs/diagrams/*.mmd`; after editing one, run `docs/render-diagrams.sh` (Podman, falls back to Docker) to regenerate the images. The diagrams summarize sections 4, 5, 8, 9 and 10; the text of those sections is authoritative.

### Module flowchart

![modules diagram](images/diagram-modules.svg)

*Source: `docs/diagrams/modules.mmd`*

### Boot and role negotiation flowchart

![role-negotiation diagram](images/diagram-role-negotiation.svg)

*Source: `docs/diagrams/role-negotiation.mmd`*

### Sequence: startup and discovery

![startup-discovery diagram](images/diagram-startup-discovery.svg)

*Source: `docs/diagrams/startup-discovery.mmd`*

### Sequence: call setup, media and teardown

![call-flow diagram](images/diagram-call-flow.svg)

*Source: `docs/diagrams/call-flow.mmd`*

### Sequence: runtime config reload

![config-reload diagram](images/diagram-config-reload.svg)

*Source: `docs/diagrams/config-reload.mmd`*

## 3. Repository layout

```
esp-p2p-phone/
  CMakeLists.txt            host build (tests, linux port)
  Dockerfile                host build + gtest (podman first, docker fallback)
  Dockerfile.idf            ESP-IDF toolchain
  compose.yaml              leader + follower (+ follower2) test rig
  docs/                     PLAN.md DESIGN.md
  core/                     portable C++ (no OS headers)
    config/ role/ sip/ media/ discovery/ app/
  hal/                      interfaces + fakes
  ports/linux/              inotify, wpa_supplicant/hostapd, ALSA/null audio
  ports/esp32/              ESP-IDF components, partitions.csv, sdkconfig.defaults
  config/etc/               default Lua (goes in the RO image)
  config/runtime-examples/  sample /runtime/config files
  test/                     gtest (unit), container tests (integration)
  scripts/                  build-test.sh, run-pair.sh, flash.sh
```

## 4. Role negotiation

Same firmware on both units. The SSID is hidden, so followers use a directed scan (probe request carrying the SSID); a hidden AP answers it.

States: `Boot -> Scan -> Follower | Backoff -> Scan2 -> Leader`, plus `Leader -> Yield` and `Follower -> Scan` on loss.

```
Boot: load config, derive node_id from MAC.
Scan:    directed scan for SSID on the fixed channel, up to scan_ms (default 3000).
         At scan_ms the scan is stopped (`stopScan`) and its last word awaited for up to 500 ms; no new scan
         starts before that, so a late ScanDone is never taken for the next scan's answer.
  found  -> Follower: connect STA with PSK, wait for DHCP/static IP, mDNS.
  none   -> Backoff: wait random(0..backoff_ms) seeded by MAC (default 0-2000).
Scan2:   scan again.
  found  -> Follower.
  none   -> Leader: start AP (hidden, PSK), choose subnet, start DHCP, mDNS.
Leader steady: every beacon_check_s, if no call is active, short directed scan.
  sees a foreign AP with the same SSID and a different BSSID
     -> tiebreak: lower node_id stays leader; the other goes to Yield.
Yield: stop AP, wait random, go to Scan (will now find the winner).
Follower loses AP for lost_ms (default 5000) -> Scan (may become leader).
```

Why this works: random MAC-seeded backoff makes simultaneous boots rare to collide; the tiebreak repairs the rest. The state machine is pure (inputs: scan results, timers, link events; outputs: actions), so it is tested with a fake `WifiHal` and a fake clock. Invariant tested: after settling, exactly one leader.

Config can pin a role (`role = "leader"|"follower"|"auto"`) for lab use.

## 5. Wi-Fi and addressing

- SSID hidden, from config. PSK from config. WPA2-PSK (WPA3-SAE where supported). Channel: `network.channel` (0 = the default for the country, 6; section 6), for the AP and for every scan, so a scan probes one channel (about 100-300 ms) instead of all 13 (up to about 3.9 s, longer than `scan_ms`). Both units must use the same channel (a follower scans only its own): treat it like the SSID, per pair. Choosing the least busy of 1/6/11 automatically is a later option. `network.country` (ISO alpha-2, e.g. `IN`) sets the radio's regulatory domain on the ESP32 and decides which channels the config accepts: 1..11 for an empty country (world-safe), US, CA, MX and a few territories; 1..13 for other countries; 14 is never offered. The table is approximate: the driver's own regulatory table has the last word, and a code it does not know is logged and ignored.
- ESP32: leader uses `WIFI_MODE_APSTA` (STA half is used only for election scans); follower uses `WIFI_MODE_STA`. Linux port: hostapd for the AP role, wpa_supplicant for STA (this is idea item 1/2 on a PC or Pi).
- AP subnet selection (item 4), run only by the leader before starting the AP:
  1. Candidate list from config (default `10.<a>.<b>.0/24` with a, b derived from a hash of the SSID, then probe sequence a+1...).
  2. Collect the subnets the unit can see: any STA/Ethernet interface address and routes, plus the home AP's subnet if the unit is also associated to it (optional uplink).
  3. Skip the private ranges commonly used by routers if the config says so (192.168.0.0/24, 192.168.1.0/24, 192.168.2.0/24, 192.168.100.0/24, 10.0.0.0/24, 10.0.1.0/24, 10.10.10.0/24, 172.16.0.0/24).
  4. First non-overlapping candidate wins; the choice is logged and published on the bus.
  5. Leader is `.1`; DHCP pool `.10-.60`; max clients from config (placeholder for several followers).
- Followers need no collision check: they take whatever the leader assigns.
- A phone that is not near the home network cannot detect its subnet. The hash-derived `10.x.y.0/24` default makes a collision unlikely; config can force one.

## 6. Configuration (Lua)

Read-only defaults in `/etc/phone/*.lua`, overlays in `/runtime/config/*.lua` (sorted by name, later wins, per key).

```lua
-- /etc/phone/network.lua
return {
  network = {
    ssid = "p2p-phone-net", hidden = true,
    psk  = "change-me-in-factory",
    role = "auto",
    scan_ms = 3000, backoff_ms = 2000, lost_ms = 5000,
    max_followers = 4,
    subnet_candidates = { "10.77.12.0/24" },
    avoid = { "192.168.0.0/24", "192.168.1.0/24" },
  },
}
-- 2.4 GHz channel and regulatory domain (both restart-only; set the same on both units):
--   network = { country = "IN", channel = 0 }    -- country: "" (world-safe 1..11) or two letters
--                                                -- channel: 0 = default for the country (6), or 1..13 if allowed there
-- /etc/phone/sip.lua
return { sip = { port = 5060, codecs = {"PCMU","PCMA"} } }   -- user: optional, see "Unit names" below
```

Rules:
- Config files run in a sandboxed Lua state: no `io`, `os`, `package`, `debug`; instruction and memory limit; 1 s time limit.
- A file must `return` a table. Invalid file => rejected whole, previous good config kept, error published on `ConfigBus` and logged.
- Typed schema with per-key default, range and "hot-reloadable?" flag. Keys that need a restart (e.g. SSID) are accepted, stored, and reported as `pending_restart`.
- Each module registers the sections it owns and receives a typed struct, never the Lua state.
- Validation runs in a host tool too: `phone-config-check <dir>`.

## 7. Filesystems and runtime reload

ESP32 flash layout (partitions.csv):

| Partition | Type | Content | Mode |
|---|---|---|---|
| nvs | data | Wi-Fi calibration only | RW |
| factory/ota_0 | app | firmware | RO |
| rofs | data | read-only image (`/etc/phone`, certificates) built by the host tool | RO (mounted read-only) |
| runtime | data | LittleFS, mounted at `/runtime` | RW |

Linux/container: root `--read-only`, `/runtime` a tmpfs or volume.

Watching `/runtime/config`:
- `FileWatcher` interface: `watch(dir, callback)`; events `Created|Modified|Deleted`, with `std::chrono` debounce (default 200 ms) so a partial write is not parsed.
- Linux impl: `inotify` (`IN_CLOSE_WRITE|IN_MOVED_TO|IN_DELETE`). Writers should write to a temp name and rename.
- ESP impl: poll mtime/size every 1 s (cheap on LittleFS), and an explicit `notify()` from the code that writes config (for example a future web/serial config tool).
- On event: reload all of `/runtime/config` as a set, validate as a whole, diff against the active config, publish changed sections only.

## 8. SIP (sip-lite)

- UDP only, port 5060, one UA, no registrar and no proxy. The address of record is `sip:<name>@<ip>` or `sip:<name>@<host>.local`.
- Methods: INVITE, ACK, BYE, CANCEL, OPTIONS (also used as a keepalive). Responses: 100, 180, 200, 4xx/5xx/6xx basics.
- Transactions: INVITE client/server and non-INVITE per RFC 3261 timers, driven by `std::chrono` timers.
- SDP: one audio m-line, PCMU/PCMA, `a=ptime:20`, connection address = the interface IP (no NAT, so no STUN needed).
- Interop target: the `stun` SIP client (in the container) must be able to call and be called.
- Parser is a separate, allocation-light library with its own gtests (malformed input, fuzz corpus).

## 9. Media

- RTP over UDP, 20 ms frames, 8 kHz G.711; adaptive jitter buffer (min 40 ms, max 200 ms); PLC by repeating last frame.
- `AudioIo` HAL: capture/playback callbacks at 8 kHz mono 16-bit; fakes: tone generator, file recorder, loopback.
- ESP32: I2S with a DMA ring (4 buffers of 20 ms per direction); QoS: DSCP EF set on RTP, WMM voice AC on the AP. The intended dedicated audio task pinned to the core that does not run Wi-Fi is **not built yet**: see the known risk below.
- Metrics (loss, jitter, late frames) are exported on the bus and used by the container tests as pass/fail thresholds.

## 9a. User interface and power

HAL additions: `Input` (events `CallPressed`, `EndPressed`; debounce 30 ms and long-press 1 s via `std::chrono`), `Ringer`, `Display`, `Power`.

`CallController` (app layer) state machine:

| State | Green CALL | Red END | Incoming INVITE | Remote BYE |
|---|---|---|---|---|
| Idle (not connected) | ignored, screen says "No link" | ignored | n/a | n/a |
| Idle (connected) | dial configured peer, go Calling | ignored | go Ringing, start ringer | n/a |
| Calling | ignored | CANCEL, go Idle | busy (486) | go Idle |
| Ringing | answer 200, stop ringer, go InCall | reject 603, stop ringer, go Idle | busy (486) | stop ringer, go Idle |
| InCall | ignored | BYE, go Idle | busy (486) | go Idle |

Peer to dial: config `call.peer` (name or IP); default is the other unit (leader dials the first follower, followers dial the leader at `.1`). With several followers later, a peer-select step is added before dialing.

Screen content comes from a pure `StatusModel` (role, link state, peer count, call state, call timer, battery) so it is unit-tested; the `Display` port only draws lines/icons. Suggested layout for a small 128x64 monochrome screen: top row link status and battery, middle row call state, bottom row peer name or timer.

`Power` HAL: battery percent, charging flag, low-battery event. ESP32 reads an ADC divider (or a fuel gauge if the board has one); thresholds `warn_pct` and `shutdown_pct` come from Lua. At `shutdown_pct` the leader first ends the call and stops the AP so followers see a clean loss, then enters deep sleep. Battery notes: Wi-Fi TX bursts draw several hundred mA, and the leader (AP always on) draws more than a follower, so the supply needs headroom and the leader will run down sooner. Use Wi-Fi power save on followers when idle; the leader cannot sleep its AP.

Battery sizing (estimates, to be measured in Phase 10): follower idle 30-80 mA, leader idle 100-150 mA, in call 200-300 mA, Wi-Fi TX peaks 400-500 mA, LCD backlight 20-60 mA. A 5V supply is sufficient if it can deliver 1 A peaks and is regulated to 3.3V (buck for 4xAA, not an LDO; power banks may auto-off below about 50-100 mA idle draw; Li-ion needs charge/protection). Percent readout is only reliable for Li-ion; for alkaline/NiMH show a coarse level.

### 9a.1 Display drivers (selectable panel)

Two SPI panels are supported, and more can follow: the 1.3" 240x240 ST7789 IPS of [HARDWARE.md](HARDWARE.md) item 5, and a generic 2.8" 240x320 ILI9341 module with an XPT2046 resistive touch chip (red board marked "2.8" TFT 240xRGBx320 V1.1"). Nothing above the ESP port changes between them.

**Layers.** `hal::Display` (section 9a) stays exactly as it is: `show(rows)` and `setBacklight(on)`. The core, `UiController`, `StatusModel` and `MirrorDisplay` never learn which panel is fitted. The new seam is inside the ESP port, below `hal::Display`:

| Layer | Owns | Knows the panel? |
|---|---|---|
| `hal::Display` (unchanged) | text rows, backlight | no |
| `esp::EspDisplay` (text renderer) | 5x7 font, scale, row layout computed from the panel geometry, band buffer | only through `PanelInfo` |
| `esp::Panel` (new, port-internal interface) | `init()`, `info()`, `drawBand(x, y, w, h, rgb565)` | yes |
| `St7789Panel`, `Ili9341Panel` (new) | controller init, orientation, colour inversion | yes |

`PanelInfo` is `{ width, height, invert, swapXy, mirrorX, mirrorY }` (pixels and flags, no behaviour). The renderer takes its row pitch, top margin and characters per row from `width` and `height`, so the 240x240 numbers that are constants in `esp_display.cpp` today become derived values. The ST7789 path must draw the same pixels as before; that is the regression check.

**Selection by Lua**, in `/etc/phone/ui.lua`:

```lua
return {
  ui = { backlight_s = 10, press_ignore_ms = 1000, hold_ms = 600, hold_repeat_ms = 300 },
  display = {
    driver   = "ili9341",  -- "st7789" | "ili9341" | "none"
    -- Optional overrides of the driver's defaults (240x240 / 240x320, per-driver invert):
    -- width = 240, height = 320, rotation = 0, invert = false, spi_mhz = 40,
  },
}
```

Rules:
- `driver` is an enum with a default of `"st7789"`, so an existing `ui.lua` without a `display` table behaves as today. The shipped `config/etc/ui.lua` sets `"ili9341"`, the panel the carrier board is designed for. `"none"` runs without an LCD (the screen is still mirrored to the serial UI, as when init fails).
- All `display.*` keys are **not hot-reloadable**: they are accepted, stored and reported as `pending_restart` (section 6). The panel is created once at boot.
- An unknown `driver` string rejects the file whole (section 6), so a typo cannot blank the screen.
- If the chosen panel fails to initialise, log the error and continue without an LCD; do not fall back to another driver, because sending the wrong init sequence to a panel can leave it garbled.
- Pins stay compile-time in `pins.h`. Both panels use the same VSPI pins (HARDWARE.md); a different board needs a different `pins.h`, not a Lua key. Revisit if a second board layout appears.

**Hardware detection is not the default.** Reading the controller ID (ILI9341 command `0x04` / `0xD3`) needs the panel's MISO line, which is not wired in the pin map and which the 1.3" ST7789 modules do not even expose; the ST7789 ID reads are also unreliable on clones. So the Lua `driver` key is the source of truth. A probe (`driver = "auto"`) is a later option for boards that wire MISO; it must fall back to the configured default when the ID is unknown.

**Touch is optional.** The ILI9341 module's XPT2046 is read by `esp::Xpt2046` on the shared SPI bus (own chip-select) and mapped to CALL/END by `ui::TouchInput`; it is off unless `touch.enabled = true`. It is not part of `hal::Display`. Bench status: the chip has not answered yet (reads all zero), so calibration is unmeasured.

**Driver source.** ESP-IDF 5.4 (the `Dockerfile.idf` base) ships the ST7789 panel in `esp_lcd` but not the ILI9341; the choice between the registry component `espressif/esp_lcd_ili9341` and a small in-tree panel with its own init table is Open question 6. Whichever is picked must build inside the container (`scripts/build-esp32.sh`), where fetching a managed component needs network access.

**Tests.** `Panel` has a fake that records `drawBand` calls, so the renderer is tested on the host for both geometries (240x240 and 240x320): the same status rows give the expected band positions, nothing is drawn past `width` or `height`, and text longer than the row is cut, not wrapped. The Lua schema test covers the default, each valid driver, an unknown driver and `pending_restart`. On hardware, each panel is checked by eye: all three status rows readable, colours right (no inverted white-on-black), backlight on and off.

## 9b. UI-to-core boundary (same model as soft-fone)

The UI never touches SIP, audio or Wi-Fi; the core never draws or reads buttons. They are two components joined by a text line protocol, as in `stun/softphone/SPEC.md` sections 2-4 and `stun/docs/hal.md` rule 2.

```text
UI  (buttons, ringer, SPI LCD, battery) --- commands: CALL, HANGUP, ANSWER, DECLINE --->  core (election, SIP, media)
UI  <--- events: LINK, RINGING, INCOMING, CONNECTED, ENDED, ERROR ---------------  core
```

Channel: a `LineChannel` HAL (send line, receive line, closed notification).
- Linux/container: two pipes (stdin/stdout of the core, or a Unix socket pair), so the real UI process can be a separate program, a test script, or a web page, with no change to the core.
- ESP32: a pair of FreeRTOS queues between the UI task and the core task carrying the same lines (no pipes on ESP-IDF; `hal.md` already says the pipes become queues with the same text).
- Fake: in-memory pair for gtest.

Line rules (as soft-fone): UTF-8, one message per line, words separated by one space, `\n` only (`\r\n` rejected), at most 512 bytes, free text only at the end of a line. Unknown commands get `ERROR <text>`; a closed channel makes the core end any call (no call nobody can end).

Commands (UI to core):

| Command | Meaning |
|---|---|
| `CALL <sip-uri or ->` | Call the peer; `-` means the configured default peer |
| `HANGUP` | End or cancel the call; while ringing it declines |
| `ANSWER` | Answer the ringing incoming call |
| `DECLINE` | Refuse the ringing call (486) |
| `VOLUME UP` / `VOLUME DOWN` | Change the volume one step. The core picks the ring volume while idle or ringing and the call volume while in a call |
| `QUIT` | Shut the core down |

Events (core to UI):

| Event | Meaning |
|---|---|
| `HELLO <protocol-version>` | First line the core sends when the channel opens (and again after a core restart). The version is an integer, now `1` |
| `LINK <state> <peers>` | `state` is `searching`, `leader` or `connected` (follower joined); `peers` is how many other units are linked |
| `RINGING` | The peer we called is ringing |
| `INCOMING <sip-uri> [name]` | A call is coming in; the UI starts the ringer and shows it |
| `CONNECTED` | The call is up |
| `ENDED <reason>` | Finished, failed, cancelled, `busy` (the other phone is in a call), `declined` (its user declined), `not answered`, `peer hung up` |
| `PEERS [<label>=<sip-uri> ...]` | The units the core can see (from mDNS), whole list each time, sent when it changes. The label is the unit's name, else its host name; no spaces. No entries means nobody found. The line is cut at 512 bytes, keeping the front of the list. Added in version 1 as a new event, so an older UI ignores it |
| `VOLUME <ring or call> <percent>` | The new volume after a change, for the screen |
| `ERROR <text>` | A command could not be done |

Versioning (backward compatibility):
- The UI waits for `HELLO <n>` before sending anything. It may send commands only if it knows version `n`, or an older one it still supports.
- Within a version, changes are additive only: new commands, new events, new trailing words on a line. Existing commands and events are never renamed or repurposed. A UI ignores events it does not know; the core answers an unknown command with `ERROR unknown command`.
- A change that breaks this rule bumps the number. A UI that does not support `n` shows "update firmware" instead of guessing.
- `HELLO` also tells the UI that the core is up, so no command is sent into a channel nobody reads.

Who owns what:
- Core: election, Wi-Fi, SIP, media, and the call state (the single source of truth). Sends `LINK`/call events, accepts commands.
- UI: debounce and long-press, green CALL (sends `CALL -`, or `ANSWER` while ringing), red END (sends `HANGUP`, or `DECLINE` while ringing), the `StatusModel` and LCD drawing, the volume gestures (see 9c), and the battery reading and low-battery policy. A press within 1 s of starting or ending a call is ignored (as soft-fone).
- The ringer sounds through the speaker, so the core's audio module owns it and plays the ring tone on an incoming call and stops it on answer, decline or cancel. The UI only shows `INCOMING`.
- So `CallController` from 9a is split: its button-to-command mapping and screen logic live in the UI module; the SIP call state machine lives in the core. The table in 9a stays the behaviour spec for the pair.
- Battery is a UI-side concern (the core does not need it). The one exception is the shutdown path: at `shutdown_pct` the UI sends `HANGUP` then `QUIT`, so the core stops the AP cleanly.

Why: the UI can be tested with a script or a fake channel, the core can be tested without any UI, the SPI LCD firmware and a future web or phone UI use the same protocol, and the container rig can drive a leader and follower with plain text.

## 9c. Microphone, speaker, ringer and volume

Hardware: an I2S audio codec with a microphone and a speaker (via an amplifier). There is no separate buzzer: the ringer is a tone played through the speaker.

- `AudioIo` captures from the mic and plays to the speaker (already in the HAL). Add `setVolume(percent)` for the speaker path in Phase 7 (fake records it).
- The ring tone is generated by the core (cadence from config) and played through `AudioIo` when the unit is idle; during a call the same speaker carries the voice. The two never play at once: ringing stops before the call audio starts.
- Two volume levels, both 0-100 %: `ring_volume_pct` and `call_volume_pct`, defaults from config. A change by the buttons lasts until reboot (no flash write per press); to keep it, put the value in `/runtime/config`.
- Volume uses the existing buttons (overloaded), so the unit still has only two:

| Gesture | Effect |
|---|---|
| Short press green CALL / red END | Unchanged: call, answer, hang up, decline (table in 9a) |
| Hold green CALL (600 ms, then repeats every 300 ms) | `VOLUME UP`: ring volume while idle or ringing, call volume in a call |
| Hold red END (same timing) | `VOLUME DOWN` |

**Picking whom to call (more than one other unit).** With zero or one unit in the last `PEERS` list a short green press sends `CALL -` as before. With two or more it opens a picker instead, because the core could only guess:

| Gesture in the picker | Effect |
|---|---|
| Short green CALL | `CALL <uri>` for the highlighted unit |
| Short red END | Close the picker, nothing is dialled |
| Hold green CALL / hold red END | Highlight moves up / down (same 600 ms then 300 ms timing; wraps around); no volume change while the picker is open |
| Nothing for 10 s, an incoming call, the call starting, or the link dropping | The picker closes by itself |

Screen: row 1 `Call who?` and the position (`2/3`), row 2 `> <highlighted>`, row 3 the next unit, or `CALL go    END back` on the last. If the list changes while open, the highlight stays on the same unit when it is still there. Units are ordered as mDNS reports them (by instance name), the same on every phone.

A hold never also fires its short-press action. The UI shows the level on the LCD for 1 s. The 1 s "ignore after a call starts or ends" window from soft-fone also ignores holds. Hold timing is in `ui` config. Volume 0 mutes the ringer; the core still sends `INCOMING` so the screen shows the call.

Power note: the amplifier adds load at call and ring peaks on the 4xAA supply; include it in the Phase 10 current measurements.

## 9d. SIP trace log (config controlled, replayable)

Every SIP datagram the unit sends or receives can be logged as **one line**, in the record format of the `stun` project, so a call can be read, shipped to Elasticsearch, and replayed later.

```lua
-- /etc/phone/log.lua (or a /runtime overlay); both keys are restart-only and default to false
return { log = { sip_trace = true, sip_hex = true } }
```

| Key | Effect |
|---|---|
| `log.sip_trace` | One log line per SIP message: `SIP OUT text=...` or `SIP IN text=...`. The text is the datagram with CR LF escaped (so it stays one line) and any digest `response="..."` masked. Retransmissions are logged each time they are sent; a datagram we drop as garbage is logged on arrival. |
| `log.sip_hex` | Adds ` hex=<lower-case hex of the exact bytes>` to the same line. The hex is **not masked** (it exposes a digest response, if one is ever used), so keep it for the bench. It is what makes the call replayable. |

Line, as written on the console (`I (ms) sip: ` prefix from the ESP log, then the record):

```json
{"uptime_ms":22123,"level":"debug","module":"sip","unit":"phone-5a0d94","peer":"10.190.155.10:5060","message":"SIP OUT text=INVITE sip:phone-58732c@10.190.155.10:5060 SIP/2.0\r\nVia: ... hex=494e56495445..."}
```

- Same keys and the same `message` shape as stun (`SIP IN text=... hex=...`), so its replay one-liner works: `jq -r 'select(.message|startswith("SIP IN text="))|.message' t.ndjson | head -1 | sed 's/.* hex=//' | xxd -r -p`.
- Extra fields: `unit` (our SIP user), `peer` (`host:port` of the other end), `uptime_ms` (the unit's monotonic clock). The units have no real-time clock, so **there is no `timestamp` on the unit**: `scripts/sip-trace.py extract` adds one from the wall-clock start that `scripts/phone_ui.py --log` writes at the top of its log (`# started ...Z`), plus `source` (the file).
- Core: `core/sip/sip_trace.{h,cpp}` are pure functions (format, mask, escape, hex); the `UserAgent` has one hook, `setTraceSink`, called for every datagram in and out; the ESP port writes the line with `ESP_LOGI("sip", ...)`, the Linux node to stdout.
- **Cost:** the console is 115200 baud (about 11 KB/s). A message with hex is 1 to 3 KB, so a call of about ten messages takes a few hundred milliseconds of console time on the core task, which also carries audio (section 12, known risk). Keep it off in normal use; switch it on to capture a session.

Host tool `scripts/sip-trace.py` (standard library only; tests in `scripts/test_sip_trace.py`):

| Command | Does |
|---|---|
| `extract <serial.log>... -o t.ndjson` | the trace records as NDJSON with `timestamp` and `source` |
| `list <file>` | one line per message: time, unit, IN/OUT, peer, request or status line |
| `check <file>` | every record has hex, text equals the masked hex, `uptime_ms` never goes backwards (a reset in the capture) |
| `save <file> <dir> [--unit U] [--dir in\|out]` | each message's exact bytes as `NNN-<dir>-<unit>.sip` |
| `replay <file> --to host:port [--unit U] [--dir in\|out] [--speed X] [--dry-run]` | sends the recorded datagrams as UDP with the original spacing (default: the messages the unit received) |

Replay sends exactly what was recorded and rewrites nothing: the addresses inside the messages (Via, Contact, SDP) are the originals. It re-creates a call faithfully against the unit that received it, or a stand-in on the same addresses; delivering to a different address needs a stand-in that accepts those addresses. It replays signalling only, not RTP.

## 10. Discovery and multi-follower

mDNS (idea item 11):
- Service `_sip._udp` with TXT `role=leader|follower`, `name=<x>`; hostname `<name>.local`. ESP-IDF `mdns` component; Linux: avahi or a small responder.
- Leader is also always reachable at its fixed `.1`, so a call never depends on mDNS. mDNS is for names and for followers finding each other.
- Caveat: multicast on an AP is sent at a low rate and can be lost to power-saving clients. Treat mDNS as best effort, with the `.1` fallback and a leader-served peer list (small SIP OPTIONS/NOTIFY or a tiny UDP "who is here" message) as a second path.

Multi-follower (placeholder):
- `PeerDirectory`: id, name, IP, state; fed by DHCP leases and mDNS.
- `ConferenceBridge` interface: `addLeg`, `removeLeg`, `mix`. v1 implementation absent; the interface and a stub exist.
- Intended design: leader hosts the bridge (each follower sends one RTP stream to the leader; the leader sends back N-1 mix), because a full mesh multiplies Wi-Fi traffic and CPU.
- Config `max_followers` bounds AP clients (ESP32 AP default limit 4, hard limit about 10).

### Unit names (SIP user)

The SIP user (From, Contact, mDNS `user=`) is stable and self-assigned, never leader-assigned: the leader
can change at any time and an identity must not change with it. Order: a name stored on the unit
(NVS, set over USB by `scripts/provision_name.py`), else `sip.user` from the Lua config, else
`phone-<last 3 MAC bytes>`, which is also the mDNS host label and so unique without coordination.
The incoming request's user part is not checked (a call to any user on the unit's address rings it).
The screen shows the caller by user name, without `sip:`, the default port or URI parameters.
A leader-assigned slot number ("Phone 2") is possible later as a label only, kept in NVS by each
follower so it survives a leader change; it needs mDNS name-conflict handling first.

## 11. Security notes

- Hidden SSID only reduces noise; it is not a secret. Security comes from the PSK.
- A PSK in a shared read-only image is the same on every unit. Mitigations: PSK overridable from `/runtime/config` and a per-device provisioning step in manufacturing; ESP32 flash encryption and secure boot for production.
- Lua is sandboxed (section 6); the runtime directory is the only writable input and is size-capped.
- SIP/RTP are plaintext (SRTP, SIPS are future work). Acceptable for a private net, noted.
- Do not log the PSK.

## 12. Test strategy

| Level | Tool | What |
|---|---|---|
| Unit | GoogleTest + fakes + fake clock | config, watcher logic, role state machine, subnet selector, SIP parser/transactions, RTP/jitter |
| Property/randomised | gtest loops | 1000 randomised boot orders => one leader |
| Integration (container) | compose: leader, follower, follower2 | election, IP plan, mDNS, call, tone with loss/latency thresholds, reload of config while running, leader kill and re-election |
| Interop | `stun` softphone container | call both directions |
| Hardware | checklist script | Wi-Fi join time, call quality, 24 h soak |

### Known risk: audio shares the core task

Today the ESP32 build has three tasks (`core`, `ui`, `serial`), all created with `xTaskCreate`, so none is pinned to a CPU. There is **no separate audio task**: `MediaSession::tick()` (capture, RTP send, playout) and the ring tone run inside `coreTask`, in the same loop as SIP, mDNS, the role controller and config reloads.

- **What protects audio now.** The loop sleeps at most 20 ms and wakes earlier for the next 20 ms frame. The I2S DMA ring holds about 80 ms per direction (4 x 160 samples), and a stall of more than ten frame times resets the media timer instead of sending a burst.
- **The risk.** Anything in the loop that takes longer than the DMA ring can cover (roughly 80 ms) makes a gap in the call: a Lua config reload, NVS or flash writes, or a burst of SIP or mDNS work. Wi-Fi events run on the driver's own task and may compete for the same core, because the core task has no affinity.
- **Not measured.** Loop iteration time on the real chip is unknown; nothing here has run on hardware.
- **Mitigation if needed (Phase 11, after step 8 of BUILD.md section 6 and the soak test).** First measure the worst loop time and count audio gaps. Then, in order: shorten or defer the slow work in the loop; pin `coreTask` to the non-Wi-Fi core with `xTaskCreatePinnedToCore`; or move `MediaSession` into its own task on that core. The last one is a real design change: the call manager, UA and audio task would exchange events through queues (as the Wi-Fi event queue does), and the portable core must stay free of thread code.

Build/test always through the container (Podman first, then Docker), never on the macOS host.

## 13. Open questions

1. (Decided) ESP32-WROOM-32 with an I2S mic (INMP441) and an I2S amplifier (MAX98357A), no codec chip; parts and proposed pin map in [HARDWARE.md](HARDWARE.md).
2. (Decided) No uplink in v1; revisit for OTA/NTP.
3. Reuse `stun` SIP code on the chip, or keep sip-lite? (Plan decision B.)
4. (Decided) v1 has a green CALL button, a red END button, a ringer, a small status screen and a 5V toy battery (section 9a). Screen: SPI LCD (decided; `Display` port uses an SPI driver, backlight dimmed/off after `backlight_s`). Battery: 4xAA (decided): 3.3V buck regulator (not an LDO), coarse battery level from voltage (flat discharge curve), see 9a sizing; pins are board-specific.
5. (Decided) Conference mixing is later.
6. (Decided, 2026-12-15) The LCD is selectable: a port-internal `Panel` interface below the unchanged `hal::Display`, chosen by Lua `display.driver` (section 9a.1); no hardware auto-detection in v1. Decided 2026-12-15: the ILI9341 is an in-tree panel (`lcd_panels.cpp`, init table over the esp_lcd SPI panel-IO), so no network fetch is needed in the container build; and `display.driver` is the only key, because geometry, orientation and inversion are per-driver defaults (the optional `width`/`height`/`rotation`/`invert`/`spi_mhz` overrides listed in 9a.1 are not implemented; an unknown `display.*` key is rejected). The ILI9341 is used in landscape, 320x240 (the first try assumed 240x320 portrait and left a noisy strip of unwritten memory on the right). Implemented: `esp::Panel` (`panel.h`), `TextScreen` (`text_screen.{h,cpp}`, host tested), `St7789Panel` and `Ili9341Panel` (`lcd_panels.{h,cpp}`).
