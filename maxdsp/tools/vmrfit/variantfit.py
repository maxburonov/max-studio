# Max Virtual Mix Rack (306, Lab 1.6 data): a switch's other position (a circuit / mode / tone) as the ratio to its default
# position, both measured with the section's amount up (the Lab 1.6 companions): H_word / H_default ~ up to three RBJ
# sections (peaks / shelves, the best set by least squares on the magnitude). In the module the sections' gains follow the
# section's amount (dB scaled by amount / the measured amount). Null: the ratio on the default position's voice render
# vs the word's voice render.
# usage: python3 variantfit.py <module> <out.json> <setting>:<reference setting>:<amount control>:<measured amount> ...
import sys, json, itertools, numpy as np
from scipy import signal
from scipy.optimize import least_squares
from lin import response, grid, rd, null, SR, db, rbj
lab = '/mnt/user-data/uploads/Plugin Lab'; M = f'{lab}/Virtual_Mix_Rack 3/Virtual_Mix_Rack/modules/{sys.argv[1]}'
f = None; out = {}
def resp(s):
    global f
    ff, H = grid(*response(lab, f'{M}/{s}/sweep.wav'), lo=20, hi=20000, n=240); f = ff; return H
for arg in sys.argv[3:]:
    s, ref, amtc, amt = arg.split(':'); d = db(resp(s) / resp(ref)); z = np.exp(-2j * np.pi * f / SR)
    def Hs(secs):
        h = np.ones_like(z)
        for k, p in secs: b, a = rbj(k, p[0], p[1], p[2]); h = h * (b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)
        return h
    best = None
    for kinds in [('pk',), ('ls',), ('hs',), ('pk', 'pk'), ('ls', 'pk'), ('pk', 'hs'), ('ls', 'hs'), ('ls', 'pk', 'hs'), ('pk', 'pk', 'pk'), ('ls', 'pk', 'pk'), ('pk', 'pk', 'hs')]:
        n = len(kinds); f0s = np.geomspace(60, 10000, n + 2)[1:-1]
        x0 = np.concatenate([[np.log(f0s[i]), 1.0, np.log(0.8)] for i in range(n)])
        lo = np.concatenate([[np.log(15), -30, np.log(0.1)]] * n); hi = np.concatenate([[np.log(22000), 30, np.log(12)]] * n)
        def res(p): return db(Hs([(kinds[i], (np.exp(p[3 * i]), p[3 * i + 1], np.exp(p[3 * i + 2]))) for i in range(n)])) - d
        try: r = least_squares(res, x0, bounds=(lo, hi), max_nfev=3000)
        except Exception: continue
        cost = r.cost * (1 + 0.04 * n)   # a small price per section
        if best is None or cost < best[0]: best = (cost, kinds, r.x)
    _, kinds, p = best; secs = [(kinds[i], (float(np.exp(p[3 * i])), float(p[3 * i + 1]), float(np.exp(p[3 * i + 2])))) for i in range(len(kinds))]
    err = float(np.max(np.abs(db(Hs(secs)) - d)))
    yv = rd(f'{M}/{ref}/voice.wav'); ours = yv.copy()
    for k, q in secs:
        b, a = rbj(k, *q); ours = np.stack([signal.lfilter(b, a, ours[:, c]) for c in range(2)], 1)
    nl = null(ours, rd(f'{M}/{s}/voice.wav')); flat = null(yv, rd(f'{M}/{s}/voice.wav'))
    out[s] = {'ref': ref, 'amount': amtc, 'measured_amount': float(amt), 'sections': [{'kind': k, 'f0': q[0], 'gain': q[1], 'q': q[2]} for k, q in secs], 'mag_err_db': err, 'voice_null_db': nl, 'null_without_db': flat}
    print(f'{s:32s} vs {ref:28s} {"+".join(kinds):10s} err {err:5.2f} dB  null {nl:6.1f} dB (without it {flat:6.1f})', flush=True)
json.dump(out, open(sys.argv[2], 'w'), indent=1)
