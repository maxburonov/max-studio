# Max Virtual Mix Rack (299): fit each setting of a linear module (an EQ) with a few RBJ biquads + gain, by the complex
# response of its -12 dBFS sweep (30 Hz - 18 kHz, 1/24 octave), then the voice null. Writes <out>.json.
# LINFIT_LO=<Hz> fits from that frequency up (default 30; the sweep reaches lower, a bass shelf may keep rising below 30 Hz)
# usage: python3 linfit.py <module> "<kinds, e.g. ls,pk,hs>" <out.json> [setting filter]
import sys, os, json, numpy as np
from scipy.optimize import least_squares
from lin import *
lab = '/mnt/user-data/uploads/Plugin Lab'; M = f'{lab}/Virtual_Mix_Rack 3/Virtual_Mix_Rack/modules/{sys.argv[1]}'
kinds = sys.argv[2].split(','); outp = sys.argv[3]; filt = sys.argv[4] if len(sys.argv) > 4 else ''
xv = rd(f'{lab}/_signals/voice.wav')
P0 = {'ls': [100, 0, 0.7], 'pk': [1000, 0, 0.7], 'hs': [5000, 0, 0.7], 'hp': [20, 0, 0.7], 'lp': [20000, 0, 0.7]}
LO = {'ls': [5, -40, .1], 'pk': [5, -40, .1], 'hs': [500, -30, .1], 'hp': [1, -.01, .3], 'lp': [500, -.01, .3]}
HI = {'ls': [3000, 40, 5], 'pk': [22000, 40, 10], 'hs': [22000, 30, 5], 'hp': [2000, .01, 3], 'lp': [23500, .01, 3]}
def model(p, fg):
    bq = []
    for i, k in enumerate(kinds): bq.append(rbj(k, p[3 * i], p[3 * i + 1], p[3 * i + 2]))
    g = 10 ** (p[-1] / 20); return cascade(fg, bq, g), bq, g
out = {}
for s in sorted(os.listdir(M)):
    if filt not in s or not os.path.exists(f'{M}/{s}/sweep.wav'): continue
    f, H = response(lab, f'{M}/{s}/sweep.wav'); fg, Hg = grid(f, H, lo=float(os.environ.get('LINFIT_LO', 30)))
    def res(p): m, _, _ = model(p, fg); e = (m - Hg) / np.abs(Hg); return np.r_[e.real, e.imag]
    best = None
    rng = np.random.default_rng(1)
    for f0s in [[1.0] * len(kinds), [0.5] * len(kinds), [2.0] * len(kinds)] + [list(np.exp(rng.uniform(-2.5, 1.5, len(kinds)))) for _ in range(9)]:
        p0 = sum(([P0[k][0] * m, P0[k][1], P0[k][2]] for k, m in zip(kinds, f0s)), []) + [0]
        lo = sum((LO[k] for k in kinds), []) + [-30]; hi = sum((HI[k] for k in kinds), []) + [30]
        try: r = least_squares(res, p0, bounds=(lo, hi))
        except Exception: continue
        if best is None or r.cost < best.cost: best = r
    m, bq, g = model(best.x, fg)
    nl = null(run(bq, xv, g), rd(f'{M}/{s}/voice.wav')) if os.path.exists(f'{M}/{s}/voice.wav') else None
    out[s] = {'p': list(map(float, best.x)), 'mag_err_db': float(np.max(np.abs(db(m) - db(Hg)))), 'voice_null_db': nl}
    print(f'{s:30s} max mag err {out[s]["mag_err_db"]:.2f} dB  voice null {nl if nl is None else round(nl, 1)} dB  p {np.round(best.x, 2)}', flush=True)
json.dump({'kinds': kinds, 'settings': out}, open(outp, 'w'), indent=1)
