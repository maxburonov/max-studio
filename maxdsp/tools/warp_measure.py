#!/usr/bin/env python3
"""(308) Measure time-stretch renders against the unstretched reference.

Usage: warp_measure.py REF.wav RATIO FILE.wav [FILE.wav ...]
  RATIO = output length / input length (1.0 = no stretch, 1.25 = 25 % slower).

Reports per file (all on a mono mix):
  null_db      ratio 1 only: residual after best lag + gain, dB under the reference RMS (lower = closer)
  len_ratio    measured length ratio of the sounding part (should equal RATIO)
  pitch_cents  median f0 difference to the reference, cents (0 = pitch kept)
  spec_db      mean log-spectral distance to the reference at the mapped time, dB (lower = closer)
  onset_keep   onset sharpness relative to the reference (1.0 = attacks as sharp, < 1 = smeared)
Method notes are in docs/daw_study/audio_quantize.md. Numbers are only as good as this simple model.
"""
import sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import stft


def load(path):
    sr, x = wavfile.read(path)
    if x.dtype.kind == 'i':
        x = x.astype(np.float64) / float(np.iinfo(x.dtype).max)
    else:
        x = x.astype(np.float64)
    if x.ndim == 2:
        x = x.mean(axis=1)
    return sr, x


def sounding(x, sr, thr_db=-50):
    hop = int(0.01 * sr)
    n = len(x) // hop
    e = np.array([np.sqrt(np.mean(x[i * hop:(i + 1) * hop] ** 2) + 1e-20) for i in range(n)])
    ref = e.max()
    on = np.where(20 * np.log10(e / ref) > thr_db)[0]
    return (on[0] * hop, (on[-1] + 1) * hop) if len(on) else (0, len(x))


def null_db(ref, x, sr):
    n = min(len(ref), len(x))
    a, b = ref[:n], x[:n]
    maxlag = int(0.2 * sr)
    seg = slice(int(sr * 1), min(n, int(sr * 21)))
    # FFT cross-correlation over the segment
    A = a[seg]; B = b[seg]
    m = len(A) + len(B)
    c = np.fft.irfft(np.fft.rfft(A, m) * np.conj(np.fft.rfft(B, m)), m)
    c = np.concatenate([c[-maxlag:], c[:maxlag + 1]])
    lag = int(np.argmax(c)) - maxlag
    if lag > 0:
        a2, b2 = a[lag:], b[:n - lag]
    else:
        a2, b2 = a[:n + lag], b[-lag:]
    g = np.dot(a2, b2) / (np.dot(b2, b2) + 1e-20)
    res = a2 - g * b2
    return 20 * np.log10(np.sqrt(np.mean(res ** 2)) / np.sqrt(np.mean(a2 ** 2))), lag, g


def f0_track(x, sr, frame=0.04, hop=0.01, fmin=70, fmax=900):
    N, H = int(frame * sr), int(hop * sr)
    out = []
    for i in range(0, len(x) - N, H):
        f = x[i:i + N] * np.hanning(N)
        if np.sqrt(np.mean(f ** 2)) < 1e-3:
            out.append(np.nan); continue
        ac = np.fft.irfft(np.abs(np.fft.rfft(f, 2 * N)) ** 2)[:N]
        ac /= ac[0] + 1e-20
        lo, hi = int(sr / fmax), int(sr / fmin)
        k = lo + int(np.argmax(ac[lo:hi]))
        out.append(sr / k if ac[k] > 0.5 else np.nan)
    return np.array(out)


def logspec(x, sr):
    f, t, Z = stft(x, sr, nperseg=2048, noverlap=2048 - 441)
    S = np.abs(Z) ** 2
    # 40 log bands 60 Hz .. 16 kHz
    edges = np.geomspace(60, 16000, 41)
    bands = np.array([S[(f >= edges[i]) & (f < edges[i + 1])].sum(axis=0) for i in range(40)])
    return t, 10 * np.log10(bands + 1e-12)


def onset_env(x, sr):
    t, L = logspec(x, sr)
    d = np.maximum(0, np.diff(L, axis=1)).sum(axis=0)
    return t[1:], d


def sharpness(t, d):
    # mean of the 30 strongest onset peaks over their local (±60 ms) mean
    pk = [i for i in range(6, len(d) - 6) if d[i] == d[i - 6:i + 7].max()]
    pk = sorted(pk, key=lambda i: -d[i])[:30]
    return float(np.mean([d[i] / (d[i - 6:i + 7].mean() + 1e-9) for i in pk])) if pk else np.nan


def dtw_spec(Lr, tr, Lx, tx, a0, r0, ratio, sr, band=40):
    """mean |dB| difference after aligning frames by DTW in a band around the linear map (timing taken out)."""
    live_r = Lr.max(axis=0) > Lr.max() - 50
    n, m = Lr.shape[1], Lx.shape[1]
    centre = np.clip(np.searchsorted(tr, r0 / sr + (tx - a0 / sr) / ratio), 0, n - 1)
    INF = 1e18
    prev = {}
    cost_prev = None
    # band DTW over x frames (j) and ref frames (i in centre[j] +- band)
    D = np.full((m, 2 * band + 1), INF); B = np.zeros((m, 2 * band + 1), dtype=np.int8)
    for j in range(m):
        lo = centre[j] - band
        for k in range(2 * band + 1):
            i = lo + k
            if i < 0 or i >= n: continue
            c = np.mean(np.abs((Lx[:, j] - Lx[:, j].mean()) - (Lr[:, i] - Lr[:, i].mean())))
            if j == 0: D[j, k] = c; continue
            plo = centre[j - 1] - band
            best = INF
            for di in (0, -1):                       # from (j-1, i) or (j-1, i-1)
                kk = i + di - plo
                if 0 <= kk <= 2 * band and D[j - 1, kk] < best: best = D[j - 1, kk]
            kk = k - 1                                 # from (j, i-1)
            if kk >= 0 and D[j, kk] < best: best = D[j, kk]
            D[j, k] = best + c
    # average cost along the path ~ total / path length (approx m + n)
    k = int(np.argmin(D[m - 1]))
    return float(D[m - 1, k] / (m + n) * 2)


def onset_times(x, sr):
    t, d = onset_env(x, sr)
    thr = np.percentile(d, 90)
    pk = [i for i in range(3, len(d) - 3) if d[i] == d[i - 3:i + 4].max() and d[i] > thr]
    # sub-frame refinement (parabola)
    out = []
    for i in pk:
        a, b, c = d[i - 1], d[i], d[i + 1]
        den = a - 2 * b + c
        out.append(t[i] + (0.5 * (a - c) / den if den != 0 else 0) * (t[1] - t[0]))
    return np.array(out)


def timing_ms(ref, x, sr, r0, a0, ratio):
    """onsets of the reference mapped by the ratio vs the nearest onsets of x: median / 90th pct |error| in ms."""
    orf = onset_times(ref, sr); ox = onset_times(x, sr)
    exp = a0 / sr + (orf - r0 / sr) * ratio
    errs = []
    for e in exp:
        j = np.searchsorted(ox, e)
        cand = [ox[k] for k in (j - 1, j) if 0 <= k < len(ox)]
        if cand:
            d = min(cand, key=lambda v: abs(v - e)) - e
            if abs(d) < 0.04: errs.append(d * 1000)
    errs = np.array(errs)
    if len(errs): errs = np.abs(errs - np.median(errs))
    # remove a constant offset (latency): median signed error is ~0 for a good stretcher
    return (float(np.median(errs)), float(np.percentile(errs, 90)), len(errs)) if len(errs) else (np.nan, np.nan, 0)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    ref_path, ratio, files = args[0], float(args[1]), args[2:]
    sr, ref = load(ref_path)
    r0, r1 = sounding(ref, sr)
    f0r = f0_track(ref, sr)
    tr, Lr = logspec(ref, sr)
    sharp_ref = sharpness(*onset_env(ref, sr))
    print(f"reference {ref_path}: {len(ref)/sr:.2f} s, sounding {(r1-r0)/sr:.2f} s, onset sharpness {sharp_ref:.2f}")
    print(f"{'file':40s} {'null_db':>8s} {'len_ratio':>9s} {'pitch_c':>8s} {'spec_db':>8s} {'onset_keep':>10s} {'dtw_db':>7s} {'t_med':>6s} {'t_p90':>6s} {'n':>4s}")
    for p in files:
        s2, x = load(p)
        assert s2 == sr, f"{p}: {s2} Hz vs {sr} Hz"
        a0, a1 = sounding(x, sr)
        lr = (a1 - a0) / (r1 - r0)
        nd = null_db(ref, x, sr)[0] if abs(ratio - 1) < 1e-6 else np.nan
        f0x = f0_track(x, sr)
        # pitch: medians of voiced frames
        pc = 1200 * np.log2(np.nanmedian(f0x) / np.nanmedian(f0r))
        # spectrum at the mapped time: stretched frame at t <-> reference frame at r0 + (t - a0) / ratio
        tx, Lx = logspec(x, sr)
        idx = np.searchsorted(tr, r0 / sr + (tx - a0 / sr) / lr)
        ok = (idx > 0) & (idx < len(tr)) & (Lr.max(axis=0)[np.clip(idx, 0, len(tr) - 1)] > Lr.max() - 50)
        R = Lr[:, idx[ok]]; D = Lx[:, ok] - R
        live = R > Lr.max() - 60                                   # cells with sound in the reference
        sd = float(np.mean(np.abs(D[live] - np.median(D[live])))) if live.any() else np.nan   # level difference taken out
        ok_ = sharpness(*onset_env(x, sr)) / sharp_ref
        dt = dtw_spec(Lr, tr, Lx, tx, a0, r0, lr, sr) if '--dtw' in sys.argv else np.nan
        tm = timing_ms(ref, x, sr, r0, a0, lr)
        name = p.split('/')[-1]
        print(f"{name:40s} {nd:8.1f} {lr:9.3f} {pc:8.1f} {sd:8.2f} {ok_:10.2f} {dt:7.2f} {tm[0]:6.1f} {tm[1]:6.1f} {tm[2]:4d}")


if __name__ == '__main__':
    main()
