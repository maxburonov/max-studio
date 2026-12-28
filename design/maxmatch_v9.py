# Max Match window mockup v9 (376): after "Multfilm dizayn qilma" - the channel-strip layout of v8 kept, the cartoon look
# dropped: no coloured tiles, symbols or pills. A sober studio-tool look: dark anodised panel with engraved dividers,
# machined knobs with a printed scale, precise displays with grids and dB scales, small LCD readouts, one cool accent.
# Run: python3 maxmatch_v9.py -> maxmatch_v9.html
import math, random
AC = "#7fd8ff"
def bump(f, c, w, g): return g * math.exp(-0.5 * (math.log2(f / c) / w) ** 2)
N = 140
hz = [40 * (20000 / 40) ** (i / (N - 1)) for i in range(N)]
ref = [-6 * math.log2(max(f, 300) / 1000) * 0.9 + bump(f, 180, 0.8, 6) + bump(f, 3200, 0.7, 4) + bump(f, 9000, 0.9, 5) - (18 if f < 90 else 0) * (90 - f) / 30 for f in hz]
own = [-6 * math.log2(max(f, 300) / 1000) * 1.25 + bump(f, 250, 0.7, 9) + bump(f, 2500, 0.5, 1.5) + bump(f, 600, 0.4, 2.5) - (6 if f < 90 else 0) * (90 - f) / 30 for f in hz]
res = [r + (0.8 * math.sin(i * 0.5) + 0.4 * math.sin(i * 0.19)) for i, r in enumerate(ref)]
H = 132
def fx(f, W): return math.log(f / 40) / math.log(20000 / 40) * W
def fy(d): return max(3, min(H - 3, H * 0.5 - d * (H / 2) / 24))
def curve(v, W): return "M" + " L".join(f"{fx(f,W):.1f},{fy(d):.1f}" for f, d in zip(hz, v))
T = 'font-family="ui-monospace,SF Mono,Menlo,monospace" font-size="7.5" fill="#5f6672"'
def grid_h(W, labels):
    return "".join(f'<line x1="0" y1="{y:.1f}" x2="{W}" y2="{y:.1f}" stroke="#1d2127" stroke-width="1"/><text x="3" y="{y-3:.1f}" {T}>{l}</text>' for y, l in labels)
random.seed(11)
def disp(kind, W):
    if kind == "tone":
        g = "".join(f'<line x1="{fx(f,W):.1f}" y1="0" x2="{fx(f,W):.1f}" y2="{H}" stroke="#1d2127"/><text x="{fx(f,W)+3:.1f}" y="{H-4}" {T}>{l}</text>' for f, l in [(100, "100"), (1000, "1k"), (10000, "10k")])
        g += "".join(f'<line x1="{fx(f,W):.1f}" y1="0" x2="{fx(f,W):.1f}" y2="{H}" stroke="#15181d"/>' for f in (50, 200, 500, 2000, 5000))
        g += grid_h(W, [(fy(12), "+12"), (fy(0), "0"), (fy(-12), "-12")])
        return f'{g}<path d="{curve(own,W)}" fill="none" stroke="#69707c" stroke-width="1" stroke-dasharray="2 3"/><path d="{curve(ref,W)}" fill="none" stroke="#e8ebef" stroke-width="1"/><path d="{curve(res,W)}" fill="none" stroke="{AC}" stroke-width="1.5"/>'
    if kind == "dyn":
        g = grid_h(W, [(H * .25, "-3"), (H * .5, "-6"), (H * .75, "-9")]); n = W // 3
        return g + "".join(f'<rect x="{i*3+1}" y="0" width="1.6" height="{max(.5,(abs(math.sin(i*0.33))*0.7+0.3*random.random())*H*0.62*(0.12 if (i//9)%3==2 else 1)):.1f}" fill="{AC}" opacity=".85"/>' for i in range(n))
    if kind == "s": return grid_h(W, [(H * .25, "-3"), (H * .5, "-6"), (H * .75, "-9")])
    if kind == "delay":
        g = grid_h(W, [(H * .2, "-12"), (H * .5, "-30"), (H * .8, "-48")])
        return g + "".join(f'<line x1="{16+k*((W-30)/4):.1f}" y1="{H}" x2="{16+k*((W-30)/4):.1f}" y2="{H*0.2+k*H*0.15:.1f}" stroke="{AC}" stroke-width="2"/><circle cx="{16+k*((W-30)/4):.1f}" cy="{H*0.2+k*H*0.15:.1f}" r="2.4" fill="{AC}"/>' for k in range(4))
    if kind == "rev":
        g = grid_h(W, [(H * .2, "-12"), (H * .5, "-30"), (H * .8, "-48")])
        p = " L".join(f"{i/80*W:.1f},{min(H-2,H*0.2+i*H*0.0094+1.6*math.sin(i*1.1)):.1f}" for i in range(81))
        q = " L".join(f"{i/80*W:.1f},{min(H-2,H*0.2+i*H*0.0102):.1f}" for i in range(81))
        return f'{g}<path d="M{q}" fill="none" stroke="#e8ebef" stroke-width="1"/><path d="M{p}" fill="none" stroke="{AC}" stroke-width="1.5"/>'
    return f'<circle cx="{W/2}" cy="{H/2}" r="36" fill="none" stroke="#1d2127"/><line x1="{W/2-36}" y1="{H/2}" x2="{W/2+36}" y2="{H/2}" stroke="#1d2127"/><line x1="{W/2}" y1="{H/2-36}" x2="{W/2}" y2="{H/2+36}" stroke="#69707c" stroke-width="1.4"/><text x="{W/2-41}" y="{H/2+3}" {T} text-anchor="end">L</text><text x="{W/2+41}" y="{H/2+3}" {T}>R</text>'

def knob(r, frac, on=True, big=False):
    S = 2 * r + 56; c = S / 2; av = -135 + 270 * frac; s = f'<div class="kb" style="width:{S}px;height:{S}px"><svg width="{S}" height="{S}" style="position:absolute;inset:0">'
    for i in range(51):
        a = math.radians(-135 + 270 * i / 50); m = i % 5 == 0; r0, r1 = r + 6, r + (12 if m else 9)
        s += f'<line x1="{c+r0*math.sin(a):.1f}" y1="{c-r0*math.cos(a):.1f}" x2="{c+r1*math.sin(a):.1f}" y2="{c-r1*math.cos(a):.1f}" stroke="{"#aab0ba" if m else "#565c67"}" stroke-width="{1.1 if m else .8}"/>'
        if i % 10 == 0: s += f'<text x="{c+(r+20)*math.sin(a):.1f}" y="{c-(r+20)*math.cos(a)+2.6:.1f}" text-anchor="middle" font-family="ui-monospace,SF Mono,Menlo,monospace" font-size="7" fill="#8a909b">{i*2}</text>'
    s += '</svg>'
    s += f'<div class="ks" style="left:{c-r-2}px;top:{c-r-1}px;width:{2*r+4}px;height:{2*r+4}px"></div><div class="kr" style="left:{c-r}px;top:{c-r}px;width:{2*r}px;height:{2*r}px"><div class="kt" style="transform:rotate({av}deg)"><i style="background:{"#f3f5f7" if on else "#6b717c"}"></i></div></div>'
    return s + '</div>'

MODS = [("tone", "TONE", "17 BANDS", 240, 1.0, "100", "5.3 &rarr; 1.1 dB", 0.79, True), ("dyn", "DYNAMICS", "4:1", 120, 1.0, "100", "5.4 &rarr; 4.1 dB", 0.81, True),
        ("s", "DE-ESS", "S", 106, 0.0, "0", "NOT NEEDED", 0, False), ("delay", "DELAY", "375 ms", 120, 1.0, "100", "&minus;12.1 dB", 0.99, True),
        ("rev", "REVERB", "1.2 s", 120, 1.0, "100", "TAIL &minus;12.6 dB", 0.95, True), ("width", "WIDTH", "M/S", 106, 0.0, "0", "REF IS MONO", 0, False)]
cols = ""
for k, n, sub, w, fr, v, rd, close, on in MODS:
    seg = "".join(f'<i class="{"on" if on and i/20<close else ""}"></i>' for i in range(20))
    cols += f'''<div class="mod{"" if on else " off"}" style="width:{w+24}px"><div class="mh"><span class="led"></span><b>{n}</b><em>{sub}</em></div>
<div class="ds"><svg width="{w}" height="{H}">{disp(k, w)}</svg></div>{knob(27, fr, on)}<div class="lb">AMOUNT</div><div class="lcd">{v}<small>%</small></div>
<div class="rd">{rd}</div><div class="cl">{seg}</div><div class="lb">REF MATCH</div></div>'''
def meter(v):
    return '<div class="mt">' + "".join(f'<i class="{("hot" if i<3 else "on") if (35-i)/35<=v else ""}"></i>' for i in range(36)) + '</div>'
scale = "".join(f'<span style="top:{t}%">{l}</span>' for t, l in [(0, "0"), (17, "-6"), (33, "-12"), (50, "-18"), (67, "-24"), (100, "-36")])
wav = "".join(f'<rect x="{i*2.5:.1f}" y="{(30-h)/2:.1f}" width="1.2" height="{h:.1f}" fill="#9aa1ad"/>' for i, h in [(i, max(1, 30*(abs(math.sin(i*0.17+2))*0.6+0.25)*(0.2 if (i//19)%4==3 else 1)*(0.6+0.5*random.random()))) for i in range(60)])
html = f'''<!doctype html><html><head><meta charset="utf-8"><style>
*{{box-sizing:border-box}}body{{margin:0;background:#1b1c21;font-family:"Helvetica Neue",Helvetica,Arial,sans-serif;color:#dfe3e8}}
.page{{padding:28px 34px 40px;width:1388px}}h2{{margin:0 0 4px;font-size:17px;color:#f2f4ff}}.lead{{color:#a5a9b8;font-size:12px;margin:0 0 20px;line-height:1.5}}
.m{{font-family:ui-monospace,"SF Mono",Menlo,monospace}}
.win{{width:1320px;border-radius:6px;overflow:hidden;box-shadow:0 30px 80px rgba(0,0,0,.7),0 0 0 1px #000,inset 0 1px 0 rgba(255,255,255,.08);
 background:url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='120' height='120'%3E%3Cfilter id='n'%3E%3CfeTurbulence baseFrequency='.9' numOctaves='2'/%3E%3CfeColorMatrix values='0 0 0 0 1 0 0 0 0 1 0 0 0 0 1 0 0 0 .05 0'/%3E%3C/filter%3E%3Crect width='120' height='120' filter='url(%23n)'/%3E%3C/svg%3E"),linear-gradient(180deg,#24272c,#1b1d21 30%,#17191c)}}
.top{{height:46px;display:flex;align-items:center;gap:16px;padding:0 20px;border-bottom:1px solid #0a0b0d;box-shadow:0 1px 0 rgba(255,255,255,.05)}}
.nm{{font-size:13px;font-weight:500;letter-spacing:.34em;color:#e8ebef}}.nm span{{color:#7d8490;font-weight:400}}
.pre{{width:240px;height:24px;background:#0c0d0f;border:1px solid #000;box-shadow:0 1px 0 rgba(255,255,255,.06);display:flex;align-items:center;justify-content:space-between;padding:0 9px;font-size:11px;color:#c9ced6;margin-left:20px}}.pre span{{color:#69707c;font-size:9px}}
.sw{{display:flex;border:1px solid #000;box-shadow:0 1px 0 rgba(255,255,255,.06)}}.sw i{{font-style:normal;font-size:9px;letter-spacing:.14em;padding:0 11px;height:22px;display:flex;align-items:center;background:linear-gradient(180deg,#2c2f35,#202327);color:#7d8490;border-right:1px solid #000}}.sw i:last-child{{border:0}}
.sw i.on{{background:linear-gradient(180deg,#14161a,#1b1d21);color:#eef1f4;box-shadow:inset 0 2px 4px #000}}
.body{{display:flex}}.col,.mod{{padding:14px 12px 14px;border-right:1px solid #0a0b0d;box-shadow:1px 0 0 rgba(255,255,255,.045);flex:none}}
.lb,.cap{{font-size:7.5px;letter-spacing:.2em;color:#7d8490;white-space:nowrap}}
.ref{{width:176px;display:flex;flex-direction:column}}.ref .scr{{background:#0a0b0d;border:1px solid #000;box-shadow:0 1px 0 rgba(255,255,255,.06);padding:9px 10px;margin-top:7px}}
.ref .scr b{{display:block;font-size:11.5px;font-weight:500;color:#e8ebef}}.ref .scr span{{white-space:nowrap;display:block;font-size:9.5px;color:#7d8490;margin:2px 0 8px}}
.ref table{{border-collapse:collapse;width:100%;margin-top:7px;font-size:9.5px}}.ref td{{padding:3.5px 0;border-bottom:1px solid #22252a;color:#7d8490}}.ref td:last-child{{text-align:right;color:#dfe3e8}}
.go{{margin-top:auto;height:40px;display:flex;align-items:center;justify-content:center;font-size:11px;letter-spacing:.34em;color:#06181f;font-weight:600;background:linear-gradient(180deg,#b8ecff,{AC} 45%,#4fb8e6);border:1px solid #000;box-shadow:0 0 18px rgba(127,216,255,.35),inset 0 1px 0 rgba(255,255,255,.6)}}
.chg{{margin-top:6px;height:26px;display:flex;align-items:center;justify-content:center;font-size:9px;letter-spacing:.16em;color:#aab0ba;background:linear-gradient(180deg,#2c2f35,#202327);border:1px solid #000;box-shadow:inset 0 1px 0 rgba(255,255,255,.08)}}
.mod{{display:flex;flex-direction:column;align-items:center}}
.mh{{display:flex;align-items:center;gap:7px;align-self:stretch;margin-bottom:9px;white-space:nowrap}}.led{{width:6px;height:6px;border-radius:50%;background:{AC};box-shadow:0 0 6px {AC}}}
.mh b{{font-size:10px;font-weight:500;letter-spacing:.22em;color:#e8ebef}}.mh em{{margin-left:auto;font-style:normal;font-family:ui-monospace,"SF Mono",Menlo,monospace;font-size:8.5px;color:#7d8490}}
.ds{{background:#0a0b0d;border:1px solid #000;box-shadow:0 1px 0 rgba(255,255,255,.06);height:{H+2}px;margin-bottom:2px}}
.kb{{position:relative}}.ks{{position:absolute;border-radius:50%;background:#000;filter:blur(5px);opacity:.75;transform:translateY(5px)}}
.kr{{position:absolute;border-radius:50%;background:conic-gradient(from 40deg,#4a4e56,#8c929c,#3a3d44,#70757f,#2a2c31,#858b95,#3d4047,#4a4e56);box-shadow:inset 0 1px 1px rgba(255,255,255,.5),inset 0 -1px 2px rgba(0,0,0,.7),0 0 0 1px #000}}
.kr::after{{content:"";position:absolute;inset:5px;border-radius:50%;background:linear-gradient(165deg,#3b3e45,#1e2024 60%,#15161a);box-shadow:inset 0 1px 0 rgba(255,255,255,.18),0 0 0 1px rgba(0,0,0,.7)}}
.kt{{position:absolute;inset:0;z-index:1}}.kt i{{position:absolute;left:50%;top:7px;width:2px;height:11px;margin-left:-1px}}
.lcd{{font-family:ui-monospace,"SF Mono",Menlo,monospace;font-size:12px;color:#eef1f4;background:#0a0b0d;border:1px solid #000;box-shadow:0 1px 0 rgba(255,255,255,.06);padding:3px 10px;margin:4px 0 12px;min-width:58px;text-align:center}}.lcd small{{font-size:8px;color:#7d8490;margin-left:2px}}
.rd{{font-family:ui-monospace,"SF Mono",Menlo,monospace;font-size:9.5px;color:#c9ced6;white-space:nowrap;margin-bottom:6px}}
.cl{{display:flex;gap:1.5px;margin-bottom:5px}}.cl i{{width:4px;height:7px;background:#0c0d0f;box-shadow:inset 0 0 0 1px #000}}.cl i.on{{background:{AC};box-shadow:0 0 4px rgba(127,216,255,.6)}}
.mod.off .mh b,.mod.off .rd,.mod.off .lcd{{color:#5f6672}}.mod.off .led{{background:#0c0d0f;box-shadow:inset 0 0 0 1px #000}}
.out{{flex:1;display:flex;flex-direction:column;align-items:center;border-right:0;box-shadow:none}}
.mts{{display:flex;gap:4px;margin:8px 0 6px;position:relative;padding-right:22px}}.mt{{display:flex;flex-direction:column;gap:1px}}.mt i{{width:9px;height:2.7px;background:#0c0d0f}}.mt i.on{{background:{AC}}}.mt i.hot{{background:#ff4a4a}}
.sc{{position:absolute;right:0;top:0;bottom:0;width:18px}}.sc span{{position:absolute;left:0;font-family:ui-monospace,"SF Mono",Menlo,monospace;font-size:7px;color:#69707c;transform:translateY(-50%)}}
.ft{{border-top:1px solid #0a0b0d;box-shadow:inset 0 1px 0 rgba(255,255,255,.045);padding:9px 20px;font-size:9.5px;color:#aab0ba;display:flex;gap:14px;align-items:center}}.ft b{{font-family:"Helvetica Neue",Helvetica,Arial,sans-serif;font-size:7.5px;letter-spacing:.2em;color:#7d8490;font-weight:400}}
</style></head><body><div class="page">
<h2>Max Match &mdash; oyna maketi, 9-variant (jiddiy studiya asbobi ko'rinishi)</h2>
<p class="lead">8-maketning joylashuvi qoldi, &laquo;multfilm&raquo; ko'rinish olib tashlandi: rangli plitkalar, belgilar va dumaloq tugmalar yo'q. Qorong'i anodlangan panel, o'yilgan ajratgichlar, shkalali metall dastaklar, to'r va dB shkalali aniq ekranlar, kichik raqamli ekranchalar, bitta sovuq rang. Raqamlar sun'iy sinovdan; egri chiziqlar rasm uchun chizilgan.</p>
<div class="win">
<div class="top"><span class="nm">MAX MATCH <span>&nbsp;VOCAL MATCHING PROCESSOR</span></span><span class="pre m">Default<span>&#9660;</span></span><span class="sw"><i class="on">A</i><i>B</i></span><span class="sw" style="margin-left:auto"><i>YOURS</i><i class="on">MATCHED</i></span></div>
<div class="body">
<div class="col ref"><div class="cap">REFERENCE</div><div class="scr"><b>My favourite song</b><span class="m">vocal isolated &middot; 60.0 s</span><svg width="132" height="30" viewBox="0 0 150 30" preserveAspectRatio="none">{wav}</svg></div>
<div class="cap" style="margin-top:14px">ANALYSIS</div><table class="m"><tr><td>Level spread</td><td>3.8 dB</td></tr><tr><td>Delay</td><td>375 ms</td></tr><tr><td>Reverb</td><td>1.08 s</td></tr><tr><td>Tail</td><td>&minus;12.0 dB</td></tr><tr><td>Width</td><td>mono</td></tr></table>
<div class="go">MATCH</div><div class="chg">LOAD REFERENCE</div></div>
{cols}
<div class="col out"><div class="cap">OUTPUT</div><div class="mts">{meter(.74)}{meter(.70)}<div class="sc">{scale}</div></div>{knob(31, 1.0)}<div class="lb">MATCH</div><div class="lcd">100<small>%</small></div><div class="rd">+4.0 dB</div><div class="lb">&minus;14.7 LUFS KEPT</div></div>
</div>
<div class="ft m"><b>NOT MATCHED</b>Reference is mono: no width to match. &nbsp;|&nbsp; Around 16 kHz the reference differs by 8.7 dB, only 6 dB applied.</div>
</div></div></body></html>'''
open('maxmatch_v9.html', 'w').write(html)
