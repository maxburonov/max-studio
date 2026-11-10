# The backing for the Auto FX demo songs (our own synthesis): drums, bass, piano, a string pad, a plucked arpeggio
# (Karplus-Strong), a small stereo reverb, and the mix helpers. Everything on an exact tempo and key.
import numpy as np
SR = 48000

def secs (n): return int (n * SR)
def midi_hz (m): return 440.0 * 2 ** ((m - 69) / 12.0)

def env_adsr (n, a, d, s, r, sustain_n):
    e = np.zeros (n)
    A, D, R = max (1, secs (a)), max (1, secs (d)), max (1, secs (r))
    i = 0
    seg = np.linspace (0, 1, A, endpoint=False); e[:min (n, A)] = seg[:min (n, A)]; i = A
    if i < n: k = min (n - i, D); e[i:i + k] = np.linspace (1, s, D, endpoint=False)[:k]; i += k
    if i < sustain_n: e[i:sustain_n] = s; i = sustain_n
    if i < n: k = min (n - i, R); e[i:i + k] = np.linspace (e[i - 1] if i else s, 0, R)[:k]
    return e

def kick (gain=1.0):
    n = secs (0.45); t = np.arange (n) / SR
    f = 45 + 95 * np.exp (-t / 0.035)
    x = np.sin (2 * np.pi * np.cumsum (f) / SR) * np.exp (-t / 0.18)
    x[:secs (0.004)] += np.random.default_rng (1).normal (0, 0.3, secs (0.004)) * np.linspace (1, 0, secs (0.004))
    return x * gain
def snare (gain=1.0, rng=np.random.default_rng (2)):
    n = secs (0.3); t = np.arange (n) / SR
    tone = np.sin (2 * np.pi * 185 * t) * np.exp (-t / 0.05) * 0.5
    nz = rng.normal (0, 1, n); nz = np.convolve (nz, [1, -0.9], 'same')            # a little high-passed
    return (tone + nz * 0.45 * np.exp (-t / 0.09)) * gain
def hat (gain=1.0, open_=False, rng=np.random.default_rng (3)):
    n = secs (0.25 if open_ else 0.06); t = np.arange (n) / SR
    nz = rng.normal (0, 1, n)
    for _ in range (3): nz = np.diff (nz, prepend=0)                                 # bright
    nz /= np.abs (nz).max()
    return nz * np.exp (-t / (0.08 if open_ else 0.015)) * 0.35 * gain
def clap (gain=1.0, rng=np.random.default_rng (4)):
    n = secs (0.25); t = np.arange (n) / SR; x = np.zeros (n)
    for d in (0, 0.011, 0.022): k = secs (d); x[k:] += rng.normal (0, 1, n - k) * np.exp (-(t[:n - k]) / 0.012)
    x += rng.normal (0, 1, n) * np.exp (-t / 0.07) * 0.6
    x = np.convolve (x, [1, -0.95], 'same')
    return x * 0.25 * gain

def bass_note (midi, dur, gain=1.0):
    n = secs (dur + 0.15); t = np.arange (n) / SR; f = midi_hz (midi)
    x = np.zeros (n)
    for h in range (1, 12): x += np.sin (2 * np.pi * f * h * t) / h ** 1.4 * np.exp (-t * (1.5 + 0.9 * h))
    return x * env_adsr (n, 0.004, 0.1, 0.8, 0.12, secs (dur)) * 0.5 * gain

def piano_note (midi, dur, gain=1.0):
    n = secs (dur + 0.6); t = np.arange (n) / SR; f = midi_hz (midi)
    x = np.zeros (n)
    for h in range (1, 14):
        fh = f * h * np.sqrt (1 + 0.0004 * h * h)                                     # a little inharmonic
        if fh > 16000: break
        x += np.sin (2 * np.pi * fh * t) / h ** 1.1 * np.exp (-t * (0.9 + 0.55 * h))
    x *= np.minimum (1, t / 0.003) * np.where (t < dur, 1.0, np.exp (-(t - dur) / 0.12))
    return x * 0.18 * gain

def pad_note (midi, dur, gain=1.0, rng=np.random.default_rng (5)):
    n = secs (dur + 1.0); t = np.arange (n) / SR; f = midi_hz (midi)
    L = np.zeros (n); R = np.zeros (n)
    for det, pan in ((-7, -0.7), (0, 0.0), (6, 0.7)):
        fd = f * 2 ** (det / 1200.0); ph = rng.uniform (0, 2 * np.pi)
        saw = np.zeros (n)
        for h in range (1, 18):
            if fd * h > 9000: break
            saw += np.sin (2 * np.pi * fd * h * t + ph * h) / h * (1.0 / (1 + (fd * h / 2200.0) ** 2))
        L += saw * (1 - pan) * 0.5; R += saw * (1 + pan) * 0.5
    e = env_adsr (n, 0.35, 0.3, 0.85, 0.9, secs (dur))
    return np.stack ([L * e, R * e]) * 0.06 * gain

def pluck_note (midi, dur, gain=1.0, rng=np.random.default_rng (6)):
    # Karplus-Strong (a harp / nylon string)
    f = midi_hz (midi); N = int (SR / f); n = secs (dur + 1.2)
    buf = rng.uniform (-1, 1, N); buf = np.convolve (buf, np.ones (9) / 9, 'same')    # a soft finger, not a pick
    out = np.zeros (n); idx = 0; prev = 0.0
    for i in range (n):
        v = buf[idx]; nv = 0.5 * (v + buf[(idx + 1) % N]) * 0.996
        out[i] = v; buf[idx] = nv; idx = (idx + 1) % N
    out[:secs (0.002)] *= np.linspace (0, 1, secs (0.002))
    return out * 0.16 * gain

def reverb (x, decay=1.8, pre=0.02, mix=1.0, damp=0.3, seed=7):
    """a small stereo FDN (8 lines, Householder), returns (L, R) of the wet signal"""
    if x.ndim == 1: x = np.stack ([x, x])
    ms = np.array ([29.7, 37.1, 41.1, 43.7, 47.9, 53.3, 59.1, 61.7]) * 1.3
    lens = (ms * 1e-3 * SR).astype (int)
    g = 10 ** (-3.0 * lens / (decay * SR))
    n = x.shape[1] + secs (decay * 1.5)
    inp = np.zeros (n); inp[secs (pre):secs (pre) + x.shape[1]] = (x[0] + x[1]) * 0.5
    # block processing: each line's output depends on its own past by at least its length (> block)
    B = int (lens.min()) - 1
    lines = [np.zeros (n + l) for l in lens]
    outL = np.zeros (n); outR = np.zeros (n)
    lp = np.zeros (8)
    M = np.eye (8) - 2.0 / 8.0
    for s0 in range (0, n, B):
        s1 = min (n, s0 + B)
        taps = np.stack ([lines[k][s0:s1] for k in range (8)])         # what comes out now (written l samples ago)
        fb = M @ taps
        for k in range (8):
            # one-pole damping across the block (approximate: per sample with a short loop is too slow in python)
            y = fb[k] * g[k]
            y = np.convolve (y, [1 - damp, damp], 'same')
            lines[k][s0 + lens[k]:s1 + lens[k]] = inp[s0:s1] * 0.35 + y
        outL[s0:s1] = taps[0] + taps[2] + taps[4] + taps[6]
        outR[s0:s1] = taps[1] + taps[3] + taps[5] + taps[7]
    return np.stack ([outL, outR]) * 0.35 * mix

def place (dst, src, t, gain=1.0, pan=0.0):
    """add a mono or stereo src into stereo dst at time t (equal-power pan for mono)"""
    i = secs (t)
    if src.ndim == 1:
        a = (pan + 1) * np.pi / 4; src = np.stack ([src * np.cos (a), src * np.sin (a)]) * np.sqrt (2)
    j = min (dst.shape[1], i + src.shape[1])
    if j > i: dst[:, i:j] += src[:, :j - i] * gain

def envelope_follow (x, att=0.005, rel=0.12):
    a = np.exp (-1 / (att * SR)); r = np.exp (-1 / (rel * SR))
    e = np.abs (x); out = np.zeros_like (e); v = 0.0
    # decimate for speed
    d = 48; ed = e[:len (e) // d * d].reshape (-1, d).max (1)
    od = np.zeros_like (ed); a2, r2 = a ** d, r ** d
    for i, s in enumerate (ed): v = a2 * v + (1 - a2) * s if s > v else r2 * v + (1 - r2) * s; od[i] = v
    out[:len (od) * d] = od.repeat (d)
    return out

def compress (x, thr_db=-18, ratio=3.0, att=0.005, rel=0.1, makeup=0.0):
    mono = x if x.ndim == 1 else x.mean (0)
    e = envelope_follow (mono, att, rel)
    lv = 20 * np.log10 (e + 1e-9)
    gr = np.where (lv > thr_db, (thr_db - lv) * (1 - 1 / ratio), 0.0)
    g = 10 ** ((gr + makeup) / 20)
    return x * g

def biquad (x, typ, f, q=0.707, gain_db=0.0):
    w = 2 * np.pi * f / SR; c = np.cos (w); al = np.sin (w) / (2 * q); A = 10 ** (gain_db / 40)
    if typ == 'hp': b = [(1 + c) / 2, -(1 + c), (1 + c) / 2]; a = [1 + al, -2 * c, 1 - al]
    elif typ == 'lp': b = [(1 - c) / 2, 1 - c, (1 - c) / 2]; a = [1 + al, -2 * c, 1 - al]
    elif typ == 'peak': b = [1 + al * A, -2 * c, 1 - al * A]; a = [1 + al / A, -2 * c, 1 - al / A]
    elif typ == 'hs':
        sq = 2 * np.sqrt (A) * al
        b = [A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq)]
        a = [(A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq]
    from scipy.signal import lfilter
    b = np.array (b) / a[0]; a = np.array (a) / a[0]
    return lfilter (b, a, x, axis=-1)

def limiter (x, ceiling_db=-1.0, release=0.08):
    c = 10 ** (ceiling_db / 20)
    peak = np.abs (x).max (0)
    # look-ahead peak hold (2 ms) and smooth release
    from scipy.ndimage import maximum_filter1d
    need = np.maximum (1.0, maximum_filter1d (peak, secs (0.002)) / c)
    g = 1.0 / need
    r = np.exp (-1 / (release * SR)); d = 32
    gd = g[:len (g) // d * d].reshape (-1, d).min (1); sm = np.zeros_like (gd); v = 1.0
    for i, s in enumerate (gd): v = s if s < v else r ** d * v + (1 - r ** d) * s; sm[i] = v
    gs = np.ones_like (g); gs[:len (sm) * d] = sm.repeat (d)
    return np.clip (x * gs, -c, c)
