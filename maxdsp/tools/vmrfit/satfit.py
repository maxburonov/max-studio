# generic: python3 satfit.py <module> <setting prefix> - linear part (hp1 + low shelf + gain) and a static polynomial, per setting
# Revival Thickness: linear part (hp1 5 Hz + low shelf + gain, from revival_lin) and a static polynomial curve
# g(u) = u + a2 u^2 + a3 u^3 (+ a5 u^5), fitted to the 1 kHz level steps (gain, H2, H3); placed before or after the
# filter - the voice null decides.
import os, numpy as np
from scipy.optimize import least_squares
from lin import *
lab = '/mnt/user-data/uploads/Plugin Lab'; import sys
M = lab + '/Virtual_Mix_Rack 2/Virtual_Mix_Rack/modules/' + sys.argv[1]
xl = rd(f'{lab}/_signals/levels.wav')[:, 0]; xv = rd(f'{lab}/_signals/voice.wav')
ST = int(0.4 * SR)
def harm(seg, t, hz=1000.0):
    r = []
    for k in (1, 2, 3):
        Mx = np.c_[np.sin(2 * np.pi * hz * k * t), np.cos(2 * np.pi * hz * k * t)]; c, *_ = np.linalg.lstsq(Mx, seg, rcond=None); r.append(np.hypot(*c))
    return np.array(r)
amps = []
for k in range(17):
    a, b = k * ST + 4800, (k + 1) * ST - 2400; amps.append(harm(xl[a:b], np.arange(a, b) / SR)[0])
amps = np.array(amps); PH = np.sin(2 * np.pi * np.arange(64) / 64)
def lin_fit(name):
    f, H = response(lab, f'{M}/{name}/sweep.wav'); fg, Hg = grid(f, H)
    def model(p): bq = [rbj('hp1', p[0], 0, .7), rbj('ls', p[1], p[2], p[3])]; return cascade(fg, bq, 10 ** (p[4] / 20)), bq, 10 ** (p[4] / 20)
    def res(p): m, _, _ = model(p); e = (m - Hg) / np.abs(Hg); return np.r_[e.real, e.imag]
    r = least_squares(res, [5, 180, 3, .5, 0], bounds=([.5, 20, -1, .2, -6], [100, 2000, 30, 3, 3])); return model(r.x)
def g(u, a): return u + a[0] * u * u + a[1] * u ** 3 + a[2] * u ** 5
for s in sorted(d for d in os.listdir(M) if d.startswith(sys.argv[2]) and d != sys.argv[2] + '0.00'):
    _, bq, G = lin_fit(s)
    y = rd(f'{M}/{s}/levels.wav')[:len(xl), 0]
    tg = []
    for k in range(17):
        a, b = k * ST + 4800, (k + 1) * ST - 2400; h = harm(y[a:b], np.arange(a, b) / SR); tg.append([db(h[0] / amps[k]), db(h[1] / h[0]), db(h[2] / h[0])])
    tg = np.array(tg)
    H1k = abs(cascade(np.array([1000.0]), bq, G))[0]
    def stats(a, pre):
        A = amps * (H1k if pre else 1.0)            # amplitude at the curve
        Y = np.fft.rfft(g(np.outer(A, PH), a), axis=1) * 2 / 64; c1, c2, c3 = abs(Y[:, 1]), abs(Y[:, 2]), abs(Y[:, 3])
        gain = db(c1 / A) + db(H1k)
        return np.c_[gain, db(c2 / c1), db(c3 / c1)]
    best = None
    for pre in (True, False):
        def res(a):
            m = stats(a, pre); return np.r_[(m[:, 0] - tg[:, 0]) * 3, 0.6 * (np.clip(m[:, 1], -90, 0) - np.clip(tg[:, 1], -90, 0)), 0.6 * (np.clip(m[:, 2], -90, 0) - np.clip(tg[:, 2], -90, 0))]
        r = least_squares(res, [0.0, 0.0, 0.0], bounds=([-2, -2, -2], [2, 2, 2]))
        lin = run(bq, xv, G)
        ours = g(lin, r.x) if pre else run(bq, g(xv, r.x), G)
        nl = null(ours, rd(f'{M}/{s}/voice.wav'))
        m = stats(r.x, pre)
        if best is None or nl < best[0]: best = (nl, pre, r.x, m)
    nl, pre, a, m = best
    print(f'{s:18s} curve {"after" if pre else "before"} filter a2 {a[0]:+.4f} a3 {a[1]:+.4f} a5 {a[2]:+.4f}  gain@0dBFS ref {tg[16,0]:+.2f} ours {m[16,0]:+.2f}  H2 ref {tg[16,1]:.0f} ours {m[16,1]:.0f}  H3 ref {tg[16,2]:.0f} ours {m[16,2]:.0f}  voice null {nl:.1f} dB', flush=True)
