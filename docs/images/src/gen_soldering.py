# ---------------------------------------------------------------------------
# File:        docs/images/src/gen_soldering.py
# Created:     2026-12-19
# Description: Generates two beginner pictures: soldering-joint-guide.svg (one joint in four
#              steps, good and bad joints, the check before power) and soldering-bench-layout.svg
#              (a top view of a bench). Plain Python 3, no packages. Run from the repository root:
#                python3 docs/images/src/gen_soldering.py docs/images
#              These are schematic drawings, not photographs.
# ---------------------------------------------------------------------------
import os, sys
OUT = sys.argv[1]
INK, MUTE = "#1d1f22", "#4a4e53"
FONT = "system-ui,-apple-system,'Segoe UI',sans-serif"
SOLDER, COPPER, BOARD, PIN = "#d5d8dc", "#c9803a", "#3f8f5a", "#b8bcc2"

class S:
    def __init__(s, w, h): s.w, s.h, s.p = w, h, []
    def a(s, x): s.p.append(x)
    def rect(s, x, y, w, h, fill="none", stroke="none", sw=1, rx=0, op=1, dash=None):
        d = f' stroke-dasharray="{dash}"' if dash else ""
        s.a(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" fill-opacity="{op}" stroke="{stroke}" stroke-width="{sw}"{d}/>')
    def circ(s, cx, cy, r, fill="none", stroke="none", sw=1, op=1):
        s.a(f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="{fill}" fill-opacity="{op}" stroke="{stroke}" stroke-width="{sw}"/>')
    def ell(s, cx, cy, rx, ry, fill, stroke="none", sw=1):
        s.a(f'<ellipse cx="{cx}" cy="{cy}" rx="{rx}" ry="{ry}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"/>')
    def path(s, d, fill="none", stroke="none", sw=1):
        s.a(f'<path d="{d}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}" stroke-linecap="round"/>')
    def line(s, x1, y1, x2, y2, c=MUTE, sw=1):
        s.a(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{c}" stroke-width="{sw}" stroke-linecap="round"/>')
    def text(s, x, y, t, size=13, fill=INK, anchor="start", weight="400"):
        t = t.replace("&", "&amp;").replace("<", "&lt;")
        s.a(f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" font-weight="{weight}" font-family="{FONT}">{t}</text>')
    def save(s, name):
        open(os.path.join(OUT, name), "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" width="{s.w}" height="{s.h}" viewBox="0 0 {s.w} {s.h}"><rect width="{s.w}" height="{s.h}" fill="#f1efe9"/>' + "".join(s.p) + "</svg>")

def card(s, x, y, w, h): s.rect(x, y, w, h, "#fbfaf6", "#c9c5b8", 1.5, 12)

def board(s, px, py, bx0, bx1, top, pinx, padw, pintop):
    s.rect(px+bx0, py+top, bx1-bx0, 22, BOARD, "#2f6f45", 1)
    s.rect(px+pinx-padw/2, py+top-4, padw, 4, COPPER)
    s.rect(px+pinx-35, py+top+22, 70, 26, "#2a2d31", rx=3)
    s.text(px+pinx, py+top+40, "part", 11, "#e1e4e8", "middle")
    s.rect(px+pinx-4, py+pintop, 8, top+22-pintop, PIN, "#8a8d92", 1)

def fillet(s, px, py, top, pinx, half, tip, shine=False):
    l, r = px+pinx-half, px+pinx+half
    s.path(f"M {l},{py+top} Q {px+pinx-18},{py+top-8} {px+pinx-4},{py+tip} L {px+pinx+4},{py+tip} Q {px+pinx+18},{py+top-8} {r},{py+top} Z", SOLDER, "#8a8d92", 1)
    if shine: s.path(f"M {px+pinx-22},{py+top-6} Q {px+pinx-12},{py+top-22} {px+pinx-6},{py+tip+8}", "none", "#ffffff", 2.5)

def iron(s, tx, ty, angle=30):
    s.a(f'<g transform="translate({tx},{ty}) rotate({angle})"><rect x="-9" y="-90" width="18" height="70" rx="3" fill="#6b6f76"/>'
        f'<polygon points="-9,-22 9,-22 3,0 -3,0" fill="#cfd3d8" stroke="#6b6f76" stroke-width="1"/>'
        f'<rect x="-13" y="-170" width="26" height="80" rx="8" fill="#2a2d31"/></g>')

# ---------------------------------------------------------------- sheet 1
s = S(1240, 1190)
s.text(60, 52, "Soldering a through-hole joint: a picture guide", 30, weight="700")
s.text(60, 82, "Schematic drawings, side view of a pin through a board (not photographs). The joint is on the side of the board with the solder pad.", 14, MUTE)
s.text(60, 130, "One joint, in four steps", 18, weight="600")
steps = [("1  Heat the pin and the pad together", ["Touch the iron to both.", "About 1 to 2 seconds."]),
         ("2  Feed solder to the joint, not the iron", ["Touch the wire to the pin and pad", "on the side away from the iron."]),
         ("3  Pull the solder away first", ["A small amount is enough:", "the cone forms by itself."]),
         ("4  Then lift the iron", ["About 3 seconds in all. Hold", "the part still until it cools."])]
for i, (t1, t2) in enumerate(steps):
    px, py = 60 + i*300, 150
    card(s, px, py, 270, 330)
    board(s, px, py, 25, 245, 200, 135, 90, 120)
    if i == 0:
        iron(s, px+150, py+196); s.text(px+60, py+170, "heat", 12, "#b3261e", "middle")
    if i == 1:
        iron(s, px+150, py+196); s.line(px+35, py+95, px+126, py+186, "#c8ccd2", 5); s.ell(px+112, py+196, 16, 6, SOLDER, "#8a8d92")
    if i == 2:
        fillet(s, px, py, 200, 135, 46, 150); iron(s, px+150, py+196); s.line(px+30, py+70, px+70, py+118, "#c8ccd2", 5)
    if i == 3:
        fillet(s, px, py, 200, 135, 46, 150, True); iron(s, px+175, py+170, 25)
    s.text(px+16, py+268, t1, 14, weight="600"); s.text(px+16, py+290, t2[0], 13, MUTE); s.text(px+16, py+308, t2[1], 13, MUTE)

s.text(60, 530, "Good and bad joints", 18, weight="600")
cases = [("Good joint", ["Shiny and smooth, shaped", "like a small cone."]),
         ("Too much solder", ["A dome that hides the pin.", "Can join neighbours. Wick some off."]),
         ("Cold joint", ["Dull and lumpy; the solder sits on", "the pin, not the pad. Add flux, reheat."]),
         ("Solder bridge", ["Neighbouring pins joined by", "solder. Flux, braid, heat."]),
         ("Stray strand", ["A hair-thin wire or whisker", "across pads: likely the mic's", "SD to VDD short."])]
for i, (t1, ls) in enumerate(cases):
    px, py = 60 + i*236, 550
    card(s, px, py, 226, 300)
    if i < 3:
        board(s, px, py, 15, 211, 170, 113, 84, 100)
        if i == 0: fillet(s, px, py, 170, 113, 42, 130, True)
        if i == 1: s.ell(px+113, py+142, 54, 30, SOLDER, "#8a8d92")
        if i == 2:
            s.circ(px+113, py+124, 16, "#8e9196", "#6a6e73", 1.5); s.text(px+142, py+150, "gap", 11, "#b3261e")
    else:
        s.rect(px+14, py+60, 198, 120, BOARD, "#2f6f45", 1, 6)
        xs = (px+75, px+151)
        for cx in xs: s.circ(cx, py+120, 22, COPPER)
        if i == 3: s.rect(px+75, py+108, 76, 24, SOLDER, "#8a8d92", 1, 10)
        for cx in xs: s.circ(cx, py+120, 6, PIN, "#8a8d92", 1)
        if i == 4:
            s.path(f"M {px+90},{py+132} C {px+100},{py+170} {px+128},{py+170} {px+136},{py+132}", "none", "#2a2d31", 2)
            s.text(xs[0], py+90, "SD", 12, "#ffffff", "middle"); s.text(xs[1], py+90, "VDD", 12, "#ffffff", "middle")
    s.text(px+14, py+232, t1, 14, weight="600")
    for k, l in enumerate(ls): s.text(px+14, py+252 + 16*k, l, 12, MUTE)

s.text(60, 880, "After soldering, check before you power it up", 18, weight="600")
card(s, 60, 900, 1120, 250)
items = ["1  Brush the board with isopropyl alcohol and let it dry (flux residue can conduct).",
         "2  Look at every joint under the magnifier: shiny cones, no blobs, no strands.",
         "3  Multimeter on continuity (the beep setting), with the power off and USB unplugged.",
         "4  3V3 to GND must NOT beep. Neighbouring signal pins must NOT beep either",
         "    (for example the mic's SD and VDD). A beep means a short: find it before power-up."]
for i, t in enumerate(items): s.text(84, 940 + 30*i, t, 15)
s.rect(900, 925, 130, 200, "#d8b13a", "#8a6d12", 2, 14); s.rect(915, 940, 100, 48, "#cfe3d4", "#6a6e73", 1, 3)
s.text(965, 974, "BEEP", 20, INK, "middle", "700"); s.circ(965, 1038, 30, "#2a2d31"); s.line(965, 1038, 982, 1022, "#ffffff", 3)
s.line(930, 1125, 905, 1150, "#b3261e", 3); s.line(1000, 1125, 1040, 1150, "#2a2d31", 3)
s.save("soldering-joint-guide.svg")

# ---------------------------------------------------------------- sheet 2
b = S(1200, 900)
b.text(60, 52, "A starter bench, seen from above", 30, weight="700")
b.text(60, 82, "A schematic layout, not a photograph. The iron is on the right for right-handers; swap the sides if you are left-handed.", 14, MUTE)
b.rect(60, 110, 1080, 690, "#d9d3c3", "#b9b2a0", 2, 14)
def lab(x, y, t, anchor="middle"): b.text(x, y, t, 13, INK, anchor)
b.rect(330, 250, 390, 290, "#6f8a77", "#4f6a57", 2, 10); b.text(525, 274, "heat-proof silicone mat: work on it", 13, "#f4f7f4", "middle")
b.rect(455, 350, 140, 90, BOARD, "#2f6f45", 2, 6)
for i in range(6): b.circ(473 + i*20, 428, 4, "#d8b13a")
lab(525, 470, "your board, held steady")
b.circ(230, 440, 26, "#4a4e53"); b.line(230, 440, 230, 330, "#2a2d31", 4); b.circ(230, 310, 44, "#bfe3f0", "#2a2d31", 3, 0.6)
b.line(230, 440, 300, 395, "#2a2d31", 4); b.line(230, 440, 300, 440, "#2a2d31", 4); b.rect(296, 386, 22, 12, "#b3261e"); b.rect(296, 434, 22, 12, "#b3261e")
lab(230, 490, "helping hands with magnifier")
b.circ(150, 190, 24, "#f2d36b", "#a8871b", 2); b.line(150, 190, 235, 255, "#2a2d31", 4); lab(150, 232, "bright lamp")
b.rect(800, 330, 100, 130, "#4a4e53", rx=10); b.rect(760, 387, 220, 22, "#2a2d31", rx=11); b.a('<polygon points="760,387 730,395 760,409" fill="#cfd3d8" stroke="#6b6f76"/>')
lab(850, 484, "iron in its stand"); b.rect(1000, 330, 100, 64, "#2a2d31", rx=8); lab(1050, 414, "adapter / station")
b.line(980, 398, 1000, 362, "#2a2d31", 3)
b.circ(860, 560, 34, "#b08d3c", "#7a5f1c", 2); lab(860, 620, "brass wool tip cleaner")
b.circ(815, 195, 40, "#c8ccd2", "#6a6e73", 3); b.circ(815, 195, 14, "#d9d3c3", "#6a6e73", 2); lab(815, 255, "solder 0.6 to 0.8 mm")
b.rect(915, 150, 16, 80, "#6aa0d8", "#3f6fa0", 2, 8); lab(923, 252, "flux pen")
b.circ(1030, 195, 28, COPPER, "#8a5a24", 2); b.circ(1030, 195, 10, "#d9d3c3"); lab(1030, 252, "desoldering braid")
b.line(300, 640, 330, 740, "#4a4e53", 3); b.line(322, 640, 338, 740, "#4a4e53", 3); lab(330, 770, "fine tweezers")
b.rect(400, 650, 40, 90, "#d8403a", rx=6, op=0.9); b.rect(440, 650, 40, 90, "#2a2d31", rx=6); lab(440, 770, "flush cutters (stylised)")
b.rect(120, 590, 100, 170, "#d8b13a", "#8a6d12", 2, 12); b.rect(134, 604, 72, 36, "#cfe3d4", "#6a6e73", 1, 3); b.circ(170, 690, 22, "#2a2d31"); lab(170, 785, "multimeter")
b.rect(560, 640, 56, 100, "#dfe9ee", "#8a8d92", 2, 8); b.rect(574, 626, 28, 16, "#2a6fb0", rx=3); lab(588, 770, "isopropyl alcohol")
b.rect(640, 700, 70, 14, "#c9a56a", "#8a6d12", 1, 5); lab(675, 735, "cleaning brush")
b.circ(760, 690, 20, "#e8f2f6", "#2a2d31", 3, 0.7); b.circ(812, 690, 20, "#e8f2f6", "#2a2d31", 3, 0.7); b.line(780, 688, 792, 688, "#2a2d31", 3); lab(786, 735, "safety glasses")
b.circ(1060, 600, 38, "#e8e6df", "#6a6e73", 2)
for ang in (0, 90): b.a(f'<ellipse cx="1060" cy="600" rx="30" ry="9" fill="#9aa0a6" transform="rotate({ang} 1060 600)"/>')
b.circ(1060, 600, 7, "#4a4e53"); lab(1060, 664, "small fan: blow fumes away from you")
b.text(60, 840, "Also: stand the iron in its holder whenever you let go, keep its cable away from the edge of the mat, tie back long hair, and wash your hands after handling solder.", 13, MUTE)
b.save("soldering-bench-layout.svg")
print("ok")
