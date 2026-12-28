# Max Match window mockup v10 (376): a studio hardware unit, after the user sent a collage of hardware-modelled plug-in
# windows as the direction (2026-12-28). Our own unit: wood cheeks, a painted steel faceplate with silk-screened legends,
# two VU meters with a warm lamp, a glass scope for the tone curve, lamp buttons, machined knobs, red LED readouts,
# a bat toggle. Nothing of any maker's panel, name, logo or artwork is taken.
# Run: python3 maxmatch_v10.py -> maxmatch_v10.html
import math
def bump(f, c, w, g): return g * math.exp(-0.5 * (math.log2(f / c) / w) ** 2)
N = 120
hz = [60 * (16000 / 60) ** (i / (N - 1)) for i in range(N)]
ref = [-6 * math.log2(max(f, 300) / 1000) * 0.9 + bump(f, 180, 0.8, 6) + bump(f, 3200, 0.7, 4) + bump(f, 9000, 0.9, 5) - (18 if f < 90 else 0) * (90 - f) / 30 for f in hz]
own = [-6 * math.log2(max(f, 300) / 1000) * 1.25 + bump(f, 250, 0.7, 9) + bump(f, 2500, 0.5, 1.5) + bump(f, 600, 0.4, 2.5) - (6 if f < 90 else 0) * (90 - f) / 30 for f in hz]
res = [r + (0.8 * math.sin(i * 0.6) + 0.4 * math.sin(i * 0.23)) for i, r in enumerate(ref)]
SW, SH = 380, 150
def curve(v): return "M" + " L".join(f"{i/(N-1)*SW:.1f},{max(3,min(SH-3,SH*0.5-d*(SH/2)/24)):.1f}" for i, d in enumerate(v))

def screw(x, y, s=14, rot=30):
    return f'<span class="screw" style="left:{x}px;top:{y}px;width:{s}px;height:{s}px"><i style="transform:rotate({rot}deg)"></i></span>'

def vu(label, db):
    # a VU face: -20 .. +3, the needle at db
    W, H, cx, cy, R = 250, 150, 125, 188, 150
    pos = lambda d: {-20: 0, -10: .22, -7: .34, -5: .44, -3: .56, -2: .63, -1: .71, 0: .80, 1: .87, 2: .94, 3: 1}.get(d)
    ang = lambda t: math.radians(-42 + 84 * t)
    pt = lambda t, r: (cx + r * math.sin(ang(t)), cy - r * math.cos(ang(t)))
    s = ""
    (x0, y0), (x1, y1) = pt(0, R), pt(.80, R); s += f'<path d="M{x0:.1f},{y0:.1f} A{R},{R} 0 0 1 {x1:.1f},{y1:.1f}" fill="none" stroke="#1b1610" stroke-width="2"/>'
    (x0, y0), (x1, y1) = pt(.80, R + 3), pt(1, R + 3); s += f'<path d="M{x0:.1f},{y0:.1f} A{R+3},{R+3} 0 0 1 {x1:.1f},{y1:.1f}" fill="none" stroke="#b3201a" stroke-width="8"/>'
    for d in (-20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3):
        t = pos(d); (a, b), (c, e), (tx, ty) = pt(t, R), pt(t, R + 12), pt(t, R + 24); col = "#b3201a" if d > 0 else "#1b1610"
        s += f'<line x1="{a:.1f}" y1="{b:.1f}" x2="{c:.1f}" y2="{e:.1f}" stroke="{col}" stroke-width="1.6"/><text x="{tx:.1f}" y="{ty+3:.1f}" text-anchor="middle" font-size="10" font-weight="600" fill="{col}" font-family="Helvetica Neue,Arial">{abs(d)}</text>'
    for i in range(41):
        t = i / 40; (a, b), (c, e) = pt(t, R - 7), pt(t, R - 2); s += f'<line x1="{a:.1f}" y1="{b:.1f}" x2="{c:.1f}" y2="{e:.1f}" stroke="#1b1610" stroke-width=".7"/>'
    order = sorted([-20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3]); lo = max(d for d in order if d <= db); hi = min(d for d in order if d >= db)
    t = pos(lo) if hi == lo else pos(lo) + (pos(hi) - pos(lo)) * (db - lo) / (hi - lo); (nx, ny) = pt(t, R + 16); (bx, by) = pt(t, 60)
    s += f'<text x="{cx}" y="96" text-anchor="middle" font-size="15" font-weight="700" fill="#1b1610" font-family="Helvetica Neue,Arial">VU</text><text x="{cx}" y="110" text-anchor="middle" font-size="7.5" letter-spacing="2" fill="#1b1610" font-family="Helvetica Neue,Arial">{label}</text>'
    s += f'<line x1="{bx+1.5:.1f}" y1="{by+2:.1f}" x2="{nx+1.5:.1f}" y2="{ny+2:.1f}" stroke="rgba(60,30,0,.28)" stroke-width="2"/><line x1="{bx:.1f}" y1="{by:.1f}" x2="{nx:.1f}" y2="{ny:.1f}" stroke="#16110c" stroke-width="1.6"/>'
    return f'<div class="vu"><div class="face"><svg width="{W}" height="{H}" viewBox="0 0 {W} {H}">{s}</svg><div class="cowl"></div><div class="gl"></div></div></div>'

def knob(r, frac, lit=True):
    S = 2 * r + 64; c = S / 2; av = -135 + 270 * frac; s = f'<div class="kb" style="width:{S}px;height:{S}px"><svg width="{S}" height="{S}" style="position:absolute;inset:0">'
    for i in range(51):
        a = math.radians(-135 + 270 * i / 50); m = i % 5 == 0; r0, r1 = r + 8, r + (15 if m else 12)
        s += f'<line x1="{c+r0*math.sin(a):.1f}" y1="{c-r0*math.cos(a):.1f}" x2="{c+r1*math.sin(a):.1f}" y2="{c-r1*math.cos(a):.1f}" stroke="currentColor" stroke-opacity="{1 if m else .7}" stroke-width="{1.3 if m else .8}"/>'
        if m: s += f'<text x="{c+(r+24)*math.sin(a):.1f}" y="{c-(r+24)*math.cos(a)+3:.1f}" text-anchor="middle" font-size="8.5" font-weight="700" fill="currentColor" font-family="Helvetica Neue,Arial">{i//5}</text>'
    s += f'</svg><div class="ksh" style="left:{c-r-3}px;top:{c-r+3}px;width:{2*r+6}px;height:{2*r+6}px"></div><div class="kk" style="left:{c-r}px;top:{c-r}px;width:{2*r}px;height:{2*r}px"><div class="kcap"></div><div class="kp" style="transform:rotate({av}deg)"><i></i></div></div></div>'
    return s

MODS = [("TONE", "#19b6ff", 1.0, "1.1", "dB OFF", 4, True), ("DYNAMICS", "#22d36b", 1.0, "4.1", "dB SPREAD", 4, True), ("DE-ESS", "#ff3b3b", 0.0, "- -", "NOT NEEDED", 0, False),
        ("DELAY", "#ff4fa0", 1.0, "375", "MS", 5, True), ("REVERB", "#3d7bff", 1.0, "1.2", "SEC", 5, True), ("WIDTH", "#f2f2f2", 0.0, "- -", "REF MONO", 0, False)]
ch = ""
for n, c, fr, led, unit, leds, on in MODS:
    row = "".join(f'<i class="{"on" if i < leds else ""}"></i>' for i in range(5))
    ch += f'''<div class="ch"><div class="lamp{" on" if on else ""}" style="--c:{c}"><span></span></div><div class="lg">{n}</div>{knob(36, fr)}
<div class="seg{"" if on else " off"}">{led}</div><div class="lg s">{unit}</div><div class="ld">{row}</div><div class="lg s">MATCH</div></div>'''
def gx(f): return math.log(f / 60) / math.log(16000 / 60) * SW
grid = "".join(f'<line x1="{gx(f):.1f}" y1="0" x2="{gx(f):.1f}" y2="{SH}" stroke="#1b1610" stroke-opacity="{.38 if f in (100,1000,10000) else .16}" stroke-width="1"/>' for f in (100, 200, 500, 1000, 2000, 5000, 10000))
grid += "".join(f'<line x1="0" y1="{SH*0.5-d*(SH/2)/24:.1f}" x2="{SW}" y2="{SH*0.5-d*(SH/2)/24:.1f}" stroke="#1b1610" stroke-opacity="{.38 if d==0 else .16}" stroke-width="1"/><text x="5" y="{SH*0.5-d*(SH/2)/24-3:.1f}" font-size="8" font-weight="600" fill="#1b1610" fill-opacity=".7" font-family="Helvetica Neue,Arial">{("+" if d>0 else "")+str(d)}</text>' for d in (12, 0, -12))
flab = "".join(f'<text x="{gx(f)+4:.1f}" y="{SH-6}" font-size="8" font-weight="600" fill="#1b1610" fill-opacity=".7" font-family="Helvetica Neue,Arial">{l}</text>' for f, l in ((100, "100"), (1000, "1k"), (10000, "10k")))
html = f'''<!doctype html><html><head><meta charset="utf-8"><style>
*{{box-sizing:border-box}}body{{margin:0;background:#141416;font-family:"Helvetica Neue",Helvetica,Arial,sans-serif;color:#e9e3d2}}
.page{{padding:28px 34px 44px;width:1428px}}h2{{margin:0 0 4px;font-size:17px;color:#f2f4ff}}h3{{font-size:14px;font-weight:500;margin:22px 0 10px;color:#e6e8f2}}.lead{{color:#a5a9b8;font-size:12px;margin:0 0 20px;line-height:1.5}}
.unit{{width:1360px;height:600px;display:flex;border-radius:8px;box-shadow:0 40px 90px rgba(0,0,0,.85),0 0 0 1px #000;position:relative}}
.wood{{width:34px;flex:none;background:repeating-linear-gradient(88deg,rgba(0,0,0,.20) 0 1px,transparent 1px 5px,rgba(255,220,170,.06) 5px 6px,transparent 6px 11px),repeating-linear-gradient(92deg,rgba(0,0,0,.14) 0 2px,transparent 2px 17px),linear-gradient(90deg,#3a1f10,#6b3c1e 30%,#7d4826 55%,#4a2813);box-shadow:inset 0 1px 0 rgba(255,220,180,.35),inset 0 -2px 4px rgba(0,0,0,.6)}}
.wood.l{{border-radius:8px 0 0 8px}}.wood.r{{border-radius:0 8px 8px 0;transform:scaleX(-1)}}
.plate{{flex:1;position:relative;background:url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='160' height='160'%3E%3Cfilter id='n'%3E%3CfeTurbulence baseFrequency='1.1' numOctaves='3'/%3E%3CfeColorMatrix values='0 0 0 0 1 0 0 0 0 1 0 0 0 0 1 0 0 0 .09 0'/%3E%3C/filter%3E%3Crect width='160' height='160' filter='url(%23n)'/%3E%3C/svg%3E"),linear-gradient(180deg,#3b3d40 0,#2c2e31 12%,#25272a 60%,#1c1d20 100%);box-shadow:inset 0 2px 0 rgba(255,255,255,.22),inset 0 -3px 6px rgba(0,0,0,.7),inset 2px 0 0 rgba(255,255,255,.06),inset -2px 0 0 rgba(0,0,0,.5)}}
.screw{{position:absolute;border-radius:50%;background:radial-gradient(circle at 35% 30%,#d6d8dc,#7e8187 55%,#2e3034);box-shadow:0 1px 2px #000,inset 0 0 0 1px rgba(0,0,0,.5)}}.screw i{{position:absolute;left:14%;right:14%;top:44%;height:12%;background:#17181a;box-shadow:0 1px 0 rgba(255,255,255,.3)}}
.lg{{font-size:9.5px;font-weight:700;letter-spacing:.16em;color:#e9e3d2;text-shadow:0 1px 0 rgba(0,0,0,.6);white-space:nowrap}}.lg.s{{font-size:7px;letter-spacing:.2em;font-weight:600;opacity:.8}}
.brand{{position:absolute;left:30px;top:22px}}.brand b{{display:block;font-size:22px;font-weight:300;letter-spacing:.28em;color:#f1ecdd}}.brand span{{font-size:7.5px;letter-spacing:.32em;font-weight:600;opacity:.75}}
.bridge{{position:absolute;left:30px;right:30px;top:74px;height:226px;display:flex;align-items:center;justify-content:space-between}}
.vu{{width:278px;height:190px;border-radius:12px;padding:14px;background:linear-gradient(180deg,#0c0c0d,#1c1d1f);box-shadow:0 2px 0 rgba(255,255,255,.14),0 -1px 0 #000,inset 0 2px 5px #000,0 10px 20px rgba(0,0,0,.5)}}
.face{{width:250px;height:162px;border-radius:5px;position:relative;overflow:hidden;background:radial-gradient(190px 150px at 50% 112%,#fff3cf 0,#f6dfa6 38%,#e3bd72 70%,#b98a45 100%);box-shadow:inset 0 0 22px rgba(90,50,0,.55),inset 0 0 0 1px rgba(0,0,0,.6)}}
.cowl{{position:absolute;left:50%;bottom:-40px;width:84px;height:66px;margin-left:-42px;border-radius:50% 50% 0 0;background:linear-gradient(180deg,#2a2b2d,#0d0d0e);box-shadow:0 -2px 5px rgba(60,30,0,.5)}}
.gl{{position:absolute;inset:0;background:linear-gradient(118deg,rgba(255,255,255,.36) 0,rgba(255,255,255,.06) 26%,rgba(255,255,255,0) 42%)}}
.scope{{width:420px;height:206px;border-radius:14px;padding:14px 20px;background:linear-gradient(180deg,#0c0c0d,#1c1d1f);box-shadow:0 2px 0 rgba(255,255,255,.14),0 -1px 0 #000,inset 0 2px 5px #000,0 10px 20px rgba(0,0,0,.5)}}
.crt{{width:380px;height:150px;border-radius:5px;overflow:hidden;position:relative;background:radial-gradient(300px 170px at 50% 112%,#fff3cf 0,#f6dfa6 38%,#e3bd72 72%,#b98a45 100%);box-shadow:inset 0 0 22px rgba(90,50,0,.55),inset 0 0 0 1px rgba(0,0,0,.6)}}
.scl{{display:flex;justify-content:space-between;margin-top:9px;font-size:7px;letter-spacing:.2em;font-weight:600;color:#cfc9b8}}.scl i{{display:inline-block;width:12px;height:2px;vertical-align:middle;margin-right:5px}}
.rule{{position:absolute;left:30px;right:30px;top:316px;height:2px;background:#0d0e0f;box-shadow:0 1px 0 rgba(255,255,255,.12)}}
.row{{position:absolute;left:30px;right:30px;top:328px;bottom:22px;display:flex}}
.sec{{border:1.4px solid rgba(233,227,210,.75);border-radius:10px;position:relative;margin-top:10px}}.sec>.ttl{{position:absolute;top:-8px;left:16px;padding:0 8px;background:#27292c;font-size:8.5px;font-weight:700;letter-spacing:.24em}}
.refs{{width:300px;height:206px;margin-top:0;padding:22px 18px 0;display:flex;flex-direction:column;align-items:center}}.rb{{display:flex;gap:16px;align-items:center;margin-top:20px}}.rb .bigbtn{{margin-top:0}}.rb .smbtn{{margin:0 0 8px;width:92px}}.rb .smbtn:last-child{{margin:0}}.vus{{display:flex;gap:18px}}
.tape{{align-self:stretch;height:44px;border-radius:3px;background:linear-gradient(180deg,#f3ecd6,#e2d8bb);color:#22201b;padding:6px 9px;box-shadow:0 2px 4px rgba(0,0,0,.6),inset 0 0 0 1px rgba(0,0,0,.2);font-family:"Bradley Hand","Segoe Print","Comic Sans MS",cursive;font-size:13px;line-height:1.15;transform:rotate(-.6deg)}}.tape small{{display:block;font-size:9.5px;opacity:.75}}
.bigbtn{{margin-top:20px;width:112px;height:66px;border-radius:7px;padding:6px;background:linear-gradient(180deg,#0c0c0d,#232427);box-shadow:0 1px 0 rgba(255,255,255,.16),inset 0 2px 4px #000}}
.bigbtn span{{display:flex;align-items:center;justify-content:center;width:100%;height:100%;border-radius:4px;font-size:13px;font-weight:800;letter-spacing:.3em;color:#3a0704;background:radial-gradient(circle at 50% 40%,#ffd9d2,#ff5a45 45%,#c81e12);box-shadow:0 0 26px rgba(255,70,50,.75),inset 0 1px 0 rgba(255,255,255,.7),inset 0 -5px 9px rgba(120,0,0,.5)}}
.smbtn{{margin-top:12px;width:112px;height:26px;border-radius:4px;display:flex;align-items:center;justify-content:center;font-size:7.5px;font-weight:700;letter-spacing:.2em;color:#d9d3c2;background:linear-gradient(180deg,#4a4c50,#2a2b2e);box-shadow:0 2px 3px #000,inset 0 1px 0 rgba(255,255,255,.25),0 0 0 1px #000}}
.mods{{flex:1;display:flex;justify-content:space-around;padding:14px 4px 0}}
.ch{{display:flex;flex-direction:column;align-items:center;width:170px}}
.lamp{{width:38px;height:30px;border-radius:5px;padding:4px;background:linear-gradient(180deg,#0c0c0d,#232427);box-shadow:0 1px 0 rgba(255,255,255,.16),inset 0 2px 4px #000;margin-bottom:6px}}
.lamp span{{display:block;width:100%;height:100%;border-radius:3px;background:linear-gradient(180deg,#3a3b3e,#1d1e20);box-shadow:inset 0 1px 0 rgba(255,255,255,.12)}}
.lamp.on span{{background:radial-gradient(circle at 50% 38%,#fff,var(--c) 55%,color-mix(in srgb,var(--c) 60%,#000));box-shadow:0 0 18px var(--c),inset 0 1px 0 rgba(255,255,255,.7),inset 0 -3px 5px rgba(0,0,0,.3)}}
.kb{{position:relative;margin:-6px 0 -10px}}.ksh{{position:absolute;border-radius:50%;background:#000;filter:blur(6px);opacity:.8}}
.kk{{position:absolute;border-radius:50%;background:repeating-conic-gradient(#2a2b2e 0 3deg,#77797e 3deg 6deg);box-shadow:0 0 0 1px #000,inset 0 2px 2px rgba(255,255,255,.4),inset 0 -2px 3px rgba(0,0,0,.7)}}
.kcap{{position:absolute;inset:5px;border-radius:50%;background:conic-gradient(from 20deg,#c9ccd1,#f4f5f7,#8d9097,#e4e6e9,#73767c,#f0f1f3,#9a9da3,#dfe1e4,#85888e,#c9ccd1);box-shadow:inset 0 0 0 1px rgba(0,0,0,.45),inset 0 1px 1px #fff}}
.kcap::after{{content:"";position:absolute;inset:7px;border-radius:50%;background:repeating-radial-gradient(circle,rgba(0,0,0,.05) 0 1px,rgba(255,255,255,.07) 1px 2px),conic-gradient(from 200deg,#b9bcc1,#eceef0,#9c9fa5,#e2e4e7,#8a8d93,#eceef0,#b9bcc1);box-shadow:inset 0 0 0 1px rgba(0,0,0,.25)}}
.kp{{position:absolute;inset:0;z-index:2}}.kp i{{position:absolute;left:50%;top:6px;width:3px;height:16px;margin-left:-1.5px;background:#111;border-radius:1px}}
.seg{{margin:6px 0 4px;min-width:62px;text-align:center;padding:3px 8px;border-radius:3px;background:#1a0303;box-shadow:inset 0 2px 4px #000,0 1px 0 rgba(255,255,255,.14);font-family:ui-monospace,"SF Mono",Menlo,monospace;font-size:15px;font-weight:700;font-style:italic;letter-spacing:.06em;color:#ff3a2a;text-shadow:0 0 8px rgba(255,50,30,.9)}}.seg.off{{color:#5a1009;text-shadow:none}}
.ld{{display:flex;gap:5px;margin:8px 0 4px}}.ld i{{width:7px;height:7px;border-radius:50%;background:#10210f;box-shadow:inset 0 1px 2px #000,0 1px 0 rgba(255,255,255,.12)}}.ld i.on{{background:radial-gradient(circle at 40% 35%,#eaffea,#32e05a 55%,#0d8a2b);box-shadow:0 0 8px #32e05a}}
.mast{{width:300px;height:206px;margin-top:0;padding:12px 0 0;display:flex;flex-direction:column;align-items:center}}.mrow{{display:flex;align-items:center;gap:6px}}.mcol{{display:flex;flex-direction:column;align-items:center;gap:6px}}.mcol .seg{{margin:10px 0 0}}
.tg{{display:flex;align-items:center;gap:10px;margin-top:8px}}.bat{{width:26px;height:26px;border-radius:50%;background:radial-gradient(circle at 40% 35%,#d6d8dc,#6f7277 60%,#2e3034);box-shadow:0 2px 3px #000;position:relative}}
.bat::after{{content:"";position:absolute;left:9px;top:-13px;width:8px;height:26px;border-radius:4px;background:linear-gradient(90deg,#8d9097,#f4f5f7 45%,#8d9097);box-shadow:0 3px 4px rgba(0,0,0,.7);transform:rotate(24deg);transform-origin:50% 100%}}
.msg{{position:absolute;right:30px;top:26px;padding:6px 12px;border-radius:3px;background:#1a0303;box-shadow:inset 0 2px 4px #000,0 1px 0 rgba(255,255,255,.14);font-family:ui-monospace,"SF Mono",Menlo,monospace;font-size:10px;letter-spacing:.1em;color:#ff3a2a;text-shadow:0 0 7px rgba(255,50,30,.8)}}.msg b{{margin-right:10px}}.note{{position:absolute;right:30px;top:26px;text-align:right;font-size:7.5px;letter-spacing:.14em;font-weight:600;opacity:.8;line-height:1.7}}.note b{{color:#ff5a45;letter-spacing:.24em}}
.pl{{position:absolute;right:30px;bottom:8px;display:flex;align-items:center;gap:8px;font-size:7px;letter-spacing:.2em;font-weight:600;opacity:.85}}.pl i{{width:9px;height:9px;border-radius:50%;background:radial-gradient(circle at 40% 35%,#ffe0dc,#ff3a2a 55%,#8a0d05);box-shadow:0 0 9px #ff3a2a}}

/* ---- v12: crisp materials, new colours ---- */
.unit{{height:600px;margin-bottom:8px}}
.wood,.wood.r{{width:44px;border-radius:6px 0 0 6px;transform:none;position:relative;background:repeating-linear-gradient(0deg,rgba(255,255,255,.10) 0 1px,rgba(0,0,0,.05) 1px 2px),linear-gradient(90deg,#b9bcc2,#eef0f3 45%,#c3c6cc);box-shadow:inset 0 1px 0 #fff,inset 0 -1px 0 rgba(0,0,0,.4),inset -1px 0 0 rgba(0,0,0,.35)}}
.wood.r{{border-radius:0 6px 6px 0;box-shadow:inset 0 1px 0 #fff,inset 0 -1px 0 rgba(0,0,0,.4),inset 1px 0 0 rgba(0,0,0,.35)}}
.wood::before,.wood::after{{content:"";position:absolute;left:13px;width:18px;height:30px;border-radius:9px;background:#0a0a0b;box-shadow:inset 0 2px 3px #000,0 1px 0 #fff}}.wood::before{{top:46px}}.wood::after{{bottom:46px}}
.plate{{background:var(--plate);box-shadow:inset 0 1px 0 var(--hi),inset 0 -2px 3px rgba(0,0,0,.35);color:var(--ink)}}
.lg{{font-size:11px;color:var(--ink);text-shadow:none;letter-spacing:.14em}}.lg.s{{font-size:8px;opacity:1;font-weight:700}}
.brand b{{color:var(--ink);font-weight:700;font-size:23px;letter-spacing:.2em}}.brand span{{opacity:1;font-weight:700;font-size:8px}}
.sec{{border:1.6px solid var(--ink)}}.sec>.ttl{{background:var(--flat);font-size:9.5px;color:var(--ink)}}
.rule{{background:var(--ink);height:1.6px;box-shadow:none;opacity:.9}}
.kb{{color:var(--ink)}}.ch .kb{{margin:-6px 0 -2px}}
.face,.crt{{background:radial-gradient(220px 170px at 50% 118%,#ffffff 0,#fff6d8 40%,#ffe7a6 78%,#f3cf7c 100%);box-shadow:inset 0 0 10px rgba(120,70,0,.35),inset 0 0 0 1px #000}}
.vu{{background:#0b0b0c;box-shadow:0 1px 0 rgba(255,255,255,.5),inset 0 0 0 2px #2a2b2e,0 8px 16px rgba(0,0,0,.35)}}
.gl{{background:linear-gradient(118deg,rgba(255,255,255,.55) 0,rgba(255,255,255,.08) 22%,rgba(255,255,255,0) 36%)}}
.tape{{background:#fffdf4;color:#111;box-shadow:0 2px 4px rgba(0,0,0,.4),inset 0 0 0 1px rgba(0,0,0,.25);font-size:14px}}
.ksh{{filter:blur(4px);opacity:.55}}
.seg,.msg{{background:#120000;color:#ff2a1a;text-shadow:0 0 6px rgba(255,40,20,.95)}}.seg{{font-size:16px}}.msg{{font-size:10.5px;font-weight:700}}
.ld i{{width:8px;height:8px;background:#0c1a0c}}.ld i.on{{background:radial-gradient(circle at 40% 35%,#f4fff4,#19f04e 55%,#0a9a2c);box-shadow:0 0 9px #19f04e}}
.smbtn{{color:#111;font-size:8.5px;background:linear-gradient(180deg,#fafafa,#cfd2d6);box-shadow:0 2px 3px rgba(0,0,0,.5),inset 0 1px 0 #fff,0 0 0 1px #000}}
.pl{{color:var(--ink);opacity:1;font-weight:700}}
.screw{{background:radial-gradient(circle at 35% 30%,#ffffff,#a9acb2 55%,#4a4c50)}}
/* A: brushed aluminium, black knobs */
.ta{{--ink:#101113;--flat:#d6d8dc;--hi:#fff;--plate:repeating-linear-gradient(0deg,rgba(255,255,255,.16) 0 1px,rgba(0,0,0,.035) 1px 2px),linear-gradient(180deg,#e6e8eb,#d2d5d9 50%,#c2c5ca)}}
.ta .kk{{background:repeating-conic-gradient(#050505 0 4deg,#3a3b3e 4deg 8deg);box-shadow:0 0 0 1px #000,inset 0 1px 1px rgba(255,255,255,.35)}}
.ta .kcap{{background:radial-gradient(circle at 38% 28%,#55575c,#1b1c1e 55%,#050505);box-shadow:inset 0 1px 1px rgba(255,255,255,.4),inset 0 0 0 1px #000}}.ta .kcap::after{{background:radial-gradient(circle at 40% 30%,#3a3b3f,#101012 70%);box-shadow:none}}
.ta .kp i{{background:#fff;width:3px;height:17px;top:5px}}
/* B: vivid blue enamel, polished knobs */
.tb{{--ink:#ffffff;--flat:#0f4fd6;--hi:rgba(255,255,255,.55);--plate:linear-gradient(180deg,#2f74ff 0,#1458e6 22%,#0f4fd6 60%,#0b3fb4 100%)}}
.tb .kp i{{background:#0a0a0b;width:3.5px}}
.tb .lamp,.tb .bigbtn{{background:linear-gradient(180deg,#06163f,#0a2466)}}
</style></head><body><div class="page">
<h2>Max Match &mdash; oyna maketi, 12-variant (tiniq, yangi ranglar)</h2>
<p class="lead">11-maketning joylashuvi, lekin tiniq va yorqin: xira g'adir-budur bo'yoq va yog'och o'rniga toza metall, o'tkir bosma yozuvlar, yorug' o'lchagichlar. Ikki rang varianti. Raqamlar sun'iy sinovdan.</p><h3>A &mdash; silliqlangan alyuminiy, qora dastaklar</h3>
<div class="unit ta"><div class="wood l"></div><div class="plate">
{screw(8,8)}{screw(1248,8,14,70)}{screw(8,578,14,110)}{screw(1248,578,14,10)}
<div class="brand"><b>MAX MATCH</b><span>VOCAL MATCHING PROCESSOR</span></div>
<div class="msg"><b>NOT MATCHED</b> REF IS MONO - NO WIDTH &nbsp;&nbsp; 16 KHZ: 8.7 DB OFF, 6 DB APPLIED</div>
<div class="bridge">
<div class="sec refs"><span class="ttl">REFERENCE</span><div class="tape">My favourite song<small>vocal &middot; 60 s</small></div><div class="rb"><div class="bigbtn"><span>MATCH</span></div><div><div class="smbtn">LOAD</div><div class="smbtn">CLEAR</div></div></div></div>
<div class="vus">{vu("INPUT", -4)}{vu("OUTPUT", -2)}</div>
<div class="sec mast"><span class="ttl">MASTER</span><div class="mrow">{knob(40, 1.0)}<div class="mcol"><div class="tg"><span class="lg s">YOURS</span><span class="bat"></span><span class="lg s">MATCHED</span></div><div class="seg">+4.0</div><div class="lg s">OUTPUT dB</div></div></div><div class="lg" style="margin-top:-4px;margin-left:-104px">MATCH</div></div>
</div>
<div class="rule"></div>
<div class="row"><div class="sec mods"><span class="ttl">MATCH SECTIONS</span>{ch}</div></div>
<div class="pl"><i></i>POWER</div>
</div><div class="wood r"></div></div><h3>B &mdash; yorqin ko'k emal, yaltiroq metall dastaklar</h3><div class="unit tb"><div class="wood l"></div><div class="plate">
{screw(8,8)}{screw(1248,8,14,70)}{screw(8,578,14,110)}{screw(1248,578,14,10)}
<div class="brand"><b>MAX MATCH</b><span>VOCAL MATCHING PROCESSOR</span></div>
<div class="msg"><b>NOT MATCHED</b> REF IS MONO - NO WIDTH &nbsp;&nbsp; 16 KHZ: 8.7 DB OFF, 6 DB APPLIED</div>
<div class="bridge">
<div class="sec refs"><span class="ttl">REFERENCE</span><div class="tape">My favourite song<small>vocal &middot; 60 s</small></div><div class="rb"><div class="bigbtn"><span>MATCH</span></div><div><div class="smbtn">LOAD</div><div class="smbtn">CLEAR</div></div></div></div>
<div class="vus">{vu("INPUT", -4)}{vu("OUTPUT", -2)}</div>
<div class="sec mast"><span class="ttl">MASTER</span><div class="mrow">{knob(40, 1.0)}<div class="mcol"><div class="tg"><span class="lg s">YOURS</span><span class="bat"></span><span class="lg s">MATCHED</span></div><div class="seg">+4.0</div><div class="lg s">OUTPUT dB</div></div></div><div class="lg" style="margin-top:-4px;margin-left:-104px">MATCH</div></div>
</div>
<div class="rule"></div>
<div class="row"><div class="sec mods"><span class="ttl">MATCH SECTIONS</span>{ch}</div></div>
<div class="pl"><i></i>POWER</div>
</div><div class="wood r"></div></div></div></body></html>'''
open('maxmatch_v12.html', 'w').write(html)
