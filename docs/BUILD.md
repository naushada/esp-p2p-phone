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

## 2a. Per-pair Wi-Fi key

Before giving units to anyone, give each pair its own key, sent over USB to each board:
`scripts/provision-pair.sh <name> <port> [<port> ...]` (needs `pip install pyserial` on the Mac and the
boards already flashed). The key is stored in NVS, encrypted in the secure flavor. It has to be sent
again after `erase_flash` or a switch between plain and secure. Details: docs/SECURITY.md.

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
