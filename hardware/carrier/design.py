#!/usr/bin/env python3
# File: hardware/carrier/design.py
# Created: 2026-12-16
# Description: Single source of truth for the esp-p2p-phone carrier board: parts,
#   footprints, pin-to-net map and placement. gen_sch.py and gen_pcb.py both read
#   this file, so the schematic and the PCB cannot disagree. The pin map mirrors
#   ports/esp32/components/phone/esp/pins.h and docs/HARDWARE.md.
"""Carrier board design data (no KiCad imports, plain Python)."""

NC = None  # a pin that is deliberately not connected

# ---- ESP32 DevKit, 30-pin DOIT "ESP32 DevKit V1" style --------------------------------
# Rows are numbered from the antenna end (top) to the USB end (bottom).
# ASSUMPTION to confirm against the real board before ordering: the rows are
# DEVKIT_ROW_PITCH apart (centre to centre), checked by printing hardware/carrier/out/
# carrier-fit.pdf at 100 % and holding the board over it.
DEVKIT_ROW_PITCH = 25.4

DEVKIT_LEFT = ["EN", "VP", "VN", "D34", "D35", "D32", "D33", "D25", "D26", "D27",
               "D14", "D12", "D13", "GND", "VIN"]
DEVKIT_RIGHT = ["D23", "D22", "TX0", "RX0", "D21", "D19", "D18", "D5", "TX2", "RX2",
                "D4", "D2", "D15", "GND", "3V3"]

# Pin number (1-based) -> net name.
J1_NETS = {4: "BAT_ADC", 5: "T_DO", 6: "T_IRQ", 7: "MIC_SD", 8: "MIC_WS", 9: "MIC_SCK",
           10: "AMP_BCLK", 11: "AMP_LRC", 13: "AMP_DIN", 14: "GND"}
J2_NETS = {1: "SPI_MOSI", 2: "LCD_LED", 5: "LCD_DC", 6: "LCD_RST", 7: "SPI_SCK",
           8: "LCD_CS", 9: "T_CS", 10: "BTN_END", 11: "BTN_CALL", 14: "GND", 15: "3V3"}

# ---- 2.8" ILI9341 module, 14-pin header (order printed on the back, HARDWARE.md) -------
LCD_PINS = [("VCC", "3V3"), ("GND", "GND"), ("CS", "LCD_CS"), ("RESET", "LCD_RST"),
            ("DC", "LCD_DC"), ("SDI", "SPI_MOSI"), ("SCK", "SPI_SCK"), ("LED", "LCD_LED"),
            ("SDO", NC), ("T_CLK", "SPI_SCK"), ("T_CS", "T_CS"), ("T_DIN", "SPI_MOSI"),
            ("T_DO", "T_DO"), ("T_IRQ", "T_IRQ")]

# ---- INMP441 module, 6-pin. ORDER IS AN ASSUMPTION: clones differ. Confirm it against
# the silkscreen of the module you own before ordering boards. -------------------------
MIC_PINS = [("L/R", "GND"), ("WS", "MIC_WS"), ("SCK", "MIC_SCK"), ("SD", "MIC_SD"),
            ("VDD", "3V3"), ("GND", "GND")]

# ---- MAX98357A (Adafruit 3006 order, read from the photo of the real module) ----------
AMP_PINS = [("VIN", "3V3"), ("GND", "GND"), ("SD", NC), ("GAIN", NC),
            ("DIN", "AMP_DIN"), ("BCLK", "AMP_BCLK"), ("LRC", "AMP_LRC")]

SOCKET = "Connector_PinSocket_2.54mm:PinSocket_1x%02d_P2.54mm_Vertical"
HEADER = "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical"
RES = "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal"
CDISC = "Capacitor_THT:C_Disc_D5.0mm_W2.5mm_P5.00mm"
CELEC = "Capacitor_THT:CP_Radial_D8.0mm_P3.50mm"
TERM = "TerminalBlock:TerminalBlock_bornier-2_P5.08mm"
HOLE = "MountingHole:MountingHole_3.2mm_M3"  # plain 3.2 mm mounting hole


def _pins(names, nets):
    return [(str(i + 1), names[i], nets.get(i + 1)) for i in range(len(names))]


def _pairs(pairs):
    return [(str(i + 1), n, net) for i, (n, net) in enumerate(pairs)]


# ref -> dict(value, footprint, pins=[(number, name, net)], x, y, rot, label_side)
# x, y are the position of pin 1 in mm from the board's top-left corner (y grows down).
BOARD_W, BOARD_H = 100.0, 80.0
PARTS = {
    "J1": dict(value="ESP32 DevKit left row (30-pin)", footprint=SOCKET % 15,
               pins=_pins(DEVKIT_LEFT, J1_NETS), x=36.0, y=14.0, rot=0, side="L"),
    "J2": dict(value="ESP32 DevKit right row (30-pin)", footprint=SOCKET % 15,
               pins=_pins(DEVKIT_RIGHT, J2_NETS), x=36.0 + DEVKIT_ROW_PITCH, y=14.0, rot=0, side="R"),
    "J3": dict(value="LCD 2.8in ILI9341 + XPT2046", footprint=SOCKET % 14,
               pins=_pairs(LCD_PINS), x=84.0, y=14.0, rot=0, side="R"),
    "J4": dict(value="INMP441 microphone", footprint=SOCKET % 6,
               pins=_pairs(MIC_PINS), x=12.0, y=40.0, rot=0, side="L"),
    "J5": dict(value="MAX98357A amplifier", footprint=SOCKET % 7,
               pins=_pairs(AMP_PINS), x=12.0, y=14.0, rot=0, side="L"),
    "J6": dict(value="CALL button (green)", footprint=HEADER,
               pins=[("1", "CALL", "BTN_CALL"), ("2", "GND", "GND")], x=42.0, y=70.0, rot=0, side="T"),
    "J7": dict(value="END button (red)", footprint=HEADER,
               pins=[("1", "END", "BTN_END"), ("2", "GND", "GND")], x=52.0, y=70.0, rot=0, side="T"),
    "J8": dict(value="Battery pack in", footprint=TERM,
               pins=[("1", "BAT+", "BAT+"), ("2", "GND", "GND")], x=12.0, y=72.0, rot=0, side="T"),
    "J9": dict(value="3V3 in (ext buck, no USB)", footprint=HEADER,
               pins=[("1", "3V3", "3V3"), ("2", "GND", "GND")], x=90.0, y=70.0, rot=0, side="T"),
    "R1": dict(value="120k", footprint=RES, pins=[("1", "~", "BAT+"), ("2", "~", "BAT_ADC")],
               x=14.0, y=58.0, rot=0, side="T"),
    "R2": dict(value="100k", footprint=RES, pins=[("1", "~", "BAT_ADC"), ("2", "~", "GND")],
               x=14.0, y=62.0, rot=0, side="T"),
    "C1": dict(value="100nF", footprint=CDISC, pins=[("1", "~", "BAT_ADC"), ("2", "~", "GND")],
               x=14.0, y=66.0, rot=0, side="T"),
    "C2": dict(value="470uF 10V", footprint=CELEC, pins=[("1", "+", "3V3"), ("2", "-", "GND")],
               x=68.0, y=66.0, rot=0, side="T"),
    "C3": dict(value="100nF", footprint=CDISC, pins=[("1", "~", "3V3"), ("2", "~", "GND")],
               x=78.0, y=66.0, rot=0, side="T"),
}
MOUNT_HOLES = [(4.0, 4.0), (BOARD_W - 4.0, 4.0), (4.0, BOARD_H - 4.0), (BOARD_W - 4.0, BOARD_H - 4.0)]

# Net names in a stable order (GND and 3V3 first).
def all_nets():
    seen = []
    for p in PARTS.values():
        for _, _, net in p["pins"]:
            if net and net not in seen:
                seen.append(net)
    seen.sort(key=lambda n: (n not in ("GND", "3V3"), n))
    return seen


def connections():
    """net -> sorted list of 'REF.pin' (for the schematic-vs-PCB check)."""
    out = {}
    for ref, p in PARTS.items():
        for num, _, net in p["pins"]:
            if net:
                out.setdefault(net, []).append("%s.%s" % (ref, num))
    return {k: sorted(v) for k, v in out.items()}
