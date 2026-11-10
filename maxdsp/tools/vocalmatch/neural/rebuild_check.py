# Max Rebuild check (leave-one-out, no listening needed): for well sung frames k, the envelope the take really has at
# k is the truth. Baseline = what pitch moving does: take another well sung frame j of the same sound (nearest by the
# content features) sung 1-3 semitones away and move it to k's pitch keeping its envelope (= the engine without the
# model). Model = the k nearest neighbours at k's pitch (frames within +-200 ms of k excluded). Error: mean |dB| 0-5 kHz
# after level matching.
import sys, numpy as np
sys.argv += []
from rebuild import harmonics, envelope_db, smooth_f, grid
from rmvpe_run import rd
wav, editf, cvf, rmf = sys.argv[1:5]
x, sr = rd(wav); E = np.genfromtxt(editf, delimiter=',', names=True); hz, shift = E['hz'], E['shift']; K = len(hz); hop = .005
cv = np.load(cvf)['L9'].astype(np.float32); rm = np.loadtxt(rmf); conf = np.interp(np.arange(K) * hop, rm[:, 0], rm[:, 2])
good = (hz > 40) & (np.abs(shift) < 30) & (conf > 0.85)
pk = np.where(good)[0][::2]                       # every 2nd frame (10 ms) for speed
env = np.stack([smooth_f(envelope_db(harmonics(x, sr, int(round(k * hop * sr)), hz[k]), hz[k])) for k in pk])
lo = grid <= 5000
env -= env[:, lo].mean(1, keepdims=True)
P = cv[np.minimum((pk * hop / .02).round().astype(int), len(cv) - 1)]; P = P - cv.mean(0); P /= np.linalg.norm(P, axis=1, keepdims=True)
st = 12 * np.log2(hz[pk])
rng = np.random.default_rng(1); test = rng.choice(len(pk), 1500, replace=False)
eb, em, en = [], [], []
for i in test:
    s = P @ P[i]; s[np.abs(pk - pk[i]) < 40] = -9
    d = np.abs(st - st[i])
    sb = np.where((d >= 1) & (d <= 3), s, -9); j = np.argmax(sb)
    if sb[j] < 0.5: continue
    sm = np.where(d <= 2, s, -9)
    if (sm > -9).sum() < 8: continue
    nb = np.argpartition(-sm, 4)[:4]
    m = 10 * np.log10((10 ** (env[nb] / 10)).mean(0)); m -= m[lo].mean()
    eb.append(np.abs(env[j] - env[i])[lo].mean()); em.append(np.abs(m - env[i])[lo].mean())
    # the same sound, any pitch (content only): how much the pitch condition adds
    nn = np.argpartition(-s, 4)[:4]; m2 = 10 * np.log10((10 ** (env[nn] / 10)).mean(0)); m2 -= m2[lo].mean()
    en.append(np.abs(m2 - env[i])[lo].mean())
eb, em, en = map(np.array, (eb, em, en))
print(f'test frames {len(eb)}: envelope error 0-5 kHz vs the real one (mean |dB|)')
print(f'  moved from 1-3 semitones away (the engine alone): median {np.median(eb):.2f}, mean {eb.mean():.2f}')
print(f'  model, same sound at this pitch (Max Rebuild):     median {np.median(em):.2f}, mean {em.mean():.2f}; better in {100*(em<eb).mean():.0f} %')
print(f'  model without the pitch condition:                 median {np.median(en):.2f}, mean {en.mean():.2f}')
