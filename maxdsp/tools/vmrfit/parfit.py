# Max Virtual Mix Rack (299): a linear module setting as  H(z) = g0 + sum_i (b0 + b1 z^-1 + b2 z^-2) / (1 - 2 r cos w z^-1 + r^2 z^-2)
# (parallel 2nd-order sections; poles from (f, Q), numerators solved by linear least squares for given poles).
# For responses a cascade of RBJ shelves cannot reach: AirEQ Earth's boost turns polarity below ~20 Hz (dry minus a large
# low-pass), so its phase goes to 180 degrees at DC. Fits the complex sweep response from FLO Hz (default 1) to 18 kHz.
# usage: python3 parfit.py <module> <sections> <out.json> [setting filter]
import sys, os, json, numpy as np
from scipy.optimize import least_squares
from scipy import signal
from lin import response, grid, rd, null, SR, db
lab = '/mnt/user-data/uploads/Plugin Lab'; M = f'{lab}/Virtual_Mix_Rack 3/Virtual_Mix_Rack/modules/{sys.argv[1]}'
K = int(sys.argv[2]); outp = sys.argv[3]; filt = sys.argv[4] if len(sys.argv) > 4 else ''; FLO = float(os.environ.get('FLO', 1))
xv = rd(f'{lab}/_signals/voice.wav')
def poles(p): return [(p[2 * i], p[2 * i + 1]) for i in range(K)]
def den(f0, q):
    w = 2 * np.pi * f0 / SR; r = np.exp(-w / (2 * q)); wd = w * np.sqrt(max(1 - 1 / (4 * q * q), 1e-9))
    return np.array([1, -2 * r * np.cos(wd), r * r])
def basis(fg, p):
    z1 = np.exp(-2j * np.pi * fg / SR); cols = [np.ones_like(z1)]
    for f0, q in poles(p):
        a = den(f0, q); D = a[0] + a[1] * z1 + a[2] * z1 ** 2
        cols += [1 / D, z1 / D, z1 ** 2 / D]
    return np.stack(cols, 1)
def solve(fg, Hg, p):
    B = basis(fg, p) / np.abs(Hg)[:, None]; y = Hg / np.abs(Hg)
    A = np.vstack([B.real, B.imag]); c, *_ = np.linalg.lstsq(A, np.r_[y.real, y.imag], rcond=None); return c
def apply(x, p, c):
    y = c[0] * x
    for i, (f0, q) in enumerate(poles(p)): y = y + signal.lfilter(c[1 + 3 * i:4 + 3 * i], den(f0, q), x)
    return y
out = {}
for s in sorted(os.listdir(M)):
    if filt not in s or not os.path.exists(f'{M}/{s}/sweep.wav'): continue
    f, H = response(lab, f'{M}/{s}/sweep.wav'); fg, Hg = grid(f, H, lo=FLO, hi=18000, n=260)
    def res(p):
        B = basis(fg, p); e = (B @ solve(fg, Hg, p) - Hg) / np.abs(Hg); return np.r_[e.real, e.imag]
    best = None; rng = np.random.default_rng(1)
    fpk = float(fg[np.argmax(np.abs(db(Hg) - np.median(db(Hg))))])    # where the response departs most: one pole starts there
    for t in range(int(os.environ.get('PF_RESTARTS', 12))):
        p0 = sum(([float(np.exp(rng.uniform(np.log(2), np.log(20000)))), float(np.exp(rng.uniform(np.log(0.3), np.log(3))))] for _ in range(K)), [])
        if t % 2 == 0: p0[0] = fpk
        try: r = least_squares(res, p0, bounds=([0.3, 0.2] * K, [20000, 10] * K))
        except Exception: continue
        if best is None or r.cost < best.cost: best = r
    p = best.x; c = solve(fg, Hg, p); m = basis(fg, p) @ c
    ours = np.stack([apply(xv[:, ch], p, c) for ch in range(2)], 1)
    nl = null(ours, rd(f'{M}/{s}/voice.wav')) if os.path.exists(f'{M}/{s}/voice.wav') else None
    out[s] = {'poles': [list(map(float, pq)) for pq in poles(p)], 'coefs': list(map(float, c)), 'mag_err_db': float(np.max(np.abs(db(m) - db(Hg)))), 'voice_null_db': nl}
    print(f'{s:30s} max mag err {out[s]["mag_err_db"]:.2f} dB  voice null {nl if nl is None else round(nl, 1)} dB  poles {np.round(p, 2)}', flush=True)
json.dump({'sections': K, 'settings': out}, open(outp, 'w'), indent=1)
