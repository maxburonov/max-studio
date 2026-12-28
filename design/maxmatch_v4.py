# Max Match window mockup v4 (376): in Max Glow's own look (design/maxglow_fresh.png, src/MaxGlow.h) - a night-glass
# display on top with a halo in the accent colour, a frosted light deck below with soft white knobs in value rings.
# One accent colour, no violet. Run: python3 maxmatch_v4.py -> maxmatch_v4.html
import math, random

def arc(cx, cy, r, a0, a1):
    p = lambda a: (cx + r * math.sin(math.radians(a)), cy - r * math.cos(math.radians(a)))
    (x0, y0), (x1, y1) = p(a0), p(a1)
    return f"M{x0:.1f},{y0:.1f} A{r},{r} 0 {1 if a1-a0>180 else 0} 1 {x1:.1f},{y1:.1f}"

def knob(cx, cy, r, frac, col, value, name, on=True):
    R = r + 9; av = -135 + 270 * frac
    s = f'<svg style="position:absolute;left:{cx-R-12}px;top:{cy-R-12}px" width="{2*R+24}" height="{2*R+24}">'
    s += f'<path d="{arc(R+12,R+12,R,-135,135)}" fill="none" stroke="rgba(120,130,170,.22)" stroke-width="3.5" stroke-linecap="round"/>'
    if on and frac > 0.002:
        s += f'<path d="{arc(R+12,R+12,R,-135,av)}" fill="none" stroke="{col}" stroke-opacity=".25" stroke-width="7" stroke-linecap="round"/>'
        s += f'<path d="{arc(R+12,R+12,R,-135,av)}" fill="none" stroke="{col}" stroke-width="3.5" stroke-linecap="round"/>'
    s += '</svg>'
    big = r > 50
    px = lambda k: (cx + r * k * math.sin(math.radians(av)), cy - r * k * math.cos(math.radians(av)))
    (x0, y0), (x1, y1) = px(0.62), px(0.84); pc = col if on else "#b3b8cc"
    s += f'<div class="cap" style="left:{cx-r}px;top:{cy-r}px;width:{2*r}px;height:{2*r}px;box-shadow:0 {r*0.30:.0f}px {r*0.55:.0f}px rgba(60,70,120,.30),0 {r*0.08:.0f}px {r*0.14:.0f}px rgba(60,70,120,.22),inset 0 1.5px 0 #fff,inset 0 0 0 1px rgba(120,130,180,.18)"></div>'
    s += f'<svg style="position:absolute;left:0;top:0;pointer-events:none" width="960" height="330"><line x1="{x0:.1f}" y1="{y0:.1f}" x2="{x1:.1f}" y2="{y1:.1f}" stroke="{pc}" stroke-opacity=".3" stroke-width="5" stroke-linecap="round"/><line x1="{x0:.1f}" y1="{y0:.1f}" x2="{x1:.1f}" y2="{y1:.1f}" stroke="{pc}" stroke-width="3" stroke-linecap="round"/></svg>'
    s += f'<div class="kv" style="left:{cx-r}px;top:{cy-(23 if big else 11)}px;width:{2*r}px;font-size:{38 if big else 23}px;{"" if on else "color:#a9aec2"}">{value}</div>'
    s += (f'<div class="kn" style="left:{cx-r}px;top:{cy+20}px;width:{2*r}px">{name}</div>' if big else
          f'<div class="kn" style="left:{cx-60}px;top:{cy-r-34}px;width:120px;color:{"#6b7191" if on else "#a9aec2"}">{name}</div>')
    return s

W, H = 520, 150
def fx(hz): return (math.log(hz / 60) / math.log(16000 / 60)) * W
def fy(db): return H * 0.52 - db * (H / 2) / 20
hz = [60 * (16000 / 60) ** (i / 129) for i in range(130)]
def bump(f, c, w, g): return g * math.exp(-0.5 * (math.log2(f / c) / w) ** 2)
ref = [-6 * math.log2(max(f, 300) / 1000) * 0.9 + bump(f, 180, 0.8, 6) + bump(f, 3200, 0.7, 4) + bump(f, 9000, 0.9, 5) - (18 if f < 90 else 0) * (90 - f) / 30 for f in hz]
own = [-6 * math.log2(max(f, 300) / 1000) * 1.25 + bump(f, 250, 0.7, 9) + bump(f, 2500, 0.5, 1.5) + bump(f, 600, 0.4, 2.5) - (6 if f < 90 else 0) * (90 - f) / 30 for f in hz]
res = [r + (0.8 * math.sin(i * 0.55) + 0.4 * math.sin(i * 0.21)) for i, r in enumerate(ref)]
def path(v): return "M" + " L".join(f"{fx(f):.1f},{max(4,min(H-2,fy(d))):.1f}" for f, d in zip(hz, v))

def window(col, glow, name):
    # the display's graph in the meter's manner: ticks lit up to the matched curve, a white line for the reference
    ticks = ""
    for f, d in zip(hz, res):
        y = max(4, min(H - 2, fy(d)))
        ticks += f'<line x1="{fx(f):.1f}" y1="{H}" x2="{fx(f):.1f}" y2="{y:.1f}" stroke="{col}" stroke-width="1.6" opacity="{0.35+0.65*(1-y/H):.2f}"/>'
        ticks += f'<line x1="{fx(f):.1f}" y1="{y-3:.1f}" x2="{fx(f):.1f}" y2="{max(0,y-12):.1f}" stroke="#a0afeb" stroke-width="1.6" opacity=".16"/>'
    labels = "".join(f'<text x="{fx(f):.1f}" y="{H+15}" text-anchor="middle" fill="#7f88b4" font-size="9">{l}</text>' for f, l in [(100, "100"), (300, "300"), (1000, "1k"), (3000, "3k"), (10000, "10k")])
    graph = f'''<svg width="{W}" height="{H+20}" style="overflow:visible"><defs><filter id="gg{name}" x="-10%" y="-50%" width="120%" height="200%"><feGaussianBlur stdDeviation="2.4" result="b"/><feMerge><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/></feMerge></filter></defs>
{ticks}<path d="{path(own)}" fill="none" stroke="#7f88b4" stroke-width="1.2" stroke-dasharray="2 4" opacity=".8"/><path d="{path(res)}" fill="none" stroke="{col}" stroke-width="2" filter="url(#gg{name})"/>
<path d="{path(ref)}" fill="none" stroke="#f2f4ff" stroke-width="1.5"/>{labels}</svg>'''
    ks = knob(480, 150, 78, 1.0, col, "100", "MATCH")
    small = [(118, "TONE", 1.0, "100", "5.3 &rarr; 1.1 dB", 0.79, True), (226, "DYNAMICS", 1.0, "100", "5.4 &rarr; 4.1 dB", 0.81, True), (334, "S", 0.0, "0", "not needed", 0, False),
             (626, "DELAY", 1.0, "100", "375 ms &middot; &minus;12.1", 0.99, True), (734, "REVERB", 1.0, "100", "1.2 s &middot; &minus;12.6", 0.95, True), (842, "WIDTH", 0.0, "0", "reference is mono", 0, False)]
    for x, n, fr, v, rd, close, on in small:
        ks += knob(x, 158, 38, fr, col, v, n, on)
        ks += f'<div class="rd" style="left:{x-54}px;top:228px">{rd}</div>'
        ks += f'<div class="ln" style="left:{x-30}px;top:249px"><i style="width:{close*100:.0f}%;background:{col};box-shadow:0 0 8px {glow}"></i></div>'
    return f'''<div class="win">
<div class="bar"><span class="pwr"></span><span class="nv">&lsaquo;</span><span class="nv">&rsaquo;</span><span class="pre">Default<span>&#9662;</span></span><span class="ab on">A</span><span class="ab">B</span><span class="nv" style="margin-left:10px">&#8630;</span><span class="nv">&#8631;</span></div>
<div class="disp" style="background:radial-gradient(520px 300px at 50% 118%,{glow},transparent 70%),radial-gradient(900px 520px at 50% 125%,#1b2350,#0b0f22 45%,#05060c)">
 <div class="ttl">M A X &nbsp; M A T C H</div><div class="sub">VOCAL MATCH</div>
 <div class="keys"><span class="key on" style="border-color:{col};background:{glow};box-shadow:0 0 0 2px {glow},0 0 22px {glow}">TONE</span><span class="key">SPACE</span><em>VIEW</em></div>
 <div class="graph">{graph}</div>
 <div class="num"><b>1.1</b><em>dB OFF THE REFERENCE</em><small>before: 5.3</small></div>
 <div class="refl"><em>REFERENCE</em>My favourite song &middot; vocal isolated &middot; 60 s</div>
 <span class="go" style="border-color:{col};background:{glow};box-shadow:0 0 0 2px {glow},0 0 26px {glow}">MATCH</span>
 <div class="lg"><span><i style="background:#f2f4ff"></i>reference</span><span><i style="background:{col}"></i>matched</span><span><i style="background:#7f88b4"></i>yours</span></div>
</div>
<div class="deck">{ks}
 <div class="rk" style="left:34px;top:258px"><svg width="20" height="20" viewBox="-10 -10 20 20"><path d="M-4,-5.7 A7,7 0 1 0 4,-5.7" fill="none" stroke="{col}" stroke-width="1.8" stroke-linecap="round"/><line x1="0" y1="-9" x2="0" y2="-2" stroke="{col}" stroke-width="1.8" stroke-linecap="round"/></svg></div><div class="rkl" style="left:14px;top:308px">POWER</div>
 <div class="rk" style="left:888px;top:258px;font-size:9px;font-weight:700;color:#a3a9c2;letter-spacing:.5px">A/B</div><div class="rkl" style="left:868px;top:308px">COMPARE</div>
 <div class="note"><b>Not matched</b> &nbsp; the reference is mono: no width to match &nbsp;&middot;&nbsp; around 16 kHz the reference differs by 8.7 dB, only 6 dB is applied</div>
</div></div>'''

html = f'''<!doctype html><html><head><meta charset="utf-8"><style>
*{{box-sizing:border-box}}body{{margin:0;background:#2a2b31;font-family:-apple-system,"SF Pro Display","Inter","Helvetica Neue",Arial,sans-serif;color:#f2f4ff}}
.page{{padding:28px 34px 40px;width:1028px}}h2{{margin:0 0 4px;font-size:17px}}.lead{{color:#a5a9b8;font-size:12px;margin:0 0 20px;line-height:1.5}}h3{{font-size:14px;font-weight:500;margin:26px 0 10px;color:#e6e8f2}}
.win{{width:960px;height:656px;border-radius:14px;overflow:hidden;position:relative;box-shadow:0 30px 80px rgba(0,0,0,.55)}}
.bar{{height:36px;background:#16171b;border-bottom:1px solid #0a0a0c;display:flex;align-items:center;gap:8px;padding:0 14px;color:#8f95b2;font-size:13px}}
.pwr{{width:10px;height:10px;border-radius:50%;background:#ff2a3d;box-shadow:0 0 8px #ff2a3d;margin-right:6px}}.nv{{padding:0 3px}}
.pre{{width:230px;height:24px;border-radius:4px;background:#202127;display:flex;align-items:center;justify-content:space-between;padding:0 10px;color:#e6e8f2;font-size:12px}}.pre span{{color:#8f95b2;font-size:10px}}
.ab{{width:24px;height:22px;border-radius:3px;background:#202127;display:inline-flex;align-items:center;justify-content:center;font-size:11px;font-weight:700}}.ab.on{{background:#34353d;color:#fff}}
.disp{{height:290px;position:relative}}
.ttl{{position:absolute;left:0;right:0;top:18px;text-align:center;font-size:17px;font-weight:300;letter-spacing:.5em;color:#f2f4ff}}.sub{{position:absolute;left:0;right:0;top:44px;text-align:center;font-size:8.5px;font-weight:600;letter-spacing:.45em;color:#7f88b4}}
.keys{{position:absolute;left:34px;top:104px;display:flex;flex-direction:column;gap:10px;align-items:center}}.keys em{{font-style:normal;font-size:7.5px;letter-spacing:.4em;color:#555d86;font-weight:600;margin-top:2px}}
.key{{width:72px;height:28px;border-radius:14px;border:1.2px solid #2a3058;display:flex;align-items:center;justify-content:center;font-size:10px;font-weight:700;letter-spacing:.18em;color:#7c84ad}}.key.on{{color:#fff}}
.graph{{position:absolute;left:220px;top:88px}}
.num{{position:absolute;right:34px;top:92px;text-align:right}}.num b{{display:block;font-size:50px;font-weight:200;line-height:1;color:#f2f4ff}}.num em{{display:block;font-style:normal;font-size:8px;letter-spacing:.3em;color:#7f88b4;font-weight:600;margin-top:9px}}.num small{{display:block;font-size:10px;color:#555d86;margin-top:7px;letter-spacing:.1em}}
.refl{{position:absolute;left:34px;top:22px;font-size:11px;color:#c9cee6;max-width:230px;line-height:1.5}}.refl em{{display:block;font-style:normal;font-size:7.5px;letter-spacing:.4em;color:#555d86;font-weight:600}}
.go{{position:absolute;right:34px;top:22px;width:104px;height:32px;border-radius:16px;border:1.2px solid;display:flex;align-items:center;justify-content:center;font-size:10.5px;font-weight:700;letter-spacing:.3em;color:#fff}}
.lg{{position:absolute;right:34px;bottom:22px;display:flex;flex-direction:column;gap:5px;font-size:9px;color:#7f88b4;letter-spacing:.1em}}.lg i{{display:inline-block;width:12px;height:2px;vertical-align:middle;margin-right:7px}}
.deck{{height:330px;position:relative;background:radial-gradient(700px 240px at 50% 0,rgba(255,255,255,.7),rgba(255,255,255,0) 70%),repeating-linear-gradient(135deg,rgba(120,130,170,.035) 0 1px,transparent 1px 4px),linear-gradient(180deg,#e8ebf5,#d9deee)}}
.cap{{position:absolute;border-radius:50%;background:radial-gradient(circle at 38% 28%,#fff 0,#f4f6fc 45%,#dde2f0 100%)}}
.kv{{position:absolute;text-align:center;font-weight:300;color:#4b5170;line-height:1}}.kn{{position:absolute;text-align:center;font-size:7.5px;font-weight:700;letter-spacing:.3em;color:#8a90ad;padding-left:.3em}}
.rd{{position:absolute;width:108px;text-align:center;font-size:10px;color:#7d84a3;white-space:nowrap}}.ln{{position:absolute;width:60px;height:3px;border-radius:2px;background:rgba(120,130,170,.22)}}.ln i{{display:block;height:3px;border-radius:2px}}
.rk{{position:absolute;width:40px;height:40px;border-radius:50%;background:radial-gradient(circle at 38% 28%,#fff,#f4f6fc 45%,#dde2f0);box-shadow:0 10px 18px rgba(60,70,120,.28),0 2px 4px rgba(60,70,120,.2),inset 0 1.5px 0 #fff;display:flex;align-items:center;justify-content:center}}
.rkl{{position:absolute;width:80px;white-space:nowrap;text-align:center;font-size:7.5px;font-weight:700;letter-spacing:.3em;color:#8a90ad}}
.note{{position:absolute;left:110px;right:110px;bottom:18px;text-align:center;font-size:10px;color:#7d84a3}}.note b{{color:#4b5170;letter-spacing:.2em;font-size:8px;text-transform:uppercase}}
</style></head><body><div class="page">
<h2>Max Match &mdash; oyna maketi, 4-variant (Max Glow uslubida)</h2>
<p class="lead">Max Glow'ning o'z ko'rinishi: tepada tungi shisha ekran va rangli nur, pastda yorug' panel va oq yumshoq dastaklar. Bitta rang, binafsha yo'q. O'rtadagi katta dastak &mdash; moslashning qanchasi; yon dastaklar &mdash; har qismning miqdori, ostidagi chiziq &mdash; referensga qanchalik yaqin kelgani. Raqamlar sun'iy sinovdan; egri chiziqlar rasm uchun chizilgan.</p>
<h3>A &mdash; pushti (Max Glow 361 rangi)</h3>{window("#ff2d74","rgba(255,45,116,.28)","a")}
<h3>B &mdash; ko'k (Max Glow 180 rangi)</h3>{window("#2f6bff","rgba(47,107,255,.30)","b")}
</div></body></html>'''
open('maxmatch_v4.html', 'w').write(html)
