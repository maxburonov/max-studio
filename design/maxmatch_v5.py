# Max Match window mockup v5 (376): mockup v3's layout (TONE screen | big MATCH knob | SPACE screen, six module units,
# a readout strip) built in our "fresh" look (design/maxglow_fresh.png, src/MaxGlow.h): frosted light body, night-glass
# screens with a halo, soft white knobs in value rings. No violet: the tone side is blue, the space side rose.
# Run: python3 maxmatch_v5.py -> maxmatch_v5.html
import math

BLUE, ROSE = "#2f6bff", "#ff2d74"
def rgba(c, a): return f"rgba({int(c[1:3],16)},{int(c[3:5],16)},{int(c[5:7],16)},{a})"

def arc(c, r, a0, a1):
    p = lambda a: (c + r * math.sin(math.radians(a)), c - r * math.cos(math.radians(a)))
    (x0, y0), (x1, y1) = p(a0), p(a1)
    return f"M{x0:.1f},{y0:.1f} A{r},{r} 0 {1 if a1-a0>180 else 0} 1 {x1:.1f},{y1:.1f}"

def knob(r, frac, col, value, name="", on=True, ticks=False):
    R = r + (13 if r > 60 else 9); S = 2 * R + 40; c = S / 2; av = -135 + 270 * frac; w = 5 if r > 60 else 3.5
    s = f'<div class="kbox" style="width:{S}px;height:{S}px"><svg width="{S}" height="{S}" style="position:absolute;inset:0">'
    if ticks:
        for i in range(41):
            a = math.radians(-135 + 270 * i / 40); r0, r1 = R + 9, R + (17 if i % 5 == 0 else 13)
            s += f'<line x1="{c+r0*math.sin(a):.1f}" y1="{c-r0*math.cos(a):.1f}" x2="{c+r1*math.sin(a):.1f}" y2="{c-r1*math.cos(a):.1f}" stroke="#7882aa" stroke-opacity="{.55 if i%5==0 else .3}" stroke-width="1.3" stroke-linecap="round"/>'
    s += f'<path d="{arc(c,R,-135,135)}" fill="none" stroke="rgba(120,130,170,.22)" stroke-width="{w}" stroke-linecap="round"/>'
    if on and frac > 0.002:
        s += f'<path d="{arc(c,R,-135,av)}" fill="none" stroke="{col}" stroke-opacity=".22" stroke-width="{w*2.4}" stroke-linecap="round"/><path d="{arc(c,R,-135,av)}" fill="none" stroke="{col}" stroke-width="{w}" stroke-linecap="round"/>'
    px = lambda k: (c + r * k * math.sin(math.radians(av)), c - r * k * math.cos(math.radians(av)))
    (x0, y0), (x1, y1) = px(0.64), px(0.85); pc = col if on else "#b3b8cc"
    ptr = f'<svg width="{S}" height="{S}" style="position:absolute;inset:0"><line x1="{x0:.1f}" y1="{y0:.1f}" x2="{x1:.1f}" y2="{y1:.1f}" stroke="{pc}" stroke-opacity=".3" stroke-width="{w+2}" stroke-linecap="round"/><line x1="{x0:.1f}" y1="{y0:.1f}" x2="{x1:.1f}" y2="{y1:.1f}" stroke="{pc}" stroke-width="{w-0.5}" stroke-linecap="round"/></svg>'
    big = r > 60
    s += (f'</svg><div class="cap" style="left:{c-r}px;top:{c-r}px;width:{2*r}px;height:{2*r}px;box-shadow:0 {r*0.30:.0f}px {r*0.55:.0f}px rgba(60,70,120,.30),0 {r*0.08:.0f}px {r*0.14:.0f}px rgba(60,70,120,.22),inset 0 1.5px 0 #fff,inset 0 0 0 1px rgba(120,130,180,.18)"></div>{ptr}'
          f'<div class="kv" style="top:{c-(34 if big else 11)}px;font-size:{58 if big else 22}px;{"" if on else "color:#a9aec2"}">{value}</div>')
    if name: s += f'<div class="kn" style="top:{c+34}px">{name}</div>'
    return s + '</div>'

def ladder(frac, col, n=10):
    return '<div class="lad">' + "".join(f'<i style="{"background:"+col+";box-shadow:0 0 7px "+rgba(col,.6) if frac>0 and (n-1-i)/(n-1)<=frac else ""}"></i>' for i in range(n)) + '</div>'

# ---------- screens ----------
W, H = 348, 190
def fx(hz): return (math.log(hz / 60) / math.log(16000 / 60)) * W
def fy(db): return H * 0.52 - db * (H / 2) / 21
hz = [60 * (16000 / 60) ** (i / 99) for i in range(100)]
def bump(f, c, w, g): return g * math.exp(-0.5 * (math.log2(f / c) / w) ** 2)
ref = [-6 * math.log2(max(f, 300) / 1000) * 0.9 + bump(f, 180, 0.8, 6) + bump(f, 3200, 0.7, 4) + bump(f, 9000, 0.9, 5) - (18 if f < 90 else 0) * (90 - f) / 30 for f in hz]
own = [-6 * math.log2(max(f, 300) / 1000) * 1.25 + bump(f, 250, 0.7, 9) + bump(f, 2500, 0.5, 1.5) + bump(f, 600, 0.4, 2.5) - (6 if f < 90 else 0) * (90 - f) / 30 for f in hz]
res = [r + (0.8 * math.sin(i * 0.7) + 0.4 * math.sin(i * 0.27)) for i, r in enumerate(ref)]
cl = lambda y: max(4, min(H - 2, y))
def path(v): return "M" + " L".join(f"{fx(f):.1f},{cl(fy(d)):.1f}" for f, d in zip(hz, v))
glowf = lambda i: f'<filter id="{i}" x="-10%" y="-60%" width="120%" height="220%"><feGaussianBlur stdDeviation="2.4" result="b"/><feMerge><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/></feMerge></filter>'
tt = ""
for f, d in zip(hz, res):
    y = cl(fy(d))
    tt += f'<line x1="{fx(f):.1f}" y1="{H}" x2="{fx(f):.1f}" y2="{y:.1f}" stroke="{BLUE}" stroke-width="1.7" opacity="{0.35+0.65*(1-y/H):.2f}"/><line x1="{fx(f):.1f}" y1="{y-3:.1f}" x2="{fx(f):.1f}" y2="{max(0,y-12):.1f}" stroke="#a0afeb" stroke-width="1.7" opacity=".16"/>'
tl = "".join(f'<text x="{fx(f):.1f}" y="{H+15}" text-anchor="middle" fill="#7f88b4" font-size="9">{l}</text>' for f, l in [(100, "100"), (300, "300"), (1000, "1k"), (3000, "3k"), (10000, "10k")])
tone = f'<svg width="{W}" height="{H+20}" style="overflow:visible"><defs>{glowf("g1")}</defs>{tt}<path d="{path(own)}" fill="none" stroke="#7f88b4" stroke-width="1.2" stroke-dasharray="2 4" opacity=".85"/><path d="{path(res)}" fill="none" stroke="{BLUE}" stroke-width="2" filter="url(#g1)"/><path d="{path(ref)}" fill="none" stroke="#f2f4ff" stroke-width="1.5"/>{tl}</svg>'

def tx(ms): return ms / 1500 * W
def ty(db): return 6 - db / 60 * (H - 10)
def lev(ms, level=-21, rt=1.7, wob=0.0):
    v = level - 60 / rt * ms / 1000
    if ms < 40: v = max(v, -ms * 0.3)
    v = max(v, -60)
    for k in range(3):
        d = ms - 375 * (k + 1)
        if -8 <= d <= 45: v = max(v, -12.2 - 8 * k - max(0, d) * 0.5)
    return min(0, v + wob * math.sin(ms * 0.05))
st = ""
for i in range(100):
    ms = i * 15; y = ty(lev(ms, rt=1.75, wob=0.6)); rep = any(-8 <= ms - 375 * (k + 1) <= 30 for k in range(3))
    st += f'<line x1="{tx(ms)+2:.1f}" y1="{H}" x2="{tx(ms)+2:.1f}" y2="{y:.1f}" stroke="{"#ffd0e0" if rep else ROSE}" stroke-width="1.7" opacity="{1 if rep else 0.35+0.65*(1-y/H):.2f}"/>'
sref = "M" + " L".join(f"{tx(i*15)+2:.1f},{ty(lev(i*15)):.1f}" for i in range(100))
sl = "".join(f'<text x="{tx(m)+2:.1f}" y="{H+15}" text-anchor="middle" fill="#7f88b4" font-size="9">{l}</text>' for m, l in [(0, "0"), (375, "375 ms"), (750, "0.75 s"), (1125, "1.1 s")])
space = f'<svg width="{W}" height="{H+20}" style="overflow:visible">{st}<path d="{sref}" fill="none" stroke="#f2f4ff" stroke-width="1.5"/>{sl}</svg>'

def screen(col, title, sub, big, unit, before, graph, legend, right=False):
    lg = "".join(f'<span><i style="background:{c}"></i>{t}</span>' for c, t in legend)
    return f'''<div class="scr" style="background:radial-gradient(360px 220px at 50% 112%,{rgba(col,.30)},transparent 70%),radial-gradient(640px 420px at 50% 125%,#1b2350,#0b0f22 45%,#05060c)">
<div class="st"><b>{title}</b><em>{sub}</em></div><div class="sn"><b>{big}</b><em>{unit}</em><small>{before}</small></div><div class="sg">{graph}</div><div class="lg">{lg}</div></div>'''

mods = [("TONE", "17 BANDS", 1.0, "100", "5.3 &rarr; 1.1 dB", 0.79, BLUE, True), ("DYNAMICS", "COMP", 1.0, "100", "5.4 &rarr; 4.1 dB", 0.81, BLUE, True), ("S", "DE-ESSER", 0.0, "0", "not needed", 0, BLUE, False),
        ("DELAY", "375 MS", 1.0, "100", "&minus;12.1 dB", 0.99, ROSE, True), ("REVERB", "1.2 S", 1.0, "100", "tail &minus;12.6 dB", 0.95, ROSE, True), ("WIDTH", "SIDES", 0.0, "0", "reference is mono", 0, ROSE, False)]
mh = "".join(f'''<div class="mod{"" if on else " off"}"><div class="mt"><span class="dot" style="{"background:"+c+";box-shadow:0 0 8px "+rgba(c,.8) if on else ""}"></span><b>{n}</b><em>{sub}</em></div>
<div class="mb">{knob(34, fr, c, v, on=on)}{ladder(close, c)}</div><div class="mr">{rd}</div></div>''' for n, sub, fr, v, rd, close, c, on in mods)

html = f'''<!doctype html><html><head><meta charset="utf-8"><style>
*{{box-sizing:border-box}}body{{margin:0;background:#2a2b31;font-family:-apple-system,"SF Pro Display","Inter","Helvetica Neue",Arial,sans-serif;color:#f2f4ff}}
.page{{padding:28px 34px 40px;width:1308px}}h2{{margin:0 0 4px;font-size:17px}}.lead{{color:#a5a9b8;font-size:12px;margin:0 0 20px;line-height:1.5}}
.win{{width:1240px;border-radius:14px;overflow:hidden;box-shadow:0 30px 80px rgba(0,0,0,.55)}}
.bar{{height:36px;background:#16171b;border-bottom:1px solid #0a0a0c;display:flex;align-items:center;gap:8px;padding:0 14px;color:#8f95b2;font-size:13px}}
.pwr{{width:10px;height:10px;border-radius:50%;background:#ff2a3d;box-shadow:0 0 8px #ff2a3d;margin-right:6px}}.nv{{padding:0 3px}}
.pre{{width:230px;height:24px;border-radius:4px;background:#202127;display:flex;align-items:center;justify-content:space-between;padding:0 10px;color:#e6e8f2;font-size:12px}}.pre span{{color:#8f95b2;font-size:10px}}
.ab{{width:24px;height:22px;border-radius:3px;background:#202127;display:inline-flex;align-items:center;justify-content:center;font-size:11px;font-weight:700}}.ab.on{{background:#34353d;color:#fff}}
.bar .nm{{margin-left:auto;font-size:12px;font-weight:300;letter-spacing:.5em;color:#f2f4ff}}.bar .tg{{font-size:8px;font-weight:600;letter-spacing:.4em;color:#7f88b4;margin-left:6px}}
.body{{padding:22px 24px 22px;background:radial-gradient(900px 300px at 50% 0,rgba(255,255,255,.75),rgba(255,255,255,0) 70%),repeating-linear-gradient(135deg,rgba(120,130,170,.035) 0 1px,transparent 1px 4px),linear-gradient(180deg,#e8ebf5,#d9deee)}}
.hd{{display:flex;align-items:center;gap:14px;margin-bottom:20px}}
.ref{{flex:1;height:46px;border-radius:23px;padding:0 22px;display:flex;align-items:center;gap:14px;background:radial-gradient(500px 80px at 30% 130%,{rgba(BLUE,.28)},transparent 70%),linear-gradient(180deg,#05060c,#0b0f22);box-shadow:inset 0 2px 6px #000,0 1px 0 #fff;font-size:12px;color:#e6e8f2}}
.ref em{{font-style:normal;font-size:7.5px;letter-spacing:.4em;color:#7f88b4;font-weight:600}}.ref span{{margin-left:auto;color:#7f88b4;font-size:11px}}
.pill{{height:46px;border-radius:23px;display:flex;align-items:center;padding:4px;background:linear-gradient(180deg,#d3d8e8,#e4e8f3);box-shadow:inset 0 2px 5px rgba(60,70,120,.28),0 1px 0 #fff}}
.pill span{{height:38px;padding:0 20px;border-radius:19px;display:flex;align-items:center;font-size:10px;font-weight:700;letter-spacing:.2em;color:#8a90ad}}
.pill span.on{{color:#4b5170;background:radial-gradient(circle at 38% 20%,#fff,#f4f6fc 55%,#e3e7f2);box-shadow:0 6px 12px rgba(60,70,120,.28),inset 0 1.5px 0 #fff}}
.go{{height:46px;padding:0 40px;border-radius:23px;display:flex;align-items:center;font-size:11.5px;font-weight:700;letter-spacing:.32em;color:#fff;background:linear-gradient(180deg,#4f84ff,{BLUE});box-shadow:0 0 0 4px {rgba(BLUE,.16)},0 10px 22px {rgba(BLUE,.45)},inset 0 1.5px 0 rgba(255,255,255,.5)}}
.main{{display:grid;grid-template-columns:396px 1fr 396px;align-items:center}}
.scr{{height:316px;border-radius:14px;position:relative;box-shadow:0 0 0 1px #05060c,0 0 0 5px rgba(255,255,255,.55),0 0 0 6px rgba(120,130,180,.2),0 20px 34px rgba(60,70,120,.32)}}
.st{{position:absolute;left:24px;top:20px}}.st b{{display:block;font-size:14px;font-weight:300;letter-spacing:.5em;color:#f2f4ff}}.st em{{display:block;font-style:normal;font-size:7.5px;font-weight:600;letter-spacing:.4em;color:#7f88b4;margin-top:6px}}
.sn{{position:absolute;right:24px;top:14px;text-align:right}}.sn b{{font-size:36px;font-weight:200;line-height:1;color:#f2f4ff}}.sn em{{font-style:normal;font-size:8px;letter-spacing:.3em;color:#7f88b4;font-weight:600;margin-left:6px}}.sn small{{display:block;font-size:9.5px;color:#555d86;letter-spacing:.1em;margin-top:3px}}
.sg{{position:absolute;left:24px;top:72px}}.lg{{position:absolute;left:24px;bottom:12px;display:flex;gap:16px;font-size:9px;color:#7f88b4;letter-spacing:.1em}}.lg i{{display:inline-block;width:12px;height:2px;vertical-align:middle;margin-right:6px}}
.mid{{display:flex;flex-direction:column;align-items:center}}
.kbox{{position:relative;flex:none}}.cap{{position:absolute;border-radius:50%;background:radial-gradient(circle at 38% 28%,#fff 0,#f4f6fc 45%,#dde2f0 100%)}}
.kv{{position:absolute;left:0;right:0;text-align:center;font-weight:300;color:#4b5170;line-height:1}}.kn{{position:absolute;left:0;right:0;text-align:center;font-size:8.5px;font-weight:700;letter-spacing:.4em;color:#8a90ad;padding-left:.4em}}
.mods{{display:grid;grid-template-columns:repeat(6,minmax(0,1fr));gap:12px;margin-top:20px}}
.mod{{border-radius:14px;padding:14px 16px 13px;background:linear-gradient(160deg,rgba(255,255,255,.85),rgba(236,239,248,.6));box-shadow:0 12px 22px rgba(60,70,120,.18),0 2px 4px rgba(60,70,120,.10),inset 0 1.5px 0 #fff,inset 0 0 0 1px rgba(255,255,255,.6)}}
.mt{{display:flex;align-items:center;gap:8px;white-space:nowrap}}.dot{{width:8px;height:8px;border-radius:50%;background:#c3c8da;box-shadow:inset 0 1px 2px rgba(60,70,120,.4)}}
.mt b{{font-size:10.5px;letter-spacing:.24em;color:#4b5170}}.mt em{{margin-left:auto;font-style:normal;font-size:7.5px;letter-spacing:.14em;color:#8a90ad;font-weight:700}}
.mb{{display:flex;align-items:center;justify-content:space-between;margin:-4px -4px -10px -14px}}
.lad{{display:flex;flex-direction:column;gap:3px;padding:7px 6px;border-radius:9px;background:linear-gradient(180deg,#d3d8e8,#e4e8f3);box-shadow:inset 0 2px 5px rgba(60,70,120,.28),0 1px 0 #fff}}.lad i{{width:15px;height:4px;border-radius:2px;background:rgba(120,130,170,.25)}}
.mr{{text-align:center;font-size:10.5px;color:#7d84a3;white-space:nowrap}}.mod.off .mt b{{color:#a9aec2}}.mod.off .mr{{color:#a9aec2}}
.ft{{display:flex;align-items:center;gap:14px;margin-top:20px}}
.note{{flex:1;height:44px;border-radius:22px;padding:0 22px;display:flex;align-items:center;gap:12px;background:radial-gradient(600px 80px at 60% 130%,{rgba(ROSE,.22)},transparent 70%),linear-gradient(180deg,#05060c,#0b0f22);box-shadow:inset 0 2px 6px #000,0 1px 0 #fff;font-size:11px;color:#c9cee6}}
.note b{{font-size:7.5px;letter-spacing:.4em;color:#7f88b4;font-weight:600}}
.out{{text-align:center;font-size:7.5px;font-weight:700;letter-spacing:.3em;color:#8a90ad}}.out b{{display:block;font-size:19px;font-weight:300;letter-spacing:0;color:#4b5170;margin-bottom:3px}}
.rk{{width:44px;height:44px;border-radius:50%;background:radial-gradient(circle at 38% 28%,#fff,#f4f6fc 45%,#dde2f0);box-shadow:0 10px 18px rgba(60,70,120,.28),0 2px 4px rgba(60,70,120,.2),inset 0 1.5px 0 #fff;display:flex;align-items:center;justify-content:center}}
</style></head><body><div class="page">
<h2>Max Match &mdash; oyna maketi, 5-variant (3-maket joylashuvi, Fresh uslubida)</h2>
<p class="lead">3-maketning tuzilishi (TONE ekrani &middot; katta MATCH dastagi &middot; SPACE ekrani, olti modul, pastki qator) Max Glow / Max Breath'dagi Fresh ko'rinishida: yorug' panel, tungi shisha ekranlar, oq yumshoq dastaklar. Binafsha yo'q: ton tomoni ko'k, makon tomoni pushti. Raqamlar sun'iy sinovdan; egri chiziqlar rasm uchun chizilgan.</p>
<div class="win">
<div class="bar"><span class="pwr"></span><span class="nv">&lsaquo;</span><span class="nv">&rsaquo;</span><span class="pre">Default<span>&#9662;</span></span><span class="ab on">A</span><span class="ab">B</span><span class="nv" style="margin-left:10px">&#8630;</span><span class="nv">&#8631;</span><span class="nm">M A X &nbsp; M A T C H</span><span class="tg">VOCAL MATCH</span></div>
<div class="body">
<div class="hd"><div class="rk"><svg width="20" height="20" viewBox="-10 -10 20 20"><path d="M-4,-5.7 A7,7 0 1 0 4,-5.7" fill="none" stroke="{BLUE}" stroke-width="1.8" stroke-linecap="round"/><line x1="0" y1="-9" x2="0" y2="-2" stroke="{BLUE}" stroke-width="1.8" stroke-linecap="round"/></svg></div>
<div class="ref"><em>REFERENCE</em>My favourite song<span>vocal isolated &middot; 60 s &middot; 33 phrases</span></div><div class="pill"><span>YOURS</span><span class="on">MATCHED</span></div><div class="go">MATCH</div></div>
<div class="main">
{screen(BLUE, "T O N E", "OFF THE REFERENCE", "1.1", "dB", "before: 5.3", tone, [("#f2f4ff", "reference"), (BLUE, "matched"), ("#7f88b4", "yours")])}
<div class="mid">{knob(104, 1.0, BLUE, "100", "MATCH", ticks=True)}</div>
{screen(ROSE, "S P A C E", "AFTER A PHRASE ENDS", "1.2", "s", "delay 375 ms", space, [("#f2f4ff", "reference"), (ROSE, "matched"), ("#ffd0e0", "delay repeats")])}
</div>
<div class="mods">{mh}</div>
<div class="ft"><div class="note"><b>NOT MATCHED</b>the reference is mono: no width to match &nbsp;&middot;&nbsp; around 16 kHz the reference differs by 8.7 dB, only 6 dB is applied</div>
<div class="out"><b>+4.0 dB</b>OUTPUT</div><div class="out" style="margin:0 8px"><b>&minus;14.7 LUFS</b>LOUDNESS KEPT</div></div>
</div></div></div></body></html>'''
open('maxmatch_v5.html', 'w').write(html)
