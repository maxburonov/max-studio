# Max Tape (298): what the reference tape plug-in does, measured from its Plugin Lab renders.
# python3 -I analyze.py <lab folder> <setting folder>   (e.g. "Plugin Lab" "Virtual_Tape_Machines/default")
import sys, numpy as np
from scipy.io import wavfile
from scipy import signal
lab, setting = sys.argv[1], sys.argv[2]
def rd(p):
    sr, d = wavfile.read(p); d = d.astype(np.float64)
    return (d if d.ndim > 1 else d[:, None]), sr
def db(x): return 20 * np.log10(np.maximum(np.abs(x), 1e-20))
out = {}
# ---- latency: the voice in against out
x, sr = rd(f'{lab}/_signals/voice.wav'); y, _ = rd(f'{lab}/{setting}/voice.wav')
n = len(x); c = signal.fftconvolve(y[:n + 4000, 0], x[::-1, 0], mode='full')
lat = int(np.argmax(np.abs(c))) - (n - 1)
out['latency'] = lat
print(f'latency {lat} samples ({1000*lat/sr:.1f} ms), polarity {"+" if c[np.argmax(np.abs(c))] > 0 else "-"}')
# ---- noise floor (hiss, hum): silence in
s, _ = rd(f'{lab}/{setting}/silence.wav')
s = s[int(0.5 * sr):]
print(f'silence out: rms L {db(np.sqrt(np.mean(s[:,0]**2))):.1f} dBFS, R {db(np.sqrt(np.mean(s[:,1]**2))):.1f}, peak {db(np.max(np.abs(s))):.1f}, L/R correlation {np.corrcoef(s[:,0], s[:,1])[0,1]:.2f}')
f, P = signal.welch(s[:, 0], sr, nperseg=8192)
for band in [(20, 200), (200, 2000), (2000, 8000), (8000, 20000)]:
    m = (f >= band[0]) & (f < band[1]); print(f'   noise {band[0]}-{band[1]} Hz: {10*np.log10(np.sum(P[m])*(f[1]-f[0]) + 1e-30):.1f} dB')
# ---- level steps: gain, THD, harmonics, frequency drift (wow / flutter)
for name, hz in (('levels', 1000.0), ('levels_100hz', 100.0)):
    x, _ = rd(f'{lab}/_signals/{name}.wav'); y, _ = rd(f'{lab}/{setting}/{name}.wav')
    y = y[lat:lat + len(x)]
    step = int(0.4 * sr)
    print(f'{name}:')
    for k in range(17):
        a, b = k * step + int(0.1 * sr), (k + 1) * step - int(0.05 * sr)
        xin, yo = x[a:b, 0], y[a:b, 0]
        lin = db(np.sqrt(2 * np.mean(xin ** 2)))
        t = np.arange(a, b) / sr
        H = [np.c_[np.sin(2*np.pi*hz*h*t), np.cos(2*np.pi*hz*h*t)] for h in range(1, 6)]
        amps = []
        for M in H:
            cf, *_ = np.linalg.lstsq(M, yo, rcond=None); amps.append(np.hypot(*cf))
        M1 = H[0]; cf, *_ = np.linalg.lstsq(M1, yo, rcond=None); r = yo - M1 @ cf
        g = db(amps[0]) - lin
        if k % 2 == 0 or k == 16:
            print(f'  in {lin:6.1f} dBFS  gain {g:+6.2f} dB  THD+N {db(np.sqrt(np.mean(r**2))/ (amps[0]/np.sqrt(2))):6.1f} dB  H2 {db(amps[1]/amps[0]):6.1f} H3 {db(amps[2]/amps[0]):6.1f} H4 {db(amps[3]/amps[0]):6.1f} H5 {db(amps[4]/amps[0]):6.1f}')
# ---- wow / flutter: the 1 kHz tone's instantaneous frequency at -12 dBFS (step 12)
x, _ = rd(f'{lab}/{setting}/levels.wav'); seg = x[lat + 12 * step + int(0.05*sr): lat + 13 * step - int(0.02*sr), 0]
an = signal.hilbert(seg); ph = np.unwrap(np.angle(an)); fi = np.diff(ph) * sr / (2 * np.pi)
fi = signal.medfilt(fi, 101)[200:-200]
print(f'1 kHz tone: frequency {np.mean(fi):.2f} Hz, drift +-{np.std(fi):.3f} Hz ({100*np.std(fi)/1000:.4f} %), min {fi.min():.2f} max {fi.max():.2f}')
# ---- frequency response from the sweeps (out spectrum / in spectrum, smoothed to 1/6 octave)
cent = [31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 12000, 16000, 20000]
for name in ('sweep_-30', 'sweep_-18', 'sweep', 'sweep_-6'):
    x, _ = rd(f'{lab}/_signals/{name}.wav'); y, _ = rd(f'{lab}/{setting}/{name}.wav')
    y = y[lat:lat + len(x)]
    X = np.fft.rfft(x[:, 0]); Y = np.fft.rfft(y[:, 0]); fr = np.fft.rfftfreq(len(x), 1 / sr)
    resp = []
    for fc in cent:
        m = (fr > fc / 2**(1/12)) & (fr < fc * 2**(1/12))
        resp.append(10 * np.log10(np.sum(np.abs(Y[m])**2) / np.sum(np.abs(X[m])**2)))
    print(f'{name:10s} ' + ' '.join(f'{c:>6g}:{r:+5.1f}' for c, r in zip(cent, resp)))
