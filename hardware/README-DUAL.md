# Dual carrier: ESP32-S3-DevKitC-1 or classic 30-pin ESP32 DevKit, one PCB

Same phone + IoT groups as `README-S3.md`. The board has **two sets of devkit sockets, interleaved**:
`J1`/`J2` for the ESP32-S3-DevKitC-1 and `J19`/`J20` for the classic 30-pin ESP32 DevKit. **Fit ONE devkit,
never both** (their nets are tied together; the courtyard-overlap DRC entry between `J2` and `J20` is this).
Board 194 x 84 mm, 2 layers, all through-hole.

Status: routed (Freerouting) and checked in KiCad: **DRC 0 unconnected, no shorts, no clearance errors**;
schematic = PCB = design (`check_nets`). Remaining DRC entries are silkscreen only plus the intended
`J2`/`J20` courtyard overlap. **Not fabricated, assembled or tested.** Module pin orders are still assumptions
(see README-S3.md, "Before you order").

## Classic ESP32 pin map (carrier net to GPIO)

| Net | GPIO | Note |
|---|---|---|
| SPI_MOSI / SPI_SCK / LCD_CS | 23 / 18 / 5 | IOMUX pins, 40 MHz display |
| SPI_MISO | 35 | input-only |
| LCD_DC / LCD_RST / LCD_LED / T_CS | 22 / 21 / 14 / 13 | |
| BTN_CALL / BTN_END | 32 / 33 | internal pull-ups |
| I2S_BCLK / I2S_WS / AMP_DIN | 25 / 26 / 27 | |
| MIC_SD | 36 (VP) | input-only |
| BAT_ADC | 34 | ADC1, input-only |
| CAN_TX / CAN_RX | 19 / 16 | |
| MODEM_TX / MODEM_RX / MODEM_PWRKEY | 17 / 39 (VN) / 4 | |
| **Not wired on the classic** | GPS_TX, GPS_RX, SD_CS | no safe pins left |
| Left open | EN, 12, 2, 15 (strapping), 1/3 (console) | |

Power: `JP5` (3V3) and `JP6` (VIN = 5 V) are the classic's jumpers, `JP1`/`JP2` the S3's.
The S3 pin map is in `README-S3.md`. The firmware for each chip keeps its own pin map.

## Assumptions to check with the fit print
- Classic row pitch 25.4 mm (carried over from `carrier/`); classic pin 1 sits 18.6 mm lower than the S3's so
  the antenna zone (no copper, one shared keep-out between the pad columns) stays clear.
- The shared keep-out is a little narrower than a real antenna.

## Build
`hardware/build-hw-dual.sh` (podman, nothing installed on the host): KiCad container places and exports a
`.dsn`; a Java container runs Freerouting 2.6.0 (jar cached in `hardware/.cache/`, downloaded on first run);
KiCad imports the result, pours GND, runs ERC/DRC and writes `out-dual/` (Gerbers, drill, PDFs, reports).
