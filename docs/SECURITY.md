# Security and hardening (Phase 11)

## Wi-Fi key per pair

Every unit ships with the same placeholder key (`change-me-in-factory`) in the read-only image, so
any unit can join any other unit's network. The firmware logs a warning at boot while it is in use.

Give each pair its own key:

```sh
scripts/build-esp32.sh                 # once, if the firmware image does not exist yet
scripts/provision-pair.sh kitchen      # random 40-character key for the pair "kitchen"
```

It writes `dist/provision/kitchen/`: `psk.txt` (the key, mode 600), `files/10-pair.lua` and
`image/runtime.bin`, a flash image of the `runtime` partition. The script prints the exact flash
command; flash the SAME image to BOTH units of the pair (the leader's AP and the follower's station
must share the key), then reset them. The file `10-pair.lua` sorts after the defaults, so it wins; a
changed key needs a restart (`requiresRestart("network.psk")`). A unit without the file still works
with the factory key. Never commit `dist/` (it is git-ignored). The key is never logged: `describe()`
prints `psk=***` and config errors name the key, not its value (tests in `secrets_test.cpp`).

Provisioning a unit does not protect the key against someone holding the unit: it is readable in the
flash. For that, see flash encryption below.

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

The per-pair key image from `provision-pair.sh` is a data partition and is written the same way in every row.
All of this follows Espressif's documented development-mode behaviour but has not been run on a
board yet; do it first on a sacrificial one, and treat the "encrypted + plain image" row as the one
most likely to need adjusting (it depends on how the plain bootloader copes with an encrypted chip).

Not done yet, needs boards: release mode (burns the last fuses; do it only after a unit has been
through the whole bring-up), and Secure Boot V2 (the ESP32 supports V2 only on chip revision v3;
check the boards first). Open question to verify on a board: SPIFFS cannot live on an encrypted
partition, so the `runtime` partition, and the per-pair key in it, stays readable from the flash. If
that matters, the key has to move to encrypted NVS; until then flash encryption protects the firmware
but not the pair key.

## Other notes

- The hidden SSID only reduces noise; the key is the protection.
- SIP and RTP are plaintext (SRTP/SIPS are future work); fine on a private two-unit network.
