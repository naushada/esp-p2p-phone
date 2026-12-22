#!/usr/bin/env python3
# File: hardware/carrier/check_nets.py
# Created: 2026-12-16
# Description: Fails unless the schematic netlist (KiCad XML), the PCB pad nets (JSON from
#   gen_pcb.py nets) and design.py all describe the same connections.
"""Usage: check_nets.py SCHEMATIC.xml PCB-NETS.json"""
import json
import sys
import xml.etree.ElementTree as ET

import design


def sch_nets(path):
    out = {}
    for net in ET.parse(path).getroot().iter("net"):
        name = net.get("name").lstrip("/")
        nodes = sorted("%s.%s" % (n.get("ref"), n.get("pin")) for n in net.iter("node"))
        if name.startswith("unconnected-") or len(nodes) < 2:
            continue
        out[name] = nodes
    return out


def main():
    want = {k: v for k, v in design.connections().items() if len(v) >= 2}
    got_sch = sch_nets(sys.argv[1])
    got_pcb = {k.lstrip("/"): v for k, v in json.load(open(sys.argv[2])).items() if len(v) >= 2}
    bad = 0
    for label, got in (("schematic", got_sch), ("pcb", got_pcb)):
        for name in sorted(set(want) | set(got)):
            if want.get(name) != got.get(name):
                bad += 1
                print("MISMATCH %s net %s: design=%s %s=%s" % (label, name, want.get(name), label, got.get(name)))
    print("check_nets: %d nets, %s" % (len(want), "OK (schematic = pcb = design)" if not bad else "%d mismatches" % bad))
    sys.exit(1 if bad else 0)


main()
