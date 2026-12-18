# ---------------------------------------------------------------------------
# File:        docs/images/src/gen_layouts.py
# Created:     2026-12-18
# Description: Generates the concept drawing(s) for layouts A to D (front faces of the concept phone): layout-a-speaker-left.svg, layout-b-speaker-bottom.svg, layout-c-speaker-above-screen.svg, layout-d-narrow-column.svg.
#              Plain Python 3, no packages. Run from the repository root:
#                python3 docs/images/src/gen_layouts.py docs/images
#              Part sizes are vendor figures where found (see docs/HARDWARE.md), otherwise
#              estimates; nothing here is measured on the parts in hand.
# ---------------------------------------------------------------------------
import math, sys, os
OUT = sys.argv[1]
INK, MUTE, CASE, EDGE, LAB = "#1d1f22", "#4a4e53", "#2a2d31", "#3a3e43", "#cfd3d8"
FONT = "system-ui,-apple-system,'Segoe UI',sans-serif"
MONO = "ui-monospace,Menlo,Consolas,monospace"

def esc(s): return s.replace("&", "&amp;").replace("<", "&lt;")

class Svg:
    def __init__(s, w, h): s.w, s.h, s.p = w, h, []
    def add(s, x): s.p.append(x)
    def rect(s, x, y, w, h, fill, rx=0, stroke="none", sw=0):
        s.add(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"/>')
    def circ(s, cx, cy, r, fill, stroke="none", sw=0):
        s.add(f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"/>')
    def text(s, x, y, t, size=14, fill=INK, anchor="start", weight="400", family=FONT, ls=0):
        s.add(f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" font-weight="{weight}" font-family="{family}" letter-spacing="{ls}">{esc(t)}</text>')
    def line(s, x1, y1, x2, y2, c=MUTE):
        s.add(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{c}" stroke-width="1"/>')
    def out(s):
        return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{s.w}" height="{s.h}" viewBox="0 0 {s.w} {s.h}">'
                f'<rect width="{s.w}" height="{s.h}" fill="#f1efe9"/>' + "".join(s.p) + "</svg>")

def screen(s, ox, oy, px, py):
    s.rect(ox+px, oy+py, 344, 240, "#15171a", 8, EDGE, 2)
    wx, wy = ox+px+56, oy+py+32
    s.rect(wx, wy, 232, 176, "#0c1b26", 3)
    s.text(wx+14, wy+30, "Connected", 15, "#8cc0d8", family=MONO)
    s.text(wx+218, wy+30, "--%", 15, "#8cc0d8", "end", family=MONO)
    s.text(wx+14, wy+98, "Ready", 32, "#e8f1f5", weight="600", family=MONO)
    s.text(wx+14, wy+158, "Press CALL", 21, "#a9cfe0", family=MONO)

def button(s, ox, oy, cx, cy, color, label):
    s.circ(ox+cx, oy+cy, 28, "#1b1d20"); s.circ(ox+cx, oy+cy, 24, color)
    s.text(ox+cx, oy+cy+48, label, 12, LAB, "middle", ls=1.7)

def mic(s, ox, oy, cx, cy):
    s.circ(ox+cx, oy+cy, 7, "#0c0d0f", EDGE, 2)
    s.text(ox+cx, oy+cy+28, "MIC", 12, LAB, "middle", ls=1.7)

def round_grille(s, ox, oy, cx, cy, r, label_dy):
    s.circ(ox+cx, oy+cy, r, CASE, EDGE, 3)
    for gy in range(-r+10, r-8, 16):
        for gx in range(-r+10, r-8, 16):
            if math.hypot(gx, gy) < r-9: s.circ(ox+cx+gx, oy+cy+gy, 2.4, "#0c0d0f")
    s.text(ox+cx, oy+cy+r+label_dy, "SPEAKER", 12, LAB, "middle", ls=1.7)

def slot_grille(s, ox, oy, x, y, w, h, step, bar, label_xy):
    s.rect(ox+x, oy+y, w, h, CASE, 14, EDGE, 3)
    k = y + 8
    while k + bar < y + h - 6:
        s.rect(ox+x+10, oy+k, w-20, bar, "#0c0d0f", 2); k += step
    lx, ly, anc = label_xy
    s.text(ox+lx, oy+ly, "SPEAKER", 12, LAB, anc, ls=1.7)

def frame(name, title, sub, fw, fh, wl, hl, body, notes):
    ox, oy = 80, 150
    s = Svg(max(fw + 160, 940), fh + oy + 60 + 24*len(notes))
    s.text(80, 52, title, 30, weight="700"); s.text(80, 80, sub, 14, MUTE)
    s.text(ox+fw/2, 118, wl, 14, MUTE, "middle"); s.line(ox, 130, ox+fw, 130)
    s.line(ox, 125, ox, 135); s.line(ox+fw, 125, ox+fw, 135)
    s.line(54, oy, 54, oy+fh); s.line(49, oy, 59, oy); s.line(49, oy+fh, 59, oy+fh)
    s.add(f'<text transform="translate(36,{oy+fh/2}) rotate(-90)" font-size="14" fill="{MUTE}" text-anchor="middle" font-family="{FONT}">{hl}</text>')
    s.rect(ox, oy, fw, fh, CASE, 22)
    body(s, ox, oy)
    y = oy + fh + 40
    for i, n in enumerate(notes):
        s.text(80, y + 22*i, n, 14, INK if i == 0 else MUTE, weight="600" if i == 0 else "400")
    open(os.path.join(OUT, name), "w").write(s.out())

def A(s, ox, oy):
    screen(s, ox, oy, 268, 40); button(s, ox, oy, 360, 400, "#2f9e5b", "CALL"); button(s, ox, oy, 520, 400, "#d24a43", "END")
    round_grille(s, ox, oy, 120, 280, 80, 22); mic(s, ox, oy, 760, 472)
def B(s, ox, oy):
    screen(s, ox, oy, 268, 36); button(s, ox, oy, 150, 156, "#2f9e5b", "CALL"); button(s, ox, oy, 730, 156, "#d24a43", "END")
    slot_grille(s, ox, oy, 96, 400, 320, 88, 16, 6, (256, 510, "middle")); mic(s, ox, oy, 820, 52)
def C(s, ox, oy):
    screen(s, ox, oy, 268, 112); button(s, ox, oy, 360, 416, "#2f9e5b", "CALL"); button(s, ox, oy, 520, 416, "#d24a43", "END")
    slot_grille(s, ox, oy, 200, 24, 480, 64, 13, 5, (696, 60, "start")); mic(s, ox, oy, 810, 500)
def D(s, ox, oy):
    slot_grille(s, ox, oy, 48, 30, 344, 56, 13, 5, (220, 22, "middle")); screen(s, ox, oy, 48, 108)
    button(s, ox, oy, 100, 430, "#2f9e5b", "CALL"); button(s, ox, oy, 190, 430, "#d24a43", "END"); mic(s, ox, oy, 330, 430)

frame("layout-a-speaker-left.svg", "Layout A: speaker on the left", "Concept drawing, 4 px per mm. Not built.", 880, 560, "220 mm", "140 mm", A,
      ["About 160 mm from the speaker to the mic. The docs ask for at least 15 cm.",
       "Round grille about 40 mm. Screen window about 58 x 44 mm is typical for a 2.8 inch module: confirm before cutting."])
frame("layout-b-speaker-bottom.svg", "Layout B: speaker at the bottom", "Concept drawing, 4 px per mm. Not built.", 880, 560, "220 mm", "140 mm", B,
      ["About 170 mm from the speaker to the mic, corner to corner. The docs ask for at least 15 cm.",
       "Slot grille about 80 x 22 mm. How loud the speaker is behind a slot this size is untested."])
frame("layout-c-speaker-above-screen.svg", "Layout C: speaker above the screen, mic below", "Concept drawing, 4 px per mm. Not built.", 880, 560, "220 mm", "140 mm", C,
      ["About 145 mm from the speaker to the mic, a little under the 15 cm in the docs (a centred mic: about 110 mm).",
       "Everything fits a column about 90 mm wide, so a smaller case could hold it, with a bigger echo risk."])
frame("layout-d-narrow-column.svg", "Layout D: a narrow column", "Concept drawing, 4 px per mm. Not built.", 440, 512, "about 110 mm", "about 128 mm", D,
      ["About 100 mm from the speaker to the mic, well short of the 15 cm in the docs.",
       "Needs a smaller case than the 220 x 140 mm Hammond 1599T (none looked up).",
       "The docs say a speakerphone with the mic near the speaker echoes and can howl. Untested."])
print("ok")
