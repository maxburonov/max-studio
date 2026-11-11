# Max Tape (298) first model, Python prototype: y = h * g(x)
#   g: a static, slightly asymmetric soft curve (fitted to the 1 kHz and 100 Hz level steps: gain, H2, H3);
#   h: the reference's own small-signal response, measured from its -30 dBFS sweep (magnitude and phase).
# Prints the fit and the null test on the voice (and how far the reference is from itself: default vs default_again).
import sys, numpy as np
from scipy.io import wavfile
from scipy.optimize import least_squares
from scipy import signal
lab, plug, setting = sys.argv[1], sys.argv[2], sys.argv[3]
def rd(p): sr, d = wavfile.read(p); return d.astype(np.float64), sr
def db(v): return 20 * np.log10(np.maximum(np.abs(v), 1e-20))
sr = 48000
# ---- the small-signal response h (deconvolved from the -30 dBFS sweep; gain of the curve at 0 taken out below)
x, _ = rd(f'{lab}/_signals/sweep_-30.wav'); y, _ = rd(f'{lab}/{plug}/{setting}/sweep_-30.wav')
N = 1 << int(np.ceil(np.log2(len(y) * 2))); f = np.fft.rfftfreq(N, 1 / sr)
X = np.fft.rfft(x[:, 0], N); Y = np.fft.rfft(y[:, 0], N)
H = Y * np.conj(X) / (np.abs(X) ** 2 + 1e-9 * np.max(np.abs(X)) ** 2)
H[(f < 12) | (f > 21500)] = 0
h = np.fft.irfft(H, N)[:16384]
# ---- the curve
def g(u, p):
    # a gentle polynomial (a2: even, a3: odd) under a soft-knee limit at +T / -T*(1+asym) with hardness n
    a2, a3, T, n, asym = p
    v = u + a2 * u * u + a3 * u ** 3
    Tp, Tn = T, T * (1 + asym)
    lim = np.where(v >= 0, Tp, Tn)
    return v / (1 + np.abs(v / lim) ** n) ** (1 / n) - a2 * 0
def tone_stats(out, hz, k):
    step = int(0.4 * sr); a0, b0 = k * step + int(0.1 * sr), (k + 1) * step - int(0.05 * sr)
    t = np.arange(a0, b0) / sr; seg = out[a0:b0]; r = []
    for hh in (1, 2, 3):
        M = np.c_[np.sin(2*np.pi*hz*hh*t), np.cos(2*np.pi*hz*hh*t)]; c, *_ = np.linalg.lstsq(M, seg, rcond=None); r.append(np.hypot(*c))
    return np.array(r)
ref = {}
for name, hz in (('levels', 1000.0), ('levels_100hz', 100.0)):
    xi, _ = rd(f'{lab}/_signals/{name}.wav'); yo, _ = rd(f'{lab}/{plug}/{setting}/{name}.wav')
    ref[name] = (xi[:, 0], yo[1881:1881 + len(xi), 0], hz)
def stats_of(out, xi, hz, ks):
    rows = []
    for k in ks:
        s = tone_stats(out, hz, k); lin = tone_stats(xi, hz, k)[0]
        rows.append([db(s[0] / lin), db(s[1] / s[0]), db(s[2] / s[0])])
    return np.array(rows)
KS = list(range(6, 17))
target = {n: stats_of(yo, xi, hz, KS) for n, (xi, yo, hz) in ref.items()}
lin_gain = {n: target[n][0, 0] for n in target}          # small-signal gain at that frequency (the response h has it)
def model_stats(p, n):
    xi, _, hz = ref[n]
    out = g(xi, p) * 10 ** (lin_gain[n] / 20)            # (h at a single frequency = its gain; the phase does not matter here)
    return stats_of(out, xi, hz, KS)
def resid(p):
    r = []
    for n in target:
        m = model_stats(p, n); t = target[n]
        r += list((m[:, 0] - t[:, 0]) * 3)                                  # gain (compression) in dB
        r += list(np.clip(m[:, 1], -90, 0) - np.clip(t[:, 1], -90, 0))      # H2
        r += list(np.clip(m[:, 2], -90, 0) - np.clip(t[:, 2], -90, 0))      # H3
    return np.array(r) * np.repeat([1, 0.15, 0.15], 1).mean()
best = None
for T0 in (0.8, 1.0, 1.3):
    for n0 in (2.0, 4.0, 8.0):
        fit = least_squares(resid, [0.01, 0.0, T0, n0, 0.0], bounds=([-0.5, -1, 0.3, 1.0, -0.5], [0.5, 1, 4.0, 30, 0.5]))
        if best is None or fit.cost < best.cost: best = fit
p = best.x
print('curve: a2 %.4f a3 %.4f T %.3f n %.2f asym %.4f' % tuple(p))
for n in target:
    m = model_stats(p, n); t = target[n]
    print(n, 'in dBFS: ' + ' '.join(f'{-48+3*k:>4d}' for k in KS[::2]))
    print('  ref  gain ' + ' '.join(f'{v:+5.2f}' for v in t[::2, 0]) + ' | H2 ' + ' '.join(f'{v:5.0f}' for v in t[::2, 1]) + ' | H3 ' + ' '.join(f'{v:5.0f}' for v in t[::2, 2]))
    print('  ours gain ' + ' '.join(f'{v:+5.2f}' for v in m[::2, 0]) + ' | H2 ' + ' '.join(f'{v:5.0f}' for v in m[::2, 1]) + ' | H3 ' + ' '.join(f'{v:5.0f}' for v in m[::2, 2]))
# ---- null test on the voice: ours = h * g(x)
xv, _ = rd(f'{lab}/_signals/voice.wav'); yv, _ = rd(f'{lab}/{plug}/{setting}/voice.wav')
ours = np.stack([signal.fftconvolve(g(xv[:, c], p), h)[:len(yv)] for c in range(2)], 1)
def null(a, b):
    n = min(len(a), len(b)); a, b = a[:n], b[:n]
    return db(np.sqrt(np.mean((a - b) ** 2)) / np.sqrt(np.mean(b ** 2)))
print(f'voice null (ours - reference): {null(ours, yv):.1f} dB under the reference')
print(f'reference effect itself (dry delayed - reference): {null(np.vstack([np.zeros((1881,2)), xv]), yv):.1f} dB')
try:
    ya, _ = rd(f'{lab}/{plug}/default_again/voice.wav'); print(f'reference against itself (default vs default_again): {null(ya, yv):.1f} dB')
except Exception: pass
np.save(f'/tmp/tape_{setting}.npy', {'p': p, 'h': h}, allow_pickle=True)
