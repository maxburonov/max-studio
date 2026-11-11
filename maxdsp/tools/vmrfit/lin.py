# Max Virtual Mix Rack (299): shared tools for the linear part of a module.
# response(): the complex response H(f) from the -12 dBFS sweep (deconvolved, band 25 Hz - 19 kHz, latency taken out).
# rbj(): RBJ cookbook biquads; cascade(): H of a list of biquads; null(): voice residual in dB under the reference.
import numpy as np
from scipy.io import wavfile
from scipy import signal
SR = 48000
def rd(p): return wavfile.read(p)[1].astype(np.float64)
def db(v): return 20 * np.log10(np.maximum(np.abs(v), 1e-20))
_sw = {}
def response(lab, path, lat=0):
    if lab not in _sw: _sw[lab] = rd(f'{lab}/_signals/sweep.wav')[:, 0]
    x = _sw[lab]; y = rd(path)[:, 0]
    N = 1 << int(np.ceil(np.log2(len(y) * 2))); f = np.fft.rfftfreq(N, 1 / SR)
    X = np.fft.rfft(x, N); Y = np.fft.rfft(y, N)
    H = Y * np.conj(X) / (np.abs(X) ** 2 + 1e-12 * np.max(np.abs(X)) ** 2)
    H *= np.exp(2j * np.pi * f * lat / SR)
    return f, H
def grid(f, H, lo=30, hi=18000, n=200):
    # smoothed complex response on a log grid (mean over 1/24 octave)
    fg = np.geomspace(lo, hi, n); out = []
    for q in fg:
        m = (f > q * 2 ** (-1 / 48)) & (f < q * 2 ** (1 / 48)); out.append(np.mean(H[m]))
    return fg, np.array(out)
def rbj(kind, f0, gdb, q, fs=SR):
    A = 10 ** (gdb / 40); w = 2 * np.pi * f0 / fs; cw, sw = np.cos(w), np.sin(w); al = sw / (2 * q)
    if kind == 'hs':
        b = [A * ((A + 1) + (A - 1) * cw + 2 * np.sqrt(A) * al), -2 * A * ((A - 1) + (A + 1) * cw), A * ((A + 1) + (A - 1) * cw - 2 * np.sqrt(A) * al)]
        a = [(A + 1) - (A - 1) * cw + 2 * np.sqrt(A) * al, 2 * ((A - 1) - (A + 1) * cw), (A + 1) - (A - 1) * cw - 2 * np.sqrt(A) * al]
    elif kind == 'ls':
        b = [A * ((A + 1) - (A - 1) * cw + 2 * np.sqrt(A) * al), 2 * A * ((A - 1) - (A + 1) * cw), A * ((A + 1) - (A - 1) * cw - 2 * np.sqrt(A) * al)]
        a = [(A + 1) + (A - 1) * cw + 2 * np.sqrt(A) * al, -2 * ((A - 1) + (A + 1) * cw), (A + 1) + (A - 1) * cw - 2 * np.sqrt(A) * al]
    elif kind == 'pk':
        b = [1 + al * A, -2 * cw, 1 - al * A]; a = [1 + al / A, -2 * cw, 1 - al / A]
    elif kind == 'hp':
        b = [(1 + cw) / 2, -(1 + cw), (1 + cw) / 2]; a = [1 + al, -2 * cw, 1 - al]
    elif kind == 'lp':
        b = [(1 - cw) / 2, 1 - cw, (1 - cw) / 2]; a = [1 + al, -2 * cw, 1 - al]
    elif kind == 'hp1':
        k = np.tan(w / 2); b = [1 / (1 + k), -1 / (1 + k), 0]; a = [1, (k - 1) / (k + 1), 0]
    b = np.array(b) / a[0]; a = np.array(a) / a[0]; return b, a
def cascade(fs_hz, bqs, gain=1.0):
    z = np.exp(-2j * np.pi * fs_hz / SR); H = np.full(len(fs_hz), gain, complex)
    for b, a in bqs: H *= (b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)
    return H
def run(bqs, x, gain=1.0):
    y = x * gain
    for b, a in bqs: y = signal.lfilter(b, a, y, axis=0)
    return y
def null(ours, ref, lat=0):
    n = min(len(ours), len(ref) - lat); r = ours[:n] - ref[lat:lat + n]
    return float(db(np.sqrt(np.mean(r ** 2)) / np.sqrt(np.mean(ref[lat:lat + n] ** 2))))
