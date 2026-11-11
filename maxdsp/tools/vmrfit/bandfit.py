# Max Virtual Mix Rack (299): one EQ band of a module whose base response (the default setting) is fitted already by
# parfit.py: H_setting / H_default is fitted as general IIR sections (Sanathanan-Koerner iterations, then a
# Levenberg-Marquardt polish on the complex error), y = band(base(x)). Voice null per setting.
# BF_FLOOR=<linear>: errors are relative down to this level, absolute below it (a high-pass's deep stop band is noise)
# usage: python3 bandfit.py <module> <parfit json (has 'default')> <order 2|4> <out.json> [setting filter]
import sys, os, json, numpy as np
from scipy import signal
from scipy.optimize import least_squares
from lin import response, grid, rd, null, SR, db
import importlib.util
lab = '/mnt/user-data/uploads/Plugin Lab'; M = f'{lab}/Virtual_Mix_Rack 2/Virtual_Mix_Rack/modules/{sys.argv[1]}'
base = json.load(open(sys.argv[2])); order = int(sys.argv[3]); outp = sys.argv[4]; filt = sys.argv[5] if len(sys.argv) > 5 else ''
bd = base['settings']['default']
def den(f0, q):
    w = 2 * np.pi * f0 / SR; r = np.exp(-w / (2 * q)); wd = w * np.sqrt(max(1 - 1 / (4 * q * q), 1e-9))
    return np.array([1, -2 * r * np.cos(wd), r * r])
def base_apply(x):
    c = bd['coefs']; y = c[0] * x
    for i, (f0, q) in enumerate(bd['poles']): y = y + signal.lfilter(c[1 + 3 * i:4 + 3 * i], den(f0, q), x)
    return y
xv = rd(f'{lab}/_signals/voice.wav'); bv = np.stack([base_apply(xv[:, c]) for c in range(2)], 1)
f, H0 = response(lab, f'{M}/default/sweep.wav'); fg, H0g = grid(f, H0, lo=2, hi=20000, n=300)
z1 = np.exp(-2j * np.pi * fg / SR); Z = np.stack([z1 ** k for k in range(order + 1)], 1)
def sk(Hr, w):
    a = np.r_[1, np.zeros(order)]
    for it in range(30):
        A = Z @ a; W = w / np.abs(A)
        # Hr * (1 + a1 z + ...) = b0 + b1 z + ...  ->  unknowns b (order+1), a1..a_order
        Mx = np.hstack([Z, -Hr[:, None] * Z[:, 1:]]) * W[:, None]; rhs = Hr * W
        sol, *_ = np.linalg.lstsq(np.vstack([Mx.real, Mx.imag]), np.r_[rhs.real, rhs.imag], rcond=None)
        b = sol[:order + 1]; a = np.r_[1, sol[order + 1:]]
    return b, a
def stabilise(a):
    r = np.roots(a); r = np.where(np.abs(r) > 0.9999, 0.9999 / np.conj(r), r); return np.real(np.poly(r))
out = {}
for s in sorted(os.listdir(M)):
    if filt not in s or not os.path.exists(f'{M}/{s}/sweep.wav'): continue
    f, H = response(lab, f'{M}/{s}/sweep.wav'); _, Hg = grid(f, H, lo=2, hi=20000, n=300); Hr = Hg / H0g
    FL = float(os.environ.get('BF_FLOOR', 1e-3)); W = 1 / np.maximum(np.abs(Hr), FL)
    b, a = sk(Hr, W); a = stabilise(a)
    def res(p):
        bb = p[:order + 1]; aa = np.r_[1, p[order + 1:]]; e = ((Z @ bb) / (Z @ aa) - Hr) * W; return np.r_[e.real, e.imag]
    r = least_squares(res, np.r_[b, a[1:]], method='lm'); b = r.x[:order + 1]; a = stabilise(np.r_[1, r.x[order + 1:]])
    m = (Z @ b) / (Z @ a)
    ours = np.stack([signal.lfilter(b, a, bv[:, c]) for c in range(2)], 1)
    nl = null(ours, rd(f'{M}/{s}/voice.wav')) if os.path.exists(f'{M}/{s}/voice.wav') else None
    out[s] = {'b': list(map(float, b)), 'a': list(map(float, a)), 'mag_err_db': float(np.max(np.abs(db(m) - db(Hr)))), 'voice_null_db': nl}
    print(f'{s:30s} max mag err {out[s]["mag_err_db"]:.2f} dB  voice null {nl if nl is None else round(nl, 1)} dB', flush=True)
json.dump({'order': order, 'base': sys.argv[2], 'settings': out}, open(outp, 'w'), indent=1)
