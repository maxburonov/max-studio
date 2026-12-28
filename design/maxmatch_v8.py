# Max Match window mockup v8 (376): a dark vocal channel strip in the manner the user named (one dark window, the
# modules side by side in signal order, each with its own colour and symbol, a few big knobs, meters).
# Drawn from published descriptions only - no screenshot of that product was seen or copied; the artwork is ours.
# Run: python3 maxmatch_v8.py -> maxmatch_v8.html
import math, random
def rgba(c, a): return f"rgba({int(c[1:3],16)},{int(c[3:5],16)},{int(c[5:7],16)},{a})"
def bump(f, c, w, g): return g * math.exp(-0.5 * (math.log2(f / c) / w) ** 2)
N = 100
hz = [60 * (16000 / 60) ** (i / (N - 1)) for i in range(N)]
ref = [-6 * math.log2(max(f, 300) / 1000) * 0.9 + bump(f, 180, 0.8, 6) + bump(f, 3200, 0.7, 4) + bump(f, 9000, 0.9, 5) - (18 if f < 90 else 0) * (90 - f) / 30 for f in hz]
own = [-6 * math.log2(max(f, 300) / 1000) * 1.25 + bump(f, 250, 0.7, 9) + bump(f, 2500, 0.5, 1.5) + bump(f, 600, 0.4, 2.5) - (6 if f < 90 else 0) * (90 - f) / 30 for f in hz]
res = [r + (0.8 * math.sin(i * 0.6) + 0.4 * math.sin(i * 0.23)) for i, r in enumerate(ref)]
def curve(v, W, H, rng=22): return "M" + " L".join(f"{i/(N-1)*W:.1f},{max(2,min(H-2,H*0.52-d*(H/2)/rng)):.1f}" for i, d in enumerate(v))
def arc(c, r, a0, a1):
    p = lambda a: (c + r * math.sin(math.radians(a)), c - r * math.cos(math.radians(a)))
    (x0, y0), (x1, y1) = p(a0), p(a1)
    return f"M{x0:.1f},{y0:.1f} A{r},{r} 0 {1 if a1-a0>180 else 0} 1 {x1:.1f},{y1:.1f}"
def knob(r, frac, col, value, on=True):
    R = r + 9; S = 2 * R + 16; c = S / 2; av = -135 + 270 * frac; a = math.radians(av)
    s = f'<div class="kb" style="width:{S}px;height:{S}px"><svg width="{S}" height="{S}" style="position:absolute;inset:0"><path d="{arc(c,R,-135,135)}" fill="none" stroke="#23252e" stroke-width="5" stroke-linecap="round"/>'
    if on and frac > 0.002: s += f'<path d="{arc(c,R,-135,av)}" fill="none" stroke="{col}" stroke-width="5" stroke-linecap="round"/>'
    s += f'</svg><div class="kc" style="left:{c-r}px;top:{c-r}px;width:{2*r}px;height:{2*r}px"></div>'
    s += f'<svg width="{S}" height="{S}" style="position:absolute;inset:0"><line x1="{c+r*0.55*math.sin(a):.1f}" y1="{c-r*0.55*math.cos(a):.1f}" x2="{c+r*0.86*math.sin(a):.1f}" y2="{c-r*0.86*math.cos(a):.1f}" stroke="{col if on else "#4a4d5c"}" stroke-width="3.5" stroke-linecap="round"/></svg>'
    return s + f'<div class="kv" style="top:{c-(13 if r>40 else 9)}px;font-size:{26 if r>40 else 18}px;{"" if on else "color:#4a4d5c"}">{value}</div></div>'

random.seed(7)
W, H = 0, 104
def disp(kind, col, W):
    if kind == "tone":
        g = "".join(f'<line x1="{x*W:.0f}" y1="0" x2="{x*W:.0f}" y2="{H}" stroke="#1c1e26"/>' for x in (.2, .4, .6, .8)) + f'<line x1="0" y1="{H*.52:.0f}" x2="{W}" y2="{H*.52:.0f}" stroke="#1c1e26"/>'
        h = "".join(f'<circle cx="{i/(N-1)*W:.1f}" cy="{max(2,min(H-2,H*0.52-res[i]*(H/2)/22)):.1f}" r="4.5" fill="#0d0e12" stroke="{col}" stroke-width="2"/>' for i in (8, 30, 52, 72, 90))
        return f'{g}<path d="{curve(res,W,H)} L{W},{H} L0,{H} Z" fill="{col}" opacity=".14"/><path d="{curve(own,W,H)}" fill="none" stroke="#5b6072" stroke-width="1.2" stroke-dasharray="2 4"/><path d="{curve(ref,W,H)}" fill="none" stroke="#fff" stroke-width="1.2"/><path d="{curve(res,W,H)}" fill="none" stroke="{col}" stroke-width="2.2"/>{h}'
    if kind == "dyn":
        n = W // 5
        return "".join(f'<rect x="{i*5+1}" y="0" width="3" height="{max(1,(abs(math.sin(i*0.6))*0.7+0.3*random.random())*H*0.7*(0.2 if (i//6)%3==2 else 1)):.1f}" rx="1.5" fill="{col}" opacity="{0.5+0.5*random.random():.2f}"/>' for i in range(n))
    if kind == "s": return f'<line x1="8" y1="{H/2}" x2="{W-8}" y2="{H/2}" stroke="#2e3140" stroke-width="1.4" stroke-dasharray="3 5"/>'
    if kind == "delay": return "".join(f'<rect x="{14+k*((W-28)/4):.0f}" y="{H-H*(0.88*0.6**k):.1f}" width="12" height="{H*(0.88*0.6**k):.1f}" rx="4" fill="{col}" opacity="{1-0.22*k:.2f}"/>' for k in range(4))
    if kind == "rev":
        p = " L".join(f"{i/60*W:.1f},{H-H*0.9*math.exp(-i/19)*(0.9+0.1*math.sin(i*1.3)):.1f}" for i in range(61))
        return f'<path d="M0,{H} L{p} L{W},{H} Z" fill="{col}" opacity=".2"/><path d="M{p}" fill="none" stroke="{col}" stroke-width="2.2"/>'
    return f'<line x1="{W/2}" y1="14" x2="{W/2}" y2="{H-14}" stroke="#4a4d5c" stroke-width="2" stroke-linecap="round"/><path d="M{W/2-34},{H/2} h-14 m0,0 l6,-5 m-6,5 l6,5 M{W/2+34},{H/2} h14 m0,0 l-6,-5 m6,5 l-6,5" stroke="#2e3140" stroke-width="1.6" fill="none" stroke-linecap="round"/>'

ICON = {"tone": '<path d="M3,14 C7,14 7,6 11,6 S15,13 19,10" />', "dyn": '<path d="M4,5 h14 M4,17 h14 M11,7 v3 m0,0 l-2,-2 m2,2 l2,-2 M11,15 v-3 m0,0 l-2,2 m2,-2 l2,2"/>',
        "s": '<path d="M15,7 C13,4 6,5 7,9 S16,11 15,15 S7,17 6,14"/>', "delay": '<path d="M5,17 V5 M11,17 V9 M17,17 V13"/>',
        "rev": '<path d="M5,16 a1,1 0 0 1 0,-10 M5,13 M9,18 a7,7 0 0 0 0,-14 M13,19 a8,8 0 0 0 0,-16" transform="translate(-1,0)"/>', "width": '<path d="M9,11 H3 m0,0 l3,-3 m-3,3 l3,3 M13,11 h6 m0,0 l-3,-3 m3,3 l-3,3"/>'}
MODS = [("tone", "TONE", "17 bands", "#19c8ff", 230, 1.0, "5.3 &rarr; 1.1 dB", 0.79, True), ("dyn", "COMP", "4 : 1", "#00d68f", 116, 1.0, "5.4 &rarr; 4.1 dB", 0.81, True),
        ("s", "DS", "de-esser", "#ff2d74", 100, 0.0, "not needed", 0, False), ("delay", "DELAY", "375 ms", "#ff4433", 116, 1.0, "&minus;12.1 dB", 0.99, True),
        ("rev", "SPACE", "1.2 s", "#2f6bff", 116, 1.0, "tail &minus;12.6 dB", 0.95, True), ("width", "WIDTH", "sides", "#00d6c8", 100, 0.0, "reference is mono", 0, False)]
cols = ""
for k, n, sub, c, w, fr, rd, close, on in MODS:
    cc = c if on else "#3a3d4a"
    cols += f'''<div class="mod{"" if on else " off"}" style="width:{w+28}px;--c:{cc}"><div class="mh"><span class="ic" style="background:{cc};{"box-shadow:0 6px 18px "+rgba(c,.45) if on else ""}"><svg width="22" height="22" viewBox="0 0 22 22" fill="none" stroke="#0b0c10" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round">{ICON[k]}</svg></span><div><b>{n}</b><em>{sub}</em></div><span class="pw"></span></div>
<div class="ds"><svg width="{w}" height="{H}">{disp(k, cc, w)}</svg></div>{knob(36, fr, c, "100" if on else "0", on)}<div class="lb">AMOUNT</div><div class="rd">{rd}</div><div class="cl"><i style="width:{close*100:.0f}%"></i></div><div class="lb" style="margin-top:6px">CLOSENESS</div></div>'''
wav = "".join(f'<rect x="{i*4}" y="{(34-h)/2:.1f}" width="2" height="{h:.1f}" rx="1" fill="#e9ebf3"/>' for i, h in [(i, max(2, 34*(abs(math.sin(i*0.21+2))*0.6+0.25)*(0.25 if (i//13)%4==3 else 1)*(0.6+0.5*random.random()))) for i in range(30)])
def meter(v, col="#00d68f"):
    return '<div class="mt">' + "".join(f'<i style="{"background:"+("#ff2d43" if i<2 else col) if (23-i)/23<=v else ""}"></i>' for i in range(24)) + '</div>'
html = f'''<!doctype html><html><head><meta charset="utf-8"><style>
*{{box-sizing:border-box}}body{{margin:0;background:#1b1c21;font-family:-apple-system,"SF Pro Display","Inter","Helvetica Neue",Arial,sans-serif;color:#f2f4ff}}
.page{{padding:28px 34px 40px;width:1408px}}h2{{margin:0 0 4px;font-size:17px}}.lead{{color:#a5a9b8;font-size:12px;margin:0 0 20px;line-height:1.5}}
.win{{width:1340px;border-radius:16px;overflow:hidden;background:#08090c;box-shadow:0 30px 80px rgba(0,0,0,.7),0 0 0 1px #000}}
.top{{height:58px;display:flex;align-items:center;gap:14px;padding:0 18px;background:#0e0f14;border-bottom:1px solid #000}}
.lg{{font-size:17px;font-weight:800;letter-spacing:-.02em}}.lg i{{font-style:normal;color:#19c8ff}}
.pre{{width:250px;height:34px;border-radius:10px;background:#16171e;display:flex;align-items:center;justify-content:space-between;padding:0 12px;font-size:12.5px;color:#e9ebf3;margin-left:18px}}.pre span{{color:#6b7083}}
.ab{{display:flex;background:#16171e;border-radius:10px;padding:3px}}.ab i{{font-style:normal;font-size:11px;font-weight:700;width:30px;height:28px;display:flex;align-items:center;justify-content:center;border-radius:8px;color:#6b7083}}.ab i.on{{background:#2a2c37;color:#fff}}
.seg{{margin-left:auto;display:flex;background:#16171e;border-radius:10px;padding:3px}}.seg i{{font-style:normal;font-size:10px;font-weight:700;letter-spacing:.14em;padding:0 14px;height:28px;display:flex;align-items:center;border-radius:8px;color:#6b7083}}.seg i.on{{background:#2a2c37;color:#fff}}
.body{{display:flex;gap:8px;padding:10px}}
.col,.mod{{background:#101116;border-radius:14px;padding:14px;position:relative}}
.ref{{width:170px;flex:none;display:flex;flex-direction:column}}.ref em,.lb,.out em{{white-space:nowrap;display:block;font-style:normal;font-size:8px;font-weight:700;letter-spacing:.26em;color:#5b6072}}
.ref h4{{margin:8px 0 3px;font-size:16px;font-weight:700;letter-spacing:-.01em}}.ref p{{margin:0 0 12px;font-size:11px;color:#8b90a3}}
.chips{{display:flex;flex-wrap:wrap;gap:5px;margin:8px 0 0}}.chips span{{font-size:10.5px;font-weight:600;padding:5px 9px;border-radius:999px;background:#191a22;color:#c9cee0}}
.go{{margin-top:auto;height:46px;border-radius:12px;display:flex;align-items:center;justify-content:center;font-size:13px;font-weight:800;letter-spacing:.2em;color:#06070a;background:linear-gradient(90deg,#19c8ff,#00d68f);box-shadow:0 10px 26px rgba(25,200,255,.35)}}
.chg{{margin-top:8px;height:34px;border-radius:10px;display:flex;align-items:center;justify-content:center;font-size:11px;font-weight:600;color:#c9cee0;background:#191a22}}
.mod{{flex:none;display:flex;flex-direction:column;align-items:center;border-top:3px solid var(--c)}}
.mh{{display:flex;align-items:center;gap:10px;align-self:stretch;margin-bottom:12px}}.ic{{width:36px;height:36px;border-radius:11px;display:flex;align-items:center;justify-content:center;flex:none}}
.mh b{{display:block;font-size:13px;font-weight:800;letter-spacing:.08em}}.mh em{{font-style:normal;font-size:10.5px;color:#6b7083;white-space:nowrap}}.pw{{margin-left:auto;width:9px;height:9px;border-radius:50%;background:var(--c);box-shadow:0 0 9px var(--c)}}
.ds{{background:#08090c;border-radius:10px;height:104px;overflow:hidden;box-shadow:inset 0 0 0 1px #1a1b23;margin-bottom:10px}}
.kb{{position:relative}}.kc{{position:absolute;border-radius:50%;background:linear-gradient(160deg,#2b2d39,#15161c);box-shadow:0 10px 18px rgba(0,0,0,.6),inset 0 1px 0 rgba(255,255,255,.12)}}.kv{{position:absolute;left:0;right:0;text-align:center;font-weight:700;letter-spacing:-.03em;line-height:1}}
.rd{{font-size:11.5px;font-weight:600;color:#e9ebf3;margin-top:12px;white-space:nowrap}}.cl{{align-self:stretch;height:5px;border-radius:3px;background:#1b1c24;margin-top:8px}}.cl i{{display:block;height:5px;border-radius:3px;background:var(--c)}}
.mod.off .mh b,.mod.off .rd{{color:#4a4d5c}}.mod.off .pw{{box-shadow:none}}
.out{{width:140px;flex:none;display:flex;flex-direction:column;align-items:center}}.mts{{display:flex;gap:6px;margin:12px 0 12px}}.mt{{display:flex;flex-direction:column;gap:2px}}.mt i{{width:12px;height:4px;border-radius:1.5px;background:#1b1c24}}
.out b{{font-size:13px;font-weight:700;margin-top:10px}}
.ft{{padding:4px 18px 14px;font-size:11.5px;color:#8b90a3;display:flex;gap:12px;align-items:center}}.ft b{{font-size:8px;letter-spacing:.26em;color:#ff2d74;font-weight:800}}
</style></head><body><div class="page">
<h2>Max Match &mdash; oyna maketi, 8-variant (qorong'i vokal kanal-strip)</h2>
<p class="lead">Siz aytgan plagin atrofida: bitta qorong'i oyna, qismlar signal tartibida yonma-yon, har birining o'z rangi va belgisi, kichik ekrani va bitta katta dastagi; chapda referens va MATCH, o'ngda umumiy miqdor va o'lchagich. O'sha plaginning oynasini ko'rmadim &mdash; faqat ochiq tavsiflarga tayandim; chizma o'zimizniki. Raqamlar sun'iy sinovdan; egri chiziqlar rasm uchun chizilgan.</p>
<div class="win">
<div class="top"><span class="lg">max<i>match</i></span><span class="pre">Default<span>&#9662;</span></span><span class="ab"><i class="on">A</i><i>B</i></span><span class="seg"><i>YOURS</i><i class="on">MATCHED</i></span></div>
<div class="body">
<div class="col ref"><em>REFERENCE</em><h4>My favourite song</h4><p>vocal isolated &middot; 60 s</p><svg width="120" height="34">{wav}</svg><em style="margin-top:14px">HEARD</em><div class="chips"><span>bright top</span><span>delay 375 ms</span><span>reverb 1.2 s</span><span>mono</span></div><div class="go">MATCH</div><div class="chg">Change reference</div></div>
{cols}
<div class="col out"><em>OUTPUT</em><div class="mts">{meter(.72)}{meter(.68)}</div>{knob(38, 1.0, "#ffffff", "100")}<div class="lb" style="margin-top:2px">MATCH %</div><b>+4.0 dB</b><div class="lb" style="margin-top:4px">&minus;14.7 LUFS KEPT</div></div>
</div>
<div class="ft"><b>NOT MATCHED</b>the reference is mono: no width to match &nbsp;&middot;&nbsp; around 16 kHz the reference differs by 8.7 dB, only 6 dB is applied</div>
</div></div></body></html>'''
open('maxmatch_v8.html', 'w').write(html)
