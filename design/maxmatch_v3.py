# Max Match window mockup v3 (376): a dimensional look - metal chassis, machined knobs, glass screens, light.
# Drawn ours (no other maker's panel, logo or artwork). Run: python3 maxmatch_v3.py  -> maxmatch_v3.html
import math, random

C1, C2, C3 = "#19e6ff", "#7a5cff", "#ff3fb4"          # the light: cyan -> violet -> magenta

def mix(a, b, t):
    a = [int(a[i:i+2], 16) for i in (1, 3, 5)]; b = [int(b[i:i+2], 16) for i in (1, 3, 5)]
    return "#%02x%02x%02x" % tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))
def light(t): return mix(C1, C2, t * 2) if t < 0.5 else mix(C2, C3, t * 2 - 1)

# ---------- the core: a dotted sphere inside the lens ----------
def orb(size):
    N, s = 700, ""
    pts = []
    for i in range(N):
        y = 1 - 2 * (i + 0.5) / N; r = math.sqrt(1 - y * y); th = i * math.pi * (3 - math.sqrt(5))
        x, z = math.cos(th) * r, math.sin(th) * r
        a = 0.6; x, z = x * math.cos(a) + z * math.sin(a), -x * math.sin(a) + z * math.cos(a)
        b = -0.4; y, z = y * math.cos(b) - z * math.sin(b), y * math.sin(b) + z * math.cos(b)
        k = 1 + 0.07 * math.sin(5 * x + 2) * math.cos(4 * y)
        pts.append((x * k, y * k, z))
    R = size * 0.40
    for x, y, z in sorted(pts, key=lambda p: p[2]):
        d = (z + 1) / 2
        s += f'<circle cx="{size/2+x*R:.1f}" cy="{size/2+y*R:.1f}" r="{0.4+1.5*d:.2f}" fill="{light((x+1)/2)}" opacity="{0.10+0.9*d*d:.2f}"/>'
    return f'<svg width="{size}" height="{size}" style="position:absolute;inset:0">{s}</svg>'

# ---------- a ring of LEDs around a knob ----------
def leds(size, r, n, frac, w=3.2, ln=9):
    s = ""
    for i in range(n):
        t = i / (n - 1); a = math.radians(-225 + 270 * t); on = frac > 0 and t <= frac + 1e-6
        x0, y0 = size / 2 + r * math.cos(a), size / 2 + r * math.sin(a); x1, y1 = size / 2 + (r + ln) * math.cos(a) + 0.02, size / 2 + (r + ln) * math.sin(a) + 0.02
        col = light(t) if on else "#1a1c22"
        s += f'<line x1="{x0:.1f}" y1="{y0:.1f}" x2="{x1:.1f}" y2="{y1:.1f}" stroke="{col}" stroke-width="{w}" stroke-linecap="round" {"filter=\"url(#glow)\"" if on else ""}/>'
    return (f'<svg width="{size}" height="{size}" style="position:absolute;inset:0;overflow:visible"><defs><filter id="glow" filterUnits="userSpaceOnUse" x="-40" y="-40" width="{size+80}" height="{size+80}">'
            f'<feGaussianBlur stdDeviation="2.2" result="b"/><feMerge><feMergeNode in="b"/><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/></feMerge></filter></defs>{s}</svg>')

def knob(size, frac, col):
    ang = -135 + 270 * frac
    return (f'<div class="kn" style="width:{size}px;height:{size}px">{leds(size, size*0.5+5, 25, frac, 2.4, 6)}'
            f'<div class="kb"></div><div class="kc" style="transform:rotate({ang}deg)"><i style="background:{col};box-shadow:0 0 8px {col}"></i></div></div>')

def ladder(frac, n=10):
    s = ""
    for i in range(n):
        t = (n - 1 - i) / (n - 1); on = frac > 0 and t <= frac
        s += f'<i style="background:{light(t) if on else "#15171c"};{"box-shadow:0 0 7px "+light(t) if on else ""}"></i>'
    return f'<div class="lad">{s}</div>'

# ---------- screens ----------
W, H = 356, 222
def fx(hz): return (math.log(hz / 60) / math.log(16000 / 60)) * W
def fy(db): return H * 0.50 - db * (H / 2) / 22
hz = [60 * (16000 / 60) ** (i / 119) for i in range(120)]
def bump(f, c, w, g): return g * math.exp(-0.5 * (math.log2(f / c) / w) ** 2)
ref = [-6 * math.log2(max(f, 300) / 1000) * 0.9 + bump(f, 180, 0.8, 6) + bump(f, 3200, 0.7, 4) + bump(f, 9000, 0.9, 5) - (18 if f < 90 else 0) * (90 - f) / 30 for f in hz]
own = [-6 * math.log2(max(f, 300) / 1000) * 1.25 + bump(f, 250, 0.7, 9) + bump(f, 2500, 0.5, 1.5) + bump(f, 600, 0.4, 2.5) - (6 if f < 90 else 0) * (90 - f) / 30 for f in hz]
res = [r + (0.8 * math.sin(i * 0.55) + 0.4 * math.sin(i * 0.21)) for i, r in enumerate(ref)]
def path(v): return "M" + " L".join(f"{fx(f):.1f},{max(6,min(H-4,fy(d))):.1f}" for f, d in zip(hz, v))
random.seed(3)
spec = "".join(f'<rect x="{fx(f)-1.2:.1f}" y="{max(6,fy(d)+random.uniform(-4,9)):.1f}" width="2.4" height="{H}" fill="url(#bar)" opacity=".5"/>' for f, d in list(zip(hz, res))[::2])
grid = "".join(f'<line x1="{fx(f):.1f}" y1="0" x2="{fx(f):.1f}" y2="{H}" stroke="#12303a" stroke-width=".7"/><text x="{fx(f)+3:.1f}" y="{H-5}" fill="#3f6f7c" font-size="8.5" font-family="ui-monospace,Menlo,monospace">{l}</text>' for f, l in [(100, "100"), (500, "500"), (1000, "1K"), (5000, "5K"), (10000, "10K")])
grid += "".join(f'<line x1="0" y1="{fy(d):.1f}" x2="{W}" y2="{fy(d):.1f}" stroke="#12303a" stroke-width=".7"/>' for d in (12, 0, -12))
tone = f'''<svg width="{W}" height="{H}"><defs><linearGradient id="ln" x1="0" x2="1"><stop offset="0" stop-color="{C1}"/><stop offset=".55" stop-color="{C2}"/><stop offset="1" stop-color="{C3}"/></linearGradient>
<linearGradient id="bar" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="{C1}" stop-opacity=".55"/><stop offset="1" stop-color="{C2}" stop-opacity="0"/></linearGradient>
<filter id="g3" x="-10%" y="-60%" width="120%" height="220%"><feGaussianBlur stdDeviation="3.2" result="b"/><feMerge><feMergeNode in="b"/><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/></feMerge></filter></defs>
{grid}{spec}<path d="{path(own)}" fill="none" stroke="#56707a" stroke-width="1.3" stroke-dasharray="2 4"/><path d="{path(ref)}" fill="none" stroke="#f4feff" stroke-width="1.4" opacity=".95"/>
<path d="{path(res)}" fill="none" stroke="url(#ln)" stroke-width="2.6" filter="url(#g3)"/></svg>'''

def tx(ms): return ms / 1500 * W
def ty(db): return 8 - db / 60 * (H - 22)
def tail(level, rt, wob=0.0):
    p = []
    for k in range(150):
        ms = k * 10; v = level - 60 / rt * ms / 1000
        if ms < 360: v = max(v, -12.2)
        elif ms < 420: v = max(v, -12.2 - (ms - 360) * 0.5)
        p.append((ms, min(0, max(v, -60) + wob * math.sin(k * 0.7))))
    return "M" + " L".join(f"{tx(a):.1f},{ty(b):.1f}" for a, b in p)
taps = "".join(f'<rect x="{tx(375*(i+1))-3:.1f}" y="{ty(-12.2-9*i):.1f}" width="6" height="{H}" rx="3" fill="{C3}" opacity="{0.75-0.25*i}" filter="url(#g3)"/>' for i in range(3))
tg = "".join(f'<line x1="{tx(m):.1f}" y1="0" x2="{tx(m):.1f}" y2="{H}" stroke="#2a1838" stroke-width=".7"/><text x="{tx(m)+3:.1f}" y="{H-5}" fill="#7a548f" font-size="8.5" font-family="ui-monospace,Menlo,monospace">{l}</text>' for m, l in [(375, "375 MS"), (750, "0.75 S"), (1125, "1.1 S")])
tg += "".join(f'<line x1="0" y1="{ty(d):.1f}" x2="{W}" y2="{ty(d):.1f}" stroke="#2a1838" stroke-width=".7"/>' for d in (-20, -40))
space = f'''<svg width="{W}" height="{H}"><defs><linearGradient id="tf" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="{C3}" stop-opacity=".35"/><stop offset="1" stop-color="{C3}" stop-opacity="0"/></linearGradient></defs>
{tg}{taps}<path d="{tail(-21,1.75,0.7)} L{W},{H} L0,{H} Z" fill="url(#tf)"/><path d="{tail(-21,1.6)}" fill="none" stroke="#fff4fd" stroke-width="1.4" opacity=".95"/>
<path d="{tail(-21,1.75,0.7)}" fill="none" stroke="{C3}" stroke-width="2.4" filter="url(#g3)"/></svg>'''

def wave(n, w, h):
    random.seed(2); s = ""; bw = w / n
    for i in range(n):
        e = abs(math.sin(i * 0.21 + 2)) * 0.6 + 0.25; e *= 0.25 if (i // 13) % 4 == 3 else 1; a = h * min(1, e * (0.6 + 0.6 * random.random()))
        s += f'<rect x="{i*bw:.1f}" y="{(h-a)/2:.1f}" width="{bw*0.5:.1f}" height="{a:.1f}" rx="1" fill="{light(i/n)}" opacity=".9"/>'
    return f'<svg width="{w}" height="{h}">{s}</svg>'

mods = [("TONE", "17 BANDS", 1.0, 0.79, "5.3 > 1.1 dB", True), ("DYNAMICS", "COMP", 1.0, 0.81, "5.4 > 4.1 dB", True), ("S", "DE-ESSER", 0.0, 0.0, "NOT NEEDED", False),
        ("DELAY", "375 MS", 1.0, 0.99, "-12.1 dB", True), ("REVERB", "1.2 S", 1.0, 0.95, "TAIL -12.6", True), ("WIDTH", "SIDES", 0.0, 0.0, "REF IS MONO", False)]
mh = ""
for i, (n, sub, amt, close, read, on) in enumerate(mods):
    c = light(i / 5)
    mh += f'''<div class="mod{"" if on else " off"}"><span class="scr tl"></span><span class="scr tr"></span>
<div class="mt"><span class="pw" style="{"background:"+c+";box-shadow:0 0 10px "+c+",0 0 2px #fff inset" if on else ""}"></span><b>{n}</b><em>{sub}</em></div>
<div class="mb">{knob(74, amt, c)}{ladder(close)}</div><div class="lcd s">{read}</div><div class="ml"><span>AMOUNT</span><span>MATCH</span></div></div>'''

html = f'''<!doctype html><html><head><meta charset="utf-8"><style>
*{{box-sizing:border-box}}body{{margin:0;background:#020203;font-family:-apple-system,"SF Pro Display","Inter","Helvetica Neue",Arial,sans-serif;color:#e9edf5}}
.page{{padding:26px 30px 36px;width:1300px}}h2{{margin:0 0 4px;font-size:17px}}.lead{{color:#8a8f9c;font-size:12px;margin:0 0 18px;line-height:1.5}}
.mono{{font-family:ui-monospace,"SF Mono",Menlo,Consolas,monospace}}
/* the chassis: dark brushed metal with a bevel */
.win{{width:1240px;border-radius:18px;padding:18px 20px 20px;position:relative;
 background:repeating-linear-gradient(90deg,rgba(255,255,255,.022) 0 1px,rgba(0,0,0,.03) 1px 3px),linear-gradient(180deg,#2b2e36 0,#1c1e24 9%,#15161b 55%,#101116 100%);
 box-shadow:0 50px 120px rgba(0,0,0,.9),0 0 0 1px #000,inset 0 1px 0 rgba(255,255,255,.22),inset 0 -1px 0 rgba(0,0,0,.8),inset 0 0 0 1px rgba(255,255,255,.04)}}
.win::after{{content:"";position:absolute;left:0;right:0;top:0;height:120px;border-radius:18px 18px 0 0;background:linear-gradient(180deg,rgba(255,255,255,.06),transparent);pointer-events:none}}
.scr{{position:absolute;width:11px;height:11px;border-radius:50%;background:radial-gradient(circle at 35% 30%,#8d92a0,#2a2c33 65%,#0c0d10);box-shadow:0 1px 1px rgba(255,255,255,.12),inset 0 0 0 1px rgba(0,0,0,.6)}}
.scr::after{{content:"";position:absolute;left:1.5px;right:1.5px;top:4.7px;height:1.4px;background:#07080a;transform:rotate(32deg)}}
.scr.tl{{left:9px;top:9px}}.scr.tr{{right:9px;top:9px}}.scr.bl{{left:9px;bottom:9px}}.scr.br{{right:9px;bottom:9px}}
/* header */
.hd{{display:flex;align-items:center;gap:16px;padding:4px 18px 14px}}
.gem{{width:34px;height:34px;border-radius:10px;background:conic-gradient(from 210deg,{C1},{C2},{C3},{C1});box-shadow:0 0 26px rgba(122,92,255,.75),inset 0 1px 1px rgba(255,255,255,.7),inset 0 -3px 6px rgba(0,0,0,.45)}}
.nm{{font-weight:800;letter-spacing:7px;font-size:16px;color:#d9dde6;text-shadow:0 1px 0 #000,0 -1px 0 rgba(255,255,255,.18)}}
.tag{{font-size:8.5px;letter-spacing:3px;color:#7f8594;font-weight:700;margin-top:3px}}
.lcd{{background:linear-gradient(180deg,#04090c,#071318);border-radius:9px;color:#8ff3ff;text-shadow:0 0 9px rgba(25,230,255,.75);font-family:ui-monospace,"SF Mono",Menlo,monospace;
 box-shadow:inset 0 2px 7px #000,inset 0 0 0 1px #000,0 1px 0 rgba(255,255,255,.12);position:relative;overflow:hidden}}
.lcd::after{{content:"";position:absolute;inset:0;background:linear-gradient(112deg,rgba(255,255,255,.11) 0,rgba(255,255,255,0) 32%),repeating-linear-gradient(0deg,rgba(0,0,0,.22) 0 1px,transparent 1px 3px);pointer-events:none}}
.lcd.ref{{flex:1;height:50px;display:flex;align-items:center;gap:14px;padding:0 14px;font-size:12px}}.lcd.ref small{{display:block;font-size:9.5px;color:#4fa8b6;letter-spacing:1.5px;text-shadow:none;margin-bottom:3px}}
.lcd.s{{font-size:11px;text-align:center;padding:6px 0;letter-spacing:.5px;margin:9px 2px 0}}
.rock{{display:flex;border-radius:10px;overflow:hidden;box-shadow:0 2px 0 #000,0 0 0 1px #000,inset 0 1px 0 rgba(255,255,255,.2)}}
.rock span{{padding:10px 15px;font-size:11px;font-weight:800;letter-spacing:1.5px;color:#7f8594;background:linear-gradient(180deg,#2c2f37,#191b20)}}
.rock span.on{{color:#fff;background:linear-gradient(180deg,#15171c,#23262d);box-shadow:inset 0 2px 5px #000;text-shadow:0 0 10px {C1}}}
.go{{padding:14px 34px;border-radius:12px;font-weight:800;letter-spacing:4px;font-size:13px;color:#fff;background:linear-gradient(180deg,rgba(255,255,255,.32),rgba(255,255,255,0) 48%),linear-gradient(90deg,{C1},{C2} 55%,{C3});
 box-shadow:0 0 34px rgba(122,92,255,.75),0 0 0 1px #000,0 3px 0 #05060a,inset 0 1px 0 rgba(255,255,255,.6);text-shadow:0 1px 2px rgba(0,0,0,.5)}}
/* main row */
.main{{display:grid;grid-template-columns:392px 1fr 392px;gap:14px;align-items:center}}
.glass{{border-radius:14px;padding:14px 18px 12px;height:316px;position:relative;overflow:hidden;background:radial-gradient(420px 260px at 30% 0,rgba(25,230,255,.13),transparent 70%),linear-gradient(180deg,#03070a,#050b10);
 box-shadow:inset 0 3px 14px #000,inset 0 0 0 1px #000,0 1px 0 rgba(255,255,255,.14),0 0 0 4px #0c0d11,0 0 0 5px rgba(255,255,255,.06)}}
.glass.m{{background:radial-gradient(420px 260px at 70% 0,rgba(255,63,180,.13),transparent 70%),linear-gradient(180deg,#07040a,#0b0610)}}
.glass::after{{content:"";position:absolute;inset:0;background:linear-gradient(118deg,rgba(255,255,255,.10) 0,rgba(255,255,255,.02) 22%,rgba(255,255,255,0) 40%),repeating-linear-gradient(0deg,rgba(0,0,0,.18) 0 1px,transparent 1px 3px);pointer-events:none}}
.gh{{display:flex;align-items:baseline;gap:10px;font-family:ui-monospace,"SF Mono",Menlo,monospace;font-size:10px;letter-spacing:2px;color:#4fa8b6;margin-bottom:8px}}
.gh b{{font-size:13px;color:#b9fbff;text-shadow:0 0 10px rgba(25,230,255,.8);letter-spacing:3px}}.gh span{{margin-left:auto;color:#e8feff;font-size:13px;letter-spacing:.5px;text-shadow:0 0 10px rgba(25,230,255,.8)}}
.glass.m .gh{{color:#a56bb8}}.glass.m .gh b{{color:#ffd3f1;text-shadow:0 0 10px rgba(255,63,180,.8)}}.glass.m .gh span{{color:#fff0fa;text-shadow:0 0 10px rgba(255,63,180,.8)}}
.gl{{display:flex;gap:14px;font-family:ui-monospace,Menlo,monospace;font-size:9.5px;letter-spacing:1px;color:#5d8b96;margin-top:6px}}.gl i{{display:inline-block;width:12px;height:2px;background:#fff;vertical-align:middle;margin-right:5px}}
.glass.m .gl{{color:#8f6a9c}}
/* the big knob */
.big{{position:relative;width:372px;height:372px;margin:0 auto}}
.well{{position:absolute;inset:26px;border-radius:50%;background:radial-gradient(circle,#050608 60%,#0e0f13);box-shadow:inset 0 6px 18px #000,0 1px 0 rgba(255,255,255,.14),0 0 60px rgba(122,92,255,.28)}}
.bezel{{position:absolute;inset:52px;border-radius:50%;background:conic-gradient(from 20deg,#3a3d47,#9ea4b3,#2a2c34,#70758a,#1b1c22,#8b90a1,#2c2e37,#b4bac9,#33363f,#3a3d47);
 box-shadow:0 16px 34px rgba(0,0,0,.85),0 2px 3px rgba(0,0,0,.9),inset 0 2px 2px rgba(255,255,255,.55),inset 0 -3px 5px rgba(0,0,0,.7)}}
.bezel::before{{content:"";position:absolute;inset:0;border-radius:50%;background:repeating-conic-gradient(rgba(0,0,0,.42) 0 1.6deg,rgba(255,255,255,.05) 1.6deg 3.2deg);-webkit-mask:radial-gradient(circle,transparent 61%,#000 62%);mask:radial-gradient(circle,transparent 61%,#000 62%)}}
.bezel::after{{content:"";position:absolute;inset:22px;border-radius:50%;background:linear-gradient(160deg,#565a67,#1d1f25 55%,#0c0d10);box-shadow:inset 0 2px 2px rgba(255,255,255,.35),inset 0 -2px 4px #000,0 0 0 1px rgba(0,0,0,.8)}}
.lens{{position:absolute;inset:88px;border-radius:50%;overflow:hidden;background:radial-gradient(circle at 50% 55%,#150a2c,#04050a 72%);box-shadow:inset 0 8px 24px #000,inset 0 0 0 2px #000,0 0 0 1px rgba(255,255,255,.14),0 0 44px rgba(122,92,255,.55)}}
.lens .hi{{position:absolute;left:8%;top:4%;width:70%;height:46%;border-radius:50%;background:radial-gradient(ellipse at 40% 30%,rgba(255,255,255,.30),rgba(255,255,255,0) 68%);transform:rotate(-18deg)}}
.lens .tx{{position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;text-shadow:0 2px 12px #000,0 0 22px #000}}
.lens .tx small{{font-size:9px;letter-spacing:4px;color:#b9c4e8;font-weight:700}}.lens .tx b{{font-size:46px;font-weight:800;line-height:1;margin:3px 0}}.lens .tx em{{font-style:normal;font-size:9px;letter-spacing:2px;color:#8f9bc4}}
.ptr{{position:absolute;inset:52px;border-radius:50%;transform:rotate(135deg)}}.ptr i{{position:absolute;left:50%;top:5px;width:4px;height:17px;margin-left:-2px;border-radius:2px;background:#fff;box-shadow:0 0 10px {C3},0 0 3px #fff}}
.kl{{position:absolute;font-family:ui-monospace,Menlo,monospace;font-size:9.5px;letter-spacing:1.5px;color:#6d7382}}
/* modules */
.mods{{display:grid;grid-template-columns:repeat(6,minmax(0,1fr));gap:10px;margin-top:14px}}
.mod{{position:relative;border-radius:12px;padding:13px 14px 11px;background:linear-gradient(180deg,#24262d,#17181d 60%,#121317);box-shadow:0 0 0 1px #000,inset 0 1px 0 rgba(255,255,255,.16),inset 0 -1px 0 rgba(0,0,0,.7),0 6px 14px rgba(0,0,0,.5)}}
.mod .scr{{width:8px;height:8px}}.mod .scr.tl{{left:6px;top:6px}}.mod .scr.tr{{right:6px;top:6px}}.mod .scr::after{{top:3.3px;left:1px;right:1px;height:1.2px}}
.mt{{display:flex;align-items:center;gap:7px;padding:0 10px}}.pw{{width:9px;height:9px;border-radius:50%;background:#0b0c0f;box-shadow:inset 0 1px 2px #000,0 1px 0 rgba(255,255,255,.12)}}
.mt{{white-space:nowrap}}.mt b{{font-size:12px;letter-spacing:2.2px;color:#dfe3ec;text-shadow:0 1px 0 #000}}.mt em{{margin-left:auto;font-style:normal;font-size:8px;letter-spacing:1.2px;color:#737989;font-weight:700}}
.mb{{display:flex;align-items:center;justify-content:space-between;padding:16px 16px 4px 22px}}
.kn{{position:relative}}.kb{{position:absolute;inset:0;border-radius:50%;background:conic-gradient(from 30deg,#3b3e48,#a2a8b7,#2a2c34,#787d90,#1c1d23,#9197a8,#2e3039,#3b3e48);box-shadow:0 8px 14px rgba(0,0,0,.8),0 1px 2px #000,inset 0 1px 1px rgba(255,255,255,.55),inset 0 -2px 3px rgba(0,0,0,.7)}}
.kb::before{{content:"";position:absolute;inset:0;border-radius:50%;background:repeating-conic-gradient(rgba(0,0,0,.45) 0 3deg,rgba(255,255,255,.04) 3deg 6deg);-webkit-mask:radial-gradient(circle,transparent 58%,#000 60%);mask:radial-gradient(circle,transparent 58%,#000 60%)}}
.kb::after{{content:"";position:absolute;inset:11px;border-radius:50%;background:radial-gradient(circle at 36% 28%,#5c606d,#22242a 55%,#0d0e11);box-shadow:inset 0 1px 1px rgba(255,255,255,.3),0 0 0 1px rgba(0,0,0,.8)}}
.kc{{position:absolute;inset:11px;border-radius:50%}}.kc i{{position:absolute;left:50%;top:5px;width:3px;height:13px;margin-left:-1.5px;border-radius:2px}}
.lad{{display:flex;flex-direction:column;gap:3px;padding:6px 6px;border-radius:6px;background:#07080a;box-shadow:inset 0 2px 5px #000,0 1px 0 rgba(255,255,255,.1)}}.lad i{{width:16px;height:4px;border-radius:2px}}
.ml{{display:flex;justify-content:space-between;font-size:7.5px;letter-spacing:1.5px;color:#666c7a;font-weight:700;padding:6px 26px 0 36px}}
.mod.off .mt b{{color:#70768a}}.mod.off .lcd{{color:#3d6c75;text-shadow:none}}
/* footer */
.ft{{display:flex;align-items:center;gap:14px;margin-top:14px}}.lcd.note{{flex:1;padding:11px 16px;font-size:11px;line-height:1.5;color:#7fdcea;text-shadow:0 0 6px rgba(25,230,255,.45)}}.lcd.note b{{color:#e8feff}}
.rd{{text-align:right;font-size:8px;letter-spacing:2px;color:#737989;font-weight:700}}.rd .lcd{{font-size:13px;padding:7px 12px;margin-top:4px;letter-spacing:0}}
</style></head><body><div class="page">
<h2>Max Match &mdash; oyna maketi, 3-variant (hajmli ko'rinish)</h2>
<p class="lead">Metall korpus, frezerlangan dastaklar, shisha ekranlar, yorug'lik. O'rtadagi katta dastak &mdash; moslashning qanchasi qo'llanishi; linzasi ichida &laquo;tinglovchi&raquo; yadro. Har modulda: miqdor dastagi va referensga qanchalik yaqin kelganini ko'rsatuvchi chiroqli ustun. Raqamlar sun'iy sinovdan; egri chiziqlar rasm uchun chizilgan.</p>
<div class="win"><span class="scr tl"></span><span class="scr tr"></span><span class="scr bl"></span><span class="scr br"></span>
<div class="hd"><span class="gem"></span><div><div class="nm">MAX MATCH</div><div class="tag">AI VOCAL MATCH ENGINE</div></div>
<div class="lcd ref"><div><small>REFERENCE</small>MY FAVOURITE SONG</div>{wave(56,150,30)}<div style="margin-left:auto;text-align:right"><small>VOCAL ISOLATED</small>60 S &middot; 33 PHRASES</div></div>
<div class="rock"><span>YOURS</span><span class="on">MATCHED</span></div><span class="go">MATCH</span></div>
<div class="main">
<div class="glass"><div class="gh"><b>TONE</b>OFF THE REFERENCE<span>5.3 &rarr; 1.1 dB</span></div>{tone}<div class="gl"><span><i></i>REFERENCE</span><span><i style="background:#56707a"></i>YOURS</span><span><i style="background:linear-gradient(90deg,{C1},{C3})"></i>MATCHED</span></div></div>
<div class="big"><div class="well"></div>{leds(372,161,61,1.0,3.4,11)}<div class="bezel"></div><div class="ptr"><i></i></div>
<div class="lens">{orb(196)}<div class="hi"></div><div class="tx"><small>MATCH</small><b>100</b><em>PERCENT</em></div></div>
<span class="kl" style="left:42px;bottom:34px">0</span><span class="kl" style="right:34px;bottom:34px">100</span></div>
<div class="glass m"><div class="gh"><b>SPACE</b>AFTER A PHRASE ENDS<span>1.2 S &middot; 375 MS</span></div>{space}<div class="gl"><span><i></i>REFERENCE</span><span><i style="background:{C3}"></i>MATCHED</span><span><i style="background:{C3};width:4px;height:9px;border-radius:2px"></i>DELAY REPEATS</span></div></div>
</div>
<div class="mods">{mh}</div>
<div class="ft"><div class="lcd note"><b>NOT MATCHED &gt;</b> REFERENCE IS MONO: NO WIDTH TO MATCH &middot; AROUND 16 KHZ THE REFERENCE DIFFERS BY 8.7 DB, ONLY 6 DB APPLIED</div>
<div class="rd">OUTPUT<div class="lcd">+4.0 dB</div></div><div class="rd">LOUDNESS KEPT<div class="lcd">-14.7 LUFS</div></div></div>
</div></div></body></html>'''
open('maxmatch_v3.html', 'w').write(html)
