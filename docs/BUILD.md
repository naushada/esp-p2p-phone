# Build, test and run: step by step

Everything runs in containers (Podman first, Docker as the fallback). Nothing compiles on the
host. Commands are run from the repository root.

## 0. What you need

- Podman (`brew install podman`, then `podman machine init && podman machine start`) or Docker.
- For flashing only: `esptool` on the host (`brew install esptool`, which includes pyserial, or `python3 -m pip install esptool`). The flash script uses the `esptool` and `espefuse` commands if they exist, else `python3 -m`.
  That is a flashing tool, not a compiler.

## 1. Unit tests (host code, GoogleTest)

```sh
scripts/build-test.sh
```

Builds `Dockerfile` (Debian + GCC 12, `-Wall -Wextra -Wpedantic -Werror`) and runs `ctest` as
part of the image build. It succeeds only if every test passes; the last lines show
`100% tests passed`. First run takes a few minutes; later runs reuse cached layers.

## 2. Two-container rig (election, Wi-Fi emulation, SIP, RTP, mDNS)

```sh
scripts/rig-test.sh
```

Builds `Dockerfile.rig`, starts two `phone-node` containers on one bridge network, waits for one
leader and one follower in the same subnet, then runs four calls (each way, by `.local` name, and
`CALL -`) and checks packets received, tone frequency, mDNS discovery and the UI-protocol events.
It ends with `RIG PASS` (exit 0) or `RIG FAIL: <reason>` plus the container logs.
Takes about a minute after the image is built.

## 2a. Per-pair Wi-Fi key and unit names

Before giving units to anyone, give each pair its own key, sent over USB to each board, and each unit
a name:

```sh
scripts/provision-pair.sh home /dev/cu.usbserial-1=kitchen /dev/cu.usbserial-2=hall
```

(`pip install pyserial` on the Mac first, or put the Python of a Homebrew `esptool` first on the PATH: `PATH=/opt/homebrew/opt/esptool/libexec/bin:$PATH scripts/provision-pair.sh ...`; the boards must already be flashed.) The key is stored in
NVS, encrypted in the secure flavor, and has to be sent again after `erase_flash` or a switch between
plain and secure (docs/SECURITY.md). The name is optional.

**Unit names.** A unit's name is its SIP user: it is in the From of its calls, advertised over mDNS
(`user=`), and shown on the other phone's screen ("kitchen" instead of an address). It is stable and does
not depend on which unit is leader. The unit picks it in this order:

1. the name stored on the unit (`=<unit-name>` above, or `scripts/provision_name.py <port> <name>`),
2. `sip.user` from the Lua config, if set,
3. `phone-<last 3 MAC bytes>`, for example `phone-a1b2c3` (the same label as its `.local` name).

Names are letters, digits and `-`, 1 to 24 characters, not starting with `-`. Two units with the same
name are not prevented: give each a different one. `scripts/provision_name.py <port> --status` shows
the stored name and `--clear` removes it. The boot log prints `unit name: ...`.

## 2b. Interop with the stun project's SIP client

Checks that our phone and the independent `sip-client` from the sibling `stun` repository (sofia-sip
and oRTP) can call each other. One phone container becomes leader; a `stun` container takes an address
in the leader's subnet; the `stun` client calls the phone (A), then the phone calls it (B).

```sh
(cd ../stun && podman build -t stun-sip:interop .)    # once; builds the stun client image
scripts/interop-stun.sh
```

(The first command only builds an image from the `stun` repo's own Dockerfile and tags it
`stun-sip:interop`; it changes nothing in that repo and leaves your `sofia:latest` alone.)
It ends with `INTEROP PASS`: both calls set up, the phone measured 440 Hz from the `stun` tone, the
`stun` client's recording of the phone's audio is 440 Hz for about 4 s, and each call ended cleanly.
Config for the `stun` side is `test/interop/stun-sip.lua` (direct calls, no registrar, no STUN server,
`media_addr` set to the container's address because the default 127.0.0.1 only works on one host).

## 3. ESP32 firmware (build in the container)

```sh
scripts/build-esp32.sh
```

Builds `Dockerfile.idf` on `espressif/idf:v5.4` (about 3 GB image, downloaded once). It fetches
Lua 5.4.7 into the `lua` component, sets the target to `esp32`, then compiles the whole firmware
with `ninja -k 0` (so one run lists every error), builds the images and prints the size table.
The image build finishing means the firmware compiled and linked. A cold run is 10-20 minutes;
later runs are faster because unchanged layers are cached.

If it fails, the compiler errors are in the output; search for `error:` and `FAILED:`.

## 4. Get the flashable files out of the image

```sh
scripts/extract-esp32.sh
```

Copies to `dist/esp32/` (`dist/esp32-secure/` with `--secure`; see docs/SECURITY.md for the two flavors and the build id): `bootloader/bootloader.bin`, `partition_table/partition-table.bin`,
`esp_p2p_phone.bin` (the app), `rofs.bin` (the read-only config image from `config/etc`),
`flash_args` and `flasher_args.json` (offsets).

## 5. Program (flash) a board

Flashing runs on the Mac with `esptool`, because a container on macOS cannot reach the USB serial
port. Do steps 3 and 4 first so `dist/esp32/` exists.

### 5.0 Powering the board from the Mac

For all bench work (flashing, serial logs, bring-up) the board is powered by its **micro-USB** port,
straight from the Mac. No separate supply is needed. The USB 5 V goes through the board's regulator
down to 3.3 V.

**Cable.** It must be a **data** cable, not a charge-only one (a charge-only cable lights the LED but
never shows a serial port, and is the most common cause of "the board is not found"). MacBooks have
only USB-C ports, so use one of:

- a **USB-C to micro-USB** cable, or
- a USB-A to micro-USB cable with a small USB-C to USB-A adapter.

Some newer boards have USB-C instead of micro-USB: then a USB-C to USB-C cable does it. A direct
cable is more reliable than a hub for flashing.

**Check that it is powered and seen.**

1. Plug the board in: the power LED lights.
2. `ls /dev/cu.usb*` shows a port such as `/dev/cu.usbserial-0001`. That is your `PORT`.
3. LED on but no port: swap the cable (almost always the cause), then install the CP210x or CH340
   driver (5.1).

**Power budget.** The Wi-Fi radio draws peaks of a few hundred mA, which a Mac port supplies; a weak
hub or a long thin cable can cause brown-out resets (`Brownout detector was triggered` in the log;
the boot guard then delays restarts, docs/SECURITY.md). Use a direct port and a short cable.

**One power source at a time.** The finished phone runs from 4xAA through a 3.3 V buck regulator that
feeds the board's 3V3 pin (docs/HARDWARE.md). Do not connect the battery supply and USB to the board
at the same time unless the board or the battery path is protected against back-feeding: use USB for the
bench, the batteries when the phone is assembled.

A bare board is enough for the first flash and boot. The LCD, mic, amplifier and buttons can stay
unwired: the firmware logs errors for parts it cannot find (this is how the board has not been tested
yet; if it hangs or resets, keep the serial log and look at 5.8).

### Quick start: the first board

1. Get a data cable (5.0), plug in, find `PORT` (`ls /dev/cu.usb*`).
2. Install esptool: `brew install esptool` (5.1). `phone_ui.py` and the provisioning scripts need pyserial for `python3`, or run them with brew's Python: `/opt/homebrew/opt/esptool/libexec/bin/python scripts/phone_ui.py $PORT`.
3. `scripts/extract-esp32.sh` so `dist/esp32/` matches the latest build (step 4).
4. `esptool --chip esp32 -p $PORT chip-id`: note the chip revision (it decides whether
   Secure Boot V2 is possible later, docs/SECURITY.md).
5. `scripts/flash-esp32.sh $PORT plain --dry-run`, then without `--dry-run` (5.4b). Use the **plain**
   flavor first; do not burn any eFuse until the board has booted our firmware once.
6. Watch the boot (5.6): `firmware 0.1.0-plain...`, the reset reason, `mac ...`, and the warning
   that the factory Wi-Fi key is in use.
7. `scripts/provision-pair.sh test $PORT`: the next boot logs `pair key loaded from the secure store`
   (2a).
8. No LCD yet? Run `scripts/phone_ui.py $PORT` (5.6b): the screen and the two buttons on the Mac.
9. Continue with the bench bring-up order (section 6): LCD, buttons, audio; then a second board (5.7).

### 5.1 One-time setup

```sh
python3 -m pip install esptool pyserial      # flashing + serial monitor (no compiler involved)
```

Most dev boards use a CP210x or CH340 USB-serial chip. Recent macOS needs no driver for CP210x
and CH340; if `ls /dev/cu.usb*` shows nothing with the board plugged in, install the vendor driver
(Silicon Labs CP210x or WCH CH34x) and use a data-capable USB cable (many cables are charge-only).

### 5.2 Connect and find the port

1. Plug the board into the Mac with USB. Unplug anything wired to the LCD/buttons/battery while
   you flash if you see flashing errors (the pin map avoids the boot pins, but long wires can
   interfere).
2. Find the port: `ls /dev/cu.usb*` (for example `/dev/cu.usbserial-0001`). Use it as `PORT` below.

### 5.3 Check the chip answers

```sh
esptool --chip esp32 -p $PORT chip-id
```

It should print `Chip is ESP32-D0WD...` and the MAC address. If it times out, put the board in
download mode by hand: hold **BOOT**, tap **EN/RST**, release **BOOT**, then run it again.

### 5.4 First flash of a new board (erase, then write everything)

```sh
cd dist/esp32
esptool --chip esp32 -p $PORT erase_flash
esptool --chip esp32 -p $PORT -b 460800 write_flash @flash_args
```

`flash_args` lists the offsets, so you do not type them:

| Offset | File | What |
|---|---|---|
| `0x1000` | `bootloader/bootloader.bin` | second-stage bootloader |
| `0xB000` | `partition_table/partition-table.bin` | partition table (`ports/esp32/partitions.csv`) |
| `0x10000` | `esp_p2p_phone.bin` | the application |
| `0x190000` | `rofs.bin` | read-only config (`/etc/phone`, from `config/etc`) |

The `runtime` partition (`/runtime`, writable config) is not flashed; the firmware formats it on
first boot. A successful write ends with `Hash of data verified.` and `Hard resetting via RTS pin`.
If 460800 baud fails, drop to `-b 115200`.

### 5.4b Flashing with the helper script (plain or secure, any board state)

```sh
scripts/flash-esp32.sh $PORT plain --dry-run      # show the plan, change nothing
scripts/flash-esp32.sh $PORT plain
scripts/flash-esp32.sh $PORT secure --allow-efuse-burn
```

It reads the board's flash-encryption state and picks the right steps for plain-on-plain,
secure-on-plain, secure-on-encrypted and plain-on-encrypted boards. The table, and what to do with a
release-mode board, is in docs/SECURITY.md. Using it needs the flavor extracted first
(`scripts/extract-esp32.sh [--secure]`).

### 5.5 Later updates (keep the runtime config)

Skip `erase_flash` and run only the `write_flash` command. To change only the default config:

```sh
esptool --chip esp32 -p $PORT write_flash 0x190000 rofs.bin
```

To change only the application: `write_flash 0x10000 esp_p2p_phone.bin`.

### 5.6 Watch it boot (serial log, 115200 baud)

```sh
python3 -m serial.tools.miniterm $PORT 115200
```

Quit with Ctrl-] . (Alternative: `screen $PORT 115200`; leave with Ctrl-A then K.) Press **EN/RST**
on the board to see the boot from the start. You should see `mac aa:bb:...`, then
`state=scanning`, then `state=leader` or `state=follower`, then `SIP ready ip=...`.

### 5.6b The UI on the Mac (no LCD or buttons needed)

The board's UI task keeps running without an LCD, and mirrors itself to the USB serial line: the three
screen rows, the backlight, and every event from the core go out, and button presses and commands come
back in. `scripts/phone_ui.py` shows that in the terminal and takes the keys:

```sh
python3 -m pip install pyserial        # once
scripts/phone_ui.py $PORT
```

| Key | Does |
|---|---|
| `c` | green CALL, short press: call the default peer, or answer an incoming call |
| `e` | red END, short press: hang up, cancel or decline |
| `+` / `-` | hold CALL / END for 0.7 s: volume up / down (the same hold gesture as the real buttons). While the "Call who?" list is open (three or more units on the network): highlight up / down |
| `d` | dial: type a `sip:` URI (for example `sip:unit@10.0.0.2`) |
| `h` | HANGUP command |
| `r` | ask the board to repeat the current screen |
| `q` | quit |

The window shows the screen as the LCD would draw it, the last core events (`INCOMING`, `CONNECTED`,
`ENDED` ...) and the board's own log underneath, so it replaces `miniterm` (5.6): only one program can
hold the port at a time. Opening the port resets most boards, so you see a fresh boot.
`scripts/phone_ui.py $PORT --plain` prints the same as text lines and reads the same keys from stdin,
for scripts. `--log FILE` also writes every line the board sends (its own log included) with a time stamp,
to keep as a verification record (docs/VERIFICATION.md).

This runs the real `UiController` (long-press, volume, ignore window, low-battery policy), so what you
see is what the LCD will show. The formats are in `ui/remote_ui.h`. If an LCD is wired later it works
at the same time as the Mac UI. QUIT is not accepted from the serial line.

Audio is not mirrored: a call needs the mic and speaker wired, or it runs without audio.

**Try it now, with no board at all:** `scripts/ui-rig.sh` starts two emulated units in containers (a peer
that answers automatically, and one whose UI you drive) and opens this same screen on the second one.
Press `c` to call the peer (the screen goes Ready, In call with a running timer), `e` to end the call, `q`
to quit; everything is cleaned up. It uses the same `UiController` and the same serial lines as the
board, so it shows exactly what you will see on the real unit. `scripts/ui-rig.sh --plain` prints the
screen as text lines instead (useful in scripts). The rig has no battery, so it reports 100%.

### 5.7 Second board and what a good result looks like

Flash the second board the same way (5.2 to 5.4), power both, and watch both logs. Within about
15 seconds one logs `state=leader` and the other `state=follower`, both log `SIP ready` and the
two units see each other.

### 5.8 If something goes wrong

Find your symptom by stage. "Log" means the serial log (5.6) or the board-log pane of `phone_ui.py`.
Rows marked (unverified) describe what should happen but have not been run on a real board yet.

**Power and connection**

| Symptom | Cause and what to try |
|---|---|
| Red power LED lights for a moment and goes off | Power fault, not software. Try a wall USB adapter and a second cable, then a direct connection with no hub (hubs cut power on the first current spike). Nothing wired to the pins. If it still fails, the board is defective: return it (5.0). Never touch the board while it is powered. |
| LED stays on but no `/dev/cu.usb*` port | Charge-only cable (try another, ideally one that transfers files), or install the CP210x/CH340 driver (5.1). Check System Report > USB. Use `ls /dev/cu.*`. |
| Port busy / `Resource busy` | Another program holds it (`phone_ui.py`, miniterm, a provisioning script). Quit it, or find it with `lsof $PORT`. Only one program can use the port at a time. |

**Flashing**

| Symptom | Cause and what to try |
|---|---|
| `No serial data received` / `Failed to connect` | Put the board in download mode by hand (5.3: hold BOOT, tap EN, release BOOT); another cable or port; close any program using the port. |
| `A fatal error occurred: Packet content transfer stopped` | Lower the speed: `-b 115200`. |
| `flash-esp32.sh` stops with "burns an eFuse" (exit 2) | Intended. It needs `--allow-efuse-burn`. Read docs/SECURITY.md first: fuses of the secure flavor cannot be undone. |
| `flash-esp32.sh` says "release mode" (exit 3) | The board no longer accepts UART writes for either flavor. It takes only images encrypted with its own key, or OTA. |
| A board flashed earlier no longer boots after an update | The partition table moved to 0xB000. Do a full flash with `erase_flash` first (5.4). |
| The flashed firmware is not the one you just built | Run `scripts/extract-esp32.sh` (add `--secure`) after every build; `dist/` is not refreshed by the build. |

**Boot**

| Symptom | Cause and what to try |
|---|---|
| Boot loop, `Brownout detector was triggered` | Weak USB port or cable, or a weak battery: the Wi-Fi radio draws 300 to 500 mA peaks. Use a direct port and a short cable (PLAN risk table). |
| Nothing for a long time after `restart loop (n): waiting N s` | Not hung: after repeated watchdog or brown-out resets the unit waits 5, 10, 20 s ... up to 5 minutes before starting Wi-Fi (docs/SECURITY.md). Fix the cause of the resets. |
| `storage mount failed` | Reflash with `erase_flash` first (5.4). Note: this also erases the pair key and unit name; provision them again (2a). |
| `NVS unusable (...): erasing it; the pair key must be provisioned again` | Expected after switching between plain and secure or after an erase. Provision again (2a). |
| `plain build running on a chip with flash encryption active` (or `secure build, but flash encryption is not active`) | The image flavor does not match the board's state. See the matrix in docs/SECURITY.md. A secure image on a plain board is normal only on the very first boot. |
| `WARNING: the factory Wi-Fi key is in use` | Expected until you run `provision-pair.sh` (2a). |
| Nothing on the LCD (unverified) | Check wiring against `ports/esp32/components/phone/esp/pins.h` and docs/HARDWARE.md. With no LCD wired the display driver may still report success, so the log may say nothing; the log works either way and `scripts/phone_ui.py` (5.6b) shows the screen on the Mac. |
| Battery shows `--%` | Normal with no battery divider wired (a pack reading under 2.5 V is treated as "no battery"; the phone is never shut down for it). Once the divider is wired the percent appears. |

**Wi-Fi and calls**

| Symptom | Cause and what to try |
|---|---|
| Stays in `state=scanning`, or each unit becomes its own leader | The two units do not share the same pair key (one provisioned and one not, or two different pairs): both must hold the same key. Check with `scripts/provision_psk.py <port> <key-file> --status` on each. Also check both are powered and within range. |
| `SIP ready` never appears on a follower | It has not got an address from the leader's DHCP yet, or the join failed. Look at the leader's log for `peers=` and at the follower's `state=`. |
| No `mdns peer +` line | mDNS is best effort and can take a few seconds; the leader address `.1` still works for `CALL -` as a fallback. Check both units log `SIP ready`. |
| Green button does nothing | The UI ignores buttons until the core says hello and for about 1 s after a call change. Look for `Ready` on the screen (`phone_ui.py`). |
| Caller sees `Ended / busy` | The other phone is in a call (SIP 486). It does not ring. |
| `Ended / failed` | The other unit is unreachable or answered with an error; check it is on the same network and running. |

**Provisioning and the Mac UI**

| Symptom | Cause and what to try |
|---|---|
| `provision_*.py`: "no answer" | Another program holds the port, the wrong port, or firmware older than the provisioning commands. Opening the port resets the board, so allow up to 20 s. |
| `phone_ui.py` shows "waiting for the board" | Same causes. Also check the firmware is recent enough to mirror the UI (5.6b). |
| `provision-pair.sh`: units get the same key but cannot see each other | A unit was erased or reflashed after provisioning. Run `scripts/provision_psk.py <port> <key-file> --status`; if it says `unset`, provision again. |

If a step fails and the table does not help, keep the full serial log from power-up (press EN to restart
the board and capture from the start); it shows the reset reason, the unit name and every state change.

## 6. Bring-up order on the bench (PLAN, Phase 10)

Work through these in order. Each step says what you should see and what to do if you do not. None of
this has been run on a real board yet, so expect to adjust it; keep the serial log of each step.

**Before you start.** Two boards (one is enough up to step 3), data cables (5.0), the plain flavor
flashed (5.4), and `phone_ui.py` ready (5.6b). The LCD, buttons, microphone, amplifier and battery are
not needed until step 8; wiring and pins are in `docs/HARDWARE.md` and
`ports/esp32/components/phone/esp/pins.h`.

| # | Step | You should see (serial log) | If not |
|---|---|---|---|
| 1 | One board, power and boot | LED stays on. `firmware 0.1.0-plain...`, `boot: reset reason power-on, 0 abnormal in a row`, `mac aa:bb:...`, `unit name: phone-xxxxxx`, `WARNING: the factory Wi-Fi key is in use` | 5.8 Power, Flashing, Boot |
| 2 | Give the pair a key and the units names (2a): `scripts/provision-pair.sh home $PORT1=kitchen $PORT2=hall` | After the restart: `pair key loaded from the secure store` and `unit name: kitchen`; the warning is gone. Do **both** units before step 4: a unit with a different key never sees the other | 5.8 Provisioning |
| 3 | One board alone becomes leader | `state=scanning`, then `state=leader peers=0`, then `SIP ready ip=10.x.y.1 port=5060`, within about 15 s | 5.8 Wi-Fi and calls |
| 4 | Second board joins | Second board: `state=follower`, then `SIP ready ip=10.x.y.<n>` in the same subnet. Leader: `peers=1` | 5.8 Wi-Fi: scanning or two leaders |
| 5 | mDNS discovery | Both: `mdns peer + name=phone-xxxxxx.local user=<name> ip=... role=...` for the other unit | 5.8: no `mdns peer` line |
| 6 | The UI without an LCD: run `scripts/phone_ui.py $PORT1` and again for the second board in another terminal | Screen `Connected  --%` / `Ready` / `Press CALL` (`--%` because no battery is wired) | 5.8 Provisioning and the Mac UI |
| 7 | A call (no audio parts needed to test the signalling): press `c` on one; the other shows `Ringing` and the caller's name; press `c` on the other | Caller: `Calling`, then `In call` with a running timer on both; `e` ends it (`Ended`, then `Ready`). Also try: `e` on the caller before it is answered (the other shows `Ended / cancelled` and returns to `Ready`), and a call to a phone that is already in a call (`Ended / busy`). If call setup fails because there is no audio hardware, wire step 8's audio first | 5.8 Wi-Fi and calls |
| 8 | The real hardware, one part at a time | Buttons: green and red give the same results as `c` and `e`, holding CALL / END changes the volume. LCD: log `ILI9341 ready` (`ST7789 ready` if `display.driver = "st7789"`) and the same three rows as `phone_ui.py`. Battery divider: the percent appears (compare the voltage with a meter). Speaker: ring tone on an incoming call. Microphone and call audio in both directions. | 5.8 Boot; docs/HARDWARE.md |
| 9 | Leave it running | An hour idle and then a call; later the 24 h soak (PLAN, Phase 11): watch `boot: reset reason` for unexpected `watchdog` or `brown-out`, and for lost Wi-Fi | 5.8 Boot |

To capture the SIP messages of a session (one line each, replayable), set `log = { sip_trace = true, sip_hex = true }`
(DESIGN 9d), run `scripts/phone_ui.py $PORT --plain --log run.log` (or `scripts/verify-calls.py`), then
`scripts/sip-trace.py extract run.log -o sip.ndjson` and `scripts/sip-trace.py list sip.ndjson`.

Record each bench session in [VERIFICATION.md](VERIFICATION.md) (build id, config, what passed, what was found, raw captures).

**Done when** two boards call each other with real audio and both stay up for the soak (PLAN, Phase 10 exit).
If a step does not behave as described, the serial log from power-up is what I need to help.

## 7. Changing the configuration

- Defaults live in `config/etc/*.lua`; they are baked into `rofs.bin`. Change, rebuild
  (steps 3-5) and reflash.
- Runtime overrides go in the `runtime` partition (Lua files at `/runtime`), hot-reloaded within
  about a second by the polling watcher. On the Linux rig the same files go in `/runtime/config`.

## 8. Cleaning up

```sh
podman image rm esp-p2p-phone:test esp-p2p-phone:rig esp-p2p-phone:esp32   # images this repo built
rm -rf dist
```
