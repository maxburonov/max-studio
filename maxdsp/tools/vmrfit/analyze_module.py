# Max Virtual Mix Rack (299): what one module does, per measured setting (Plugin Lab 1.5, each module alone in slot A).
# Per setting folder: latency (sweep or levels cross-correlation), 1 kHz gain at -48 / -24 / -12 / 0 dBFS, H2 / H3 at
# -12 and 0 dBFS, the sweep response (dB re 1 kHz) at 30 Hz .. 18 kHz, and the voice against the dry voice
# (residual dB under the reference render = how much the module does).
# Usage: python3 analyze_module.py <Plugin Lab> <module folder>
import sys, os, numpy as np
from scipy.io import wavfile
lab, mod = sys.argv[1], sys.argv[2]
sr = 48000
def rd(p): return wavfile.read(p)[1].astype(np.float64)
def db(v): return 20 * np.log10(np.maximum(np.abs(v), 1e-20))
sig = {n: rd(f'{lab}/_signals/{n}.wav') for n in ('levels', 'sweep', 'voice')}
def lat_of(x, y):
    n = 1 << int(np.ceil(np.log2(len(x) + len(y))))
    c = np.fft.irfft(np.fft.rfft(y, n) * np.conj(np.fft.rfft(x, n)), n)
    k = int(np.argmax(np.abs(c[:48000]))); return k, np.sign(c[k])
def harm(seg, t, hz):
    r = []
    for k in (1, 2, 3):
        M = np.c_[np.sin(2 * np.pi * hz * k * t), np.cos(2 * np.pi * hz * k * t)]; c, *_ = np.linalg.lstsq(M, seg, rcond=None); r.append(np.hypot(*c))
    return r
FR = (30, 60, 100, 250, 500, 1000, 2000, 4000, 8000, 12000, 16000, 18000)
print(f'{"setting":34s} lat pol | gain -48 -24 -12 0 | H2 H3 @-12 | H2 H3 @0 | sweep dB re 1k: ' + ' '.join(str(f) for f in FR) + ' | voice vs dry')
for s in sorted(os.listdir(mod)):
    d = f'{mod}/{s}'
    if not os.path.isdir(d): continue
    out = [f'{s[:34]:34s}']
    lat = None
    if os.path.exists(f'{d}/levels.wav'):
        x = sig['levels'][:, 0]; y = rd(f'{d}/levels.wav')[:, 0]
        lat, pol = lat_of(x, y); y = y[lat:lat + len(x)]
        st = int(0.4 * sr); g = []; hh = []
        for k in range(17):
            a, b = k * st + 4800, (k + 1) * st - 2400; t = np.arange(a, b) / sr
            hy = harm(y[a:b], t, 1000.0); hx = harm(x[a:b], t, 1000.0)[0]
            g.append(db(hy[0] / hx)); hh.append((db(hy[1] / hy[0]), db(hy[2] / hy[0])))
        out.append(f'{lat:4d} {"+" if pol > 0 else "-"} | ' + ' '.join(f'{g[k]:+.2f}' for k in (0, 8, 12, 16)) + f' | {hh[12][0]:4.0f} {hh[12][1]:4.0f} | {hh[16][0]:4.0f} {hh[16][1]:4.0f}')
    if os.path.exists(f'{d}/sweep.wav'):
        x = sig['sweep'][:, 0]; y = rd(f'{d}/sweep.wav')[:, 0]
        N = 1 << int(np.ceil(np.log2(len(y) * 2))); f = np.fft.rfftfreq(N, 1 / sr)
        X = np.fft.rfft(x, N); H = np.abs(np.fft.rfft(y, N)) / np.maximum(np.abs(X), 1e-9)
        at = lambda q: np.median(H[(f > q / 1.05) & (f < q * 1.05)])
        r1 = at(1000); out.append('| ' + ' '.join(f'{db(at(q) / r1):+.1f}' for q in FR))
    if os.path.exists(f'{d}/voice.wav'):
        x = sig['voice']; y = rd(f'{d}/voice.wav'); L = lat if lat is not None else lat_of(x[:, 0], y[:, 0])[0]
        n = min(len(x), len(y) - L); r = y[L:L + n] - x[:n]
        out.append(f'| {db(np.sqrt(np.mean(r ** 2)) / np.sqrt(np.mean(y[L:L + n] ** 2))):.1f} dB')
    print(' '.join(out), flush=True)
