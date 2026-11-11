# Max Tape (298), model 2: y = h * D( g( P( G_in * x ) ) )
#   P / D: a first-order high shelf (pre-emphasis) and its exact inverse (de-emphasis): small signals pass flat, loud
#          high frequencies reach the curve hotter and compress first - the measured level-dependent HF loss
#          (e.g. Bias High: -5.7 dB at 10 kHz for a -6 dBFS sweep against -30).
#   g:     the static soft curve (a2, a3, a5, T, n, asym) as in combofit.py.
#   h:     the small-signal response: the -12 dBFS sweep's response with the model's own compression at -12 dBFS
#          divided out, cut to 32 taps before the peak + 4064 after (latency 32 instead of the reference's 1882),
#          its magnitude corrected back to the measured one (smoothed 1/12 octave) after the cut.
# Fitted per switch combination (24) to: the 1 kHz level steps at the three input settings (gain, H2, H3) and the
# sweep's level-dependent response (+5.40 and +12.6 dB input against 0) at 40 frequencies 40 Hz - 18 kHz.
# Checked: voice null at input 0 (dB under the reference render) and the reference's own effect for scale.
# Writes <out>/tape_fit.json (all parameters + checks) and <out>/fir_<combo>.npy.
# Usage: python3 tapefit2.py <Plugin Lab> <combinations> <out dir> [filter]
import sys, os, json, numpy as np
from scipy.io import wavfile
from scipy.optimize import least_squares
from scipy import signal
from multiprocessing import Pool
lab, comb, outd = sys.argv[1], sys.argv[2], sys.argv[3]
filt = sys.argv[4] if len(sys.argv) > 4 else ''
sr = 48000
INPUTS = (('', 0.0), ('_+5.40', 5.40), ('_+12.6', 12.6))
SWEEP_A = 0.25118864                     # sweep.wav peak (-12 dBFS)
PRE, FIRLEN = 32, 4096
def rd(p): return wavfile.read(p)[1].astype(np.float64)
def db(v): return 20 * np.log10(np.maximum(np.abs(v), 1e-20))

def g(u, p):
    a2, a3, a5, T, n, asym = p[:6]
    v = u + a2 * u * u + a3 * u ** 3 + a5 * u ** 5
    lim = np.where(v >= 0, T, T * (1 + asym))
    return v / (1 + np.abs(v / lim) ** n) ** (1 / n)

PH = np.sin(2 * np.pi * np.arange(64) / 64)
def harm_table(p, amps):
    Y = np.fft.rfft(g(np.outer(amps, PH), p), axis=1) * 2 / 64
    return np.abs(Y[:, 1]), np.abs(Y[:, 2]), np.abs(Y[:, 3])

def shelf_mag(f, fc, bdb):
    B = 10 ** (bdb / 20); w = (f / fc) ** 2
    return np.sqrt((1 + w * B * B) / (1 + w))

def shelf_ba(fc, bdb, fs):
    # analog H(s) = (1 + B s/wc) / (1 + s/wc), bilinear with prewarp
    B = 10 ** (bdb / 20); wc = 2 * fs * np.tan(np.pi * fc / fs); k = 2 * fs
    b0, b1 = 1 + B * k / wc, 1 - B * k / wc; a0, a1 = 1 + k / wc, 1 - k / wc
    return np.array([b0 / a0, b1 / a0]), np.array([1.0, a1 / a0])

def harmonics(seg, t, hz):
    r = []
    for k in (1, 2, 3):
        M = np.c_[np.sin(2 * np.pi * hz * k * t), np.cos(2 * np.pi * hz * k * t)]
        c, *_ = np.linalg.lstsq(M, seg, rcond=None); r.append(np.hypot(*c))
    return np.array(r)
STEP = int(0.4 * sr); KS = list(range(17))
def stats(out, xi):
    rows = []
    for k in KS:
        a, b = k * STEP + int(0.1 * sr), (k + 1) * STEP - int(0.05 * sr); t = np.arange(a, b) / sr
        s = harmonics(out[a:b], t, 1000.0); lin = harmonics(xi[a:b], t, 1000.0)[0]
        rows.append([db(s[0] / lin), db(s[1] / s[0]), db(s[2] / s[0])])
    return np.array(rows)

def smooth_oct(f, mag, frac=12):
    out = np.empty_like(mag); lf = np.log2(np.maximum(f, 1e-9)); c = np.cumsum(np.r_[0, mag])
    lo = np.searchsorted(lf, lf - 0.5 / frac); hi = np.searchsorted(lf, lf + 0.5 / frac)
    hi = np.maximum(hi, lo + 1); out = (c[hi] - c[lo]) / (hi - lo); return out

def fit_one(base):
    xs = rd(f'{lab}/_signals/sweep.wav')[:, 0]
    N = 1 << int(np.ceil(np.log2(len(xs) + 8 * sr)))
    f = np.fft.rfftfreq(N, 1 / sr); X = np.fft.rfft(xs, N)
    Hs = {}
    for suf, gdb in INPUTS:
        ys = rd(f'{comb}/{base}{suf}/sweep.wav')[:, 0]
        Hs[gdb] = np.fft.rfft(ys, N) * np.conj(X) / (np.abs(X) ** 2 + 1e-9 * np.max(np.abs(X)) ** 2)
    FG = np.geomspace(40, 18000, 40)
    def at(H, fr): return np.array([np.median(np.abs(H[(f > q / 1.04) & (f < q * 1.04)])) for q in fr])
    base_mag = at(Hs[0.0], FG)
    ratio = {gdb: db(at(Hs[gdb], FG) / base_mag) - gdb for gdb in (5.40, 12.6)}
    h0 = np.fft.irfft(np.where((f < 12) | (f > 21500), 0, Hs[0.0]), N)[:16384]
    lat = int(np.argmax(np.abs(h0)))
    # level steps
    xi = rd(f'{lab}/_signals/levels.wav')[:, 0]; tg = {}
    for suf, gdb in INPUTS:
        tg[gdb] = stats(rd(f'{comb}/{base}{suf}/levels.wav')[lat:lat + len(xi), 0], xi)
    g1k = tg[0.0][0, 0]
    amps = []
    for k in KS:
        a, b = k * STEP + int(0.1 * sr), (k + 1) * STEP - int(0.05 * sr); t = np.arange(a, b) / sr
        amps.append(harmonics(xi[a:b], t, 1000.0)[0])
    amps = np.array(amps)
    def comp(p, A, fr):          # the fundamental's gain (linear) for a sine of amplitude A at frequencies fr
        P = shelf_mag(fr, 10 ** p[6], p[7]); a = A * P
        c1, _, _ = harm_table(p, a); return c1 / a
    def resid(p):
        r = []
        P1 = shelf_mag(np.array([1000.0]), 10 ** p[6], p[7])[0]
        for gdb, t in tg.items():
            a = amps * 10 ** (gdb / 20) * P1
            c1, c2, c3 = harm_table(p, a)
            m = np.c_[db(c1 / (P1 * amps)) + g1k, db(c2 / c1), db(c3 / c1)]
            r += list((m[:, 0] - t[:, 0]) * 3)
            r += list(0.15 * (np.clip(m[:, 1], -80, 0) - np.clip(t[:, 1], -80, 0)))
            r += list(0.15 * (np.clip(m[:, 2], -80, 0) - np.clip(t[:, 2], -80, 0)))
        c0 = comp(p, SWEEP_A, FG)
        for gdb in (5.40, 12.6):
            m = db(comp(p, SWEEP_A * 10 ** (gdb / 20), FG) / c0)
            r += list(2.0 * (m - ratio[gdb]))
        return np.array(r)
    best = None
    for T0 in (0.8, 1.2, 2.0):
        for fc0, b0 in ((3000, 6), (8000, 10), (2000, 0.5)):
            try:
                ft = least_squares(resid, [0, 0, 0, T0, 4.0, 0, np.log10(fc0), b0],
                                   bounds=([-0.5, -1, -1, 0.3, 1.0, -0.5, np.log10(300), 0], [0.5, 1, 1, 6.0, 30, 0.5, np.log10(20000), 30]), max_nfev=600)
            except Exception: continue
            if best is None or ft.cost < best.cost: best = ft
    p = best.x
    # ---- h: measured -12 dBFS response with the model's compression at -12 divided out, cut and magnitude-corrected
    Hm = Hs[0.0].copy(); band = (f >= 12) & (f <= 21500)
    corr = np.ones_like(f); corr[band] = comp(p, SWEEP_A, f[band])
    Hsmall = np.where(band, Hm / corr, 0)
    hfull = np.fft.irfft(Hsmall, N)
    pk = int(np.argmax(np.abs(hfull[:16384])))
    w = np.ones(FIRLEN); w[:PRE] = np.hanning(2 * PRE)[:PRE]; w[-512:] = np.hanning(1024)[512:]
    fir = hfull[pk - PRE: pk - PRE + FIRLEN] * w
    NF = 1 << 16; ff = np.fft.rfftfreq(NF, 1 / sr)
    target = smooth_oct(ff, np.abs(np.fft.rfft(hfull[max(0, pk - 8192): pk + 24576], NF)) if False else np.interp(ff, f, np.abs(Hsmall)))
    for _ in range(8):
        Fh = np.fft.rfft(fir, NF); cur = smooth_oct(ff, np.abs(Fh))
        r = np.clip(target / np.maximum(cur, 1e-9), 0.5, 2.0); r[(ff < 15) | (ff > 21000)] = 1
        fir = np.fft.irfft(Fh * r, NF)[:FIRLEN] * w
    Fh = np.abs(np.fft.rfft(fir, NF)); errs = {}
    for q in (31.5, 50, 80, 200, 1000, 8000, 16000):
        i = (ff > q / 1.03) & (ff < q * 1.03); errs[str(q)] = float(db(np.mean(Fh[i])) - db(np.mean(target[i])))
    # ---- voice null at input 0
    xv = rd(f'{lab}/_signals/voice.wav'); yv = rd(f'{comb}/{base}/voice.wav')
    bP, aP = shelf_ba(10 ** p[6], p[7], sr)
    ours = []
    for c in range(2):
        u = signal.lfilter(bP, aP, xv[:, c]); u = g(u, p); u = signal.lfilter(aP, bP, u)
        ours.append(signal.fftconvolve(u, fir))
    ours = np.stack(ours, 1); shift = lat - PRE
    ours = np.vstack([np.zeros((shift, 2)), ours])[:len(yv)]
    def null(a, b):
        n = min(len(a), len(b)); a, b = a[:n], b[:n]
        return float(db(np.sqrt(np.mean((a - b) ** 2)) / np.sqrt(np.mean(b ** 2))))
    dry = np.vstack([np.zeros((lat, 2)), xv]) * 10 ** (g1k / 20)
    # level-fit and ratio-fit errors
    P1 = shelf_mag(np.array([1000.0]), 10 ** p[6], p[7])[0]; lev = {}
    for gdb, t in tg.items():
        a = amps * 10 ** (gdb / 20) * P1; c1, c2, c3 = harm_table(p, a); m = np.c_[db(c1 / (P1 * amps)) + g1k, db(c2 / c1), db(c3 / c1)]
        lev[str(gdb)] = [float(np.sqrt(np.mean((m[:, j] - t[:, j]) ** 2))) if j == 0 else float(np.sqrt(np.mean((np.clip(m[:, j], -80, 0) - np.clip(t[:, j], -80, 0)) ** 2))) for j in range(3)]
    c0 = comp(p, SWEEP_A, FG)
    rat = {str(gdb): float(np.sqrt(np.mean((db(comp(p, SWEEP_A * 10 ** (gdb / 20), FG) / c0) - ratio[gdb]) ** 2))) for gdb in (5.40, 12.6)}
    res = {'combo': base, 'ref_latency': lat, 'curve': dict(zip(['a2', 'a3', 'a5', 'T', 'n', 'asym'], map(float, p[:6]))),
           'emphasis': {'fc': float(10 ** p[6]), 'boost_db': float(p[7])}, 'level_fit_rms_db [gain,H2,H3]': lev,
           'hf_ratio_fit_rms_db': rat, 'fir_mag_err_db': errs, 'voice_null_db': null(ours, yv), 'reference_effect_db': null(dry, yv)}
    np.save(f'{outd}/fir_{base}.npy', fir.astype(np.float32))
    print(f"{base:24s} null {res['voice_null_db']:6.1f} (effect {res['reference_effect_db']:6.1f})  emph {10**p[6]:7.0f} Hz +{p[7]:4.1f} dB  "
          f"lev g {lev['0.0'][0]:.2f}/{lev['12.6'][0]:.2f} H3 {lev['0.0'][2]:.1f}  HFratio {rat['5.4']:.2f}/{rat['12.6']:.2f}  FIR 31.5 {errs['31.5']:+.2f} 50 {errs['50']:+.2f}", flush=True)
    return res

if __name__ == '__main__':
    os.makedirs(outd, exist_ok=True)
    bases = sorted(d for d in os.listdir(comb) if '_+' not in d and filt in d)
    with Pool(2) as pool: out = pool.map(fit_one, bases)
    json.dump(out, open(f'{outd}/tape_fit.json', 'w'), indent=1)
