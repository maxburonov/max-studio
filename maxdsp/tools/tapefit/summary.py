# One line per measured setting of the reference tape plug-in (298): latency, gain and harmonics at 1 kHz level steps,
# frequency response from the -30 dBFS sweep (or -12 when only that one was rendered), drift of the 1 kHz tone.
import sys, os, numpy as np
from scipy.io import wavfile
lab = sys.argv[1]; plug = sys.argv[2]
def rd(p):
    sr, d = wavfile.read(p); d = d.astype(np.float64); return (d if d.ndim > 1 else d[:, None]), sr
def db(x): return 20 * np.log10(np.maximum(np.abs(x), 1e-20))
xs = {n: rd(f'{lab}/_signals/{n}.wav')[0] for n in ('levels', 'sweep', 'sweep_-30', 'voice')}
sr = 48000; LAT = 1881
cent = [31.5, 50, 80, 125, 1000, 4000, 8000, 12000, 16000, 20000]
def lvl(y, x, k, hz=1000.0):
    step = int(0.4 * sr); a, b = k * step + int(0.1 * sr), (k + 1) * step - int(0.05 * sr)
    t = np.arange(a, b) / sr; yo = y[LAT + a: LAT + b, 0]; lin = np.sqrt(2 * np.mean(x[a:b, 0] ** 2))
    amps = []
    for h in (1, 2, 3):
        M = np.c_[np.sin(2*np.pi*hz*h*t), np.cos(2*np.pi*hz*h*t)]; cf, *_ = np.linalg.lstsq(M, yo, rcond=None); amps.append(np.hypot(*cf))
    return db(amps[0] / lin), db(amps[1] / amps[0]), db(amps[2] / amps[0])
print(f'{"setting":34s} {"g-18":>6s} {"g-6":>6s} {"g0":>6s} {"H3@0":>6s} {"H2@0":>6s} | sweep ' + ' '.join(f'{c:>6g}' for c in cent))
for s in sorted(os.listdir(f'{lab}/{plug}')):
    p = f'{lab}/{plug}/{s}'
    if not os.path.isdir(p) or not os.path.exists(f'{p}/levels.wav') or s.startswith('default_') and s[8:9].isdigit(): continue
    y, _ = rd(f'{p}/levels.wav')
    g18, *_ = lvl(y, xs['levels'], 10); g6, *_ = lvl(y, xs['levels'], 14); g0, h2, h3 = lvl(y, xs['levels'], 16)
    sw = 'sweep_-30' if os.path.exists(f'{p}/sweep_-30.wav') else 'sweep'
    if not os.path.exists(f'{p}/{sw}.wav'): print(f'{s[:34]:34s} {g18:+6.2f} {g6:+6.2f} {g0:+6.2f} {h3:6.1f} {h2:6.1f} | (no sweep)'); continue
    x = xs[sw]; yy, _ = rd(f'{p}/{sw}.wav'); yy = yy[LAT:LAT + len(x)]
    X = np.fft.rfft(x[:, 0]); Y = np.fft.rfft(yy[:, 0]); fr = np.fft.rfftfreq(len(x), 1 / sr)
    resp = [10 * np.log10(np.sum(np.abs(Y[(fr > c / 2**(1/12)) & (fr < c * 2**(1/12))])**2) / np.sum(np.abs(X[(fr > c / 2**(1/12)) & (fr < c * 2**(1/12))])**2)) for c in cent]
    print(f'{s[:34]:34s} {g18:+6.2f} {g6:+6.2f} {g0:+6.2f} {h3:6.1f} {h2:6.1f} | {sw[5:] or "-12":>5s} ' + ' '.join(f'{r:+6.1f}' for r in resp))
