# Carrier board (schematic and Gerbers)

One PCB that replaces the breadboard wiring in [`docs/HARDWARE.md`](../docs/HARDWARE.md): sockets for
the ESP32 DevKit (30-pin), the 2.8" ILI9341 + XPT2046 module, the INMP441 microphone and the MAX98357A
amplifier, headers for the CALL and END buttons, a battery terminal with the 120k/100k divider, and
bulk and decoupling capacitors. No ESP32 module is soldered on the board: the devkit plugs in.

Status: **generated and checked by software only** (KiCad ERC: 0 violations; DRC: 0 clearance, short or unconnected
items, only silkscreen-overlap warnings; schematic, PCB and `design.py` agree on all 22 nets). Not fabricated, not
assembled, not tested with the firmware. Do not order boards before the checks in "Before you order" below.

## Files

| File | What it is |
|---|---|
| `carrier/design.py` | The single source of truth: parts, footprints, the pin-to-net map, placement. Mirrors `ports/esp32/components/phone/esp/pins.h`. |
| `carrier/gen_sch.py` | Writes the KiCad 8 schematic (`.kicad_sch`) and its symbol library. |
| `carrier/gen_pcb.py` | Places parts, routes every net but GND on two layers with a small grid router, and pours GND on both layers (uses KiCad's `pcbnew`). |
| `carrier/check_nets.py` | Fails unless the schematic, the PCB and `design.py` agree on every connection. |
| `ORDER-CHECKLIST.md` | What to confirm and ask before sending the Gerbers to a PCB maker. |
| `build-hw.sh` | Runs all of it in the KiCad container (Podman) and writes `out/`. Nothing is installed on the host. |
| `out/` | Generated: `carrier.kicad_sch/.kicad_pcb/.kicad_pro`, `erc.rpt`, `drc.rpt`, `carrier-schematic.pdf`, `carrier-fit.pdf`, `gerbers/`, `carrier-gerbers.zip`. |

Rebuild with `hardware/build-hw.sh` (first run pulls `docker.io/kicad/kicad:8.0`). To change a pin or move a
part, edit `carrier/design.py` and rebuild; the firmware pin map is in `pins.h` and must be changed with it.

## Design choices

- **Plug-in modules, no bare chips.** Every module sits on a 2.54 mm socket, so a dead module is swapped, not desoldered.
- **Display and touch share SCK and MOSI.** `SPI_SCK` (GPIO 18) and `SPI_MOSI` (GPIO 23) each go to two LCD pins; `T_CS` (GPIO 17, `TX2`) and `T_DO` (GPIO 35) are their own wires. `T_IRQ` goes to GPIO 32 for later; the firmware does not read it.
- **Mic and amp share no signal pin.** Mic on 26/25/33, amp on 27/14/13, as in `pins.h`.
- **Left open on purpose:** `EN`, `VP`, `VN`, `D12`, `D2`, `D15` (strapping), `TX0`/`RX0` (USB serial console), `VIN`.
- **Breakout and test points:** `J10` and `J11` (1x12 pin headers) carry every signal and both power nets, each with its own GND pins, for probing or for wiring a module whose pin order differs (jumper wires). `TP1` to `TP4` are test points on `3V3`, `GND`, `BAT_ADC` and `LCD_LED`.
- **3V3 jumper `JP1`:** joins the devkit's 3V3 pin (net `3V3_DEV`) to the board rail (`3V3`). **Fit a jumper shunt on JP1 for normal use**: without it the modules get no power from the devkit. Remove it only to power the rail from `J9`, so the devkit regulator is never back-fed.
- **Power:** from the devkit's USB. `J9` (3V3 in) is for an external buck regulator; remove `JP1` first and never use it while USB is plugged in. `J8` takes the battery pack for the voltage divider only.
- **Router:** Manhattan, 73 GND stitching vias join the two pours, 0.3 mm tracks, 0.2 mm clearance, 1.1/0.6 mm vias (pad/drill), 2 layers, GND pour front and back. It finds a legal route and checks nothing about signal quality: the fastest signal is SPI at 40 MHz over a few centimetres, which a 2-layer board handles.

## Before you order (assumptions to confirm)

1. **Devkit row spacing.** The sockets are 25.4 mm apart (`DEVKIT_ROW_PITCH`). Print `out/carrier-fit.pdf` at **100 %** (no scaling), lay your devkit on it, and check the pins fall in the holes.
2. **Devkit pinout.** The left row is `EN VP VN D34 D35 D32 D33 D25 D26 D27 D14 D12 D13 GND VIN` and the right row `D23 D22 TX0 RX0 D21 D19 D18 D5 TX2 RX2 D4 D2 D15 GND 3V3`, antenna end first. Compare with the labels on your board.
3. **INMP441 pin order.** `MIC_PINS` in `design.py` is a guess (`L/R WS SCK SD VDD GND`): clone modules differ. Read your module's silkscreen and fix it before ordering.
4. **LCD pin order.** The 14 pins follow the back of the red 2.8" module (`VCC GND CS RESET DC SDI SCK LED SDO T_CLK T_CS T_DIN T_DO T_IRQ`). The module stands upright on its header, perpendicular to the carrier.
5. **MAX98357A.** Order `VIN GND SD GAIN DIN BCLK LRC`, read from the photo of the module. The row is symmetrical, so match the silkscreen names.
6. **Read `out/erc.rpt` and `out/drc.rpt`.** Remaining silkscreen warnings are cosmetic; any clearance, short or unconnected item is not.
7. **Size changed from the first quote.** The board is now 100 x 90 mm (it was 100 x 80) because of the breakout headers. Vendors that quoted 100 x 80 need the new zip.
8. **Touch is not working on the bench yet** (the chip never answered; wiring is to be redone), so the touch traces here are untested.

## Ordering

Upload `out/carrier-gerbers.zip` to a fabricator (two layers, 100 x 90 mm, 1.6 mm, HASL or ENIG). Check the
preview there, since fabricators' viewers catch what a script does not.
