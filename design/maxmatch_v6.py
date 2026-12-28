# Max Match window mockup v6 (376): dark all over, a new layout (one wide night-glass display on top holding TONE and
# SPACE side by side; below it the big MATCH puck with three module pucks on each side), one accent colour per variant.
# Run: python3 maxmatch_v6.py -> maxmatch_v6.html
import math
def rgba(c, a): return f"rgba({int(c[1:3],16)},{int(c[3:5],16)},{int(c[5:7],16)},{a})"
def arc(c, r, a0, a1):
    p = lambda a: (c + r * math.sin(math.radians(a)), c - r * math.cos(math.radians(a)))
    (x0, y0), (x1, y1) = p(a0), p(a1)
    return f"M{x0:.1f},{y0:.1f} A{r},{r} 0 {1 if a1-a0>180 else 0} 1 {x1:.1f},{y1:.1f}"

def puck(r, frac, col, value, uid, on=True, big=False):
    R = r + (15 if big else 10); S = 2 * R + 60; c = S / 2; av = -135 + 270 * frac; w = 6 if big else 3.5
    s = f'<div class="kbox" style="width:{S}px;height:{S}px"><svg width="{S}" height="{S}" style="position:absolute;inset:0"><defs><filter id="{uid}" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="{7 if big else 4}"/></filter></defs>'
    if big:
        for i in range(61):
            a = math.radians(-135 + 270 * i / 60); r0, r1 = R + 12, R + (22 if i % 5 == 0 else 17)
            s += f'<line x1="{c+r0*math.sin(a):.1f}" y1="{c-r0*math.cos(a):.1f}" x2="{c+r1*math.sin(a):.1f}" y2="{c-r1*math.cos(a):.1f}" stroke="{col}" stroke-opacity="{.75 if i%5==0 else .35}" stroke-width="1.4" stroke-linecap="round"/>'
    s += f'<path d="{arc(c,R,-135,135)}" fill="none" stroke="rgba(160,175,235,.13)" stroke-width="{w}" stroke-linecap="round"/>'
    if on and frac > 0.002:
        s += f'<path d="{arc(c,R,-135,av)}" fill="none" stroke="{col}" stroke-width="{w*2}" stroke-linecap="round" filter="url(#{uid})" opacity=".9"/><path d="{arc(c,R,-135,av)}" fill="none" stroke="{col}" stroke-width="{w}" stroke-linecap="round"/>'
    a = math.radians(av); dx, dy = c + r * 0.72 * math.sin(a), c - r * 0.72 * math.cos(a); pc = "#fff" if on else "#5d6690"
    s += (f'</svg><div class="cap" style="left:{c-r}px;top:{c-r}px;width:{2*r}px;height:{2*r}px;box-shadow:0 {r*0.28:.0f}px {r*0.5:.0f}px rgba(0,0,0,.7),0 2px 4px #000,inset 0 1.5px 0 rgba(255,255,255,.16),inset 0 0 0 1px rgba(160,175,235,.08){",0 0 "+str(int(r*0.9))+"px "+rgba(col,.22) if on else ""}"></div>'
          f'<div class="dot" style="left:{dx-(4 if big else 2.5)}px;top:{dy-(4 if big else 2.5)}px;width:{8 if big else 5}px;height:{8 if big else 5}px;background:{pc};{"box-shadow:0 0 8px "+col if on else ""}"></div>'
          f'<div class="kv" style="top:{c-(36 if big else 11)}px;font-size:{64 if big else 22}px;{"" if on else "color:#5d6690"}">{value}</div>')
    if big: s += f'<div class="kn" style="top:{c-58}px">MATCH</div>'
    return s + '</div>'

W, H = 420, 150
def fx(hz): return (math.log(hz / 60) / math.log(16000 / 60)) * W
def fy(db): return H * 0.52 - db * (H / 2) / 21
hz = [60 * (16000 / 60) ** (i / 119) for i in range(120)]
def bump(f, c, w, g): return g * math.exp(-0.5 * (math.log2(f / c) / w) ** 2)
ref = [-6 * math.log2(max(f, 300) / 1000) * 0.9 + bump(f, 180, 0.8, 6) + bump(f, 3200, 0.7, 4) + bump(f, 9000, 0.9, 5) - (18 if f < 90 else 0) * (90 - f) / 30 for f in hz]
own = [-6 * math.log2(max(f, 300) / 1000) * 1.25 + bump(f, 250, 0.7, 9) + bump(f, 2500, 0.5, 1.5) + bump(f, 600, 0.4, 2.5) - (6 if f < 90 else 0) * (90 - f) / 30 for f in hz]
res = [r + (0.8 * math.sin(i * 0.6) + 0.4 * math.sin(i * 0.23)) for i, r in enumerate(ref)]
cl = lambda y: max(4, min(H - 2, y))
def path(v): return "M" + " L".join(f"{fx(f):.1f},{cl(fy(d)):.1f}" for f, d in zip(hz, v))
def tx(ms): return ms / 1500 * W
def ty(db): return 6 - db / 60 * (H - 10)
def lev(ms, rt=1.7, wob=0.0):
    v = max(-21 - 60 / rt * ms / 1000, -ms * 0.3 if ms < 40 else -99, -60)
    for k in range(3):
        d = ms - 375 * (k + 1)
        if -8 <= d <= 45: v = max(v, -12.2 - 8 * k - max(0, d) * 0.5)
    return min(0, v + wob * math.sin(ms * 0.05))

def graphs(col, u):
    t = ""
    for f, d in zip(hz, res):
        y = cl(fy(d)); t += f'<line x1="{fx(f):.1f}" y1="{H}" x2="{fx(f):.1f}" y2="{y:.1f}" stroke="{col}" stroke-width="1.7" opacity="{0.3+0.7*(1-y/H):.2f}"/><line x1="{fx(f):.1f}" y1="{y-3:.1f}" x2="{fx(f):.1f}" y2="{max(0,y-12):.1f}" stroke="#a0afeb" stroke-width="1.7" opacity=".14"/>'
    tl = "".join(f'<text x="{fx(f):.1f}" y="{H+15}" text-anchor="middle" fill="#7f88b4" font-size="9">{l}</text>' for f, l in [(100, "100"), (300, "300"), (1000, "1k"), (3000, "3k"), (10000, "10k")])
    tone = f'<svg width="{W}" height="{H+20}" style="overflow:visible"><defs><filter id="gl{u}" x="-10%" y="-60%" width="120%" height="220%"><feGaussianBlur stdDeviation="2.4" result="b"/><feMerge><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/></feMerge></filter></defs>{t}<path d="{path(own)}" fill="none" stroke="#7f88b4" stroke-width="1.2" stroke-dasharray="2 4" opacity=".85"/><path d="{path(res)}" fill="none" stroke="{col}" stroke-width="2" filter="url(#gl{u})"/><path d="{path(ref)}" fill="none" stroke="#f2f4ff" stroke-width="1.5"/>{tl}</svg>'
    s = ""
    for i in range(120):
        ms = i * 12.5; y = ty(lev(ms, 1.75, 0.6)); rep = any(-8 <= ms - 375 * (k + 1) <= 30 for k in range(3))
        s += f'<line x1="{tx(ms)+2:.1f}" y1="{H}" x2="{tx(ms)+2:.1f}" y2="{y:.1f}" stroke="{"#ffffff" if rep else col}" stroke-width="1.7" opacity="{.95 if rep else 0.3+0.7*(1-y/H):.2f}"/>'
    sr = "M" + " L".join(f"{tx(i*12.5)+2:.1f},{ty(lev(i*12.5)):.1f}" for i in range(120))
    sl = "".join(f'<text x="{tx(m)+2:.1f}" y="{H+15}" text-anchor="middle" fill="#7f88b4" font-size="9">{l}</text>' for m, l in [(0, "0"), (375, "375 ms"), (750, "0.75 s"), (1125, "1.1 s")])
    return tone, f'<svg width="{W}" height="{H+20}" style="overflow:visible">{s}<path d="{sr}" fill="none" stroke="#f2f4ff" stroke-width="1.5"/>{sl}</svg>'

def window(col, u):
    tone, space = graphs(col, u); g = lambda a: rgba(col, a)
    small = [(88, "TONE", 1.0, "100", "5.3 &rarr; 1.1 dB", 0.79, True), (208, "DYNAMICS", 1.0, "100", "5.4 &rarr; 4.1 dB", 0.81, True), (328, "S", 0.0, "0", "not needed", 0, False),
             (752, "DELAY", 1.0, "100", "375 ms &middot; &minus;12.1", 0.99, True), (872, "REVERB", 1.0, "100", "1.2 s &middot; &minus;12.6", 0.95, True), (992, "WIDTH", 0.0, "0", "reference is mono", 0, False)]
    ks = f'<div style="position:absolute;left:{540-159}px;top:{176-159}px">{puck(84, 1.0, col, "100", "b"+u, big=True)}</div>'
    for i, (x, n, fr, v, rd, close, on) in enumerate(small):
        ks += (f'<div style="position:absolute;left:{x-74}px;top:{186-74}px">{puck(34, fr, col, v, f"s{u}{i}", on)}</div><div class="nm2{"" if on else " off"}" style="left:{x-60}px;top:118px">{n}</div>'
               f'<div class="rd{"" if on else " off"}" style="left:{x-60}px;top:248px">{rd}</div><div class="ln" style="left:{x-30}px;top:270px"><i style="width:{close*100:.0f}%;background:{col};box-shadow:0 0 8px {col}"></i></div>')
    return f'''<div class="win">
<div class="bar"><span class="pwr"></span><span class="nv">&lsaquo;</span><span class="nv">&rsaquo;</span><span class="pre">Default<span>&#9662;</span></span><span class="ab on">A</span><span class="ab">B</span><span class="nv" style="margin-left:10px">&#8630;</span><span class="nv">&#8631;</span>
<span class="refb"><em>REFERENCE</em>My favourite song &middot; vocal isolated &middot; 60 s</span><span class="go" style="border-color:{col};background:{g(.28)};box-shadow:0 0 0 2px {g(.2)},0 0 22px {g(.55)}">MATCH</span></div>
<div class="disp" style="background:radial-gradient(700px 300px at 50% 122%,{g(.34)},transparent 70%),radial-gradient(1000px 520px at 50% 130%,#1b2350,#0b0f22 45%,#05060c)">
 <div class="ttl">M A X &nbsp; M A T C H</div><div class="sub">VOCAL MATCH</div><div class="dv"></div>
 <div class="half" style="left:44px"><div class="st"><b>T O N E</b><em>OFF THE REFERENCE</em></div><div class="sn"><b>1.1</b><em>dB</em><small>before: 5.3</small></div><div class="sg">{tone}</div></div>
 <div class="half" style="left:616px"><div class="st"><b>S P A C E</b><em>AFTER A PHRASE ENDS</em></div><div class="sn"><b>1.2</b><em>s</em><small>delay 375 ms</small></div><div class="sg">{space}</div></div>
 <div class="lg"><span><i style="background:#f2f4ff"></i>reference</span><span><i style="background:{col}"></i>matched</span><span><i style="background:#7f88b4"></i>yours</span></div>
</div>
<div class="deck" style="background:radial-gradient(520px 300px at 50% 46%,{g(.20)},transparent 70%),radial-gradient(1100px 500px at 50% -40%,#171b33,#0a0c16 60%,#06070c)">{ks}
 <div class="rk" style="left:28px;top:318px"><svg width="18" height="18" viewBox="-10 -10 20 20"><path d="M-4,-5.7 A7,7 0 1 0 4,-5.7" fill="none" stroke="{col}" stroke-width="1.8" stroke-linecap="round"/><line x1="0" y1="-9" x2="0" y2="-2" stroke="{col}" stroke-width="1.8" stroke-linecap="round"/></svg></div>
 <div class="pill" style="right:28px;top:320px"><span>YOURS</span><span class="on" style="border-color:{col};background:{g(.25)}">MATCHED</span></div>
 <div class="note"><b>NOT MATCHED</b>the reference is mono: no width to match &nbsp;&middot;&nbsp; around 16 kHz the reference differs by 8.7 dB, only 6 dB is applied</div>
</div></div>'''

html = f'''<!doctype html><html><head><meta charset="utf-8"><style>
*{{box-sizing:border-box}}body{{margin:0;background:#1b1c21;font-family:-apple-system,"SF Pro Display","Inter","Helvetica Neue",Arial,sans-serif;color:#f2f4ff}}
.page{{padding:28px 34px 40px;width:1148px}}h2{{margin:0 0 4px;font-size:17px}}.lead{{color:#a5a9b8;font-size:12px;margin:0 0 6px;line-height:1.5}}h3{{font-size:14px;font-weight:500;margin:24px 0 10px;color:#e6e8f2}}
.win{{width:1080px;border-radius:14px;overflow:hidden;box-shadow:0 30px 80px rgba(0,0,0,.7),0 0 0 1px #000}}
.bar{{height:40px;background:#16171b;border-bottom:1px solid #0a0a0c;display:flex;align-items:center;gap:8px;padding:0 14px;color:#8f95b2;font-size:13px}}
.pwr{{width:10px;height:10px;border-radius:50%;background:#ff2a3d;box-shadow:0 0 8px #ff2a3d;margin-right:6px}}.nv{{padding:0 3px}}
.pre{{width:200px;height:24px;border-radius:4px;background:#202127;display:flex;align-items:center;justify-content:space-between;padding:0 10px;color:#e6e8f2;font-size:12px}}.pre span{{color:#8f95b2;font-size:10px}}
.ab{{width:24px;height:22px;border-radius:3px;background:#202127;display:inline-flex;align-items:center;justify-content:center;font-size:11px;font-weight:700}}.ab.on{{background:#34353d;color:#fff}}
.refb{{margin-left:auto;font-size:11.5px;color:#c9cee6}}.refb em{{font-style:normal;font-size:7.5px;letter-spacing:.4em;color:#555d86;font-weight:600;margin-right:10px}}
.go{{margin-left:14px;width:96px;height:26px;border-radius:13px;border:1.2px solid;display:flex;align-items:center;justify-content:center;font-size:10px;font-weight:700;letter-spacing:.3em;color:#fff}}
.disp{{height:300px;position:relative}}.ttl{{position:absolute;left:0;right:0;top:16px;text-align:center;font-size:15px;font-weight:300;letter-spacing:.5em}}.sub{{position:absolute;left:0;right:0;top:40px;text-align:center;font-size:8px;font-weight:600;letter-spacing:.45em;color:#7f88b4}}
.dv{{position:absolute;left:540px;top:74px;bottom:44px;width:1px;background:linear-gradient(180deg,transparent,rgba(160,175,235,.22),transparent)}}
.half{{position:absolute;top:0;width:420px;height:300px}}.st{{position:absolute;left:0;top:62px}}.st b{{display:block;font-size:13px;font-weight:300;letter-spacing:.5em}}.st em{{display:block;font-style:normal;font-size:7.5px;font-weight:600;letter-spacing:.4em;color:#7f88b4;margin-top:6px}}
.sn{{position:absolute;right:0;top:54px;text-align:right}}.sn b{{font-size:34px;font-weight:200;line-height:1}}.sn em{{font-style:normal;font-size:8px;letter-spacing:.3em;color:#7f88b4;font-weight:600;margin-left:6px}}.sn small{{display:block;font-size:9.5px;color:#555d86;letter-spacing:.1em;margin-top:2px}}
.sg{{position:absolute;left:0;top:108px}}.lg{{position:absolute;left:0;right:0;bottom:8px;display:flex;justify-content:center;gap:18px;font-size:9px;color:#7f88b4;letter-spacing:.1em}}.lg i{{display:inline-block;width:12px;height:2px;vertical-align:middle;margin-right:6px}}
.deck{{height:384px;position:relative;border-top:1px solid rgba(160,175,235,.10)}}
.kbox{{position:relative}}.cap{{position:absolute;border-radius:50%;background:radial-gradient(circle at 38% 24%,#3a3f5c 0,#20233a 45%,#0f111e 100%)}}.dot{{position:absolute;border-radius:50%}}
.kv{{position:absolute;left:0;right:0;text-align:center;font-weight:200;color:#f2f4ff;line-height:1}}.kn{{position:absolute;left:0;right:0;text-align:center;font-size:8.5px;font-weight:700;letter-spacing:.4em;color:#7f88b4;padding-left:.4em}}
.nm2{{position:absolute;width:120px;text-align:center;font-size:8.5px;font-weight:700;letter-spacing:.3em;color:#c9cee6;padding-left:.3em}}.nm2.off,.rd.off{{color:#555d86}}
.rd{{position:absolute;width:120px;text-align:center;font-size:10.5px;color:#8f95b2;white-space:nowrap}}.ln{{position:absolute;width:60px;height:3px;border-radius:2px;background:rgba(160,175,235,.14)}}.ln i{{display:block;height:3px;border-radius:2px}}
.rk{{position:absolute;width:40px;height:40px;border-radius:50%;background:radial-gradient(circle at 38% 24%,#3a3f5c,#20233a 45%,#0f111e);box-shadow:0 8px 14px rgba(0,0,0,.7),inset 0 1.5px 0 rgba(255,255,255,.16);display:flex;align-items:center;justify-content:center}}
.pill{{position:absolute;display:flex;gap:6px}}.pill span{{height:28px;padding:0 13px;border-radius:14px;border:1.2px solid #2a3058;display:flex;align-items:center;font-size:9px;font-weight:700;letter-spacing:.18em;color:#7c84ad}}.pill span.on{{color:#fff}}
.note{{position:absolute;left:90px;right:230px;top:327px;text-align:center;font-size:10.5px;color:#8f95b2;white-space:nowrap}}.note b{{font-size:7.5px;letter-spacing:.4em;color:#555d86;font-weight:600;margin-right:12px}}
</style></head><body><div class="page">
<h2>Max Match &mdash; oyna maketi, 6-variant (qorong'i, yangi joylashuv)</h2>
<p class="lead">Butun oyna qorong'i. Tepada bitta keng tungi shisha ekran: chapda TONE, o'ngda SPACE. Pastda o'rtada katta MATCH dastagi, ikki yonida uchtadan modul dastagi (ostida o'lchov va referensga yaqinlik chizig'i). Bitta rang &mdash; uch variantda. Raqamlar sun'iy sinovdan; egri chiziqlar rasm uchun chizilgan.</p>
<h3>A &mdash; moviy</h3>{window("#12c8ff","a")}<h3>B &mdash; zumrad yashil</h3>{window("#10e08c","b")}<h3>C &mdash; qizil</h3>{window("#ff3347","c")}
</div></body></html>'''
open('maxmatch_v6.html', 'w').write(html)
