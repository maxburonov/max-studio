# Max Tape (298): fit the model y = h * g(G_in * x) to every switch combination of the reference
# (TAPE x SPEED x MACHINE x BIAS = 24), each measured at three input settings (0, +5.40, +12.6 dB).
#   G_in: the input control, measured to be a plain pre-gain (low-level gain rises by exactly the input dB).
#   g:    a static soft curve, fitted jointly to the 1 kHz level steps at the three input settings
#         (gain = compression/expansion, H2, H3 at -48..0 dBFS in 3 dB steps).
#   h:    the small-signal response, deconvolved from the -12 dBFS sweep at input 0.
# Checked by a null test on the voice at input 0: residual in dB under the reference render, and the
# reference's own effect (dry, delayed, minus the reference) for scale.
# Usage: python3 combofit.py <Plugin Lab folder> <combinations folder> <out.json> [name filter]
import sys, os, json, numpy as np
from scipy.io import wavfile
from scipy.optimize import least_squares
from scipy import signal
from multiprocessing import Pool
lab, comb, outp = sys.argv[1], sys.argv[2], sys.argv[3]
filt = sys.argv[4] if len(sys.argv) > 4 else ''
sr = 48000
INPUTS = (('', 0.0), ('_+5.40', 5.40), ('_+12.6', 12.6))
def rd(p): return wavfile.read(p)[1].astype(np.float64)
def db(v): return 20 * np.log10(np.maximum(np.abs(v), 1e-20))

def g(u, p):
    # odd/even polynomial shaping (a2 even, a3 and a5 odd) under a soft-knee limit +T / -T(1+asym), hardness n
    a2, a3, a5, T, n, asym = p
    v = u + a2 * u * u + a3 * u ** 3 + a5 * u ** 5
    lim = np.where(v >= 0, T, T * (1 + asym))
    return v / (1 + np.abs(v / lim) ** n) ** (1 / n)

def harmonics(seg, t, hz):
    r = []
    for k in (1, 2, 3):
        M = np.c_[np.sin(2 * np.pi * hz * k * t), np.cos(2 * np.pi * hz * k * t)]
        c, *_ = np.linalg.lstsq(M, seg, rcond=None); r.append(np.hypot(*c))
    return np.array(r)

STEP = int(0.4 * sr)
KS = list(range(0, 17))
def stats(out, xi):
    rows = []
    for k in KS:
        a, b = k * STEP + int(0.1 * sr), (k + 1) * STEP - int(0.05 * sr); t = np.arange(a, b) / sr
        s = harmonics(out[a:b], t, 1000.0); lin = harmonics(xi[a:b], t, 1000.0)[0]
        rows.append([db(s[0] / lin), db(s[1] / s[0]), db(s[2] / s[0])])
    return np.array(rows)

def fit_one(base):
    xs = rd(f'{lab}/_signals/sweep.wav')[:, 0]
    ys = rd(f'{comb}/{base}/sweep.wav')[:, 0]
    N = 1 << int(np.ceil(np.log2(len(ys) * 2))); f = np.fft.rfftfreq(N, 1 / sr)
    X = np.fft.rfft(xs, N); Y = np.fft.rfft(ys, N)
    H = Y * np.conj(X) / (np.abs(X) ** 2 + 1e-9 * np.max(np.abs(X)) ** 2)
    H[(f < 12) | (f > 21500)] = 0
    h = np.fft.irfft(H, N)[:16384]
    lat = int(np.argmax(np.abs(h)))
    # response at a few frequencies (small signal, dB re 1 kHz)
    fr = np.fft.rfftfreq(65536, 1 / sr); Hm = np.abs(np.fft.rfft(h, 65536))
    at = lambda hz: db(Hm[np.argmin(np.abs(fr - hz))])
    resp = {hz: float(at(hz) - at(1000)) for hz in (31.5, 50, 100, 3000, 8000, 12000, 16000, 20000)}
    xi = rd(f'{lab}/_signals/levels.wav')[:, 0]
    tg = {}
    for suf, gdb in INPUTS:
        p = f'{comb}/{base}{suf}/levels.wav'
        if not os.path.exists(p): continue
        yo = rd(p)[lat:lat + len(xi), 0]
        tg[gdb] = stats(yo, xi)
    g1k = tg[0.0][0, 0]                                   # small-signal gain at 1 kHz at input 0
    # amplitude of each level step (measured from the input file)
    amps = []
    for k in KS:
        a, b = k * STEP + int(0.1 * sr), (k + 1) * STEP - int(0.05 * sr); t = np.arange(a, b) / sr
        amps.append(harmonics(xi[a:b], t, 1000.0)[0])
    amps = np.array(amps)
    ph = np.sin(2 * np.pi * np.arange(48) / 48)          # one exact period of 1 kHz at 48 kHz
    def model(p, gdb):
        # the curve is static: one period per level gives its harmonics exactly
        G = 10 ** (gdb / 20)
        Y = np.fft.rfft(g(np.outer(amps * G, ph), p), axis=1) * 2 / 48
        a1, a2, a3 = np.abs(Y[:, 1]), np.abs(Y[:, 2]), np.abs(Y[:, 3])
        return np.c_[db(a1 / amps) + g1k, db(a2 / a1), db(a3 / a1)]
    def resid(p):
        r = []
        for gdb, t in tg.items():
            m = model(p, gdb); ok = t[:, 0] > -200
            r += list((m[:, 0] - t[:, 0]) * 3)
            r += list(0.15 * (np.clip(m[:, 1], -80, 0) - np.clip(t[:, 1], -80, 0)))
            r += list(0.15 * (np.clip(m[:, 2], -80, 0) - np.clip(t[:, 2], -80, 0)))
        return np.array(r)
    best = None
    for T0 in (0.8, 1.2, 2.0):
        for n0 in (2.0, 6.0):
            try:
                ft = least_squares(resid, [0.0, 0.0, 0.0, T0, n0, 0.0],
                                   bounds=([-0.5, -1, -1, 0.3, 1.0, -0.5], [0.5, 1, 1, 6.0, 30, 0.5]), max_nfev=400)
            except Exception: continue
            if best is None or ft.cost < best.cost: best = ft
    p = best.x
    err = {}
    for gdb, t in tg.items():
        m = model(p, gdb); hot = t[:, 0] > -200
        err[str(gdb)] = {'gain_rms_db': float(np.sqrt(np.mean((m[:, 0] - t[:, 0]) ** 2))),
                         'h2_rms_db': float(np.sqrt(np.mean((np.clip(m[:, 1], -80, 0) - np.clip(t[:, 1], -80, 0)) ** 2))),
                         'h3_rms_db': float(np.sqrt(np.mean((np.clip(m[:, 2], -80, 0) - np.clip(t[:, 2], -80, 0)) ** 2))),
                         'ref_gain_0dBFS': float(t[-1, 0]), 'ref_h2_0dBFS': float(t[-1, 1]), 'ref_h3_0dBFS': float(t[-1, 2]),
                         'our_gain_0dBFS': float(m[-1, 0]), 'our_h2_0dBFS': float(m[-1, 1]), 'our_h3_0dBFS': float(m[-1, 2])}
    # voice null at input 0
    xv = rd(f'{lab}/_signals/voice.wav'); yv = rd(f'{comb}/{base}/voice.wav')
    ours = np.stack([signal.fftconvolve(g(xv[:, c], p), h)[:len(yv)] for c in range(2)], 1)
    def null(a, b):
        n = min(len(a), len(b)); a, b = a[:n], b[:n]
        return float(db(np.sqrt(np.mean((a - b) ** 2)) / np.sqrt(np.mean(b ** 2))))
    dry = np.vstack([np.zeros((lat, 2)), xv]) * 10 ** (g1k / 20)
    res = {'combo': base, 'latency': lat, 'gain_1k_db': float(g1k), 'response_db_re_1k': resp,
           'curve': dict(zip(['a2', 'a3', 'a5', 'T', 'n', 'asym'], map(float, p))), 'level_fit': err,
           'voice_null_db': null(ours, yv), 'reference_effect_db': null(dry, yv)}
    np.save(f'/tmp/tapeh_{base}.npy', h)
    print(f"{base:26s} lat {lat} g {g1k:+.2f}  null {res['voice_null_db']:6.1f}  effect {res['reference_effect_db']:6.1f}  "
          + ' '.join(f"[{k}: g{v['gain_rms_db']:.2f} h2 {v['h2_rms_db']:.1f} h3 {v['h3_rms_db']:.1f}]" for k, v in err.items()), flush=True)
    return res

if __name__ == '__main__':
    bases = sorted(d for d in os.listdir(comb) if '_+' not in d and filt in d)
    with Pool(2) as pool: out = pool.map(fit_one, bases)
    json.dump(out, open(outp, 'w'), indent=1)
