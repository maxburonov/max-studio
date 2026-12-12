#!/usr/bin/env python3
# "Rebuild Song" window mockup v1 (user 2026-12-12 07:29): Suno stems -> played again by instruments, one command, no questions.
import subprocess
W, H = 980, 640
o = []
def rect(x, y, w, h, c, r=0, stroke=None, sw=1):
    s = f' stroke="{stroke}" stroke-width="{sw}"' if stroke else ''
    o.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{c}"{s}/>')
def text(x, y, s, size=12, fill="#e6e6e6", weight=400, anchor="start", ls=0):
    o.append(f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" font-weight="{weight}" text-anchor="{anchor}" letter-spacing="{ls}">{s}</text>')
def toggle(x, y, on, acc="#7c4dff"):
    rect(x, y, 36, 20, acc if on else "#3a3a40", 10); rect(x + (18 if on else 2), y + 2, 16, 16, "#fff", 8)
def dropdown(x, y, w, s, dim=False):
    rect(x, y, w, 26, "#2a2a2e", 6, "#3c3c42"); text(x + 10, y + 17, s, 12, "#9a9aa2" if dim else "#ececf0", 500)
    o.append(f'<path d="M{x+w-16} {y+11} l5 5 l5 -5" stroke="#9a9aa2" stroke-width="1.6" fill="none"/>')
def icon(x, y, c):
    rect(x, y, 26, 26, c, 7)

ACC = "#7c4dff"
rect(0, 0, W, H, "#161618", 12)
# title bar
rect(0, 0, W, 46, "#1f1f22", 12); rect(0, 40, W, 6, "#1f1f22"); rect(0, 45, W, 1, "#000")
for i, c in enumerate(["#ff5f57", "#febc2e", "#28c840"]): o.append(f'<circle cx="{20+i*20}" cy="23" r="6" fill="{c}"/>')
text(W / 2, 28, "Rebuild Song", 14, "#ececf0", 600, "middle")

# song line
y = 62
text(28, y + 16, "SONG", 10, "#8a8a92", 700, ls=1.4)
text(90, y + 17, "Hech kim sevmagan (Suno)", 13, "#ececf0", 600)
text(360, y + 17, "140 BPM", 13, "#ececf0", 700); text(432, y + 17, "Cm", 13, "#ececf0", 700)
text(470, y + 17, "found in the stems · change in the top bar if wrong", 11, "#8a8a92")
rect(28, y + 30, W - 56, 1, "#2a2a2e")

# table head
y = 106
for x, s in [(28, "STEM"), (300, "PLAY IT AS"), (470, "INSTRUMENT / SOUND"), (770, "HUMAN"), (862, "ORIGINAL")]:
    text(x, y, s, 10, "#8a8a92", 700, ls=1.4)
rect(28, y + 8, W - 56, 1, "#2a2a2e")

rows = [
    ("#ff3d7f", "Vocals",  "Vocals.wav",  "Keep as audio",     "—  (tune it yourself, or sing it again)", None, "Keep"),
    ("#2f7de1", "Drums",   "Drums.wav",   "Drums  →  MIDI",    "Step Rack · My kit (from my library)", 70, "Mute"),
    ("#7c4dff", "Bass",    "Bass.wav",    "Melody  →  MIDI",   "Max Sampler · Bass808.wav", 85, "Mute"),
    ("#00c2a8", "Keys",    "Other.wav",   "Chords  →  MIDI",   "Kontakt · Grand Piano Warm", 60, "Mute"),
    ("#ff7a1a", "Guitar",  "Guitar.wav",  "Keep as audio",     "—  (mixed part: stays as it is)", None, "Keep"),
]
y = 124
for col, name, file, mode, inst, hum, orig in rows:
    rect(28, y, W - 56, 58, "#1c1c1f", 8)
    icon(42, y + 16, col); text(80, y + 25, name, 13, "#ececf0", 600); text(80, y + 43, file, 11, "#8a8a92")
    dropdown(300, y + 16, 150, mode)
    dropdown(470, y + 16, 280, inst, dim=hum is None)
    if hum is None:
        text(770, y + 33, "—", 12, "#55555c")
    else:
        rect(770, y + 29, 70, 4, "#3a3a40", 2); rect(770, y + 29, int(70 * hum / 100), 4, ACC, 2)
        o.append(f'<circle cx="{770+int(70*hum/100)}" cy="{y+31}" r="6" fill="#fff"/>')
        text(846, y + 35, f"{hum}", 10, "#9a9aa2")
    dropdown(862, y + 16, 88, orig)
    y += 66

# options
y += 6
rect(28, y, W - 56, 1, "#2a2a2e"); y += 16
toggle(28, y, True); text(74, y + 15, "Instrumental version too:", 12, "#ececf0", 500)
text(240, y + 15, "the vocal line is played by", 12, "#9a9aa2"); dropdown(410, y - 3, 190, "Saxophone  (Kontakt)")
text(612, y + 15, "on its own track, so the song can go out with or without the voice", 11, "#8a8a92")
y += 36
toggle(28, y, True); text(74, y + 15, "Then: Listen + Balance (first mix levels), say the LUFS", 12, "#ececf0", 500)
y += 36
toggle(28, y, False); text(74, y + 15, "Export both: Song.wav and Song (instrumental).wav into the project folder", 12, "#ececf0", 500)

# footer
rect(0, H - 62, W, 62, "#1a1a1d"); rect(0, H - 62, W, 1, "#000")
text(28, H - 26, "MIDI is a sketch: listen, fix wrong notes in the piano roll. Originals stay muted for A/B. One undo step.", 11, "#8a8a92")
rect(W - 236, H - 46, 92, 32, "#2a2a2e", 7); text(W - 190, H - 25, "Cancel", 12, "#ececf0", 500, "middle")
rect(W - 132, H - 46, 104, 32, ACC, 7); text(W - 80, H - 25, "Rebuild", 13, "#fff", 700, "middle")

svg = f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" font-family="Inter, Helvetica Neue, Arial, sans-serif">' + "".join(o) + '</svg>'
open("/tmp/rebuild_song_v1.svg", "w").write(svg)
subprocess.run(["rsvg-convert", "-z", "2", "/tmp/rebuild_song_v1.svg", "-o", "design/rebuild_song_v1.png"], check=True)
print("design/rebuild_song_v1.png")
