# Max Virtual Mix Rack (299): a saturation module setting as y = h * g(x): g a static soft curve (a2, a3, a5, T, n, asym)
# fitted to the 1 kHz level steps (gain, H2, H3, one exact period per level), h the -12 dBFS sweep's response with the
# curve's own gain at -12 divided out (FIR, 32 taps before the peak + 4064). Voice null per setting.
# CF_LO=<Hz>: keep the measured response down to there (default 20; the voice has energy below 20 Hz)
# VMR=<Lab run folder> (default Virtual_Mix_Rack 3); runs without voice renders null on drums.wav
# usage: python3 curvefit.py <module> <setting filter> <out.json>
import sys, os, json, numpy as np
from scipy.optimize import least_squares
from scipy import signal
from lin import *
lab = '/mnt/user-data/uploads/Plugin Lab'; M = f'{lab}/' + os.environ.get('VMR', 'Virtual_Mix_Rack 3') + f'/Virtual_Mix_Rack/modules/{sys.argv[1]}'
filt, outp = sys.argv[2], sys.argv[3]
xl = rd(f'{lab}/_signals/levels.wav')[:, 0]; xs = rd(f'{lab}/_signals/sweep.wav')[:, 0]; VN = 'voice' if os.environ.get('VMR', 'Virtual_Mix_Rack 3') == 'Virtual_Mix_Rack 3' else 'drums'   # VMR 7 has no voice renders: the null on drums
xv = rd(f'{lab}/_signals/{VN}.wav'); XA = rd(f'{lab}/_signals/attrel.wav')
WB, WA = float(os.environ.get('CF_WIDE', 1)), min(float(os.environ.get('CF_WIDE', 1)), 1.6)   # CF_WIDE=k: wider curve bounds (heavy drive)
ST = int(0.4 * SR); PH = np.sin(2 * np.pi * np.arange(64) / 64); SWA = 0.25118864
def g(u, p):
    a2, a3, a5, T, n, asym = p
    v = u + a2 * u * u + a3 * u ** 3 + a5 * u ** 5; lim = np.where(v >= 0, T, T * (1 + asym))
    return v / (1 + np.abs(v / lim) ** n) ** (1 / n)
def harm(seg, t):
    r = []
    for k in (1, 2, 3):
        Mx = np.c_[np.sin(2 * np.pi * 1000 * k * t), np.cos(2 * np.pi * 1000 * k * t)]; c, *_ = np.linalg.lstsq(Mx, seg, rcond=None); r.append(np.hypot(*c))
    return np.array(r)
amps = np.array([harm(xl[k * ST + 4800:(k + 1) * ST - 2400], np.arange(k * ST + 4800, (k + 1) * ST - 2400) / SR)[0] for k in range(17)])
out = {}
for s in sorted(d for d in os.listdir(M) if filt in d):
    d = f'{M}/{s}'
    if not all(os.path.exists(f'{d}/{n}.wav') for n in ('levels', 'sweep')): continue
    y = rd(f'{d}/levels.wav')[:len(xl), 0]
    tg = np.array([[*(lambda h: (db(h[0] / amps[k]), db(h[1] / h[0]), db(h[2] / h[0])))(harm(y[k * ST + 4800:(k + 1) * ST - 2400], np.arange(k * ST + 4800, (k + 1) * ST - 2400) / SR))] for k in range(17)])
    g1k = tg[0, 0]
    def stats(p):
        Y = np.fft.rfft(g(np.outer(amps, PH), p), axis=1) * 2 / 64; c1, c2, c3 = abs(Y[:, 1]), abs(Y[:, 2]), abs(Y[:, 3])
        return np.c_[db(c1 / amps) + g1k, db(c2 / c1), db(c3 / c1)]
    def res(p):
        m = stats(p); return np.r_[(m[:, 0] - tg[:, 0]) * 3, 0.3 * (np.clip(m[:, 1], -80, 0) - np.clip(tg[:, 1], -80, 0)), 0.3 * (np.clip(m[:, 2], -80, 0) - np.clip(tg[:, 2], -80, 0))]
    best = None
    for T0 in (0.6, 1.2, 3.0):
        for n0 in (2.0, 8.0):
            try: r = least_squares(res, [0, 0, 0, T0, n0, 0], bounds=([-WB, -2 * WB, -2 * WB, 0.05, 1, -0.6 * WA], [WB, 2 * WB, 2 * WB, 8, 40, 0.6 * WA]), max_nfev=500)
            except Exception: continue
            if best is None or r.cost < best.cost: best = r
    p = best.x
    # h: the sweep response with the curve's fundamental gain at -12 dBFS divided out
    Y1 = np.fft.rfft(g(SWA * PH, p)) * 2 / 64; cg = abs(Y1[1]) / SWA
    N = 1 << int(np.ceil(np.log2(len(xs) * 2))); f = np.fft.rfftfreq(N, 1 / SR); X = np.fft.rfft(xs, N)
    H = np.fft.rfft(rd(f'{d}/sweep.wav')[:, 0], N) * np.conj(X) / (np.abs(X) ** 2 + 1e-12 * np.max(np.abs(X)) ** 2) / cg
    # outside the sweep's band keep the band-edge values (no brick-wall edges: they ring through the whole FIR)
    i0, i1 = np.searchsorted(f, float(os.environ.get('CF_LO', 20))), np.searchsorted(f, 20000.0)
    H[:i0] = H[i0]; H[i1:] = H[i1]
    hf = np.fft.irfft(H, N); pk = int(np.argmax(np.abs(hf[:16384]))); pre = min(32, pk)
    w = np.ones(4096); w[:pre] = np.hanning(2 * pre)[:pre] if pre > 0 else 1; w[-512:] = np.hanning(1024)[512:]
    fir = hf[pk - pre:pk - pre + 4096] * w
    # the null: the voice (drums) render when the setting has one, else attrel.wav (bursts at changing levels - not used by the fit)
    vn, xin = (VN, xv) if os.path.exists(f'{d}/{VN}.wav') else ('attrel', XA)
    ours = np.stack([signal.fftconvolve(g(xin[:, c], p), fir)[:len(xin)] for c in range(2)], 1)
    yv = rd(f'{d}/{vn}.wav'); nl = null(np.vstack([np.zeros((pk - pre, 2)), ours]), yv)
    m = stats(p)
    out[s] = {'curve': list(map(float, p)), 'latency': pk, 'voice_null_db': nl, 'null_on': vn, 'gain_rms': float(np.sqrt(np.mean((m[:, 0] - tg[:, 0]) ** 2)))}
    np.save(f'/tmp/fir_{sys.argv[1]}_{s}.npy', fir.astype(np.float32))
    print(f'{s:28s} lat {pk:3d} gain rms {out[s]["gain_rms"]:.2f} dB  H2@0 ref {tg[16,1]:.0f} ours {m[16,1]:.0f}  H3@0 ref {tg[16,2]:.0f} ours {m[16,2]:.0f}  {vn} null {nl:.1f} dB', flush=True)
json.dump(out, open(outp, 'w'), indent=1)
