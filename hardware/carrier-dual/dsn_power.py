#!/usr/bin/env python3
# File: hardware/carrier-dual/dsn_power.py
# Created: 2026-12-22
# Description: Gives the supply nets their own net classes in the Specctra .dsn, so Freerouting
#   routes them wider than signals (the modem draws about 2 A in bursts from the 5 V rail).
#   Usage: dsn_power.py BOARD.dsn
"""Add wide supply-net classes to a KiCad-exported .dsn."""
import re
import sys

import design

path = sys.argv[1]
dsn = open(path).read()
m = re.search(r"\(class kicad_default(.*?)\(circuit\s*\(use_via\s+(\S+?)\)\s*\)", dsn, re.S)
if not m:
    raise SystemExit("dsn_power: default class not found")
names, via = m.group(1), m.group(2)
classes = ""
for i, (width, nets) in enumerate(design.POWER_WIDTHS):
    for net in nets:
        names, n = re.subn(r'(?<=\s)"?%s"?(?=\s|$)' % re.escape(net), "", names)
        if n != 1:
            raise SystemExit("dsn_power: net %s listed %d times" % (net, n))
    classes += "(class power%d %s (circuit (use_via %s)) (rule (width %d) (clearance 200.1)))\n    " % (
        i, " ".join('"%s"' % x for x in nets), via, round(width * 1000))
dsn = dsn[:m.start()] + classes + "(class kicad_default" + names + dsn[m.start() + len("(class kicad_default") + len(m.group(1)):]
open(path, "w").write(dsn)
print("dsn_power: ok")
