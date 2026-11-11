# FG-Bomber (VMR): a level-relative ("drum shaper") gain: gain_dB = G0 + kUp * max(0, slow - fast) - kDn * max(0, fast - slow),
# fast / slow = peak envelopes in dB (one-pole attack / release each); fitted to the attack / release signal's gain over
# time, checked by the voice null.
import sys, numpy as np
from scipy.optimize import least_squares
from scipy.signal import lfilter
from lin import *
lab = '/mnt/user-data/uploads/Plugin Lab'; M = lab + '/Virtual_Mix_Rack 2/Virtual_Mix_Rack/modules/FG-Bomber'
xa = rd(f'{lab}/_signals/attrel.wav')[:, 0]; xv = rd(f'{lab}/_signals/voice.wav')
DS = 48   # envelope rate 1 kHz
def env(x, atk, rel):
    a = np.abs(x).reshape(-1, DS).max(1); out = np.empty_like(a); e = 0.0
    ca, cr = np.exp(-1 / (atk * 1e-3 * 1000)), np.exp(-1 / (rel * 1e-3 * 1000))
    for i, v in enumerate(a):
        c = ca if v > e else cr; e = v + c * (e - v); out[i] = e
    return 20 * np.log10(out + 1e-9)
def gain_curve(x, p):
    G0, kU, kD, fa, fr, sa, sr = p
    n = len(x) // DS * DS; f = env(x[:n], fa, fr); s = env(x[:n], sa, sr); d = s - f
    g = G0 + kU * np.maximum(0, d) - kD * np.maximum(0, -d)
    return np.repeat(g, DS)
def apply(x, p):
    if x.ndim == 2: m = x.mean(1)
    else: m = x
    g = 10 ** (gain_curve(m, p) / 20); n = len(g)
    return (x[:n].T * g).T if x.ndim == 2 else x[:n] * g
for s in sys.argv[1:]:
    ya = rd(f'{M}/{s}/attrel.wav')[:len(xa), 0]
    w = 240; ref = np.array([20 * np.log10(np.sqrt(np.mean(ya[i:i + w] ** 2)) / np.sqrt(np.mean(xa[i:i + w] ** 2))) for i in range(0, len(xa) - w, w)])
    def res(p):
        o = apply(xa, p); og = np.array([20 * np.log10(np.sqrt(np.mean(o[i:i + w] ** 2) + 1e-20) / np.sqrt(np.mean(xa[i:i + w] ** 2))) for i in range(0, len(o) - w, w)])
        n = min(len(og), len(ref)); return og[:n] - ref[:n]
    best = None
    for p0 in ([2, 0.5, 0.5, 1, 50, 30, 500], [2, 0.3, 0.3, 0.5, 20, 100, 1000], [1, 1, 1, 2, 100, 10, 300]):
        r = least_squares(res, p0, bounds=([-6, 0, 0, 0.1, 1, 1, 10], [12, 5, 5, 50, 2000, 2000, 5000]))
        if best is None or r.cost < best.cost: best = r
    p = best.x; yv = rd(f'{M}/{s}/voice.wav')
    print(f'{s}: G0 {p[0]:.2f} dB, up {p[1]:.3f}, down {p[2]:.3f} dB/dB, fast {p[3]:.1f}/{p[4]:.0f} ms, slow {p[5]:.0f}/{p[6]:.0f} ms; attrel rms err {np.sqrt(np.mean(res(p) ** 2)):.2f} dB; voice null {null(apply(xv, p), yv):.1f} dB', flush=True)
