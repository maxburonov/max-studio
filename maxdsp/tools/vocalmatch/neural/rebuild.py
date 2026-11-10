# Max Rebuild (research, 2026-11-10): the badly sung places of a vocal rebuilt from the singer's own voice.
#
# The user: "remake the badly sung places with the models - the letters and the timbre are there". Like the voice
# conversion systems (kNN-VC: Baas, van Niekerk, Kamper 2023, "Voice conversion with just nearest neighbours"; RVC's
# feature retrieval index) but without a trained network: every frame of the take is described by what is sung
# (ContentVec, the RVC project's content model, run in numpy by contentvec.py) and how the voice sounds there (the
# harmonics' envelope, measured the way the harmonic engine measures it). A badly sung frame gets the envelope of the
# take's own well sung frames that sing the same sound at about the same pitch (k nearest neighbours by the content
# features, among frames within +-2 semitones of the frame's new pitch), level-matched to the frame. The engine then
# takes in the difference (rebuilt envelope - the frame's own) at `mix`: the letters stay (the residual - consonants,
# breath - is the frame's own), the timbre is the singer's own, as he sings that sound well at that pitch.
#
#   python3 rebuild.py vocal.wav edit.csv vocal_cv.npz vocal_rmvpe.txt out.timbre [report.csv]
# edit.csv: from vocalmatch_gen real (t, hz, shift, conf per 5 ms). Output: the track VM_TIMBRE reads.
import sys, struct, numpy as np
from rmvpe_run import rd

GRID_HZ, MAX_HZ = 50.0, 16000.0
G = int(MAX_HZ / GRID_HZ) + 1
grid = np.arange(G) * GRID_HZ

def harmonics(x, sr, centre, f0, periods=3.0, max_hz=MAX_HZ):
    half = max(8, int(round(0.5 * periods * sr / f0))); n = np.arange(-half, half + 1)
    w = 0.5 + 0.5 * np.cos(np.pi * n / (half + 1))
    idx = centre + n; ok = (idx >= 0) & (idx < len(x))
    seg = np.where(ok, x[np.clip(idx, 0, len(x) - 1)], 0.0) * w
    H = max(1, int(np.floor(min(max_hz, 0.47 * sr) / f0)))
    h = np.arange(1, H + 1)[:, None]
    acc = (seg[None, :] * np.exp(-1j * 2 * np.pi * h * f0 / sr * n[None, :])).sum(1)
    return 2.0 * np.abs(acc) / w.sum()

def envelope_db(amp, f0):
    # the engine's envelopeAt on the grid: linear in power between harmonics, flat beyond the ends
    pos = np.clip(grid / f0, 1.0, len(amp)); i = np.clip(np.floor(pos).astype(int), 1, len(amp)); j = np.minimum(i + 1, len(amp))
    t = pos - i; a = amp[i - 1] ** 2; b = amp[j - 1] ** 2
    p = a + (b - a) * t
    return 10 * np.log10(p + 1e-14)

def smooth_f(db, width=3):
    # a light smoothing across frequency (in power): the jagged harmonic levels -> the shape
    p = 10 ** (db / 10); k = np.ones(2 * width + 1) / (2 * width + 1)
    q = np.apply_along_axis(lambda r: np.convolve(np.pad(r, width, mode='edge'), k, 'valid'), -1, p)
    return 10 * np.log10(q + 1e-14)

def ramp(v, a, b): return np.clip((v - a) / (b - a), 0.0, 1.0)

def main():
    wav, editf, cvf, rmf, outf = sys.argv[1:6]; rep = sys.argv[6] if len(sys.argv) > 6 else None
    x, sr = rd(wav)
    E = np.genfromtxt(editf, delimiter=',', names=True)
    hz, shift = E['hz'], E['shift']; K = len(hz); hop = 0.005
    cv = np.load(cvf)['L9'].astype(np.float32); cvhop = 0.02
    rm = np.loadtxt(rmf)                                    # t, hz, confidence (10 ms)
    conf = np.interp(np.arange(K) * hop, rm[:, 0], rm[:, 2])
    voiced = hz > 40
    target = np.where(voiced, hz * 2 ** (shift / 1200), 0)

    # what to rebuild: a big move (the engine stretched far from what was sung) or a voice that does not hold the tone
    # (the pitch tracker unsure while the frame is voiced: cracks, strain, a breaking voice)
    bad = np.maximum(ramp(np.abs(shift), 40.0, 120.0), ramp(0.75 - conf, 0.0, 0.35)) * voiced
    # held: no single frames, 30 ms in / 60 ms out
    from scipy.ndimage import maximum_filter1d, uniform_filter1d
    bad = maximum_filter1d(bad, 7); bad = uniform_filter1d(bad, 9) * voiced
    good = voiced & (np.abs(shift) < 30) & (conf > 0.85) & (bad < 0.05)

    ks_all = np.where(voiced & ((bad > 0) | good))[0]
    print(f'frames {K}, voiced {voiced.sum()}, to rebuild {(bad > 0).sum()} ({(bad > 0).sum() * hop:.1f} s), pool {good.sum()}', flush=True)
    env = {}
    for n, k in enumerate(ks_all):
        env[k] = smooth_f(envelope_db(harmonics(x, sr, int(round(k * hop * sr)), hz[k]), hz[k]))
        if n % 5000 == 0: print(f'  envelopes {n}/{len(ks_all)}', flush=True)
    def level(db, f0):   # the harmonics' power, as the engine would sum it: the envelope at the harmonic frequencies
        hs = np.arange(1, int(MAX_HZ / f0) + 1) * f0
        return 10 * np.log10((10 ** (np.interp(hs, grid, db) / 10)).sum() + 1e-14)

    pk = np.where(good)[0]
    P = cv[np.minimum((pk * hop / cvhop).round().astype(int), len(cv) - 1)]
    P = P - P.mean(0); P /= np.linalg.norm(P, axis=1, keepdims=True) + 1e-9
    mu = cv.mean(0)
    penv = np.stack([env[k] - level(env[k], hz[k]) for k in pk])     # each pool envelope at 0 dB
    pst = 12 * np.log2(hz[pk])

    bk = np.where(bad > 0)[0]
    out = {}
    Q = cv[np.minimum((bk * hop / cvhop).round().astype(int), len(cv) - 1)] - mu
    Q /= np.linalg.norm(Q, axis=1, keepdims=True) + 1e-9
    stats = []
    for c0 in range(0, len(bk), 512):
        sim = Q[c0:c0 + 512] @ P.T
        for r, k in enumerate(bk[c0:c0 + 512]):
            st = 12 * np.log2(target[k])
            s = sim[r].copy()
            for width in (2.0, 4.0, 99.0):
                ok = np.abs(pst - st) <= width
                if ok.sum() >= 8: break
            s[~ok] = -9
            # not from the same moment (the neighbours must be other, well sung frames)
            s[np.abs(pk - k) < 40] = -9
            nb = np.argpartition(-s, 4)[:4]
            m = 10 * np.log10((10 ** (penv[nb] / 10)).mean(0) + 1e-14)
            own = env[k]
            m = m + level(own, hz[k])                       # the frame's own level
            corr = np.clip(m - own, -15.0, 15.0)
            out[k] = corr.astype(np.float32)
            stats.append((k, bad[k], s[nb].mean(), np.abs(np.median(pst[nb]) - st), np.abs(corr[:100]).mean()))
        print(f'  rebuilt {min(c0 + 512, len(bk))}/{len(bk)}', flush=True)
    # the correction smoothed over time (the neighbours change frame to frame): 15 ms
    keys = sorted(out)
    for i, k in enumerate(keys):
        nbr = [out[j] for j in (k - 1, k, k + 1) if j in out]
        out[k] = np.mean(nbr, 0).astype(np.float32) if len(nbr) > 1 else out[k]
    with open(outf, 'wb') as f:
        f.write(struct.pack('<iif', K, G, GRID_HZ))
        for k in keys: f.write(struct.pack('<if', int(k), float(bad[k]))); f.write(out[k].tobytes())
    st = np.array(stats)
    print(f'written {len(keys)} frames; content similarity of the neighbours median {np.median(st[:, 2]):.3f}, '
          f'their pitch from the target median {np.median(st[:, 3]):.2f} semitones, mean |correction| 0-5 kHz {np.median(st[:, 4]):.1f} dB')
    if rep:
        # the places (stretches of at least 150 ms) for the report
        on = bad > 0.5; spans = []; i = 0
        while i < K:
            if on[i]:
                j = i
                while j < K and on[j]: j += 1
                if (j - i) * hop >= 0.15: spans.append((i * hop, j * hop, float(np.abs(shift[i:j]).mean()), float(conf[i:j].mean())))
                i = j
            else: i += 1
        with open(rep, 'w') as f:
            f.write('start,end,mean_abs_shift_c,mean_tracker_conf\n')
            for s0, s1, a, c in spans: f.write(f'{s0:.2f},{s1:.2f},{a:.0f},{c:.2f}\n')
        print(f'places over 150 ms: {len(spans)}, {sum(b - a for a, b, _, _ in spans):.1f} s')

if __name__ == '__main__': main()
