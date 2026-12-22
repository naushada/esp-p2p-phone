#!/usr/bin/env python3
# File: hardware/carrier-dual/gen_sch.py
# Created: 2026-12-21
# Description: Writes carrier.kicad_sch (KiCad 8 format) from design.py. Every part is
#   a generic box symbol whose pins carry the real pin names; every connected pin has
#   a wire stub ending in a net label, and unused pins carry a no-connect flag. Parts join
#   by label name, which keeps the file easy to generate and check.
"""Generate the carrier schematic.  Usage: gen_sch.py OUT.kicad_sch"""
import sys
import uuid

import design

NS = uuid.UUID("5a1f0c2e-7d1b-4c55-9a7e-0c0ffee00001")
ROOT = str(uuid.uuid5(NS, "root"))
FONT = "(effects (font (size 1.27 1.27)))"
HIDE = "(effects (font (size 1.27 1.27)) hide)"

def sheet_positions():
    """Flow the parts onto the sheet in columns: (x, y) of each symbol origin, mm."""
    pos, x, y = {}, 70.0, 40.0
    for ref, part in design.PARTS.items():
        h = 2.54 * len(part["pins"]) + 12.0
        if y + h > 400.0:
            x, y = x + 75.0, 40.0
        pos[ref] = (x, y)
        y += h
    return pos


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
           '  (uuid %s)' % q(ROOT), '  (paper "A2")',
           '  (title_block (title "ESP32-S3 carrier: p2p phone + IoT node") (date "2026-12-21") (rev "A")',
           '    (comment 1 "ESP32-S3-DevKitC-1 + phone (ILI9341/XPT2046, INMP441, MAX98357A, buttons, battery) + IoT (CAN, modem, GPS, microSD)")',
           '    (comment 2 "Fit only the group you need: one board, two products"))',
           '  (lib_symbols']
    for ref, part in design.PARTS.items():
        out.append(lib_symbol(ref, part))
    out.append('  )')
    sheet = sheet_positions()
    for ref, part in design.PARTS.items():
        x, y = (snap(v) for v in sheet[ref])
        out.append(instance(ref, part, x, y))
        for k, (num, _n, net) in enumerate(part["pins"]):
            px, py = x - 5.08, y + 2.54 * k
            if net:
                # A short wire from the pin to its net label: every connected pin is drawn
                # connected, and pins with the same label name are one net.
                out.append('  (wire (pts (xy %.2f %.2f) (xy %.2f %.2f)) (stroke (width 0) (type default)) (uuid %s))'
                           % (px, py, px - 5.08, py, q(uid("wire", ref, num))))
                out.append('  (label %s (at %.2f %.2f 180) (fields_autoplaced yes) (effects (font (size 1.27 1.27)) (justify right bottom)) (uuid %s))'
                           % (q(net), px - 5.08, py, q(uid("lbl", ref, num))))
            else:
                out.append('  (no_connect (at %.2f %.2f) (uuid %s))' % (px, py, q(uid("nc", ref, num))))
    notes = [
        (70.0, 40.0, "J19 / J20: classic 30-pin ESP32 DevKit sockets, fit INSTEAD of J1 / J2 (never both). JP5 / JP6 are its 3V3 / VIN jumpers. GPS and microSD are not wired on the classic."),
        (70.0, 15.0, "J1 / J2: the two 22-pin rows (J1 and J3 on the board) of the ESP32-S3-DevKitC-1. Pin 1 is at the antenna end, USB at the bottom."),
        (70.0, 20.0, "Left row = phone signals, right row = IoT signals. Open on purpose: RST, IO3, IO46, IO0, IO45 (strapping), IO19/IO20 (USB), TX/RX (console), IO35-IO37 (octal PSRAM)."),
        (70.0, 25.0, "Phone group: J3 LCD, J4 microphone, J5 amplifier, J6/J7 buttons, J8 battery, R1/R2/C1. IoT group: J14 modem, J15 GPS, J16/J17 CAN, J18 microSD, JP3, JP4, R3."),
        (70.0, 30.0, "Module pin orders for J4, J5, J14, J15, J16 and J18 are ASSUMPTIONS: confirm each against the silkscreen of the module you own before ordering boards."),
        (70.0, 35.0, "JP1 / JP2: devkit 3V3 / 5V to the board rails; fit a shunt for normal use, remove it to feed the rail from J9 / J13. JP4 picks 3V3 or 5V for the SD module. JP3 fits the 120R CAN end resistor."),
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
