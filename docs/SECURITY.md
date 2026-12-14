# Security and hardening (Phase 11)

## Wi-Fi key per pair

Every unit ships with the same placeholder key (`change-me-in-factory`) in the read-only image, so
any unit can join any other unit's network. The firmware logs a warning at boot while it is in use.

Give each pair its own key. It is generated on the host and sent to each unit over its USB serial
port; the unit stores it in NVS and restarts. In the secure flavor that NVS is encrypted (the
encryption keys live in the `nvs_keys` partition, which flash encryption protects), so the key
cannot be read back out of the flash. In the plain flavor it is stored unencrypted.

```sh
python3 -m pip install pyserial                       # once, on the host
scripts/provision-pair.sh kitchen /dev/cu.usbserial-0001 /dev/cu.usbserial-0002
```

- It generates `dist/provision/kitchen/psk.txt` (40 random characters, mode 600, git-ignored), then
  sends it to every port you list. Both units of a pair must get the same key.
- To add a unit later, run it again with the same name and the new port: the existing key is reused.
  Without a port it only generates the key file.
- Per unit it waits for the board to boot, sends the key, waits for the restart and checks that the
  unit reports the key as set. `scripts/provision_psk.py <port> <key-file> --status` (or `--clear`)
  queries or removes it. The key is read from the file, never from the command line.
- Underneath it is three serial commands, `P2P-PSK-SET <key>`, `P2P-PSK-CLEAR` and `P2P-PSK-STATUS`;
  replies never contain the key, and the firmware never logs it (`describe()` prints `psk=***`,
  config errors name the key, not its value; tests in `secrets_test.cpp` and `provisioning_test.cpp`).
- Precedence: the stored key wins over `network.psk` in any Lua file. A Lua file stays usable as a
  plaintext fallback for development only.

The key is lost, and must be provisioned again, whenever NVS is erased: `erase_flash`, or switching
between the plain and secure flavors (plaintext NVS cannot be read with encryption on, and the
reverse). The firmware erases NVS itself only for those specific errors and logs it.

Anyone holding the unit with the USB cable can send these commands, just as they can reflash a
development-mode unit; this adds no new access. Release mode does not change that for the console,
so consider disabling it in a production build.

## Watchdogs

- Task watchdog, 10 s, panic on timeout: the core task and the UI task each register and feed it every
  loop. A hang in either resets the chip; the units then re-elect a leader.
- Interrupt watchdog is on, and panics reboot instead of waiting for a debugger.

## Brown-out and restart loops

The brown-out detector is on. With a weak battery the radio's current peaks can pull the supply under
the threshold, the chip resets, starts the radio, and does it again. `core/system/boot_guard.*` counts
consecutive abnormal resets (watchdog, brown-out, panic) in RTC memory and delays the radio start:
the first abnormal reset is free, then 5 s, 10 s, 20 s ... up to 300 s. A power cycle or a deliberate
restart clears the count, and so does one minute of healthy running. The reset reason and count are
logged at every boot.

## Build flavors and build ids

Two flavors are built from the same source:

| Flavor | Build | Output | What it is |
|---|---|---|---|
| plain | `scripts/build-esp32.sh` | image `esp32`, `dist/esp32/` | No flash encryption. For bench work and the first bring-up. |
| secure | `scripts/build-esp32.sh --secure` | image `esp32-secure`, `dist/esp32-secure/` | Flash encryption on, development mode (`ports/esp32/sdkconfig.production`). |

Encryption is a build-time choice, never a Lua setting. The bootloader decides it and burns eFuses
before any config is read, and a config file that could trigger one-way fuses could brick a unit.

Build id convention: `<version>-<flavor>.<build>+<commit>[.dirty]`

- `<version>` is the contents of the `VERSION` file (bump it by hand for a release).
- `<flavor>` is `plain` or `secure`.
- `<build>` is the git commit count. The same commit gives the same number in both flavors, so
  `0.1.0-plain.151+8aa6bbc` and `0.1.0-secure.151+8aa6bbc` are known to be the same code.
- `<commit>` is the 7-character short hash; `.dirty` is added if the tree had uncommitted changes.
  Never ship a `.dirty` id.
- The id is at most 31 characters (an ESP-IDF limit); the build script refuses a longer one.

The unit logs it at boot (`firmware 0.1.0-secure.151+8aa6bbc`). It also warns about two mix-ups: a
secure build on a chip without flash encryption active (normal only on the very first boot, when the
bootloader encrypts the flash), and a plain build on a chip that is already encrypted.

## Flash encryption (secure flavor)

Development mode: the bootloader encrypts the app, bootloader and partition table on first boot with
a key generated on the chip and never readable. UART download stays possible a limited number of
times, so a mistake is recoverable.

1. Build and extract: `scripts/build-esp32.sh --secure` then `scripts/extract-esp32.sh --secure`.
2. Flash with `scripts/flash-esp32.sh $PORT secure --dry-run` first, then without `--dry-run`
   (see the matrix below; the first secure flash needs `--allow-efuse-burn`).
3. Check the boot log for `firmware ...-secure...` and no "flash encryption is not active" warning.

### Flashing any image onto any board

`scripts/flash-esp32.sh <port> <plain|secure> [--allow-efuse-burn] [--disable-encryption] [--dry-run]`
reads the board's eFuses, picks the procedure below and prints each command before it runs. It never
burns a fuse unless you pass `--allow-efuse-burn`. `--dry-run` prints the plan and changes nothing;
`--assume plain|encrypted|release` lets you see the plan without a board attached.

| Board now | Image | What the script does |
|---|---|---|
| plain (blank or plain) | plain | ordinary `write_flash` |
| plain | secure | ordinary write; the first boot encrypts the flash and burns the encryption fuse. Needs `--allow-efuse-burn` |
| encrypted (development mode) | secure | bootloader, partition table and app with `write_flash --encrypt`; the data partitions (rofs) as plain |
| encrypted | plain | same encrypted write, nothing burned; the unit runs and logs "plain build running on a chip with flash encryption active". With `--disable-encryption` (and `--allow-efuse-burn`) it burns the encryption counter off first and writes the plain image normally (development mode allows this only a limited number of times) |
| release mode | either | refused: the ROM can no longer encrypt for us; such a unit takes only images encrypted with its own key, or OTA |

The pair key lives in NVS, which flashing the app does not touch; only `erase_flash` removes it, and
switching flavors erases it on the next boot (see above), so provision again after either.
All of this follows Espressif's documented development-mode behaviour but has not been run on a
board yet; do it first on a sacrificial one, and treat the "encrypted + plain image" row as the one
most likely to need adjusting (it depends on how the plain bootloader copes with an encrypted chip).

Not done yet, needs boards: release mode (burns the last fuses; do it only after a unit has been
through the whole bring-up), and Secure Boot V2 (the ESP32 supports V2 only on chip revision v3;
check the boards first). Open to verify on a board: that NVS encryption initialises with the chip-generated keys at first boot
(`nvs_flash_init` creates them in `nvs_keys` when flash encryption is active).

## Other notes

- The hidden SSID only reduces noise; the key is the protection.
- SIP and RTP are plaintext (SRTP/SIPS are future work); fine on a private two-unit network.
