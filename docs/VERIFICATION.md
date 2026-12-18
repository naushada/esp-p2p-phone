# Hardware verification log

What was checked on real boards, with which build, what was seen, and what was found and fixed. Add a
dated entry for each session; keep the raw serial captures next to it in `docs/verification/<date>/`
(colour codes stripped). The step numbers are those of [BUILD.md](BUILD.md) section 6. Nothing here
is a claim about steps that are not listed as passed.

## Bench

| Item | Value |
|---|---|
| Host | macOS, `esptool` 5.7.0 from Homebrew (its own Python has pyserial); build and tests in Podman |
| Boards | 3 x ESP32-WROOM-32 devkit (USB-C, CP2102); 2 in use so far |
| Chip | ESP32-D0WD-V3, revision v3.1, 40 MHz crystal (Secure Boot V2 possible, see SECURITY.md) |
| Flash | 4 MB, DIO, 40 MHz; plain firmware (no eFuse burned, flash encryption off) |
| Parts on the bench | 2.8" 240x320 ILI9341 LCD with XPT2046 touch (wired on a breadboard since 2026-12-18), INMP441 microphone (wired, **no data**, see 2026-12-18), MAX98357A amplifier with an 8 ohm speaker (wired, **tone audible**) |

| Board | Serial port (Mac) | Wi-Fi STA MAC | Unit name | AP BSSID (MAC + 1) |
|---|---|---|---|---|
| 1 | `/dev/cu.usbserial-0001` | `b8:bb:11:5a:0d:94` | `phone-5a0d94` | `b8:bb:11:5a:0d:95` |
| 2 | `/dev/cu.usbserial-3` | `b8:bb:11:58:73:2c` | `phone-58732c` | not seen |

Both CP2102 chips report USB serial `0001`; macOS numbered the second port `-3`. A board plugged in
through a hub took several seconds to show up; check `ls /dev/cu.usb*` again before concluding it is dead.

## Bring-up status (BUILD.md section 6)

| # | Step | Status | Evidence |
|---|---|---|---|
| 1 | One board, power and boot | **Pass** (both boards) | 2026-12-15, `0.1.0-plain.51+1ae3a99.dirty`, `reset reason power-on, 0 abnormal in a row`, factory-key warning, `unit name: phone-xxxxxx` |
| 2 | Pair key and unit names | **Pass** for the key (no unit names set) | Both boards: `P2P-PSK-OK status set`, then `pair key loaded from the secure store`, no factory-key warning, leader/follower and mDNS as before (`04-*`) |
| 3 | One board becomes leader | **Pass** | `state=leader peers=0`, `SIP ready ip=10.190.155.1 port=5060` about 2 s after boot |
| 4 | Second board joins | **Pass** (after fix F2) | Board 2: `state=follower peers=1`, `SIP ready ip=10.190.155.10`; board 1: `peers=1` |
| 5 | mDNS discovery | **Pass** (after fix F1) | `mdns peer + name=phone-58732c.local ... role=follower` on board 1 and `... phone-5a0d94.local ... role=leader` on board 2 |
| 6 | UI over serial (`phone_ui.py`) | **Pass** (both boards) | `Connected --%` / `Ready` / `Press CALL` on both after boot (`--%`: no battery wired); `PEERS phone-xxxxxx=sip:...` event on each board (`05-*`) |
| 7 | A signalling call | **Pass** for four scenarios (see below); busy not tested | Ringing, In call with a running timer, Ended, back to Ready; no audio parts wired (`05-*`) |
| 8 | Real hardware (buttons, LCD, battery, audio) | **Partly done**: LCD, touch and speaker output pass; mic fails; buttons, battery divider, call audio not tested | ILI9341 text screen (2026-12-15 and again on the breadboard 2026-12-18); touch tap places a call (calibration unmeasured); a 440 Hz tone through `EspAudio` is audible (after F3); mic data line stuck high (2026-12-18) |
| 9 | Soak | Not done | |

## 2026-12-15

### Session summary

Two boards flashed with the plain firmware, brought up to one leader plus one follower that discover
each other over mDNS. Two firmware bugs found on the boards and fixed; a configurable 2.4 GHz channel
and country added and checked with a non-default value.

### Findings

| ID | Symptom on the board | Cause | Fix | Verified |
|---|---|---|---|---|
| F1 | After `SIP ready`-stage start, the log fills with `mdns socket: SO_REUSEPORT: Protocol not available` about every 21 ms; no `mdns peer` ever | The ESP32 build reuses the Linux `MulticastSocket`; lwIP defines `SO_REUSEPORT` but does not implement it, and the code treated the failure as fatal. The failed start was also retried on every pass of the core loop | `835b73f`: skip `SO_REUSEPORT` on `ESP_PLATFORM`; retry a failed call-stack init no sooner than every 2 s | Boot log with no mDNS errors; `mdns peer` lines both ways |
| F2 | Both boards become leader with the same address `10.190.155.1`; the second board never joins; neither leader yields (60 s watched) | A scan over all 13 channels can take up to about 3.9 s, longer than `scan_ms` (3 s). The deadline fired, the next scan began, and the first scan's late `ScanDone` was taken as the second scan's (empty) answer | `1ae3a99`: scans probe only the AP channel (about 300 ms); at the deadline the scan is stopped and no new scan starts until its `ScanDone` arrives or a 500 ms grace passes; scan start, duration and results are logged | Board 2 log: `scan done: status=0, 1 result(s) in 306 ms`, `ssid='p2p-phone-net' ch=6`, then `state=follower` |
| F3 | `flash-esp32.sh` failed with "could not find the flash encryption counter" | BSD `sed` on macOS has no `\|` in basic regular expressions; the script also called `python3 -m esptool`, which the Homebrew install does not provide | `835b73f`: `sed -E`; use the `esptool`/`espefuse` commands when installed | Dry run and real flash on both boards |

| F4 | `provision-pair.sh` printed `P2P-PSK-OK status unset (it restarts now)` and `unit after restart: ... unset` for board 2, as if the key was not stored | `provision_psk.py` waited for any line starting `P2P-PSK-OK`, so a late `P2P-PSK-OK status ...` answer to an earlier status request was taken for the answer to the SET command. The key had in fact been stored (`--status` showed `set`) | Wait for `P2P-PSK-OK set` / `P2P-PSK-OK cleared` exactly; wait 3 s for the restart | Re-sending to board 2: `unit: P2P-PSK-OK set`, `unit after restart: P2P-PSK-OK status set`, exit 0 |

Captures: `docs/verification/2026-12-15/01-*` are the F2 failure (build `0.1.0-plain.48+eb24a06.dirty`,
before the scan fix: both boards reach `state=leader`); the F1 error spam was seen on the first boot
of `0.1.0-plain.34+8aa6bbc.dirty` and was not saved.

### Runs with the fixed build

| Capture | Config | What it shows |
|---|---|---|
| `03-default-config-*` | No country, no channel (defaults) | `wifi channel 6 (country -)`; board 1 leader, board 2 follower, mDNS both ways |
| `02-country-IN-channel-11-*` | `network.country = "IN"`, `network.channel = 11` baked into `config/etc/network.lua` for this one run | `wifi:(2.4G)set country: cc=IN`; `wifi channel 11 (country IN)`; scans on `channel=11`; board 2 found the AP at `ch=11`; follower joined |

The `IN`/`11` run used a temporary change of the baked-in defaults; the committed defaults are
`country = ""` and `channel = 0`, and the boards were re-flashed with them afterwards.

### Pair key (step 2)

One 40-character key generated by `scripts/provision-pair.sh bench` (kept in the git-ignored
`dist/provision/bench/psk.txt`, mode 600, never printed or committed) and sent to both boards over
USB; the same key on both is what lets them join. Run as
`PATH=/opt/homebrew/opt/esptool/libexec/bin:$PATH scripts/provision-pair.sh bench <port1> <port2>`,
because that is the Python with pyserial on this Mac. No unit names were set, so the units stay
`phone-5a0d94` and `phone-58732c`. The plain firmware keeps the key in ordinary NVS (encrypted only
in the secure flavor); it has to be sent again after `erase_flash`. Not checked: that a board with a
different key is refused (a third board is available for that).

### Serial UI and calls (steps 6 and 7)

Driven with `scripts/verify-calls.py` (which resets both boards, opens `phone_ui.py --plain` on each, sends
the key presses at fixed times, and records a transcript plus each board's raw serial log). Build
`0.1.0-plain.51+1ae3a99.dirty`, pair key set, defaults (channel 6), no audio parts, no LCD, no battery.
The same four scenarios were run three times (the first through a throwaway copy of the same driver) with
the same result each time; `05-calls-transcript.log` and the two `05-calls-*.raw.log` files are the third
run, `05-calls-transcript-first-run.log` the first.

| Scenario | Caller screen / event | Callee screen / event | Result |
|---|---|---|---|
| 1. B1 calls, B2 answers after 3 s, B1 hangs up after 6 s | `Calling`, then `In call 0:00 ... 0:05`, then `Ended / finished`, then `Ready` | `Ringing / phone-5a0d94`, then `In call / phone-5a0d94 0:00 ...`, then `Ended / peer hung up`, then `Ready` | Pass |
| 2. B1 calls, cancels after 2.5 s | `Calling`, `Ended / finished` | `Ringing`, then `Ended / cancelled` | Pass |
| 3. B1 calls, B2 declines after 2.5 s | `Calling`, `Ended / declined` | `Ringing`, `Ended / finished` | Pass |
| 4. B2 calls, B1 answers, B2 hangs up (the other direction) | as scenario 1, roles swapped | as scenario 1, roles swapped | Pass |

Both screens return to `Ready / Press CALL` about 3 s after every call. The call set-up worked with no
microphone or speaker wired, so BUILD.md section 6 step 7's "wire the audio first" caveat did not apply here.

Observations (not failures, not investigated):
- The firmware does not log SIP messages: the raw logs hold the boot log, Wi-Fi scan lines and the `UI-EVT`
  / `UI-SCREEN` lines only. A SIP trace would need extra logging in the firmware.
- While `Calling` the caller's third row is empty, and during `In call` it shows only the timer; the
  callee's rows show the caller's name. Decide whether the caller should show the callee's name too.
- One earlier run of the driver (no reset at port open) began with about 5,800 repeated, truncated
  `... result(s) in 303 ms` fragments within 0.5 s, faster than a 115200 baud line can carry, so a reading
  artifact of that run and not board output. It was not reproduced in three later runs with an explicit
  reset first, and that capture was discarded; the cause is unknown.

### SIP trace log (DESIGN 9d)

Added `log.sip_trace` / `log.sip_hex` (one JSON line per SIP datagram, text plus optional exact hex, the
stun record format) and `scripts/sip-trace.py` (extract, list, check, save, replay). For this run the two
keys were baked in as `true` (a temporary change of `config/etc/log.lua`; the committed defaults are
`false` and the boards were re-flashed with them afterwards: no `"module":"sip"` lines, pair and mDNS as
before). Build `0.1.0-plain.54+3297500.dirty`; the four call scenarios of the previous section were
driven again with `scripts/verify-calls.py`.

| Check | Result |
|---|---|
| Calls with the trace on | Same screens and events as without it; no extra failures |
| Records captured | 22 on each board, 44 in all (`06-sip-trace.ndjson`) |
| `sip-trace.py check` | `44 record(s), 0 problem(s)`: every record has hex, every text equals its hex with digest responses masked, `uptime_ms` never goes backwards |
| Call flows seen | Answered: `INVITE`, `180 Ringing`, `200 OK`, `ACK`, `BYE`, `200 OK`. Cancel: `INVITE`, `180`, `CANCEL`, `200 OK`, `487 Request Terminated`, `ACK`. Decline: `INVITE`, `180`, `603 Decline`, `ACK`. Reverse direction as the answered call. Each message appears once on the sender and once on the receiver |
| Replay | The 11 messages board 2 received, replayed with `sip-trace.py replay --unit phone-58732c --dir in` to a UDP socket on loopback: 11 datagrams, byte-identical to the recorded hex |

Captures: `06-sip-trace-board{1,2}-*.raw.log` (serial logs, each with a `# started` wall-clock line),
`06-sip-trace-transcript.log` (key presses, screens, events), `06-sip-trace.ndjson` (the 44 records with
`timestamp` and `source`).

Things to know when reading them:
- The `timestamp` is when the Mac read the line from the serial port, not when the unit sent or received the
  message, so the two boards' stamps for the same message differ by up to about 0.2 s (serial buffering).
  Use `uptime_ms` for the spacing inside one unit; the boards' uptime clocks are not synchronised with each
  other.
- The hex is unmasked by design (no digest authentication is used today, so nothing secret appears).
- Cost: the console is 115200 baud; with hex the 22 messages of four calls made about 38 KB per board.
  Not measured: whether the console time delays audio on the core task once audio is wired.
- Not done: replaying a call into a board over Wi-Fi (the Mac is not on the boards' hidden network), and
  shipping the NDJSON into Elasticsearch. The replay was checked on loopback and byte for byte only.

### LCD: 2.8" ILI9341 (Phase 10b, step 8 in part)

One ESP32 board with the module wired as in HARDWARE.md, `display.driver = "ili9341"` baked in for the
run (a temporary edit of `config/etc/ui.lua`; the committed default stays `st7789`). Photos were taken by
the user and are not stored in the repo.

| Check | Result |
|---|---|
| Boot log | `lcd: ILI9341 ready` (no read-back on this module, so this only says the commands were sent) |
| First build (assumed 240x320 portrait) | Text readable, upright, white on black, so colour order and inversion are right. A noisy light-blue strip, about a quarter of the width, down the right edge: the screen is 320 across by 240 up, and only 240 columns were ever written |
| Fix | Panel declared 320x240; 12 text-screen tests cover that geometry (528 host tests pass) |
| Second build, photographed | No strip; rows "Connected --%", "Ready", "Press CALL" white on black, upright, not mirrored, all on screen |
| Backlight | Turns off after `ui.backlight_s` (10 s) and on again at a key press (END injected over the serial UI, as the buttons are not wired on this bench) |

Not verified: the ST7789 screen is unchanged (no such panel on the bench); touch (not used); the backlight
current; the two buttons; looking at the screen for a long time (burn-in is not an issue on LCD, but
flicker at low brightness was not looked for).

### Build and test evidence for these runs

Podman firmware build green (`0.1.0-plain.51+1ae3a99.dirty` for the runs above; the working tree held the
channel/country change, committed afterwards); 506 host tests passing (516 after the SIP trace work, plus 10
Python tests in `scripts/test_sip_trace.py`); two-container rig passing
(`RIG PASS`, calls in both directions with 160/160 packets). The log lines of F2 are checked by unit
tests on the fake Wi-Fi (stale-result and stop-handshake cases in `test/role_controller_test.cpp`).

### Not verified yet

- A simultaneous start where both boards really become leader and the tiebreak makes one yield: in the
  captures the boards started about 1.4 s apart, so one joined instead. Covered by unit tests only.
- `esp_wifi_scan_stop()`: whether it posts its own `SCAN_DONE` is not documented; the controller waits
  at most 500 ms either way. No scan overran in these runs, so this path did not run on hardware.
- A follower whose `network.channel` differs from the leader's: its scan finds nothing and it becomes a
  second leader. Both units need the same value (see DESIGN 5 and 6).
- Unit names, a negative key test (a board with another key must not join), a call to a unit already in a call (busy, needs a third unit), volume holds, the LCD, audio, battery, and the soak.

### How to add the next entry

1. Note the build id (`firmware ...` line in the boot log) and the config in effect.
2. Save the serial capture: `sed 's/\x1b\[[0-9;]*m//g'` over the raw log into `docs/verification/<date>/`.
3. List what passed, what was found (with cause and fix commit) and what was not checked.

## 2026-12-18

Board 1 (`phone-5a0d94`, `/dev/cu.usbserial-0001`) on a breadboard: ILI9341 + XPT2046 module and INMP441 mic wired,
the MAX98357A amp and an 8 ohm speaker wired later in the session, buttons and battery divider not wired. Board 2
(leader `phone-58732c`, AP BSSID `b8:bb:11:58:73:2d`) was on the air but not on a USB port of the Mac, so only
board 1's log was read until late in the session, when board 2 appeared as `/dev/cu.usbserial-3` (after cable and
port changes) and was driven over serial; it was never flashed. Captures in `docs/verification/2026-12-18/` (colour
codes stripped): `01-*` and `02-*` board 1 with touch on (a tap that placed a call, later taps), `03-*` the ring-tone
call from board 2's side, with `call-flow-ring-call.md` next to it; `04-*` and `05-*` the answered call, both boards (`04-*` is
cleaned: only the ESP-IDF log and `UI-` lines are kept, the raw capture began with reset-time noise and a repeated boot fragment) (the flow of that call, step by step, with what was observed and what is only read from the code). The mic, speaker and probe runs were read live and are not saved; the numbers quoted below are
copied from them. The user's photos are not stored in the repo.

**Builds.** Clean `0.1.0-plain.72+0408230` for the display check (rebuilt because `dist/esp32` dated from 15 Dec,
before the ILI9341 default). For touch, `0.1.0-plain.72+0408230.dirty`: a bench-only edit of `config/etc/ui.lua`
(`touch = { enabled = true }`, restart-only; the committed default stays off, not committed). For the mic and
speaker checks, temporary bench tasks in `main.cpp` (a mic-level logger, then a tone generator); all removed before
the commit. Flashed with
`scripts/flash-esp32.sh /dev/cu.usbserial-0001 plain`; the pair key in NVS survived the reflash.

| Check | Result |
|---|---|
| Boot, follower join, mDNS | Pass: `state=follower peers=1`, `SIP ready ip=10.190.155.10`, `mdns peer + name=phone-58732c.local ... role=leader` |
| ILI9341 text on the breadboard | Pass after a wiring fix. First run: `lcd: ILI9341 ready`, backlight on, screen blank (the log cannot show this: no read-back). Reseating the jumper plugs on the breadboard fixed it; rows `Connected --%`, `Ready`, `Press CALL` photographed. Cause was a poor contact; which wire was not identified |
| Backlight | Off after 10 s as configured; a touch wakes it (`UI-BACKLIGHT on` after each `touch raw`) |
| XPT2046 chip | Boot diagnostic read all zeros (`z1=0 z2=0`) before the reseat and a healthy `z1=0 z2=4085 x=4095 y=4095` after it. As before, a wiring contact, not firmware |
| Touch tap to call | Pass: `touch raw x=1025 y=1025`, then `UI-EVT RINGING` and the screen `Calling` (the leader answered 180) |
| Touch zones | Measured raw values: three taps at y 627-656 (x 1053-3080) each placed a call (CALL half); taps at y 3163-3477 (x 847-3347) woke the screen or ended a call (END half). The call placed after `touch raw x=3080 y=627` ended `UI-EVT ENDED finished` after an END-half tap and `UI-EVT ENDED not answered` when left alone |
| Touch hold | The user saw `Volume UP` on holding or dragging in the CALL zone; not in a captured log. Nothing audible yet |
| Call to the leader | Stayed at `Calling` while the leader did not answer. The user then saw the screen end the call with "No answer" (read from the screen; **not in a saved capture**, so the exact `UI-EVT ENDED` text and the timeout length are not recorded). An earlier attempt ended `UI-EVT ENDED failed` (seen in the log, not saved); its cause was not established |

| Mic (INMP441), level logger | **Fail; cause found, not fixed: a short between the SD and VDD pads of the mic module.** The I2S input opens and delivers 8000 samples/s (the clock lines work), but every second reads `rms=0 peak=1 dc=-1`, speech or not. With no I2S clock, GPIO 33 read high on 100 of 100 samples even with the pull-down on. A GPIO 32 test (the mic's VDD wire on GPIO 32, driven low then high; SD on GPIO 33; [log 06](verification/2026-12-18/06-mic-sd-vdd-probe-board1-phone-5a0d94.log)) separated the causes: with GPIO 32 and 33 open, GPIO 33 read 0 of 100 whatever GPIO 32 did; with the two wires on the pins and the mic end loose, 0 of 100; with the wires on the mic's VDD and SD pins and nothing else, GPIO 33 followed GPIO 32 (0 of 100 low, 100 of 100 high) in three rounds. The mic was lying on paper, not in the breadboard. So the short is on the module. A close-up of the solder side (user's photo, not saved in the repo) shows a thin strand of metal curving from the VDD joint to the SD joint, probably left over from soldering. Not removed yet (no tweezers or iron at hand), so the mic is **not retested**. Not proven that the strand is the whole fault |
| Speaker (MAX98357A, 8 ohm) | **Pass after a firmware fix (F3).** A raw stereo I2S tone on BCLK 27 / LRC 14 / DIN 13 was heard. The phone's own mono output was silent. After `slot_mask = I2S_STD_SLOT_BOTH` on the speaker channel in `esp_audio.cpp`, three 2 s 440 Hz beeps through `EspAudio` (mono, 8 kHz) were heard, with the same wiring and tone code. The user was asked whether anything else changed on the amp between the runs; no answer recorded |
| Incoming call and ring tone on board 1 | **Pass.** Board 2 (`phone-58732c`, serial UI key `CALL`) called board 1: board 2 logged `UI-EVT RINGING`, `Calling`, then `ENDED not answered` (nobody answered); the user heard the ring tone from board 1's speaker and saw `Ringing` on board 1's screen. Board 1's own log was not captured for this call: opening its serial port resets it. The call was not answered, so call audio is still untested |
| Answered call, both boards, scripted | **Pass** (signalling and audio path). Both boards reset together and showed `Ready`; board 2 pressed CALL over the serial UI, board 1 logged `UI-EVT INCOMING sip:phone-58732c@10.190.155.10:5060` and `Ringing`, and 5 s later answered the same way. Both reported `UI-EVT CONNECTED`, counted `In call 0:00` to `0:15`, and neither hung up by itself (a failed audio open would have ended the call at once, `CallManager::onEstablished`). Board 2 pressed END: `ENDED finished` there, `ENDED peer hung up` on board 1, both back to `Ready`. No warning or error lines. The user heard the call audio from board 1's speaker. Not shown: speech in either direction (board 1's mic fails; board 2 has no mic wired as far as is known), RTP packet counts, audio quality; what was heard (silence, hiss, tone) was not recorded. Board 1 became the leader (`10.190.155.1`) because it booted first |
| Battery readout | Fault found, not fixed: with no divider wired, GPIO 34 floats; when the amp started (the tone test) the screen went from `--%` to `Battery empty 0%!|Shutting down`, which sends `HANGUP` and `QUIT` to the core. The "no battery wired" guard (`ui/ui_controller.cpp`, reading below `kNoBatteryBelowMv`) is crossed by noise on the unconnected pin. It did not recur in the next run, but came back at boot with the committed build (`Battery empty --%|Shutting down` straight after `Ready`, nothing else changed). Grounding GPIO 34 with a jumper (the level the 100 kohm leg of the real divider gives) removed it: the screen stayed on `Ready` for 75 s. Open: a config key or a sturdier "no sensor fitted" rule, and a line in HARDWARE.md for benches without the divider |

**F3: the speaker was silent through the phone's audio path.** `EspAudio::open` set the speaker channel to mono with
the default left-only slot mask. On this amp board, with SD open, the other channel is selected, so nothing came
out. Fix: send the mono sample on both slots. The 540 host tests pass (the file builds only in the ESP32 firmware, so
the host tests do not cover it); the effect was confirmed by ear on the bench.

**Found and open.** The touch calibration is the default and unmeasured: one `x=1025 y=1025` sample and the y split
above are all there is. `UI-BACKLIGHT off` is printed in floods (hundreds of lines in 8 s) while the screen is
off, not investigated. An END key sent over serial once produced no `UI-BACKLIGHT on` line, not explained.

**Roles and board 2.** Opening board 2's port reset it, and after that board 2 joined as a follower of board 1: the leader
and follower roles changed during the session (`mdns peer + name=phone-5a0d94.local ... role=leader` in board 2's log).
Board 2 ran an older build, `0.1.0-plain.54+3297500.dirty` (15 Dec), whose default display is the ST7789 (`lcd: ST7789 ready`);
that is probably why it showed nothing on a screen, not established. It was then flashed with `0.1.0-plain.75+ce14bf6` (boot checked:
pair key and unit name kept, follower, mDNS saw board 1, `lcd: ILI9341 ready`); whether a panel is wired to it was not checked. Earlier attempts to call board 1 from the leader
by touch produced no `INCOMING` event on board 1 (the leader's screen was dark and its port was not available).

**Not verified.** Speech in either direction (the answered call itself passed, see above); the mic (fails on a SD-to-VDD short, see above; no retest); the two buttons; the battery divider; touch
calibration beyond the zone split above; the second board over USB; the soak.

