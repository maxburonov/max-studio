#!/usr/bin/env python3
# "Drum Kit" window mockup v1 (user 2026-12-12 08:29): the live drum track's sounds, swapped by ear.
import subprocess
W, H = 760, 460
o = []
def rect(x, y, w, h, c, r=0, stroke=None):
    s = f' stroke="{stroke}" stroke-width="1"' if stroke else ''
    o.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{c}"{s}/>')
def text(x, y, s, size=12, fill="#e6e6e6", weight=400, anchor="start", ls=0):
    o.append(f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" font-weight="{weight}" text-anchor="{anchor}" letter-spacing="{ls}">{s}</text>')
def btn(x, y, w, s, acc=False):
    rect(x, y, w, 26, "#7c4dff" if acc else "#2a2a2e", 6, None if acc else "#3c3c42"); text(x + w / 2, y + 17, s, 11, "#fff" if acc else "#ececf0", 600, "middle")
def wave(x, y, w, h, seed):
    import math
    pts = []
    for i in range(0, w, 2):
        a = math.exp(-i / (w * 0.35)) * (0.9 if (i * seed) % 7 < 4 else 0.5)
        pts.append(f"{x+i},{y + h/2 - a*h/2}");
    pts2 = [f"{x+i},{y + h/2 + (y + h/2 - float(p.split(',')[1]))}" for i, p in zip(range(0, w, 2), pts)]
    o.append(f'<polygon points="{" ".join(pts + pts2[::-1])}" fill="#7c4dff" opacity="0.85"/>')

ACC = "#7c4dff"
rect(0, 0, W, H, "#161618", 12)
rect(0, 0, W, 46, "#1f1f22", 12); rect(0, 40, W, 6, "#1f1f22"); rect(0, 45, W, 1, "#000")
for i, c in enumerate(["#ff5f57", "#febc2e", "#28c840"]): o.append(f'<circle cx="{20+i*20}" cy="23" r="6" fill="{c}"/>')
text(W / 2, 28, "Drum Kit  ·  Drums (live)", 14, "#ececf0", 600, "middle")

y = 62
text(28, y + 14, "CHOSEN BY EAR", 10, "#8a8a92", 700, ls=1.4)
text(140, y + 14, "each sound is the library sample closest to the hit in the Suno stem  ·  Style: Deep House", 11, "#8a8a92")
rect(28, y + 24, W - 56, 1, "#2a2a2e")

rows = [("#2f7de1", "Kick", "C1", "DH_Kick_07 (PML Afro House)", "match 92 %", "1 / 10"),
        ("#ff3d7f", "Snare", "D1", "KSHMR_Snare_Tight_03", "match 84 %", "3 / 10"),
        ("#00c2a8", "Hat", "F#1", "Splice_Hat_Closed_12", "match 88 %", "1 / 10"),
        ("#ff7a1a", "Open hat", "A#1", "— not in the stem", "", "")]
y = 100
for col, name, key, file, match, pos in rows:
    rect(28, y, W - 56, 64, "#1c1c1f", 8)
    rect(42, y + 19, 26, 26, col, 7); text(55, y + 36, key, 9, "#fff", 700, "middle")
    text(80, y + 27, name, 13, "#ececf0", 600)
    text(80, y + 46, file, 11, "#9a9aa2" if match else "#55555c")
    if match:
        wave(330, y + 14, 120, 36, len(name))
        btn(466, y + 19, 30, "▶"); btn(504, y + 19, 30, "◀"); text(553, y + 36, pos, 11, "#9a9aa2", 600, "middle"); btn(568, y + 19, 30, "▶")
        text(626, y + 31, match, 10, "#9a9aa2"); btn(626, y + 36, 64, "Browse", False)
    else:
        btn(466, y + 19, 80, "Add sound")
    y += 72

rect(0, H - 62, W, 62, "#1a1a1d"); rect(0, H - 62, W, 1, "#000")
text(28, H - 26, "Drop a sample from the Browser on a row to use it. ◀ ▶ walk the 10 closest matches, each plays at once.", 11, "#8a8a92")
btn(W - 148, H - 46, 120, "Pick all again", False)

svg = f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" font-family="Inter, Helvetica Neue, Arial, sans-serif">' + "".join(o) + '</svg>'
open("/tmp/drum_kit_v1.svg", "w").write(svg)
subprocess.run(["rsvg-convert", "-z", "2", "/tmp/drum_kit_v1.svg", "-o", "design/drum_kit_v1.png"], check=True)
print("design/drum_kit_v1.png")
