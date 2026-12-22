# ESP32-WROOM-32 firmware (Phase 10)

FreeRTOS on ESP-IDF v5.4 (not Linux). The portable `core/`, `hal/` and `ui/` code is compiled
unchanged into the `phone` component; `components/phone/esp/` holds the ESP-IDF implementations
of the HAL interfaces:

| HAL | ESP implementation |
|---|---|
| `WifiHal` | `esp_wifi_hal` (hidden-SSID AP + STA, events queued to the core task) |
| `NetIf` | `esp_net_if` (static AP address + built-in DHCP server, DHCP client on the station) |
| `Storage` | `esp_storage` (SPIFFS: `rofs` at `/etc/phone`, `runtime` at `/runtime`; flat, no mtimes) |
| `FileWatcher` | `PollingFileWatcher` (core) on top of `Storage` |
| `AudioIo` | `esp_audio` (I2S0 RX INMP441, I2S1 TX MAX98357A, 8 kHz mono) |
| `Input` / `Display` / `Power` | `esp_input`, `esp_display` (ST7789 over SPI), `esp_power` (ADC1) |
| `DatagramSocket` | the POSIX sockets from `ports/linux` (lwIP supports them) |
| `LineChannel` | `ThreadLinePair` between the core task and the UI task |

Pins are in `components/phone/esp/pins.h`, with two maps:

- **Breadboard** (default, see `docs/HARDWARE.md`): `scripts/build-esp32.sh`.
- **Carrier board rev C with a classic 30-pin DevKit** (`hardware/README-DUAL.md`):
  `scripts/build-esp32.sh --carrier`, then `scripts/extract-esp32.sh --carrier` (files in `dist/esp32-carrier/`).
  The microphone and amplifier share their clocks there, so audio is one full-duplex I2S port.
  **Compiled only, not run on hardware.** The microphone data is on GPIO36, which the ESP32 errata (GPIO-3.11)
  says can see short low pulses when the ADC powers up; listen for clicks while the battery is being read.

Build (compiles and links in the container; nothing runs on the host): `scripts/build-esp32.sh`
(`--secure` for the flash-encrypted flavor, overlay `sdkconfig.production`);
then `scripts/extract-esp32.sh` and the flashing steps in [docs/BUILD.md](../../docs/BUILD.md).
Last build: 1.09 MB image, 24 % of the flash code region, 26 % of DRAM.
Flashing and bring-up need the boards: serial log, then Wi-Fi AP, STA join, mDNS, call with tone,
real audio (PLAN, Phase 10).

Known gaps until the boards are on the bench:
- Everything here is compile- and link-verified only; none of it has run on a chip.
- Lua is built with 32-bit integers and floats (`LUA_32BITS`, patched into `luaconf.h` at fetch time).
- The AP interface uses the chip's soft-AP MAC, which differs from the station MAC used as the
  node id; the election uses the node id, so this only matters if something compares BSSIDs.
- UI config (backlight, hold timing) is read once at boot; the core's config hot reload does not
  reach the UI task yet.
- 64 KiB Lua memory limit is set but the heap budget is unmeasured (Phase 11).
