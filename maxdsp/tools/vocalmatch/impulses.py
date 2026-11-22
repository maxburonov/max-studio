#!/usr/bin/env python3
"""New impulses (crackles) of a render against its input, each one located and classed.

    impulses.py <input.wav> <render.wav> <edit.csv> [out.csv]

Method. Each file: mono (left channel), 20 ms frames, LPC (autocorrelation, order 2 + sr/1000) on a Hann-windowed
40 ms block, the block's middle 20 ms inverse-filtered -> the residual. An impulse is a residual sample over 9 x the
RMS of the residual in the 40 ms around it (the sample's own +-1 ms left out); impulses within 5 ms are one event.
A render event is NEW when the input has no sample over its own line within 3 ms of it and the render differs
from the input there (more than -80 dBFS within 2 ms).
Classes, from edit.csv (t, hz, shift, conf per hop; hz = 0 unvoiced), looked up +-15 ms around the event:
    edge    a voiced / unvoiced border
    slip    the tracked pitch steps more than 150 c between neighbouring voiced hops
    fast    the shift changes more than 10 c between neighbouring hops
    unsure  median tracker confidence under 0.5
    moved   none of these, the shift there is over 5 c
    still   none of these, shift under 5 c (the engine should not have changed the sound)
An event can be in several of the first four; the first that holds, in that order, is its class.
"""
import sys
import numpy as np
from scipy.io import wavfile
from scipy.signal import lfilter


def read(path):
    sr, x = wavfile.read(path)
    if x.ndim > 1:
        x = x[:, 0]
    if x.dtype.kind == 'i':
        x = x.astype(np.float64) / float(np.iinfo(x.dtype).max)
    return sr, x.astype(np.float64)


def residual(x, sr):
    order = 2 + sr // 1000
    hop = int(0.02 * sr)
    win = np.hanning(2 * hop)
    out = np.zeros_like(x)
    pad = np.concatenate([np.zeros(hop // 2 + order), x, np.zeros(2 * hop)])
    for s in range(0, len(x), hop):
        blk = pad[s + order: s + order + 2 * hop] * win
        r = np.correlate(blk, blk, 'full')[len(blk) - 1: len(blk) + order]
        if r[0] < 1e-12:
            continue
        r[0] *= 1.0001
        a = np.zeros(order + 1); a[0] = 1.0; err = r[0]
        for i in range(1, order + 1):          # Levinson-Durbin
            k = -(r[i] + np.dot(a[1:i], r[i - 1:0:-1])) / err
            a[1:i + 1] = a[1:i + 1] + k * np.concatenate([a[i - 1:0:-1], [1.0]])
            err *= 1.0 - k * k
        seg = pad[s + hop // 2: s + hop // 2 + hop + order]      # the frame, with `order` samples before it
        out[s: s + hop] = lfilter(a, [1.0], seg)[order: order + min(hop, len(x) - s)]
    return out


def events(res, sr, ratio=9.0):
    n = len(res)
    w = int(0.02 * sr); g = int(0.001 * sr)
    c = np.concatenate([[0.0], np.cumsum(res * res)])
    idx = np.arange(n)
    wide = c[np.minimum(n, idx + w)] - c[np.maximum(0, idx - w)]
    own = c[np.minimum(n, idx + g)] - c[np.maximum(0, idx - g)]
    cnt = (np.minimum(n, idx + w) - np.maximum(0, idx - w)) - (np.minimum(n, idx + g) - np.maximum(0, idx - g))
    rms = np.sqrt(np.maximum(wide - own, 0.0) / np.maximum(cnt, 1))
    floor = 10 ** (-70 / 20)
    hit = np.flatnonzero(np.abs(res) > ratio * np.maximum(rms, floor))
    ev = []
    for i in hit:
        if ev and i - ev[-1][1] < int(0.005 * sr):
            if abs(res[i]) > abs(res[ev[-1][0]]):
                ev[-1][0] = i
            ev[-1][1] = i
        else:
            ev.append([i, i])
    return np.array([e[0] for e in ev], dtype=np.int64), rms, hit


def main():
    sr, x = read(sys.argv[1])
    sr2, y = read(sys.argv[2])
    assert sr == sr2
    n = min(len(x), len(y)); x = x[:n]; y = y[:n]
    ed = np.genfromtxt(sys.argv[3], delimiter=',', names=True)
    hop = ed['t'][1] - ed['t'][0]
    rx = residual(x, sr); ry = residual(y, sr)
    ex, _, hx = events(rx, sr); ey, rms, _ = events(ry, sr)
    # (against every input sample over the line, not only each event's peak: a long input event's peak can sit
    # more than 3 ms from the render's peak of the same event)
    new = [i for i in ey if len(hx) == 0 or np.min(np.abs(hx - i)) > int(0.003 * sr)]
    rows = []; counts = {}
    d = y - x
    g2 = int(0.002 * sr)
    # (where the render is the input to within -80 dBFS over the 4 ms around it, nothing was changed: not new - the
    # LPC of a 40 ms block moves a little when anything in the block does, and a sample can cross the line by that)
    new = [i for i in new if np.max(np.abs(d[max(0, i - g2): i + g2])) > 1e-4]
    for i in new:
        t = i / sr
        k0 = max(0, int((t - 0.015) / hop)); k1 = min(len(ed) - 1, int((t + 0.015) / hop) + 1)
        hz = ed['hz'][k0:k1 + 1]; sh = ed['shift'][k0:k1 + 1]; cf = ed['conf'][k0:k1 + 1]
        v = hz > 0
        cents = np.where(v, 1200 * np.log2(np.maximum(hz, 1e-9)), 0.0)
        both = v[1:] & v[:-1]
        step = np.max(np.abs(np.diff(cents))[both]) if both.any() else 0.0
        dshift = np.max(np.abs(np.diff(sh))) if len(sh) > 1 else 0.0
        kc = min(len(ed) - 1, int(round(t / hop)))
        if v.any() and not v.all():      cls = 'edge'
        elif step > 150:                 cls = 'slip'
        elif dshift > 10:                cls = 'fast'
        elif v.any() and np.median(cf[v]) < 0.5: cls = 'unsure'
        elif abs(ed['shift'][kc]) > 5:   cls = 'moved'
        else:                            cls = 'still'
        counts[cls] = counts.get(cls, 0) + 1
        a = max(0, i - g2); b = min(n, i + g2)
        rows.append((t, cls, abs(ry[i]) / max(rms[i], 1e-9), 20 * np.log10(max(np.max(np.abs(d[a:b])), 1e-9)),
                     ed['hz'][kc], ed['shift'][kc], step, dshift))
    mins = n / sr / 60.0
    print(f"{sys.argv[2]}: {n / sr:.1f} s, input events {len(ex)}, render events {len(ey)}, new {len(new)} "
          f"({len(new) / mins:.2f} per minute)")
    for c in ('edge', 'slip', 'fast', 'unsure', 'moved', 'still'):
        if c in counts:
            print(f"  {c:7s} {counts[c]:4d}  ({counts[c] / mins:.2f} per minute)")
    if len(sys.argv) > 4:
        with open(sys.argv[4], 'w') as f:
            f.write("t,class,ratio,diff_peak_db,hz,shift,pitch_step,shift_step\n")
            for r in rows:
                f.write(f"{r[0]:.4f},{r[1]},{r[2]:.1f},{r[3]:.1f},{r[4]:.1f},{r[5]:.1f},{r[6]:.0f},{r[7]:.1f}\n")


if __name__ == '__main__':
    main()
