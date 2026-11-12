# Max Virtual Mix Rack (306, Lab 1.6 data): AirEQ's HiCut / LoCut as a parametric model, so every combination of
# frequency, Q and slope works (the Lab measured each control alone around the default: fc, Q 0.71, 6 dB/oct):
#   Butterworth of order N (matched sections, matched.py) = slope / 6 at fc (measured: -3 dB stays at fc for every slope, the stop band falls N x 20 dB/dec)
#   x a peaking biquad at k * fc for the Q (measured: Q only raises / lowers a bump near fc; the stop band is unchanged)
# fc per frequency setting is fitted (the Lab's labels mix Hz and kHz: "20.0" is 20 Hz, "30.0" is 30 kHz);
# the Q bump (k, gain, width) per Q setting. Null: the model on the default's voice render vs the setting's voice render.
# usage: python3 cutfit.py <module> <prefix HiCut|LoCut> <lp|hp> <out.json>
import sys, os, json, numpy as np
from scipy import signal
from scipy.optimize import least_squares
from lin import response, grid, rd, null, SR, db, rbj
import matched
lab = '/mnt/user-data/uploads/Plugin Lab'; M = f'{lab}/Virtual_Mix_Rack 3/Virtual_Mix_Rack/modules/{sys.argv[1]}'
pre, kind, outp = sys.argv[2], sys.argv[3], sys.argv[4]
f, H0 = grid(*response(lab, f'{M}/default/sweep.wav'), lo=20, hi=20000, n=240)
z = np.exp(-2j * np.pi * f / SR)
def H(sos): return np.prod([(s[0] + s[1] * z + s[2] * z * z) / (s[3] + s[4] * z + s[5] * z * z) for s in sos], axis=0)
def butter(fc, n): return matched.butter(kind, min(fc, SR * .49), n, SR)   # magnitude like the analog prototype (measured: exact to 0.0 dB)
def peak(fc, p):   # p = (k, gain dB, q)
    b, a = rbj('pk', min(fc * p[0], SR * .45), p[1], p[2]); return np.array([[*b / a[0], 1, *(np.array(a[1:]) / a[0])]])
def model(fc, n, pk): return np.vstack([butter(fc, n)] + ([peak(fc, pk)] if pk is not None and abs(pk[1]) > 1e-3 else []))
meas = {}
for s in sorted(os.listdir(M)):
    if s.startswith(pre + '_') and os.path.exists(f'{M}/{s}/sweep.wav'):
        meas[s] = db(grid(*response(lab, f'{M}/{s}/sweep.wav'), lo=20, hi=20000, n=240)[1] / H0)
band = (f > 25) & (f < 19000)
def fitfc(d, n, guess):
    r = least_squares(lambda p: np.clip(db(H(butter(np.exp(p[0]), n))), -60, 6)[band] - np.clip(d, -60, 6)[band], [np.log(guess)], bounds=([np.log(3)], [np.log(40000)]))
    return float(np.exp(r.x[0]))
on = meas[f'{pre}_On_-_On']; fc0 = fitfc(on, 1, 1000)
out = {'kind': kind, 'fc0': fc0, 'freq': {}, 'q': {}, 'slope': {}}
for s, d in meas.items():
    c, v = s[len(pre) + 1:].split('_-_')
    if c == 'Frequency':
        g = np.exp(np.interp(-3, np.sort(d), np.log(f)[np.argsort(d)])) if d.min() < -3 else 20000
        out['freq'][v] = fitfc(d, 1, float(np.clip(g, 4, 30000)))
    elif c == 'Q':
        q = float(v); base = db(H(butter(fc0, 1)))
        if abs(q - 0.71) < 0.01: out['q'][v] = {'q': q, 'pk': [1, 0, 1]}; continue
        best = None
        for k0 in (0.7, 1.0, 1.5, 2.0):
            r = least_squares(lambda p: db(H(model(fc0, 1, p))) [band] - d[band], [k0, 6 if q > .71 else -6, q], bounds=([.2, -30, .1], [5, 30, 20]))
            if best is None or r.cost < best.cost: best = r
        out['q'][v] = {'q': q, 'pk': list(map(float, best.x))}
    elif c == 'Slope':
        out['slope'][v] = int(v.split('dB')[0]) // 6
# null of every measured setting with the model at that setting
xv = rd(f'{M}/default/voice.wav')
def run(sos): return np.stack([signal.sosfilt(sos, xv[:, ch]) for ch in range(2)], 1)
res = {}
for s in meas:
    c, v = s[len(pre) + 1:].split('_-_'); fc, n, pk = fc0, 1, None
    if c == 'Frequency': fc = out['freq'][v]
    if c == 'Q': pk = out['q'][v]['pk']
    if c == 'Slope': n = out['slope'][v]
    if c == 'On' and v == 'Off': res[s] = null(xv, rd(f'{M}/{s}/voice.wav')); continue
    sos = model(fc, n, pk); res[s] = null(run(sos), rd(f'{M}/{s}/voice.wav'))
    print(f'{s:28s} fc {fc:8.1f}  n {n}  pk {pk}  mag err {np.max(np.abs(np.clip(db(H(sos)), -80, 20) - np.clip(meas[s], -80, 20))[band]):5.2f} dB  voice null {res[s]:6.1f} dB', flush=True)
out['null'] = res
json.dump(out, open(outp, 'w'), indent=1)
