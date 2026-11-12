# Max Virtual Mix Rack (299): a linear module setting as its measured FIR (the -12 dBFS sweep deconvolved; outside
# 20 Hz - 20 kHz the band-edge values are kept so the FIR does not ring), checked by the voice null.
# For responses no small biquad set matches (AirEQ Earth's boost keeps rising below 30 Hz with a non-minimum phase).
# FIRLIN_LO=<Hz>: keep the measured response down to there (the voice has energy below 20 Hz; AirEQ Earth keeps
# changing below 20 Hz, so 2 Hz there). Pre-ringing: FIRLIN_PRE=<taps> keeps that many taps before the peak.
# usage: python3 firlin.py <module> <out.json> [setting filter] [taps, default 8192]   (FIRs -> /tmp/fir_<module>_<setting>.npy)
import sys, os, json, numpy as np
from scipy import signal
from lin import rd, null, SR
lab = '/mnt/user-data/uploads/Plugin Lab'; M = f'{lab}/Virtual_Mix_Rack 3/Virtual_Mix_Rack/modules/{sys.argv[1]}'
LO = float(os.environ.get('FIRLIN_LO', 20)); outp = sys.argv[2]; filt = sys.argv[3] if len(sys.argv) > 3 else ''; taps = int(sys.argv[4]) if len(sys.argv) > 4 else 8192
xs = rd(f'{lab}/_signals/sweep.wav')[:, 0]; xv = rd(f'{lab}/_signals/voice.wav')
N = 1 << int(np.ceil(np.log2(len(xs) * 2))); f = np.fft.rfftfreq(N, 1 / SR); X = np.fft.rfft(xs, N)
out = {}
for s in sorted(os.listdir(M)):
    d = f'{M}/{s}'
    if filt not in s or not os.path.exists(f'{d}/sweep.wav'): continue
    H = np.fft.rfft(rd(f'{d}/sweep.wav')[:, 0], N) * np.conj(X) / (np.abs(X) ** 2 + 1e-12 * np.max(np.abs(X)) ** 2)
    i0, i1 = np.searchsorted(f, LO), np.searchsorted(f, 20000.0); H[:i0] = H[i0]; H[i1:] = H[i1]
    hf = np.fft.irfft(H, N); pk = int(np.argmax(np.abs(hf[:16384]))); pre = int(os.environ.get('FIRLIN_PRE', 32)); off = pk - pre   # off < 0: the FIR starts before time 0 (pre-ringing)
    w = np.ones(taps); w[:pre] = np.hanning(2 * pre)[:pre] if pre > 0 else 1; w[-512:] = np.hanning(1024)[512:]
    fir = np.roll(hf, -off)[:taps] * w
    ours = np.stack([signal.fftconvolve(xv[:, c], fir)[:len(xv)] for c in range(2)], 1)
    ours = np.vstack([np.zeros((off, 2)), ours]) if off >= 0 else ours[-off:]
    nl = null(ours, rd(f'{d}/voice.wav')) if os.path.exists(f'{d}/voice.wav') else None
    out[s] = {'latency': pk, 'fir_start': off, 'voice_null_db': nl}
    np.save(f'/tmp/fir_{sys.argv[1]}_{s}.npy', fir.astype(np.float32))
    print(f'{s:30s} lat {pk:4d}  voice null {nl if nl is None else round(nl, 1)} dB', flush=True)
json.dump(out, open(outp, 'w'), indent=1)
