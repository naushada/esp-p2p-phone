#!/usr/bin/env python3
# File: hardware/carrier/gen_sch.py
# Created: 2026-12-16
# Description: Writes carrier.kicad_sch (KiCad 8 format) from design.py. Every part is
#   a generic box symbol whose pins carry the real pin names; every connected pin has
#   a net label at its end, and unused pins carry a no-connect flag. No wires are
#   drawn: nets join by label name, which keeps the file easy to generate and check.
"""Generate the carrier schematic.  Usage: gen_sch.py OUT.kicad_sch"""
import sys
import uuid

import design

NS = uuid.UUID("5a1f0c2e-7d1b-4c55-9a7e-0c0ffee00001")
ROOT = str(uuid.uuid5(NS, "root"))
FONT = "(effects (font (size 1.27 1.27)))"
HIDE = "(effects (font (size 1.27 1.27)) hide)"

# Where each part's symbol origin goes on the A3 sheet (mm). Pins hang to the left.
SHEET_POS = {
    "J1": (70.0, 50.0), "J2": (150.0, 50.0), "J3": (240.0, 50.0),
    "J5": (70.0, 130.0), "J4": (150.0, 130.0),
    "J6": (240.0, 130.0), "J7": (240.0, 150.0),
    "J8": (70.0, 200.0), "J9": (150.0, 200.0),
    "J10": (310.0, 50.0), "J11": (370.0, 50.0), "JP1": (310.0, 130.0),
    "TP1": (310.0, 170.0), "TP2": (310.0, 185.0), "TP3": (370.0, 170.0), "TP4": (370.0, 185.0),
    "R1": (70.0, 235.0), "R2": (110.0, 235.0), "C1": (150.0, 235.0),
    "C2": (190.0, 235.0), "C3": (230.0, 235.0),
}


def uid(*key):
    return str(uuid.uuid5(NS, "/".join(str(k) for k in key)))


def q(s):
    return '"%s"' % str(s).replace("\\", "\\\\").replace('"', '\\"')


def snap(v):
    return round(v / 1.27) * 1.27


def lib_symbol(ref, part, prefix="carrier:"):
    n = len(part["pins"])
    name = "%s%s" % (prefix, ref)
    bottom = -(n - 1) * 2.54 - 1.27
    out = []
    out.append('    (symbol %s (pin_names (offset 1.016)) (exclude_from_sim no) (in_bom yes) (on_board yes)' % q(name))
    out.append('      (property "Reference" %s (at 5.08 2.54 0) %s)' % (q(ref[0]), FONT))
    out.append('      (property "Value" %s (at 5.08 %.2f 0) %s)' % (q(part["value"]), bottom - 2.54, FONT))
    out.append('      (property "Footprint" "" (at 0 0 0) %s)' % HIDE)
    out.append('      (property "Datasheet" "~" (at 0 0 0) %s)' % HIDE)
    out.append('      (symbol %s (rectangle (start -2.54 1.27) (end 12.7 %.2f) (stroke (width 0.254) (type default)) (fill (type background))))'
               % (q("%s_0_1" % ref), bottom))
    out.append('      (symbol %s' % q("%s_1_1" % ref))
    for k, (num, pname, _net) in enumerate(part["pins"]):
        out.append('        (pin passive line (at -5.08 %.2f 0) (length 2.54) (name %s %s) (number %s %s))'
                   % (-2.54 * k, q(pname), FONT, q(num), FONT))
    out.append('      )')
    out.append('    )')
    return "\n".join(out)


def instance(ref, part, x, y):
    out = []
    out.append('  (symbol (lib_id %s) (at %.2f %.2f 0) (unit 1) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (uuid %s)'
               % (q("carrier:%s" % ref), x, y, q(uid("sym", ref))))
    out.append('    (property "Reference" %s (at %.2f %.2f 0) %s)' % (q(ref), x + 5.08, y + 2.54, FONT))
    out.append('    (property "Value" %s (at %.2f %.2f 0) %s)'
               % (q(part["value"]), x + 5.08, y + 2.54 * len(part["pins"]) + 1.27, FONT))
    out.append('    (property "Footprint" %s (at %.2f %.2f 0) %s)' % (q(part["footprint"]), x, y, HIDE))
    out.append('    (property "Datasheet" "~" (at %.2f %.2f 0) %s)' % (x, y, HIDE))
    for num, _n, _net in part["pins"]:
        out.append('    (pin %s (uuid %s))' % (q(num), q(uid("pin", ref, num))))
    out.append('    (instances (project "carrier" (path %s (reference %s) (unit 1))))' % (q("/" + ROOT), q(ref)))
    out.append('  )')
    return "\n".join(out)


def build():
    out = ['(kicad_sch (version 20231120) (generator "carrier_gen") (generator_version "1.0")',
           '  (uuid %s)' % q(ROOT), '  (paper "A3")',
           '  (title_block (title "esp-p2p-phone carrier board") (date "2026-12-16") (rev "A")',
           '    (comment 1 "ESP32 DevKit (30-pin) + ILI9341/XPT2046 + INMP441 + MAX98357A + 2 buttons + battery divider")',
           '    (comment 2 "Pin map mirrors ports/esp32/components/phone/esp/pins.h"))',
           '  (lib_symbols']
    for ref, part in design.PARTS.items():
        out.append(lib_symbol(ref, part))
    out.append('  )')
    for ref, part in design.PARTS.items():
        x, y = (snap(v) for v in SHEET_POS[ref])
        out.append(instance(ref, part, x, y))
        for k, (num, _n, net) in enumerate(part["pins"]):
            px, py = x - 5.08, y + 2.54 * k
            if net:
                out.append('  (label %s (at %.2f %.2f 180) (fields_autoplaced yes) (effects (font (size 1.27 1.27)) (justify right bottom)) (uuid %s))'
                           % (q(net), px, py, q(uid("lbl", ref, num))))
            else:
                out.append('  (no_connect (at %.2f %.2f) (uuid %s))' % (px, py, q(uid("nc", ref, num))))
    notes = [
        (70.0, 20.0, "J1 / J2: the two 15-pin rows of the ESP32 DevKit V1 (30-pin). Pin 1 is at the antenna end. USB is at the bottom end."),
        (70.0, 25.0, "Unused devkit pins (EN VP VN D12 D2 D15 TX0 RX0 VIN) are left open on purpose; TX0/RX0 stay free for the USB serial console."),
        (70.0, 100.0, "J4 pin order is an ASSUMPTION: confirm it against your INMP441 module's silkscreen before ordering boards."),
        (70.0, 105.0, "J5 order is Vin, GND, SD, GAIN, DIN, BCLK, LRC (Adafruit 3006). SD and GAIN are open: amplifier always on, 9 dB gain."),
        (70.0, 180.0, "J8/R1/R2/C1: battery pack voltage to the ADC (GPIO 34) through the 120k/100k divider. J9: 3V3 from an external buck: remove the JP1 jumper first, so the devkit regulator is not back-fed."),
        (310.0, 100.0, "J10 / J11: breakout pins for every signal and power net (probing, or a module with a different pin order). TP1-TP4: test points."),
        (310.0, 105.0, "JP1: 3V3_DEV (devkit regulator) to the 3V3 rail. Fit a jumper shunt for normal use; remove it to power the rail from J9."),
        (70.0, 268.0, "SPI_MOSI and SPI_SCK are shared by the display and the touch chip. T_IRQ goes to GPIO 32 for later; the firmware does not read it yet."),
    ]
    for i, (x, y, text) in enumerate(notes):
        out.append('  (text %s (exclude_from_sim no) (at %.2f %.2f 0) (effects (font (size 1.5 1.5)) (justify left)) (uuid %s))'
                   % (q(text), x, y, q(uid("note", i))))
    out.append('  (sheet_instances (path "/" (page "1")))')
    out.append(')')
    return "\n".join(out) + "\n"


def build_lib():
    out = ['(kicad_symbol_lib (version 20231120) (generator "carrier_gen") (generator_version "1.0")']
    for ref, part in design.PARTS.items():
        out.append(lib_symbol(ref, part, prefix=""))
    out.append(")")
    return "\n".join(out) + "\n"


if __name__ == "__main__":
    with open(sys.argv[1], "w") as f:
        f.write(build())
    print("wrote", sys.argv[1])
    if len(sys.argv) > 2:
        with open(sys.argv[2], "w") as f:
            f.write(build_lib())
        print("wrote", sys.argv[2])
