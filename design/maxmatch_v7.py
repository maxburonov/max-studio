# Max Match window mockup v7 (376): three wholly different directions on one sheet, after "Butkul boshqa dizayn qil":
# A "Poster" (light, big type, flat red and black), B "Lanes" (a dark rack of horizontal strips, each module with its own
# small picture and colour), C "Aura" (a vivid colour field, white glass, a round voice print). Our own drawing.
# Run: python3 maxmatch_v7.py -> maxmatch_v7.html
import math, random
def bump(f, c, w, g): return g * math.exp(-0.5 * (math.log2(f / c) / w) ** 2)
N = 120
hz = [60 * (16000 / 60) ** (i / (N - 1)) for i in range(N)]
ref = [-6 * math.log2(max(f, 300) / 1000) * 0.9 + bump(f, 180, 0.8, 6) + bump(f, 3200, 0.7, 4) + bump(f, 9000, 0.9, 5) - (18 if f < 90 else 0) * (90 - f) / 30 for f in hz]
own = [-6 * math.log2(max(f, 300) / 1000) * 1.25 + bump(f, 250, 0.7, 9) + bump(f, 2500, 0.5, 1.5) + bump(f, 600, 0.4, 2.5) - (6 if f < 90 else 0) * (90 - f) / 30 for f in hz]
res = [r + (0.8 * math.sin(i * 0.6) + 0.4 * math.sin(i * 0.23)) for i, r in enumerate(ref)]
def curve(v, W, H, rng=21):
    return "M" + " L".join(f"{i/(N-1)*W:.1f},{max(2,min(H-2,H*0.52-d*(H/2)/rng)):.1f}" for i, d in enumerate(v))
def lev(ms, rt=1.7):
    v = max(-21 - 60 / rt * ms / 1000, -60)
    for k in range(3):
        d = ms - 375 * (k + 1)
        if -8 <= d <= 45: v = max(v, -12.2 - 8 * k - max(0, d) * 0.5)
    return v
MODS = [("Tone", "17 bands", "5.3 &rarr; 1.1 dB", 0.79, True), ("Dynamics", "compressor", "5.4 &rarr; 4.1 dB", 0.81, True), ("S", "de-esser", "not needed", 0, False),
        ("Delay", "375 ms", "&minus;12.1 dB", 0.99, True), ("Reverb", "1.2 s", "tail &minus;12.6 dB", 0.95, True), ("Width", "sides", "reference is mono", 0, False)]
NOTE = "the reference is mono: no width to match &nbsp;&middot;&nbsp; around 16 kHz the reference differs by 8.7 dB, only 6 dB is applied"

# ================= A: Poster =================
RED = "#ff2a1f"
rows = ""
for i, (n, sub, rd, close, on) in enumerate(MODS):
    rows += f'''<div class="a-row{"" if on else " off"}"><span class="a-ix">0{i+1}</span><b>{n}</b><em>{sub}</em>
<span class="a-bar"><i style="width:{close*100:.0f}%"></i></span><span class="a-rd">{rd}</span><span class="a-amt">{"100" if on else "0"}<small>%</small></span></div>'''
A = f'''<div class="win a">
<div class="a-top"><b>MAX MATCH</b><span>Reference &mdash; My favourite song, vocal isolated, 60 s</span><span class="a-seg"><i>Yours</i><i class="on">Matched</i></span><span class="a-go">Match &rarr;</span></div>
<div class="a-body"><div class="a-left"><div class="a-cap">Tone, off the reference</div><div class="a-big">1.1<small>dB</small></div><div class="a-was">was 5.3 dB</div>
<svg width="360" height="120" style="margin-top:14px;overflow:visible"><path d="{curve(own,360,120)}" fill="none" stroke="#111" stroke-width="1.2" stroke-dasharray="1 5" stroke-linecap="round"/><path d="{curve(ref,360,120)}" fill="none" stroke="#111" stroke-width="2.2"/><path d="{curve(res,360,120)}" fill="none" stroke="{RED}" stroke-width="3.2"/></svg>
<div class="a-lg"><span><i style="background:#111"></i>reference</span><span><i style="background:{RED}"></i>matched</span><span><i style="background:repeating-linear-gradient(90deg,#111 0 2px,transparent 2px 6px)"></i>yours</span></div>
<div class="a-m"><span>Match</span><span class="a-mt"><i></i><u></u></span><b>100<small>%</small></b></div></div>
<div class="a-right">{rows}</div></div>
<div class="a-ft"><b>Not matched</b>{NOTE}</div></div>'''

# ================= B: Lanes =================
random.seed(5)
def mini(kind, col):
    W, H = 300, 44
    if kind == 0: return f'<path d="{curve(own,W,H,24)}" fill="none" stroke="#5b6072" stroke-width="1" stroke-dasharray="2 3"/><path d="{curve(res,W,H,24)} L{W},{H} L0,{H} Z" fill="{col}" opacity=".16"/><path d="{curve(res,W,H,24)}" fill="none" stroke="{col}" stroke-width="1.8"/><path d="{curve(ref,W,H,24)}" fill="none" stroke="#fff" stroke-width="1"/>'
    if kind == 1: return "".join(f'<rect x="{i*5}" y="0" width="3" height="{max(1,(abs(math.sin(i*0.37))*0.7+0.3*random.random())*H*(0.2 if (i//11)%4==3 else 0.85)):.1f}" rx="1.5" fill="{col}" opacity="{0.45+0.55*random.random():.2f}"/>' for i in range(60))
    if kind == 2: return f'<line x1="0" y1="{H/2}" x2="{W}" y2="{H/2}" stroke="#3a3e4c" stroke-width="1.2" stroke-dasharray="3 5"/>'
    if kind == 3: return "".join(f'<rect x="{20+k*70}" y="{H-H*(0.9*0.62**k):.1f}" width="10" height="{H*(0.9*0.62**k):.1f}" rx="3" fill="{col}" opacity="{1-0.22*k:.2f}"/>' for k in range(4)) + f'<line x1="0" y1="{H-0.5}" x2="{W}" y2="{H-0.5}" stroke="#3a3e4c"/>'
    if kind == 4:
        p = " L".join(f"{i*3},{H-H*0.92*math.exp(-i/32)*(0.9+0.1*math.sin(i*1.3)):.1f}" for i in range(101))
        return f'<path d="M0,{H} L{p} L{W},{H} Z" fill="{col}" opacity=".22"/><path d="M{p}" fill="none" stroke="{col}" stroke-width="1.8"/>'
    return f'<line x1="{W/2}" y1="4" x2="{W/2}" y2="{H-4}" stroke="#5b6072" stroke-width="1.6"/><line x1="40" y1="{H/2}" x2="{W-40}" y2="{H/2}" stroke="#3a3e4c" stroke-dasharray="3 5"/>'
BC = ["#19c8ff", "#2f6bff", "#00d68f", "#ff2d74", "#ff4433", "#00d68f"]
lanes = ""
for i, (n, sub, rd, close, on) in enumerate(MODS):
    c = BC[i] if on else "#5b6072"
    lanes += f'''<div class="b-lane{"" if on else " off"}" style="--c:{c}"><span class="b-edge"></span><span class="b-pw"></span><div class="b-nm"><b>{n.upper()}</b><em>{sub}</em></div>
<svg width="300" height="44">{mini(i, c)}</svg><div class="b-rd">{rd}<span class="b-cl"><i style="width:{close*100:.0f}%"></i></span></div>
<div class="b-sl"><i style="width:{100 if on else 0}%"></i><u style="left:{100 if on else 0}%"></u></div><span class="b-v">{"100" if on else "0"}</span></div>'''
wav = "".join(f'<rect x="{i*4}" y="{(26-h)/2:.1f}" width="2" height="{h:.1f}" rx="1" fill="#8b90a3"/>' for i, h in [(i, max(2, 26*(abs(math.sin(i*0.21+2))*0.6+0.25)*(0.25 if (i//13)%4==3 else 1)*(0.6+0.5*random.random()))) for i in range(70)])
B = f'''<div class="win b">
<div class="b-top"><b>MAX MATCH</b><span class="b-ref"><em>REFERENCE</em>My favourite song<svg width="220" height="26" viewBox="0 0 280 26" preserveAspectRatio="none" style="margin:0 14px">{wav}</svg><em>VOCAL ISOLATED &middot; 60 S</em></span><span class="b-seg"><i>YOURS</i><i class="on">MATCHED</i></span><span class="b-go">MATCH</span></div>
<div class="b-body"><div class="b-master"><em>MATCH</em><div class="b-f"><i></i><u></u></div><b>100</b><em>PERCENT</em></div><div class="b-lanes">{lanes}</div></div>
<div class="b-ft"><b>NOT MATCHED</b>{NOTE}</div></div>'''

# ================= C: Aura =================
spokes, rp, op = "", [], []
M = 150
for i in range(M):
    a = 2 * math.pi * i / M - math.pi / 2; j = int(abs((i / M) * 2 - 1) * (N - 1)); j = N - 1 - j
    r0 = 86; r1 = r0 + 12 + max(0, (res[j] + 22)) * 2.5
    spokes += f'<line x1="{200+r0*math.cos(a):.1f}" y1="{200+r0*math.sin(a):.1f}" x2="{200+r1*math.cos(a):.1f}" y2="{200+r1*math.sin(a):.1f}" stroke="#fff" stroke-width="2.4" stroke-linecap="round" opacity="{0.45+0.55*(r1-r0)/95:.2f}"/>'
    rr = r0 + 12 + max(0, (ref[j] + 22)) * 2.5 + 7; rp.append(f"{200+rr*math.cos(a):.1f},{200+rr*math.sin(a):.1f}")
    ro = r0 + 12 + max(0, (own[j] + 22)) * 2.5 + 7; op.append(f"{200+ro*math.cos(a):.1f},{200+ro*math.sin(a):.1f}")
sl = ""
for n, sub, rd, close, on in MODS:
    sl += f'<div class="c-row{"" if on else " off"}"><b>{n}</b><span>{rd}</span><div class="c-sl"><i style="width:{100 if on else 0}%"></i><u style="left:{100 if on else 0}%"></u></div></div>'
C = f'''<div class="win c">
<div class="c-top"><b>Max Match</b><span class="c-seg"><i>Yours</i><i class="on">Matched</i></span></div>
<div class="c-body"><div class="c-card"><em>REFERENCE</em><h4>My favourite song</h4><p>vocal isolated &middot; 60 s &middot; 33 phrases</p><em style="margin-top:22px">WHAT IT HEARD</em>
<div class="c-chips"><span>bright top</span><span>even level</span><span>delay 375 ms</span><span>reverb 1.2 s</span><span>mono</span></div><div class="c-ch">Change reference</div></div>
<div class="c-mid"><svg width="400" height="400"><polygon points="{" ".join(op)}" fill="none" stroke="#fff" stroke-opacity=".55" stroke-width="1.2" stroke-dasharray="1 5" stroke-linecap="round"/>{spokes}<polygon points="{" ".join(rp)}" fill="none" stroke="#fff" stroke-width="1.6"/><circle cx="200" cy="200" r="74" fill="#fff"/></svg>
<div class="c-num"><em>MATCH</em><b>100</b><em>PERCENT</em></div><div class="c-go">Match</div></div>
<div class="c-card">{sl}</div></div>
<div class="c-ft"><b>NOT MATCHED</b>{NOTE}</div></div>'''

html = f'''<!doctype html><html><head><meta charset="utf-8"><style>
*{{box-sizing:border-box}}body{{margin:0;background:#1b1c21;font-family:-apple-system,"SF Pro Display","Inter","Helvetica Neue",Arial,sans-serif;color:#f2f4ff}}
.page{{padding:28px 34px 40px;width:1128px}}h2{{margin:0 0 4px;font-size:17px}}.lead{{color:#a5a9b8;font-size:12px;margin:0 0 6px;line-height:1.5}}h3{{font-size:14px;font-weight:500;margin:26px 0 10px;color:#e6e8f2}}h3 span{{color:#8a8f9c;font-size:12px;margin-left:8px}}
.win{{width:1060px;height:600px;border-radius:14px;overflow:hidden;position:relative;box-shadow:0 30px 80px rgba(0,0,0,.6)}}
.mono{{font-family:ui-monospace,"SF Mono",Menlo,monospace}}
/* A */
.a{{background:#f2f0ea;color:#111;padding:26px 34px}}
.a-top{{display:flex;align-items:center;gap:18px;font-size:12px;padding-bottom:16px;border-bottom:3px solid #111}}.a-top b{{font-size:15px;font-weight:900;letter-spacing:.02em}}.a-top span:nth-child(2){{flex:1;color:#555}}
.a-seg{{display:flex;border:2px solid #111;border-radius:999px;overflow:hidden;font-weight:700;font-size:11px}}.a-seg i{{font-style:normal;padding:7px 14px}}.a-seg i.on{{background:#111;color:#f2f0ea}}
.a-go{{background:{RED};color:#fff;font-weight:800;font-size:13px;padding:10px 22px;border-radius:999px}}
.a-body{{display:grid;grid-template-columns:400px 1fr;gap:34px;margin-top:20px}}
.a-cap{{font-size:12px;font-weight:700}}.a-big{{font-size:150px;font-weight:900;letter-spacing:-.06em;line-height:.9;margin-top:4px}}.a-big small{{font-size:30px;letter-spacing:0;margin-left:8px}}.a-was{{font-size:12px;color:#555;margin-top:6px}}
.a-lg{{display:flex;gap:16px;font-size:10.5px;color:#555;margin-top:8px}}.a-lg i{{display:inline-block;width:16px;height:3px;vertical-align:middle;margin-right:6px}}
.a-m{{display:flex;align-items:center;gap:14px;margin-top:26px;font-weight:800;font-size:13px}}.a-mt{{flex:1;height:12px;background:#111;border-radius:6px;position:relative}}.a-mt i{{position:absolute;inset:0;background:{RED};border-radius:6px}}.a-mt u{{position:absolute;right:-4px;top:-8px;width:28px;height:28px;border-radius:50%;background:#f2f0ea;border:4px solid #111}}
.a-m b{{font-size:34px;font-weight:900;letter-spacing:-.04em;margin-left:14px}}.a-m small,.a-amt small{{font-size:12px;margin-left:2px}}
.a-row{{display:grid;grid-template-columns:30px 124px 84px 1fr 130px 60px;align-items:center;height:66px;border-bottom:1px solid #111;font-size:12px}}.a-row:first-child{{border-top:0}}
.a-ix{{font-size:10px;color:#777}}.a-row b{{font-size:24px;font-weight:800;letter-spacing:-.03em}}.a-row em{{font-style:normal;color:#666;font-size:11px}}
.a-bar{{height:10px;border:2px solid #111;border-radius:5px;margin-right:20px;overflow:hidden}}.a-bar i{{display:block;height:100%;background:{RED}}}.a-rd{{font-size:11.5px}}.a-amt{{text-align:right;font-size:22px;font-weight:800;letter-spacing:-.03em}}
.a-row.off{{color:#a9a69c}}.a-row.off .a-bar{{border-color:#c9c6bb}}.a-row.off em,.a-row.off .a-ix{{color:#b9b6ab}}
.a-ft{{position:absolute;left:0;right:0;bottom:0;height:44px;background:{RED};color:#fff;display:flex;align-items:center;padding:0 34px;font-size:12px}}.a-ft b{{font-weight:900;margin-right:14px}}
/* B */
.b{{background:#0b0c0f}}
.b-top{{height:54px;display:flex;align-items:center;gap:16px;padding:0 20px;background:#131419;border-bottom:1px solid #000}}.b-top b{{font-size:12px;font-weight:800;letter-spacing:.3em}}
.b-ref{{flex:1;white-space:nowrap;display:flex;align-items:center;font-size:12px;color:#e6e8f2;margin-left:14px}}.b-ref em,.b-ft b,.b-master em{{font-style:normal;font-size:8px;letter-spacing:.3em;color:#6b7083;font-weight:700}}.b-ref em:first-child{{margin-right:12px}}
.b-seg{{display:flex;background:#06070a;border-radius:8px;padding:3px}}.b-seg i{{font-style:normal;font-size:9px;font-weight:700;letter-spacing:.2em;padding:7px 12px;border-radius:6px;color:#6b7083}}.b-seg i.on{{background:#262832;color:#fff}}
.b-go{{background:#fff;color:#0b0c0f;font-size:10.5px;font-weight:800;letter-spacing:.3em;padding:10px 24px;border-radius:8px}}
.b-body{{display:grid;grid-template-columns:118px 1fr;gap:10px;padding:12px 14px 0 14px}}
.b-master{{background:#131419;border-radius:10px;height:474px;display:flex;flex-direction:column;align-items:center;padding:16px 0}}.b-master b{{font-size:34px;font-weight:200;margin:12px 0 4px}}
.b-f{{flex:1;width:34px;border-radius:17px;background:#06070a;margin-top:14px;position:relative;box-shadow:inset 0 2px 6px #000}}.b-f i{{position:absolute;left:5px;right:5px;bottom:5px;top:5px;border-radius:12px;background:linear-gradient(180deg,#fff,#19c8ff 30%,#2f6bff);box-shadow:0 0 22px rgba(25,200,255,.6)}}
.b-f u{{position:absolute;left:-9px;right:-9px;top:-3px;height:18px;border-radius:5px;background:linear-gradient(180deg,#f5f6fa,#b9bdcc);box-shadow:0 4px 8px #000}}
.b-lanes{{display:flex;flex-direction:column;gap:6px}}
.b-lane{{height:74px;background:#131419;border-radius:10px;display:grid;grid-template-columns:5px 22px 118px 300px 150px 1fr 44px;align-items:center;gap:14px;padding-right:18px;overflow:hidden}}
.b-edge{{align-self:stretch;background:var(--c);box-shadow:0 0 16px var(--c)}}.b-pw{{width:9px;height:9px;border-radius:50%;background:var(--c);box-shadow:0 0 9px var(--c);justify-self:center}}
.b-nm b{{display:block;font-size:12px;font-weight:800;letter-spacing:.22em}}.b-nm em{{font-style:normal;font-size:10.5px;color:#6b7083}}
.b-rd{{font-family:ui-monospace,"SF Mono",Menlo,monospace;font-size:11px;color:#d5d8e4;white-space:nowrap}}.b-cl{{display:block;width:110px;height:3px;background:#262832;border-radius:2px;margin-top:8px}}.b-cl i{{display:block;height:3px;border-radius:2px;background:var(--c);box-shadow:0 0 8px var(--c)}}
.b-sl{{height:6px;border-radius:3px;background:#06070a;position:relative;margin-right:14px}}.b-sl i{{position:absolute;left:0;top:0;bottom:0;border-radius:3px;background:var(--c)}}.b-sl u{{position:absolute;top:-7px;width:20px;height:20px;margin-left:-10px;border-radius:50%;background:#f5f6fa;box-shadow:0 3px 7px #000,0 0 0 4px rgba(255,255,255,.08)}}
.b-v{{font-size:17px;font-weight:300;text-align:right}}.b-lane.off .b-nm b,.b-lane.off .b-rd,.b-lane.off .b-v{{color:#5b6072}}.b-lane.off .b-pw,.b-lane.off .b-edge{{box-shadow:none;background:#2a2c36}}
.b-ft{{position:absolute;left:14px;right:14px;bottom:12px;font-size:11px;color:#8b90a3;text-align:center}}.b-ft b{{margin-right:12px}}
/* C */
.c{{background:radial-gradient(520px 420px at 18% 12%,#00e5ff,transparent 70%),radial-gradient(560px 460px at 86% 92%,#00f29a,transparent 70%),radial-gradient(520px 420px at 80% 6%,#0a37ff,transparent 70%),radial-gradient(460px 380px at 8% 96%,#0057ff,transparent 70%),#0a7bff;color:#fff}}
.c-top{{display:flex;align-items:center;justify-content:space-between;padding:22px 30px 0}}.c-top b{{font-size:20px;font-weight:700;letter-spacing:-.02em}}
.c-seg{{display:flex;background:rgba(255,255,255,.18);border-radius:999px;padding:4px;backdrop-filter:blur(20px)}}.c-seg i{{font-style:normal;font-size:12px;font-weight:600;padding:7px 16px;border-radius:999px}}.c-seg i.on{{background:#fff;color:#0a4cff}}
.c-body{{display:grid;grid-template-columns:270px 1fr 300px;gap:18px;padding:14px 30px 0;align-items:center}}
.c-card{{background:rgba(255,255,255,.16);border:1px solid rgba(255,255,255,.35);border-radius:22px;padding:22px;backdrop-filter:blur(24px);box-shadow:0 20px 40px rgba(0,30,120,.25),inset 0 1px 0 rgba(255,255,255,.5);min-height:400px}}
.c-card em,.c-num em,.c-ft b{{display:block;font-style:normal;font-size:8.5px;font-weight:700;letter-spacing:.3em;opacity:.8}}.c-card h4{{margin:8px 0 4px;font-size:22px;font-weight:700;letter-spacing:-.02em}}.c-card p{{margin:0;font-size:12px;opacity:.85}}
.c-chips{{display:flex;flex-wrap:wrap;gap:7px;margin-top:10px}}.c-chips span{{font-size:11.5px;font-weight:600;padding:7px 12px;border-radius:999px;background:rgba(255,255,255,.22)}}
.c-ch{{margin-top:92px;text-align:center;font-size:12px;font-weight:600;padding:11px;border-radius:999px;border:1.5px solid rgba(255,255,255,.7)}}
.c-mid{{position:relative;height:440px;display:flex;justify-content:center}}.c-num{{position:absolute;left:0;right:0;top:158px;text-align:center;color:#0a4cff}}.c-num b{{display:block;font-size:54px;font-weight:800;letter-spacing:-.05em;line-height:1}}
.c-go{{position:absolute;bottom:0;left:50%;transform:translateX(-50%);background:#fff;color:#0a4cff;font-size:15px;font-weight:800;padding:14px 56px;border-radius:999px;box-shadow:0 14px 30px rgba(0,30,120,.35)}}
.c-row{{padding:11px 0}}.c-row b{{font-size:14px;font-weight:700}}.c-row span{{float:right;font-size:11.5px;opacity:.9}}.c-sl{{clear:both;height:6px;border-radius:3px;background:rgba(255,255,255,.28);position:relative;margin-top:11px}}.c-sl i{{position:absolute;left:0;top:0;bottom:0;background:#fff;border-radius:3px}}
.c-sl u{{position:absolute;top:-8px;width:22px;height:22px;margin-left:-11px;border-radius:50%;background:#fff;box-shadow:0 4px 10px rgba(0,30,120,.4)}}.c-row.off{{opacity:.5}}
.c-ft{{position:absolute;left:0;right:0;bottom:16px;text-align:center;font-size:11.5px}}.c-ft b{{display:inline;margin-right:12px}}
</style></head><body><div class="page">
<h2>Max Match &mdash; butkul boshqa dizayn: uch yo'nalish (7-variant)</h2>
<p class="lead">Avvalgi maketlarning hech biriga o'xshamaydigan uchta yo'nalish. Ichidagi narsa bir xil (referens, Match, Yours / Matched, olti qism, nima moslanmagani). Raqamlar sun'iy sinovdan; egri chiziqlar rasm uchun chizilgan.</p>
<h3>A &mdash; Plakat <span>yorug', katta harflar, tekis qizil va qora, dastak yo'q</span></h3>{A}
<h3>B &mdash; Yo'laklar <span>qorong'i, har qism alohida yo'lak: o'z rasmi, o'z rangi, gorizontal surgich; chapda katta MATCH surgichi</span></h3>{B}
<h3>C &mdash; Aura <span>to'yingan rangli fon, oq shisha, o'rtada dumaloq &laquo;ovoz izi&raquo;</span></h3>{C}
</div></body></html>'''
open('maxmatch_v7.html', 'w').write(html)
