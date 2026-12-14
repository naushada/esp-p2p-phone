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

## Flash encryption and secure boot (production, needs boards)

Not enabled in the default image: both are one-way fuses and make a bad flash permanent. Before
enabling them, do the bring-up in docs/BUILD.md on a sacrificial board, then follow Espressif's
"Flash Encryption" and "Secure Boot v2" guides with `CONFIG_SECURE_FLASH_ENC_ENABLED` in release mode.
Encrypted flash also means `provision-pair.sh` images must be written through the encrypted-write path.

## Other notes

- The hidden SSID only reduces noise; the key is the protection.
- SIP and RTP are plaintext (SRTP/SIPS are future work); fine on a private two-unit network.
