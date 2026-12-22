#!/usr/bin/env python3
# File: hardware/carrier-dual/silk.py
# Created: 2026-12-22
# Description: All F.Silkscreen content of the dual carrier. apply() is idempotent and touches
#   silkscreen only, so it can be re-run on a routed board without moving any copper.
#   Run: silk.py BOARD.kicad_pcb   (inside the KiCad container).
"""Silkscreen generator: labels are placed so they miss pads, other silk and the board edge."""
import math
import sys

import pcbnew
from pcbnew import FromMM, ToMM, VECTOR2I

import design

OX, OY = 20.0, 20.0     # board top-left on the KiCad page, mm (same as gen_pcb.py)
SIZE = 0.9
# Short names for the breakout headers, whose rows are only 8 mm apart.
SHORT = {"BAT_ADC": "VBAT", "CALL": "CALL", "AMP_DIN": "ADIN", "MIC_SD": "MIC", "BCLK": "BCK",
         "LCD_LED": "LED", "LCD_DC": "DC", "LCD_RST": "RST", "LCD_CS": "LCS", "SD_CS": "SDCS",
         "CAN_TX": "CTX", "CAN_RX": "CRX", "MDM_TX": "MTX", "MDM_RX": "MRX", "MDM_PWR": "PWR",
         "GPS_TX": "GTX", "GPS_RX": "GRX"}


def box_of(x, y, text, size, justify, vertical=False):
    """Conservative box (x0, y0, x1, y1) of a stroke-font text, board mm."""
    w, h = len(text) * size * 0.95 + 0.2, size + 0.35
    if vertical:        # reads downwards from (x, y)
        return (x - h / 2, y, x + h / 2, y + w)
    x0 = {"l": x, "r": x - w, "c": x - w / 2}[justify]
    return (x0, y - h / 2, x0 + w, y + h / 2)


def hit(a, b):
    return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]


def item_box(item, grow):
    bb = item.GetBoundingBox()
    return (ToMM(bb.GetLeft()) - OX - grow, ToMM(bb.GetTop()) - OY - grow,
            ToMM(bb.GetRight()) - OX + grow, ToMM(bb.GetBottom()) - OY + grow)


class Silk:
    def __init__(self, board):
        self.board, self.taken, self.failed = board, [], []

    def free(self, box):
        if box[0] < 0.4 or box[1] < 0.4 or box[2] > design.BOARD_W - 0.4 or box[3] > design.BOARD_H - 0.4:
            return False
        return not any(hit(box, t) for t in self.taken)

    def put(self, t, text, x, y, size, justify, vertical=False):
        t.SetText(text)
        t.SetLayer(pcbnew.F_SilkS)
        t.SetTextSize(VECTOR2I(FromMM(size), FromMM(size)))
        t.SetTextThickness(FromMM(0.15))
        t.SetTextAngle(pcbnew.EDA_ANGLE(270 if vertical else 0, pcbnew.DEGREES_T))
        t.SetHorizJustify({"l": pcbnew.GR_TEXT_H_ALIGN_LEFT, "r": pcbnew.GR_TEXT_H_ALIGN_RIGHT,
                           "c": pcbnew.GR_TEXT_H_ALIGN_CENTER}[justify])
        t.SetPosition(VECTOR2I(FromMM(OX + x), FromMM(OY + y)))
        self.taken.append(box_of(x, y, text, size, justify, vertical))

    def fixed(self, text, x, y, justify="l", size=SIZE, vertical=False):
        t = pcbnew.PCB_TEXT(self.board)
        self.put(t, text, x, y, size, justify, vertical)
        self.board.Add(t)

    def near(self, text, ax, ay, size=SIZE, item=None, reach=14.0):
        """Place text at the free spot closest to the anchor (ax, ay)."""
        step = 0.25
        n = int(reach / step)
        spots = sorted(((math.hypot(i * step, j * step * 1.3), ax + i * step, ay + j * step)
                        for i in range(-n, n + 1) for j in range(-n, n + 1)))
        for _, x, y in spots:
            if self.free(box_of(x, y, text, size, "c")):
                t = item or pcbnew.PCB_TEXT(self.board)
                self.put(t, text, x, y, size, "c")
                if item is None:
                    self.board.Add(t)
                return
        self.failed.append(text)


def clean(board):
    """Remove board-level silk and the footprint silk that cannot be printed cleanly."""
    # Read the footprints first and use RemoveNative: after board.Remove() the KiCad 8 Python
    # bindings hand back untyped objects.
    fps = list(board.GetFootprints())
    pads = [item_box(p, 0.1) for fp in fps for p in fp.Pads()]
    for d in [d for d in board.GetDrawings() if d.GetLayer() == pcbnew.F_SilkS]:
        board.RemoveNative(d)
    for fp in fps:
        for g in list(fp.GraphicalItems()):
            if g.GetLayer() != pcbnew.F_SilkS:
                continue
            # J20 sits 2.54 mm from J2: their outlines would print on top of each other.
            # The terminal blocks and resistors also carry reference-free texts and lines
            # that run over their own pads.
            if fp.GetReference() == "J20" or g.GetClass() == "PCB_TEXT" \
                    or any(hit(item_box(g, 0.0), p) for p in pads):
                fp.RemoveNative(g)


def apply(board):
    clean(board)
    s = Silk(board)
    fps = {fp.GetReference(): fp for fp in board.GetFootprints()}
    for fp in fps.values():
        fp.Value().SetVisible(False)
        fp.Reference().SetVisible(False)
        s.taken += [item_box(p, 0.15) for p in fp.Pads()]
        s.taken += [item_box(g, 0.05) for g in fp.GraphicalItems() if g.GetLayer() == pcbnew.F_SilkS]

    # Pin names. They go first: each has one correct place.
    for ref, part in design.PARTS.items():
        for k, (num, pname, _net) in enumerate(part["pins"]):
            y = part["y"] + 2.54 * k
            if part["side"] == "L":     # inner side: the classic socket column is on the outside
                s.fixed(pname, part["x"] + 1.9, y, "l")
            elif part["side"] == "R":
                s.fixed(pname, part["x"] + 1.9, y, "l")
            elif part["side"] == "B":
                pad = [p for p in fps[ref].Pads() if p.GetNumber() == num][0].GetPosition()
                text = SHORT.get(pname, pname) if ref in ("J10", "J11", "J12") else pname
                s.fixed(text, ToMM(pad.x) - OX, ToMM(pad.y) - OY + 1.7, "l", vertical=True)

    # Where a pin name and a part outline collide, the pin name wins.
    names = [item_box(d, 0.0) for d in board.GetDrawings() if d.GetLayer() == pcbnew.F_SilkS]
    for fp in fps.values():
        for g in list(fp.GraphicalItems()):
            if g.GetLayer() == pcbnew.F_SilkS and any(hit(item_box(g, 0.1), n) for n in names):
                fp.RemoveNative(g)

    # Antenna keep-out box.
    for (x0, y0, x1, y1) in design.KEEPOUTS:
        y0 = max(y0, 1.0)
        y1 -= 1.8       # the drawn box stops short, leaving room for "J20"; the copper keep-out does not
        for (ax, ay, bx, by) in ((x0, y0, x1, y0), (x1, y0, x1, y1), (x1, y1, x0, y1), (x0, y1, x0, y0)):
            seg = pcbnew.PCB_SHAPE(board)
            seg.SetShape(pcbnew.SHAPE_T_SEGMENT)
            seg.SetStart(VECTOR2I(FromMM(OX + ax), FromMM(OY + ay)))
            seg.SetEnd(VECTOR2I(FromMM(OX + bx), FromMM(OY + by)))
            seg.SetLayer(pcbnew.F_SilkS)
            seg.SetWidth(FromMM(0.15))
            board.Add(seg)
            s.taken.append((min(ax, bx) - 0.2, min(ay, by) - 0.2, max(ax, bx) + 0.2, max(ay, by) + 0.2))
        s.near("ANTENNA", (x0 + x1) / 2, y0 + 6.0)
        s.near("NO COPPER", (x0 + x1) / 2, y0 + 8.0)

    # Reference designators next to their parts.
    for ref, part in design.PARTS.items():
        fp = fps[ref]
        pos = [p.GetPosition() for p in fp.Pads()]
        cx = sum(ToMM(p.x) for p in pos) / len(pos) - OX
        top = min(ToMM(p.y) for p in pos) - OY
        fp.Reference().SetVisible(True)
        ay = top - 2.2
        if ref == "J20":    # directly above its column, clear of the J2 outline
            cx, ay = cx - 0.2, top - 2.0
        s.near(ref, cx, ay, item=fp.Reference())

    # What each module port is for.
    for ref, part in design.PARTS.items():
        if part.get("title"):
            pos = [p.GetPosition() for p in fps[ref].Pads()]
            right = max(ToMM(p.x) for p in pos) - OX
            s.near(part["title"], right + 2.0 + len(part["title"]) * 0.5, ToMM(pos[0].y) - OY, size=1.0)

    x0, y0, cols, rows = design.BAY
    mx = x0 + 2.54 * (cols - 1) / 2
    s.near("MODULE BAY (not connected)", mx, y0 - 3.0, size=1.2)
    s.near("Port names = the module pin to wire to", mx, y0 + 2.54 * (rows - 1) + 3.0, size=1.0)

    # What each header, jumper and terminal is for.
    for ref, part in design.PARTS.items():
        if part["side"] == "T" and ref.startswith("J"):
            # JP1: the space under it belongs to J7, so a short note goes on its own line, to the left.
            if ref == "JP1":
                s.near("3V3 jumper", 34.0, 1.8)
            else:
                s.near(part["value"], part["x"] + 1.3, part["y"] + 4.0)
        elif part["side"] == "P":
            s.near(part["value"].replace("TP ", ""), part["x"], part["y"] + 2.6)

    mid = design.DX + design.DEVKIT_ROW_PITCH / 2
    for text, y in (("FIT ONE DEVKIT", 30.0), ("S3: J1+J2", 34.0), ("JP1+JP2", 36.0),
                    ("ESP32: J19+J20", 40.0), ("JP5+JP6", 42.0)):
        s.near(text, mid + 1.0, y, size=0.9)
    s.near("PHONE", 20.0, 45.0, size=2.0)
    s.near("IOT", 118.0, 45.0, size=2.0)
    s.near("dual carrier rev C 2026-12-22", 30.0, design.BOARD_H - 2.0, size=1.0)
    if s.failed:
        raise SystemExit("silk: no room for: %s" % ", ".join(s.failed))


if __name__ == "__main__":
    b = pcbnew.LoadBoard(sys.argv[1])
    apply(b)
    pcbnew.SaveBoard(sys.argv[1], b)
    print("silk: ok")
