# Max Virtual Mix Rack (306, Lab 1.6 data): each band setting as ONE parametric RBJ biquad over the module's base
# (H_setting / H_default ~ rbj(kind, f0, gain, q)), so a band can be rebuilt at any frequency / Q / gain between the
# measured steps. The kind per section is given (pk / hs / ls). Voice null per setting (the base + this biquad).
# usage: python3 paramfit.py <module> <parfit json> <out.json> <section=kind> [<section=kind> ...]
#        e.g. paramfit.py FG-S fit/fg_s.json fit/fg_s_param.json HF=hs HMF=pk LMF=pk LF=ls
import sys, os, json, re, numpy as np
from scipy import signal
from scipy.optimize import least_squares
from lin import response, grid, rd, null, SR, db, rbj
lab = '/mnt/user-data/uploads/Plugin Lab'; M = f'{lab}/Virtual_Mix_Rack 3/Virtual_Mix_Rack/modules/{sys.argv[1]}'
base = json.load(open(sys.argv[2])); outp = sys.argv[3]
kinds = dict(a.split('=') for a in sys.argv[4:])
bd = base['settings']['default']
def den(f0, q):
    w = 2 * np.pi * f0 / SR; r = np.exp(-w / (2 * q)); wd = w * np.sqrt(max(1 - 1 / (4 * q * q), 1e-9))
    return np.array([1, -2 * r * np.cos(wd), r * r])
def base_apply(x):
    c = bd['coefs']; y = c[0] * x
    for i, (f0, q) in enumerate(bd['poles']): y = y + signal.lfilter(c[1 + 3 * i:4 + 3 * i], den(f0, q), x)
    return y
xv = rd(f'{lab}/_signals/voice.wav'); bv = np.stack([base_apply(xv[:, c]) for c in range(2)], 1)
f, H0 = response(lab, f'{M}/default/sweep.wav'); fg, H0g = grid(f, H0, lo=20, hi=20000, n=240)
z = np.exp(-2j * np.pi * fg / SR)
def Hb(kind, p):
    b, a = rbj(kind, p[0], p[1], p[2]); return (b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)
out = {}
for s in sorted(os.listdir(M)):
    sec = s.split('_')[0] if not s.startswith(('Bell_', 'High_', 'Low_')) else '_'.join(s.split('_')[:2])
    if sec not in kinds or not os.path.exists(f'{M}/{s}/sweep.wav'): continue
    kind = kinds[sec]
    _, Hg = grid(*response(lab, f'{M}/{s}/sweep.wav'), lo=20, hi=20000, n=240); Hr = Hg / H0g
    dr = db(Hr); ipk = int(np.argmax(np.abs(dr)))
    g0 = float(dr[ipk]) if kind == 'pk' else float(dr[-1] if kind == 'hs' else dr[0])
    if abs(g0) < 0.05: out[s] = {'kind': kind, 'f0': 1000.0, 'gain': 0.0, 'q': 0.7, 'mag_err_db': float(np.max(np.abs(dr))), 'voice_null_db': None, 'flat': True}; continue
    best = None
    for f0 in ([fg[ipk]] if kind == 'pk' else list(np.geomspace(40, 16000, 12))):
        for q in (0.5, 0.71, 1.0, 1.5):
            def res(p):
                e = (db(Hb(kind, [np.exp(p[0]), p[1], np.exp(p[2])])) - dr); return e
            r = least_squares(res, [np.log(f0), g0, np.log(q)], bounds=([np.log(10), -40, np.log(0.1)], [np.log(22000), 40, np.log(20)]))
            if best is None or r.cost < best.cost: best = r
    p = [float(np.exp(best.x[0])), float(best.x[1]), float(np.exp(best.x[2]))]
    m = Hb(kind, p); b, a = rbj(kind, *p)
    ours = np.stack([signal.lfilter(b, a, bv[:, c]) for c in range(2)], 1)
    nl = null(ours, rd(f'{M}/{s}/voice.wav')) if os.path.exists(f'{M}/{s}/voice.wav') else None
    out[s] = {'kind': kind, 'f0': p[0], 'gain': p[1], 'q': p[2], 'mag_err_db': float(np.max(np.abs(db(m) - dr))), 'voice_null_db': nl}
    print(f'{s:28s} {kind} f0 {p[0]:8.1f}  g {p[1]:+6.2f}  q {p[2]:5.2f}  err {out[s]["mag_err_db"]:.2f} dB  null {nl if nl is None else round(nl, 1)}', flush=True)
json.dump({'base': sys.argv[2], 'kinds': kinds, 'settings': out}, open(outp, 'w'), indent=1)
