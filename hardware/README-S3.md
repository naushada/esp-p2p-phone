# ESP32-S3 carrier board: one PCB for the p2p phone and the IoT node

One carrier for the **ESP32-S3-DevKitC-1** that serves two products. Fit the group you need and leave
the other empty; the Gerber files are the same.

| Group | Parts on the board | Used by |
|---|---|---|
| **Common** | devkit sockets (`J1`, `J2`), 3V3 and 5V rails with jumpers `JP1` and `JP2`, external power `J9` (3V3) and `J13` (5V), bulk and decoupling capacitors, three breakout headers `J10` to `J12`, test points | both |
| **PHONE** | `J3` ILI9341 + XPT2046 display, `J4` INMP441 microphone, `J5` MAX98357A amplifier, `J6` CALL, `J7` END, `J8` battery with the 120k/100k divider (`R1`, `R2`, `C1`) | the p2p phone |
| **IOT** | `J14` cellular modem, `J15` GPS, `J16` CAN transceiver with `J17` bus terminal, `R3` and `JP3` (120 ohm end resistor), `J18` microSD with `JP4` (SD supply) | the IoT node (M5 cellular and GPS, M6 CAN) |

The phone and the IoT node can also be fitted together: no GPIO is shared between the two groups. Only the
SPI bus (SCK, MOSI, MISO) is shared on purpose, between the display, the touch chip and the microSD card, each with
its own chip select.

Status: **design source written; not yet built or checked.** Nothing here has been through KiCad ERC or DRC, fabricated,
assembled or tested. Do not order boards before the checks in "Before you order".

## Why a socketed devkit (and not the bare S3 module)

The carrier takes the ESP32-S3-DevKitC-1 on 2.54 mm sockets, the same approach as the 30-pin carrier in
`README.md`. USB, the 3.3 V regulator, the reset and boot buttons and the antenna come from the devkit, so the
board needs no SMD parts and a dead devkit is swapped, not desoldered. A bare ESP32-S3-WROOM-1 module on the
board (own USB-C, regulator, auto-reset, antenna keep-out) is a larger, untested design and was not chosen.

## The devkit, from Espressif's documents

| Fact | Value | Source |
|---|---|---|
| Header rows | two rows of 22 pins, 2.54 mm pitch | DevKitC-1 user guide, "Header Block" |
| Board size | 25.40 x 62.74 mm; both USB connectors stand 8 mm past the end | `DXF_ESP32-S3-DevKitC-1_V1.1_20220429` drawing |
| Row spacing | 22.86 mm (the pins are 1.27 mm inside each long edge) | the same drawing: 25.40 - 2 x 1.27 |
| Strapping pins | GPIO0, GPIO3, GPIO45, GPIO46 | ESP32-S3 datasheet v2.2, table 2-9 notes |
| USB | GPIO19 (D-), GPIO20 (D+) | datasheet; user guide |
| JTAG | GPIO39 to GPIO42 (not needed: USB serial/JTAG on 19/20 is the debug path) | datasheet, table 2-9 |
| UART0 console | GPIO43 (TX), GPIO44 (RX) | datasheet; user guide |
| Flash and PSRAM | GPIO26 to GPIO32 are not on the headers; GPIO35 to GPIO37 are used by octal PSRAM on N8R8 and N16R8 boards | datasheet; user guide |
| RGB LED | GPIO38 on v1.1, GPIO48 on v1.0 | user guide, "Hardware Revision Details" |
| GPIO voltage | 3.3 V logic only; every module below is wired to the 3V3 rail logic level | datasheet |
| Peripheral pins | SPI, I2S, UART, TWAI and SD can be put on almost any GPIO through the GPIO matrix | datasheet, table 2-9 |

Antenna end at the top, USB at the bottom. The left row is `J1` on the devkit, the right row is `J3`.

## Pin map (devkit pin to signal)

Left row (`J1` on the devkit, `J1` in the design): the **phone**, 15 signals.

| Devkit pin | GPIO | Signal | Goes to |
|---|---|---|---|
| 1, 2 | 3V3 | `3V3_DEV` | `JP1` |
| 3 | RST | open | |
| 4 | IO4 | `BAT_ADC` | battery divider (ADC1) |
| 5 | IO5 | `BTN_CALL` | `J6` |
| 6 | IO6 | `BTN_END` | `J7` |
| 7 | IO7 | `AMP_DIN` | `J5` DIN |
| 8 | IO15 | `MIC_SD` | `J4` SD |
| 9 | IO16 | `I2S_BCLK` | `J4` SCK and `J5` BCLK |
| 10 | IO17 | `I2S_WS` | `J4` WS and `J5` LRC |
| 11 | IO18 | `LCD_LED` | `J3` LED |
| 12 | IO8 | `LCD_DC` | `J3` DC |
| 13, 14 | IO3, IO46 | open (strapping) | |
| 15 | IO9 | `LCD_RST` | `J3` RESET |
| 16 | IO10 | `LCD_CS` | `J3` CS |
| 17 | IO11 | `SPI_MOSI` | `J3`, `J18` |
| 18 | IO12 | `SPI_SCK` | `J3`, `J18` |
| 19 | IO13 | `SPI_MISO` | `J3` T_DO, `J18` |
| 20 | IO14 | `T_CS` | `J3` T_CS |
| 21 | 5V | `5V_DEV` | `JP2` |
| 22 | GND | `GND` | |

Right row (`J3` on the devkit, `J2` in the design): the **IoT node**, 8 signals.

| Devkit pin | GPIO | Signal | Goes to |
|---|---|---|---|
| 1, 21, 22 | GND | `GND` | |
| 2, 3 | TX, RX | open (console) | |
| 4 | IO1 | `SD_CS` | `J18` CS |
| 5 | IO2 | `CAN_TX` | `J16` TXD |
| 6 | IO42 | `CAN_RX` | `J16` RXD |
| 7 | IO41 | `MODEM_TX` | `J14` RXD |
| 8 | IO40 | `MODEM_RX` | `J14` TXD |
| 9 | IO39 | `MODEM_PWRKEY` | `J14` PWRKEY |
| 10 | IO38 | spare | `J12` |
| 11 to 15 | IO37, IO36, IO35, IO0, IO45 | open | |
| 16 | IO48 | spare | `J12` |
| 17 | IO47 | `GPS_TX` | `J15` RXD |
| 18 | IO21 | `GPS_RX` | `J15` TXD |
| 19, 20 | IO20, IO19 | open (USB) | |

IO39 to IO42 carry the JTAG pin functions; the devkit's USB serial/JTAG on IO19 and IO20 is the debug path, so
using them as GPIO costs nothing. This map is for the firmware's S3 port: `pins.h` for the S3 must follow it
(it is not written yet).

Changes from the 30-pin board, on purpose: the microphone and the amplifier share one bit clock and one word
select (full-duplex I2S, same sample rate for both), `T_IRQ` is not wired (the firmware never read it), and the
amplifier runs from the 5 V rail for output power.

## Power

- USB-C on the devkit feeds the 5 V rail through `JP2` and its 3V3 regulator feeds the 3V3 rail through `JP1`.
  **Fit both shunts for normal use.**
- The devkit's 3.3 V regulator is small. The display, microphone, GPS, CAN transceiver and SD card together can
  approach its limit; use `J9` for an external 3.3 V buck and remove `JP1` first.
- A cellular modem draws short bursts of up to about 2 A, which USB cannot supply. Feed 5 V (or the modem's own
  supply) through `J13`, remove `JP2` and never connect `J13` while USB is plugged in. `C4` (470 uF) sits on the
  5 V rail for the bursts.
- `J8` takes the battery pack for the divider only: it does not power the board. Divider 120k/100k, 220/100 ratio.
- `JP4` chooses the microSD module supply, 3V3 or 5 V, because breakout modules differ.

## Board

| Item | Value |
|---|---|
| Size | 134 x 80 mm, 2 layers, 1.6 mm FR-4, 35 um copper |
| Track / gap | 0.3 mm / 0.2 mm |
| Vias | 1.1 mm pad, 0.6 mm drill |
| GND | pour on both layers, stitched with vias |
| Antenna | no copper, no track and no via under the devkit's antenna end (rule area and silkscreen box) |
| USB end | keep tall parts and the cable path clear below the devkit |
| Mounting | four 3.2 mm holes |
| Parts | all through-hole: sockets, headers, screw terminals, axial resistors, radial capacitors |

## Before you order (assumptions to confirm)

1. **Devkit fit.** Print the fit drawing at 100 % and lay the devkit on it: all 44 pins must fall in the holes.
   The design assumes 22.86 mm between the rows (Espressif's drawing).
2. **Devkit variant.** The map avoids GPIO35 to GPIO37, so N8R8 and N16R8 boards (octal PSRAM) work. Check your
   board's header labels against the table above.
3. **Module pin orders are assumptions** for `J4`, `J5`, `J14`, `J15`, `J16` and `J18`. Read each module's
   silkscreen and fix `MIC_PINS`, `AMP_PINS`, `MODEM_PINS`, `GPS_PINS`, `CAN_PINS` and `SD_PINS` in
   `carrier-s3/design.py` before ordering. `J10` to `J12` break out every signal for a module with another order.
4. **Cellular modem.** The design assumes a breakout with its own SIM holder and regulator on a 6-pin header
   (`5V GND RXD TXD PWRKEY RST`). No bare modem and no SIM holder is on the board. Tell the designer which module
   to use, and check its logic level (3.3 V or 1.8 V) before connecting it.
5. **Read `out-s3/erc.rpt` and `out-s3/drc.rpt`** after building: any clearance, short, hole or unconnected entry
   is a defect; silkscreen warnings are cosmetic.
6. **Firmware.** The S3 port of the phone firmware and the IoT firmware must use the pin map above.

## Build

`hardware/build-hw-s3.sh` runs the generators in the KiCad container (Podman) and writes `hardware/out-s3/`:
`carrier-s3.kicad_sch/.kicad_pcb`, `erc.rpt`, `drc.rpt`, the schematic and fit PDFs, `gerbers/` and
`carrier-s3-gerbers.zip`. The source of truth is `carrier-s3/design.py`; the 30-pin carrier in `carrier/` is
unchanged.
