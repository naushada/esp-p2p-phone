# ---------------------------------------------------------------------------
# File:        docs/images/src/gen_fit_module_board.py
# Created:     2026-12-18
# Description: Generates the concept drawing(s) for the layout D fit check with a small module board: fit-check-layout-d-module-board.svg.
#              Plain Python 3, no packages. Run from the repository root:
#                python3 docs/images/src/gen_fit_module_board.py docs/images/fit-check-layout-d-module-board.svg
#              Part sizes are vendor figures where found (see docs/HARDWARE.md), otherwise
#              estimates; nothing here is measured on the parts in hand.
# ---------------------------------------------------------------------------
import sys
K = 4
INK, MUTE = "#1d1f22", "#4a4e53"
FONT = "system-ui,-apple-system,'Segoe UI',sans-serif"
p = []
def a(x): p.append(x)
def rect(x, y, w, h, fill="none", stroke="none", sw=1, rx=0, dash=None, op=1):
    d = f' stroke-dasharray="{dash}"' if dash else ""
    a(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" fill-opacity="{op}" stroke="{stroke}" stroke-width="{sw}"{d}/>')
def circ(cx, cy, r, fill="none", stroke="none", sw=1, dash=None, op=1):
    d = f' stroke-dasharray="{dash}"' if dash else ""
    a(f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="{fill}" fill-opacity="{op}" stroke="{stroke}" stroke-width="{sw}"{d}/>')
def text(x, y, t, size=13, fill=INK, anchor="start", weight="400"):
    t = t.replace("&", "&amp;").replace("<", "&lt;")
    a(f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" font-weight="{weight}" font-family="{FONT}">{t}</text>')

W, H = 1200, 1110
text(80, 52, "Layout D with a small module board: approximate fit check", 30, weight="700")
text(80, 80, "Sizes from vendor pages where found (marked vendor), otherwise estimates. Nothing measured on the parts in hand. 4 px per mm.", 14, MUTE)

def plan(x0, y0, title):
    text(x0, y0 - 14, title, 15, weight="600")
    rect(x0, y0, 110*K, 128*K, "#e4e1d8", "#6a6e73", 2, 22)
    rect(x0+3*K, y0+3*K, 104*K, 122*K, "none", "#8a8d92", 1, 14, "6 4")
    return lambda mx, my: (x0 + mx*K, y0 + my*K)

X1, Y1, X2, Y2 = 80, 150, 620, 150
P = plan(X1, Y1, "Front layer, just behind the face")
x, y = P(12, 7.5); rect(x, y, 86*K, 14*K, "none", INK, 1.5, 6, "5 3"); text(x+6, y+12, "slot 86 x 14", 11, MUTE)
cx, cy = P(55, 17.5); circ(cx, cy, 14*K, "#e9b949", "#9a7512", 1.5, op=0.65); text(cx, cy+4, "speaker 28", 12, INK, "middle")
cx, cy = P(55, 20); circ(cx, cy, 20*K, "none", "#b3261e", 2, "7 4")
text(x+86*K-6, y+12, "40 mm: no fit", 11, "#b3261e", "end")
x, y = P(12, 32); rect(x, y, 86*K, 50*K, "#4f9cc2", "#2d6482", 1.5, 3, op=0.6); text(x+86*K/2, y+25*K+4, "2.8 in module about 86 x 50 (vendors differ)", 13, INK, "middle")
for mx, col, lab in ((25, "#2f9e5b", "CALL"), (47.5, "#d24a43", "END")):
    cx, cy = P(mx, 107.5); circ(cx, cy, 6*K, col, "#1b1d20", 2); text(cx, cy+6*K+16, lab, 11, MUTE, "middle")
cx, cy = P(82.5, 107.5); circ(cx, cy, 3.5*K, "#0c0d0f"); text(cx, cy+3.5*K+16, "MIC", 11, MUTE, "middle")

R = plan(X2, Y2, "Rear layer: AA holder and a small main board side by side")
x, y = R(5, 40); rect(x, y, 70*K, 63.5*K, "#b9a6e0", "#5b3f8f", 2, 3, op=0.45); text(x+8, y+20, "4 x AA holder 70 x 63.5", 12, INK); text(x+8, y+36, "(vendor, turned on its side)", 11, MUTE)
x, y = R(76, 5); rect(x, y, 29*K, 118*K, "#6bbf8a", "#2f7d4d", 1.5, 4, op=0.45); text(x+4, y+112*K-6, "main board", 11, INK); text(x+4, y+112*K+8, "about 29 x 118", 11, INK)
x, y = R(77.5, 8); rect(x, y, 25.5*K, 18*K, "#d97757", "#9b4a30", 1.5, 2, op=0.7); text(x+25.5*K/2, y+18*K/2-2, "ESP32 module", 11, INK, "middle"); text(x+25.5*K/2, y+18*K/2+12, "25.5 x 18", 10, INK, "middle")
x, y = R(81, 32); rect(x, y, 19.4*K, 17.8*K, "#e9b949", "#9a7512", 1.5, 2, op=0.7); text(x+19.4*K/2, y+17.8*K/2-2, "amp", 11, INK, "middle"); text(x+19.4*K/2, y+17.8*K/2+12, "19.4 x 17.8", 10, INK, "middle")
x, y = R(81, 54); rect(x, y, 17.8*K, 17.8*K, "#b9b2d8", "#5b3f8f", 1.5, 2, op=0.8); text(x+17.8*K/2, y+17.8*K/2-2, "buck", 11, INK, "middle"); text(x+17.8*K/2, y+17.8*K/2+12, "17.8 sq", 10, INK, "middle")

# side stack
SY = 790
text(80, SY - 18, "Depth, front to back, at 8 px per mm", 15, weight="600")
segs = [("Face panel (estimate)", 3, "#8a8d92"), ("Screen module and speaker (estimate)", 7, "#4f9cc2"), ("Gap (estimate)", 2, "#d8d5cb"),
        ("AA holder, with the main board beside it (vendor, 19.1)", 19, "#5b3f8f"), ("Rear panel (estimate)", 3, "#8a8d92")]
x = 80
for name, mm, col in segs:
    rect(x, SY, mm*8, 40, col, "#1d1f22", 1)
    if mm >= 7: text(x+mm*4, SY+25, f"{mm}", 13, "#ffffff" if col in ("#5b3f8f", "#8a8d92") else INK, "middle", "600")
    x += mm*8
total = sum(s[1] for s in segs)
text(80, SY+64, f"About {total} mm in total (the Hammond 1599T in the docs is 41 or 46 mm deep).", 14, weight="600")
ly = SY + 92
for name, mm, col in segs:
    rect(80, ly-11, 14, 14, col, "#1d1f22", 1); text(102, ly, f"{name}: {mm} mm", 13); ly += 20
cy0 = SY + 92
notes = ["What it shows:",
         "A small custom board with the ESP32 module sits beside the AA holder,",
         "not the 100 x 90 devkit carrier stacked in front of it.",
         "Depth falls from about 56 mm to about 34 mm, under the 41 mm of the 1599T.",
         "Costs: this board is not designed, and the devkit carrier cannot do it.",
         "Keep metal and the cells away from the module's antenna end (check the datasheet).",
         "The speaker limit is unchanged: only a 28 mm round one fits."]
for i, n in enumerate(notes):
    text(520, cy0 + 20*i, n, 13, INK if i == 0 else MUTE, weight="600" if i == 0 else "400")
open(sys.argv[1], "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}"><rect width="{W}" height="{H}" fill="#f1efe9"/>' + "".join(p) + "</svg>")
print("ok", total)
