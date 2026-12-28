# Max Match 3D mockup: the VU face as a flat printed picture (our own drawing), used as a texture in scene.py.
# Run: python3 vu_face.py <label>  -> vu_<label>.svg ; then rendered to PNG by node (see README in scene.py)
import math, sys
label = sys.argv[1]
W, H, cx, cy, R = 1000, 620, 500, 760, 590
pos = {-20: 0, -10: .22, -7: .34, -5: .44, -3: .56, -2: .63, -1: .71, 0: .80, 1: .87, 2: .94, 3: 1}
ang = lambda t: math.radians(-40 + 80 * t)
pt = lambda t, r: (cx + r * math.sin(ang(t)), cy - r * math.cos(ang(t)))
s = f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}"><defs><radialGradient id="g" cx="50%" cy="110%" r="95%"><stop offset="0" stop-color="#fffdf0"/><stop offset=".55" stop-color="#fff1c4"/><stop offset="1" stop-color="#f2cf86"/></radialGradient></defs><rect width="{W}" height="{H}" fill="url(#g)"/>'
(x0, y0), (x1, y1) = pt(0, R), pt(.80, R); s += f'<path d="M{x0:.1f},{y0:.1f} A{R},{R} 0 0 1 {x1:.1f},{y1:.1f}" fill="none" stroke="#17120c" stroke-width="7"/>'
(x0, y0), (x1, y1) = pt(.80, R + 10), pt(1, R + 10); s += f'<path d="M{x0:.1f},{y0:.1f} A{R+10},{R+10} 0 0 1 {x1:.1f},{y1:.1f}" fill="none" stroke="#c01a14" stroke-width="28"/>'
for d, t in pos.items():
    (a, b), (c, e), (tx, ty) = pt(t, R), pt(t, R + 46), pt(t, R + 92); col = "#c01a14" if d > 0 else "#17120c"
    s += f'<line x1="{a:.1f}" y1="{b:.1f}" x2="{c:.1f}" y2="{e:.1f}" stroke="{col}" stroke-width="6"/><text x="{tx:.1f}" y="{ty+14:.1f}" text-anchor="middle" font-size="40" font-weight="700" fill="{col}" font-family="Inter,Helvetica,Arial">{abs(d)}</text>'
for i in range(41):
    (a, b), (c, e) = pt(i / 40, R - 26), pt(i / 40, R - 6); s += f'<line x1="{a:.1f}" y1="{b:.1f}" x2="{c:.1f}" y2="{e:.1f}" stroke="#17120c" stroke-width="2.6"/>'
s += f'<text x="{cx}" y="400" text-anchor="middle" font-size="62" font-weight="800" fill="#17120c" font-family="Inter,Helvetica,Arial">VU</text><text x="{cx}" y="452" text-anchor="middle" font-size="27" font-weight="600" letter-spacing="9" fill="#17120c" font-family="Inter,Helvetica,Arial">{label}</text></svg>'
open(f"vu_{label.lower()}.svg", "w").write(s)
