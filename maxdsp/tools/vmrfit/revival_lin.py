import sys, os, numpy as np
from scipy.optimize import least_squares
from lin import *
lab = '/mnt/user-data/uploads/Plugin Lab'; M = lab + '/Virtual_Mix_Rack 3/Virtual_Mix_Rack/modules/Revival'
def fitset(name, kinds, p0, lo, hi):
    f, H = response(lab, f'{M}/{name}/sweep.wav'); fg, Hg = grid(f, H)
    def model(p):
        bq = []; i = 0
        for k in kinds:
            if k == 'hp1': bq.append(rbj('hp1', p[i], 0, 0.7)); i += 1
            else: bq.append(rbj(k, p[i], p[i + 1], p[i + 2])); i += 3
        return cascade(fg, bq, 10 ** (p[i] / 20)), bq, 10 ** (p[i] / 20)
    def res(p):
        m, _, _ = model(p); e = (m - Hg) / np.maximum(np.abs(Hg), 1e-3); return np.r_[e.real, e.imag]
    r = least_squares(res, p0, bounds=(lo, hi))
    m, bq, g = model(r.x)
    xv = rd(f'{lab}/_signals/voice.wav'); yv = rd(f'{M}/{name}/voice.wav')
    nl = null(run(bq, xv, g), yv)
    err = np.max(np.abs(db(m) - db(Hg))); perr = np.max(np.abs(np.angle(m / Hg))) * 180 / np.pi
    print(f'{name:20s} p={np.round(r.x, 3)}  max mag err {err:.2f} dB, phase {perr:.1f} deg, voice null {nl:.1f} dB')
    return r.x
fitset('default', ['hp1'], [5, 0], [0.5, -3], [100, 3])
for s in sorted(d for d in os.listdir(M) if d.startswith('Shimmer')):
    fitset(s, ['hp1', 'hs'], [5, 8000, 6, 0.7, 0], [0.5, 1000, -1, 0.2, -6], [100, 22000, 30, 3, 3])
for s in sorted(d for d in os.listdir(M) if d.startswith('Thickness')):
    fitset(s, ['hp1', 'ls'], [5, 150, 4, 0.7, 0], [0.5, 20, -1, 0.2, -6], [100, 2000, 30, 3, 3])
