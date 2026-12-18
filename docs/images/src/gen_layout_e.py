# ---------------------------------------------------------------------------
# File:        docs/images/src/gen_layout_e.py
# Created:     2026-12-18
# Description: Generates the concept drawing(s) for layout E (1.3 inch ST7789 screen): layout-e-st7789-1p3.svg.
#              Plain Python 3, no packages. Run from the repository root:
#                python3 docs/images/src/gen_layout_e.py docs/images/layout-e-st7789-1p3.svg
#              Part sizes are vendor figures where found (see docs/HARDWARE.md), otherwise
#              estimates; nothing here is measured on the parts in hand.
# ---------------------------------------------------------------------------
import sys
K = 4
INK, MUTE = "#1d1f22", "#4a4e53"
FONT = "system-ui,-apple-system,'Segoe UI',sans-serif"
MONO = "ui-monospace,Menlo,Consolas,monospace"
p = []
def a(x): p.append(x)
def rect(x, y, w, h, fill="none", stroke="none", sw=1, rx=0, dash=None, op=1):
    d = f' stroke-dasharray="{dash}"' if dash else ""
    a(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" fill-opacity="{op}" stroke="{stroke}" stroke-width="{sw}"{d}/>')
def circ(cx, cy, r, fill="none", stroke="none", sw=1, dash=None, op=1):
    d = f' stroke-dasharray="{dash}"' if dash else ""
    a(f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="{fill}" fill-opacity="{op}" stroke="{stroke}" stroke-width="{sw}"{d}/>')
def text(x, y, t, size=13, fill=INK, anchor="start", weight="400", family=FONT):
    t = t.replace("&", "&amp;").replace("<", "&lt;")
    a(f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" font-weight="{weight}" font-family="{family}">{t}</text>')
def line(x1, y1, x2, y2):
    a(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="#6a6e73" stroke-width="1"/>')

FW, FH = 100, 92
W, H = 1100, 960
text(80, 52, "Layout E: 1.3 inch ST7789 screen", 30, weight="700")
text(80, 80, "Sizes from vendor pages where found (marked vendor), otherwise estimates. Nothing measured. 4 px per mm.", 14, MUTE)

# dimension lines over the first plan
X1, Y1, X2 = 80, 150, 560
text(X1 + FW*K/2, 104, "about 100 mm", 14, MUTE, "middle"); line(X1, 114, X1+FW*K, 114); line(X1, 109, X1, 119); line(X1+FW*K, 109, X1+FW*K, 119)
line(54, Y1, 54, Y1+FH*K); line(49, Y1, 59, Y1); line(49, Y1+FH*K, 59, Y1+FH*K)
a(f'<text transform="translate(36,{Y1+FH*K/2}) rotate(-90)" font-size="14" fill="{MUTE}" text-anchor="middle" font-family="{FONT}">about 92 mm</text>')

def plan(x0, y0, title):
    text(x0, y0 - 14, title, 15, weight="600")
    rect(x0, y0, FW*K, FH*K, "#e4e1d8", "#6a6e73", 2, 22)
    rect(x0+3*K, y0+3*K, (FW-6)*K, (FH-6)*K, "none", "#8a8d92", 1, 14, "6 4")
    return lambda mx, my: (x0 + mx*K, y0 + my*K)

P = plan(X1, Y1, "Front layer, just behind the face")
x, y = P(10.1, 10.1); rect(x, y, 35.8*K, 35.8*K, "#4f9cc2", "#2d6482", 1.5, 3, op=0.6)
text(x+35.8*K/2, y+35.8*K+14, "module 35.8 square (vendor)", 11, MUTE, "middle")
x, y = P(15, 15); rect(x, y, 26*K, 26*K, "#0c1b26", "none", 0, 2)
text(x+6, y+18, "Connected", 10, "#8cc0d8", family=MONO); text(x+6, y+56, "Ready", 15, "#e8f1f5", weight="600", family=MONO); text(x+6, y+92, "Press CALL", 10, "#a9cfe0", family=MONO)
cx, cy = P(73, 28); circ(cx, cy, 20*K, "#e9b949", "#9a7512", 1.5, op=0.65); text(cx, cy+4, "speaker 40", 13, INK, "middle")
for mx, col, lab in ((48, "#2f9e5b", "CALL"), (68, "#d24a43", "END")):
    cx, cy = P(mx, 68); circ(cx, cy, 6*K, col, "#1b1d20", 2); text(cx, cy+6*K+15, lab, 11, MUTE, "middle")
cx, cy = P(12, 80); circ(cx, cy, 3.5*K, "#0c0d0f"); text(cx, cy-3.5*K-6, "MIC", 11, MUTE, "middle")

R = plan(X2, Y1, "Rear layer: AA holder and a small main board")
x, y = R(3.5, 10); rect(x, y, 63.5*K, 70*K, "#b9a6e0", "#5b3f8f", 2, 3, op=0.45); text(x+8, y+20, "4 x AA holder 63.5 x 70", 12); text(x+8, y+36, "(vendor)", 11, MUTE)
x, y = R(68, 5); rect(x, y, 29*K, 80*K, "#6bbf8a", "#2f7d4d", 1.5, 4, op=0.45); text(x+3, y+80*K-14, "main board", 11); text(x+3, y+80*K-2, "about 29 x 80", 11)
x, y = R(69.5, 7); rect(x, y, 25.5*K, 18*K, "#d97757", "#9b4a30", 1.5, 2, op=0.7); text(x+25.5*K/2, y+18*K/2-2, "ESP32 module", 11, INK, "middle"); text(x+25.5*K/2, y+18*K/2+12, "25.5 x 18", 10, INK, "middle")
x, y = R(73, 29); rect(x, y, 19.4*K, 17.8*K, "#e9b949", "#9a7512", 1.5, 2, op=0.7); text(x+19.4*K/2, y+17.8*K/2-2, "amp", 11, INK, "middle"); text(x+19.4*K/2, y+17.8*K/2+12, "19.4 x 17.8", 10, INK, "middle")
x, y = R(73.5, 50); rect(x, y, 17.8*K, 17.8*K, "#b9b2d8", "#5b3f8f", 1.5, 2, op=0.8); text(x+17.8*K/2, y+17.8*K/2-2, "buck", 11, INK, "middle"); text(x+17.8*K/2, y+17.8*K/2+12, "17.8 sq", 10, INK, "middle")

SY = 610
text(80, SY - 18, "Depth, front to back, at 8 px per mm", 15, weight="600")
segs = [("Face panel (estimate)", 3, "#8a8d92"), ("Screen module (vendor, 5.3)", 5.3, "#4f9cc2"), ("Gap (estimate)", 2, "#d8d5cb"),
        ("AA holder, with the main board beside it (vendor, 19.1)", 19.1, "#5b3f8f"), ("Rear panel (estimate)", 3, "#8a8d92")]
x = 80
for name, mm, col in segs:
    rect(x, SY, mm*8, 40, col, INK, 1)
    if mm >= 5: text(x+mm*4, SY+25, f"{mm:g}", 13, "#ffffff" if col in ("#5b3f8f", "#8a8d92") else INK, "middle", "600")
    x += mm*8
total = sum(s[1] for s in segs)
text(80, SY+64, f"About {total:.0f} mm in total (the speaker's depth is not known).", 14, weight="600")
ly = SY + 92
for name, mm, col in segs:
    rect(80, ly-11, 14, 14, col, INK, 1); text(102, ly, f"{name}: {mm:g} mm", 13); ly += 20
notes = ["What it shows:",
 "Face about 100 x 92 mm, against 110 x 128 for layout D (about 35% less area).",
 "The 40 mm speaker now fits, beside the screen.",
 "The AA holder sets the size now: 63.5 wide plus a 29 mm board is 92.5 mm,",
 "in a 94 mm interior. There is almost no spare room.",
 "Text size: the firmware draws a 2x font. On a 26 mm window that is letters",
 "about 1.5 mm tall (2.5 mm on the 2.8 inch screen). A 3x font gives about",
 "2.3 mm and 15 characters per row. That is a code change.",
 "Echo: about 83 mm from the speaker to the mic, short of the 15 cm in the docs.",
 "No touch on this module; CALL and END are the controls."]
for i, n in enumerate(notes):
    text(520, SY + 92 + 20*i, n, 13, INK if i == 0 else MUTE, weight="600" if i == 0 else "400")
open(sys.argv[1], "w").write(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}"><rect width="{W}" height="{H}" fill="#f1efe9"/>' + "".join(p) + "</svg>")
print("ok", total)
