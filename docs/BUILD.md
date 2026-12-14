# Build, test and run: step by step

Everything runs in containers (Podman first, Docker as the fallback). Nothing compiles on the
host. Commands are run from the repository root.

## 0. What you need

- Podman (`brew install podman`, then `podman machine init && podman machine start`) or Docker.
- For flashing only: Python 3 on the host with `esptool` (`python3 -m pip install esptool`).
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

(`pip install pyserial` on the Mac first; the boards must already be flashed.) The key is stored in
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
2. `python3 -m pip install esptool pyserial` (5.1).
3. `scripts/extract-esp32.sh` so `dist/esp32/` matches the latest build (step 4).
4. `python3 -m esptool --chip esp32 -p $PORT chip_id`: note the chip revision (it decides whether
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
python3 -m esptool --chip esp32 -p $PORT chip_id
```

It should print `Chip is ESP32-D0WD...` and the MAC address. If it times out, put the board in
download mode by hand: hold **BOOT**, tap **EN/RST**, release **BOOT**, then run it again.

### 5.4 First flash of a new board (erase, then write everything)

```sh
cd dist/esp32
python3 -m esptool --chip esp32 -p $PORT erase_flash
python3 -m esptool --chip esp32 -p $PORT -b 460800 write_flash @flash_args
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
python3 -m esptool --chip esp32 -p $PORT write_flash 0x190000 rofs.bin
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
| `+` / `-` | hold CALL / END for 0.7 s: volume up / down (the same hold gesture as the real buttons) |
| `d` | dial: type a `sip:` URI (for example `sip:unit@10.0.0.2`) |
| `h` | HANGUP command |
| `r` | ask the board to repeat the current screen |
| `q` | quit |

The window shows the screen as the LCD would draw it, the last core events (`INCOMING`, `CONNECTED`,
`ENDED` ...) and the board's own log underneath, so it replaces `miniterm` (5.6): only one program can
hold the port at a time. Opening the port resets most boards, so you see a fresh boot.
`scripts/phone_ui.py $PORT --plain` prints the same as text lines and reads the same keys from stdin,
for scripts.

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

| Symptom | Try |
|---|---|
| `No serial data received` / `Failed to connect` | BOOT-hold download mode (5.3); another cable or port; close any other program using the port (`lsof $PORT`) |
| Port missing | Charge-only cable, or install the CP210x/CH340 driver |
| `A fatal error occurred: Packet content transfer stopped` | Lower the speed: `-b 115200` |
| Boot loop, `Brownout detector was triggered` | Weak USB port/cable or battery; the Wi-Fi radio draws 300-500 mA peaks (use a powered port; PLAN risk table) |
| `storage mount failed` in the log | Reflash with `erase_flash` first (5.4) |
| Nothing on the LCD | Check wiring against `pins.h`; the log still works without it |

## 6. Bring-up order on the bench (PLAN, Phase 10)

1. Serial log appears: `mac ...` then `state=...` lines.
2. One board logs `state=leader`, the other `state=follower` (Wi-Fi AP + STA join).
3. `SIP ready ip=...` on both (DHCP on the follower worked).
4. mDNS: each unit's peer list fills (visible once the UI/`CALL -` works).
5. Press green CALL on one board: the other rings; answer with green CALL.
6. Real audio through the INMP441 and MAX98357A; hold CALL/END for volume.

Wiring and pins are in `docs/HARDWARE.md` and `ports/esp32/components/phone/esp/pins.h`.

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
