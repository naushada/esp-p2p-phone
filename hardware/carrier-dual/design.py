#!/usr/bin/env python3
# File: hardware/carrier-dual/design.py
# Created: 2026-12-21
# Description: Single source of truth for the DUAL carrier board: it takes EITHER an ESP32-S3-DevKitC-1
#   (J1/J2) OR a classic 30-pin ESP32 DevKit (J19/J20), fit one. One PCB for two
#   products: the p2p phone (display, touch, microphone, amplifier, buttons, battery
#   sense) and the IoT node (CAN, cellular modem, GPS, microSD). gen_sch.py and
#   gen_pcb.py both read this file, so the schematic and the PCB cannot disagree.
#   Every part is a socket or header: no ESP32 module is soldered on the board.
"""Carrier board design data for the ESP32-S3-DevKitC-1 (no KiCad imports)."""

NC = None  # a pin that is deliberately not connected

# ---- ESP32-S3-DevKitC-1 (v1.0 and v1.1 share the header layout) ------------------------
# Source: Espressif ESP32-S3-DevKitC-1 user guide, "Header Block", and the mechanical
# drawing DXF_ESP32-S3-DevKitC-1_V1.1_20220429: board 25.40 x 62.74 mm, pins 2.54 mm
# apart, the pin rows 1.27 mm inside each long edge, so 22.86 mm between the rows. Both
# USB connectors stand 8 mm past the end of the board.
# Rows are numbered from the antenna end (top) to the USB end (bottom), USB at the bottom.
DEVKIT_ROW_PITCH = 22.86
DEVKIT_LEN = 62.74           # board length, antenna edge to the USB end (not the connectors)
DEVKIT_EDGE_TO_PIN1 = 2.54   # antenna edge to the first pin
DEVKIT_W = 25.40

# Pin name = the GPIO number printed on the board.
DEVKIT_LEFT = ["3V3", "3V3", "RST", "IO4", "IO5", "IO6", "IO7", "IO15", "IO16", "IO17",
               "IO18", "IO8", "IO3", "IO46", "IO9", "IO10", "IO11", "IO12", "IO13", "IO14",
               "5V", "GND"]
DEVKIT_RIGHT = ["GND", "TX", "RX", "IO1", "IO2", "IO42", "IO41", "IO40", "IO39", "IO38",
                "IO37", "IO36", "IO35", "IO0", "IO45", "IO48", "IO47", "IO21", "IO20", "IO19",
                "GND", "GND"]


# ---- Classic ESP32 DevKit, 30-pin DOIT "ESP32 DevKit V1" style (fit INSTEAD of the S3) ---
# Rows run from the antenna end (top) to the USB end (bottom). Row pitch 25.4 mm is an
# ASSUMPTION carried over from carrier/design.py: confirm it with the fit print.
CLASSIC_ROW_PITCH = 25.4
CLASSIC_LEFT = ["EN", "VP", "VN", "D34", "D35", "D32", "D33", "D25", "D26", "D27",
                "D14", "D12", "D13", "GND", "VIN"]
CLASSIC_RIGHT = ["D23", "D22", "TX0", "RX0", "D21", "D19", "D18", "D5", "TX2", "RX2",
                 "D4", "D2", "D15", "GND", "3V3"]
# The classic chip has its own GPIO numbers, so each carrier net lands on a different pin
# than on the S3; the firmware for each chip carries its own pin map. VP, VN, D34, D35 are
# input-only (no output, no pull-up), so they carry only input signals.
# Not wired on the classic: GPS_TX, GPS_RX, SD_CS (no spare safe pins left). D12, D2, D15
# (strapping) and TX0/RX0 (console) stay open.
C1_NETS = {2: "MIC_SD", 3: "MODEM_RX", 4: "BAT_ADC", 5: "SPI_MISO", 6: "BTN_CALL",
           7: "BTN_END", 8: "I2S_BCLK", 9: "I2S_WS", 10: "AMP_DIN", 11: "LCD_LED",
           13: "T_CS", 14: "GND", 15: "5V_DEVC"}
C2_NETS = {1: "SPI_MOSI", 2: "LCD_DC", 5: "LCD_RST", 6: "CAN_TX", 7: "SPI_SCK",
           8: "LCD_CS", 9: "MODEM_TX", 10: "CAN_RX", 11: "MODEM_PWRKEY", 14: "GND",
           15: "3V3_DEVC"}
CLASSIC_LEN = 52.0

# Left row = the phone (15 signals), right row = the IoT node (8 signals).
# Left row, pin number -> net.
J1_NETS = {1: "3V3_DEV", 2: "3V3_DEV", 4: "BAT_ADC", 5: "BTN_CALL", 6: "BTN_END",
           7: "AMP_DIN", 8: "MIC_SD", 9: "I2S_BCLK", 10: "I2S_WS", 11: "LCD_LED",
           12: "LCD_DC", 15: "LCD_RST", 16: "LCD_CS", 17: "SPI_MOSI", 18: "SPI_SCK",
           19: "SPI_MISO", 20: "T_CS", 21: "5V_DEV", 22: "GND"}
# Right row, pin number -> net. IO38 and IO48 (the on-board RGB LED, by hardware
# revision) go to the breakout as spares.
J2_NETS = {1: "GND", 4: "SD_CS", 5: "CAN_TX", 6: "CAN_RX", 7: "MODEM_TX", 8: "MODEM_RX",
           9: "MODEM_PWRKEY", 10: "IO38", 16: "IO48", 17: "GPS_TX", 18: "GPS_RX",
           21: "GND", 22: "GND"}
# Left open on purpose: RST (EN), IO3, IO46, IO0, IO45 (strapping), IO19/IO20 (the
# USB port), TX/RX (UART0 console), IO35/IO36/IO37 (octal PSRAM on N8R8/N16R8 boards).

# ---- Phone: 2.8" ILI9341 module, 14-pin header (order printed on the back) -------------
LCD_PINS = [("VCC", "3V3"), ("GND", "GND"), ("CS", "LCD_CS"), ("RESET", "LCD_RST"),
            ("DC", "LCD_DC"), ("SDI", "SPI_MOSI"), ("SCK", "SPI_SCK"), ("LED", "LCD_LED"),
            ("SDO", NC), ("T_CLK", "SPI_SCK"), ("T_CS", "T_CS"), ("T_DIN", "SPI_MOSI"),
            ("T_DO", "SPI_MISO"), ("T_IRQ", NC)]

# ---- Phone: INMP441 module, 6 pins. ORDER IS AN ASSUMPTION: clones differ. ------------
# Microphone and amplifier share the bit clock and the word select (one full-duplex I2S).
MIC_PINS = [("L/R", "GND"), ("WS", "I2S_WS"), ("SCK", "I2S_BCLK"), ("SD", "MIC_SD"),
            ("3V3", "3V3"), ("GND", "GND")]

# ---- Phone: MAX98357A (Adafruit 3006 order). Runs from the 5 V rail for output power. --
AMP_PINS = [("5V", "5V"), ("GND", "GND"), ("SD", NC), ("GAIN", NC),
            ("DIN", "AMP_DIN"), ("BCLK", "I2S_BCLK"), ("LRC", "I2S_WS")]

# ---- IoT: modem breakout (SIM and its own regulator on the breakout). ASSUMED order. ---
# MODEM_TX is the ESP32's transmit line, so it goes to the modem's RXD pin.
MODEM_PINS = [("5V", "5V"), ("GND", "GND"), ("RXD", "MODEM_TX"), ("TXD", "MODEM_RX"),
              ("PWRKEY", "MODEM_PWRKEY"), ("RST", NC)]

# ---- IoT: GPS module. ASSUMED order. ---------------------------------------------------
GPS_PINS = [("3V3", "3V3"), ("GND", "GND"), ("RXD", "GPS_TX"), ("TXD", "GPS_RX"),
            ("PPS", NC)]

# ---- IoT: 3.3 V CAN transceiver breakout (SN65HVD230 type). ASSUMED order. -------------
CAN_PINS = [("3V3", "3V3"), ("GND", "GND"), ("CTX", "CAN_TX"), ("CRX", "CAN_RX"),
            ("CANH", "CANH"), ("CANL", "CANL")]

# ---- IoT: microSD SPI breakout. ASSUMED order. Shares SCK, MOSI, MISO with the display.
SD_PINS = [("GND", "GND"), ("VSD", "SD_VCC"), ("MISO", "SPI_MISO"), ("MOSI", "SPI_MOSI"),
           ("SCK", "SPI_SCK"), ("CS", "SD_CS")]

SOCKET = "Connector_PinSocket_2.54mm:PinSocket_1x%02d_P2.54mm_Vertical"
# Module ports: a male header for jumper wires. The holes are the same as a socket's, so a
# socket can be soldered instead when a module's pin order matches the port.
PORT = "Connector_PinHeader_2.54mm:PinHeader_1x%02d_P2.54mm_Vertical"
HEADER = "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical"
HEADER3 = "Connector_PinHeader_2.54mm:PinHeader_1x03_P2.54mm_Vertical"
RES = "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal"
CDISC = "Capacitor_THT:C_Disc_D5.0mm_W2.5mm_P5.00mm"
CELEC = "Capacitor_THT:CP_Radial_D8.0mm_P3.50mm"
TERM = "TerminalBlock:TerminalBlock_bornier-2_P5.08mm"
HDR12 = "Connector_PinHeader_2.54mm:PinHeader_1x12_P2.54mm_Vertical"
TP = "TestPoint:TestPoint_THTPad_D2.0mm_Drill1.0mm"
HOLE = "MountingHole:MountingHole_3.2mm_M3"  # plain 3.2 mm mounting hole


def _pins(names, nets):
    return [(str(i + 1), names[i], nets.get(i + 1)) for i in range(len(names))]


def _pairs(pairs):
    return [(str(i + 1), n, net) for i, (n, net) in enumerate(pairs)]


# ---- Breakout headers: every signal and power net on a 2.54 mm pin, for probing or for
# wiring a module whose pin order differs. Each header has its own GND pins. -------------
BREAKOUT_A = [("GND", "GND"), ("3V3", "3V3"), ("5V", "5V"), ("BAT_ADC", "BAT_ADC"),
              ("CALL", "BTN_CALL"), ("END", "BTN_END"), ("AMP_DIN", "AMP_DIN"),
              ("MIC_SD", "MIC_SD"), ("BCLK", "I2S_BCLK"), ("WS", "I2S_WS"),
              ("LCD_LED", "LCD_LED"), ("LCD_DC", "LCD_DC")]
BREAKOUT_B = [("GND", "GND"), ("LCD_RST", "LCD_RST"), ("LCD_CS", "LCD_CS"),
              ("T_CS", "T_CS"), ("MOSI", "SPI_MOSI"), ("SCK", "SPI_SCK"),
              ("MISO", "SPI_MISO"), ("SD_CS", "SD_CS"), ("CAN_TX", "CAN_TX"),
              ("CAN_RX", "CAN_RX"), ("CANH", "CANH"), ("CANL", "CANL")]
BREAKOUT_C = [("GND", "GND"), ("MDM_TX", "MODEM_TX"), ("MDM_RX", "MODEM_RX"),
              ("MDM_PWR", "MODEM_PWRKEY"), ("GPS_TX", "GPS_TX"), ("GPS_RX", "GPS_RX"),
              ("IO38", "IO38"), ("IO48", "IO48"), ("BAT+", "BAT+"), ("3V3", "3V3"),
              ("5V", "5V"), ("GND", "GND")]

# ref -> dict(value, footprint, pins=[(number, name, net)], x, y, rot, side, ...)
# x, y are the position of pin 1 in mm from the board's top-left corner (y grows down).
# side: "L"/"R" pin names printed west/east of a vertical socket, "T" a small header,
# "B" a breakout header laid along x (names printed beside each pin), "P" a test point.
# Optional: ref_at=(dx, dy) moves the reference text; note=(dx, dy, left) prints the value.
BOARD_W, BOARD_H = 194.0, 84.0
DX, DY = 50.8, 4.445     # the devkit's left row, pin 1
CY = 23.0                # classic pin 1, below the antenna zone (half-pitch off the S3 rows)
CX = DX - 5.08           # classic left row, interleaved with the S3 sockets (fit ONE devkit)
PARTS = {
    "J1": dict(value="ESP32-S3-DevKitC-1 left row (J1, 22-pin)", footprint=SOCKET % 22,
               pins=_pins(DEVKIT_LEFT, J1_NETS), x=DX, y=DY, rot=0, side="L", netlabels=True),
    "J2": dict(value="ESP32-S3-DevKitC-1 right row (J3, 22-pin)", footprint=SOCKET % 22,
               pins=_pins(DEVKIT_RIGHT, J2_NETS), x=DX + DEVKIT_ROW_PITCH, y=DY, rot=0, side="R",
               netlabels=True),
    # ---- phone: horizontal rows in bands that follow the devkit pins' heights ----
    "J8": dict(value="Battery pack in", footprint=TERM,
               pins=[("1", "BAT+", "BAT+"), ("2", "GND", "GND")], x=13.0, y=6.0, rot=0, side="T",
               note=(-1.0, 6.5, False)),
    "J6": dict(value="CALL (green)", footprint=HEADER,
               pins=[("1", "CALL", "BTN_CALL"), ("2", "GND", "GND")], x=25.0, y=6.0, rot=90, side="T",
               note=(-1.0, 4.0, True)),
    "J7": dict(value="END (red)", footprint=HEADER,
               pins=[("1", "END", "BTN_END"), ("2", "GND", "GND")], x=33.0, y=6.0, rot=90, side="T",
               note=(-1.0, 4.0, True)),
    "J4": dict(value="Microphone port", title="MIC", footprint=PORT % 6,
               pins=_pairs(MIC_PINS), x=5.0, y=16.0, rot=90, side="B"),
    "J5": dict(value="Amplifier port", title="AMP", footprint=PORT % 7,
               pins=_pairs(AMP_PINS), x=24.0, y=16.0, rot=90, side="B"),
    "R1": dict(value="120k", footprint=RES, pins=[("1", "~", "BAT+"), ("2", "~", "BAT_ADC")],
               x=5.0, y=28.0, rot=0, side="T", ref_at=(5.08, -1.6)),
    "R2": dict(value="100k", footprint=RES, pins=[("1", "~", "BAT_ADC"), ("2", "~", "GND")],
               x=21.0, y=28.0, rot=0, side="T", ref_at=(5.08, -1.6)),
    "C1": dict(value="100nF", footprint=CDISC, pins=[("1", "~", "BAT_ADC"), ("2", "~", "GND")],
               x=36.0, y=28.0, rot=0, side="T", ref_at=(2.5, -2.0)),
    "J3": dict(value="LCD 2.8in ILI9341 + XPT2046", footprint=SOCKET % 14,
               pins=_pairs(LCD_PINS), x=5.0, y=66.0, rot=90, side="B"),
    # ---- power ----
    "JP1": dict(value="3V3 jumper: devkit to rail", footprint=HEADER,
                pins=[("1", "DEV", "3V3_DEV"), ("2", "RAIL", "3V3")], x=41.0, y=3.5, rot=90, side="T",
                note=(-14.0, 3.2, True)),
    "JP2": dict(value="5V jumper: devkit to rail", footprint=HEADER,
                pins=[("1", "DEV", "5V_DEV"), ("2", "RAIL", "5V")], x=38.0, y=56.0, rot=90, side="T",
                note=(-1.0, 3.2, True)),
    "J9": dict(value="3V3 in (remove JP1)", footprint=HEADER,
               pins=[("1", "3V3", "3V3"), ("2", "GND", "GND")], x=170.0, y=66.0, rot=90, side="T",
               note=(-10.0, 3.2, True)),
    "J13": dict(value="5V in (remove JP2)", footprint=TERM,
                pins=[("1", "5V", "5V"), ("2", "GND", "GND")], x=182.0, y=70.0, rot=0, side="T",
                note=(-1.0, 6.5, False)),
    "C2": dict(value="470uF 10V (3V3)", footprint=CELEC, pins=[("1", "+", "3V3"), ("2", "-", "GND")],
               x=150.0, y=74.0, rot=0, side="T", ref_at=(1.75, -5.5)),
    "C3": dict(value="100nF (3V3)", footprint=CDISC, pins=[("1", "~", "3V3"), ("2", "~", "GND")],
               x=160.0, y=74.0, rot=0, side="T", ref_at=(2.5, -2.0)),
    "C4": dict(value="470uF 10V (5V)", footprint=CELEC, pins=[("1", "+", "5V"), ("2", "-", "GND")],
               x=130.0, y=74.0, rot=0, side="T", ref_at=(1.75, -5.5)),
    "C5": dict(value="100nF (5V)", footprint=CDISC, pins=[("1", "~", "5V"), ("2", "~", "GND")],
               x=140.0, y=74.0, rot=0, side="T", ref_at=(2.5, -2.0)),
    # ---- IoT: horizontal rows, top to bottom in the order of the right-row pins ----
    "J16": dict(value="CAN transceiver port", title="CAN", footprint=PORT % 6,
                pins=_pairs(CAN_PINS), x=82.0, y=6.0, rot=90, side="B"),
    "J17": dict(value="CAN bus (H, L)", footprint=TERM,
                pins=[("1", "CANH", "CANH"), ("2", "CANL", "CANL")], x=103.0, y=6.0, rot=0, side="T",
                note=(-1.0, 6.5, False)),
    "R3": dict(value="120R CAN end", footprint=RES, pins=[("1", "~", "CANH"), ("2", "~", "CAN_TERM")],
               x=98.0, y=19.0, rot=0, side="T", ref_at=(5.08, -1.6)),
    "JP3": dict(value="CAN 120R end: fit", footprint=HEADER,
                pins=[("1", "A", "CAN_TERM"), ("2", "B", "CANL")], x=114.0, y=19.0, rot=90, side="T",
                note=(-1.0, 3.2, True)),
    "J14": dict(value="Cellular modem port", title="MODEM", footprint=PORT % 6,
                pins=_pairs(MODEM_PINS), x=82.0, y=24.0, rot=90, side="B"),
    "J18": dict(value="microSD port", title="SD", footprint=PORT % 6,
                pins=_pairs(SD_PINS), x=82.0, y=36.0, rot=90, side="B"),
    "JP4": dict(value="SD VCC: 3V3 | 5V", footprint=HEADER3,
                pins=[("1", "3V3", "3V3"), ("2", "SDVCC", "SD_VCC"), ("3", "5V", "5V")],
                x=104.0, y=36.0, rot=90, side="T", note=(-1.0, 3.2, True)),
    "J15": dict(value="GPS port", title="GPS", footprint=PORT % 5,
                pins=_pairs(GPS_PINS), x=82.0, y=48.0, rot=90, side="B"),
    # ---- classic ESP32 devkit (fit INSTEAD of the S3 on J1/J2) ----
    "J19": dict(value="Classic ESP32 DevKit left row (30-pin)", footprint=SOCKET % 15,
                pins=_pins(CLASSIC_LEFT, C1_NETS), x=CX, y=CY, rot=0, side="N"),
    "J20": dict(value="Classic ESP32 DevKit right row (30-pin)", footprint=SOCKET % 15,
                pins=_pins(CLASSIC_RIGHT, C2_NETS), x=CX + CLASSIC_ROW_PITCH, y=CY, rot=0, side="N"),
    "JP5": dict(value="Classic 3V3 jumper", footprint=HEADER,
                pins=[("1", "DEV", "3V3_DEVC"), ("2", "RAIL", "3V3")], x=120.0, y=62.0, rot=90, side="T",
                note=(-1.0, 3.2, True)),
    "JP6": dict(value="Classic 5V (VIN) jumper", footprint=HEADER,
                pins=[("1", "DEV", "5V_DEVC"), ("2", "RAIL", "5V")], x=120.0, y=70.0, rot=90, side="T",
                note=(-1.0, 3.2, True)),
    # ---- spare supply pins beside the module bay ----
    "J21": dict(value="Module bay power", title="POWER", footprint=PORT % 6,
                pins=_pairs([("3V3", "3V3"), ("3V3", "3V3"), ("5V", "5V"), ("5V", "5V"),
                             ("GND", "GND"), ("GND", "GND")]), x=148.0, y=54.0, rot=90, side="B"),
    # ---- breakout and test ----
    "J10": dict(value="Breakout A", footprint=HDR12, pins=_pairs(BREAKOUT_A), x=84.0, y=60.0, rot=90, side="B"),
    "J11": dict(value="Breakout B", footprint=HDR12, pins=_pairs(BREAKOUT_B), x=84.0, y=68.0, rot=90, side="B"),
    "J12": dict(value="Breakout C", footprint=HDR12, pins=_pairs(BREAKOUT_C), x=84.0, y=76.0, rot=90, side="B"),
    "TP1": dict(value="TP 3V3", footprint=TP, pins=[("1", "~", "3V3")], x=56.0, y=78.0, rot=0, side="P"),
    "TP2": dict(value="TP GND", footprint=TP, pins=[("1", "~", "GND")], x=62.0, y=78.0, rot=0, side="P"),
    "TP3": dict(value="TP 5V", footprint=TP, pins=[("1", "~", "5V")], x=68.0, y=78.0, rot=0, side="P"),
    "TP4": dict(value="TP BAT_ADC", footprint=TP, pins=[("1", "~", "BAT_ADC")], x=74.0, y=78.0, rot=0, side="P"),
}
# Module bay: unconnected plated holes on a 2.54 mm grid, to screw, tie or solder any module
# down next to the ports. x0, y0 (first hole, mm from the board corner), columns, rows.
BAY = (132.0, 10.0, 20, 16)

MOUNT_HOLES = [(4.0, 4.0), (BOARD_W - 4.0, 4.0), (4.0, BOARD_H - 4.0), (BOARD_W - 4.0, BOARD_H - 4.0)]

# Antenna keep-out: no copper, track, via or pour under or beside the module's antenna.
# x0, y0, x1, y1 in mm from the board corner. The module is 18 mm wide, centred on the devkit.
_dx0 = DX - 1.27
_dy0 = DY - DEVKIT_EDGE_TO_PIN1
_cx0 = CX - 1.27
# One shared keep-out between the pad columns (S3 pins at x=50.8, classic right row at 71.12), so no
# pad sits inside it; it is a little narrower than a real antenna (52.5 to 70.0 of 52.5 to 72.9).
KEEPOUTS = [(_dx0 + 3.0, 0.0, CX + CLASSIC_ROW_PITCH - 1.12, CY - 2.54)]
# Devkit outlines for the silkscreen: (label, x0, y0, x1, y1).
DEVKIT_OUTLINES = [
    ("ESP32-S3-DevKitC-1 (fit ONE devkit)", DX - 1.27, _dy0, DX + DEVKIT_ROW_PITCH + 1.27, _dy0 + DEVKIT_LEN),
    ("Classic ESP32 DevKit 30-pin (fit ONE devkit)", CX - 1.27, CY - 2.54, CX + CLASSIC_ROW_PITCH + 1.27, CY - 2.54 + CLASSIC_LEN)]

# Silkscreen boxes that show which parts belong to which product: (title, x0, y0, x1, y1).
GROUPS = [("PHONE", 2.0, 2.0, 46.0, 80.0), ("IOT", 78.0, 2.0, 106.0, 56.0)]


# Supply track widths in mm (signals are 0.3). 5 V carries the modem's bursts.
POWER_WIDTHS = [(1.5, ["5V"]), (1.0, ["3V3", "3V3_DEV", "5V_DEV", "3V3_DEVC", "5V_DEVC", "SD_VCC"])]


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
