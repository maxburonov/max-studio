#!/usr/bin/env python3
"""(309) A straight 4/4 recording into 6/8 feel, the way Max Studio does it (Warp Transients to 6/8 Feel):
the clip's transients (Tools::clipTransients, ported 1:1), each pulled to the nearest 1/8-triplet line
(maxdsp::QuantizeGrid, gridBeats 0.5, triplet), a warp marker per hit (Warp::warpToGrid rules), the audio stretched
between markers by the engine's own stretcher (stretch_harness, warp mode).

usage: sixeight.py IN.wav BPM START_SEC OUT_PREFIX [soloist|signalsmith] [strength]
writes OUT_PREFIX_markers.txt, OUT_PREFIX.wav, prints how far the hits are from the 6/8 (triplet) lines before / after.
"""
import sys, subprocess, math
import numpy as np
sys.path.insert(0, __file__.rsplit('/', 1)[0])
import warp_measure as w


def clip_transients(a, rate, sensitivity=0.5):
    hop = 128
    n = len(a) // hop
    fr = a[:n * hop].reshape(n, hop)
    env = np.log10(1.0e-9 + (fr * fr).sum(axis=1) / hop)
    flux = np.zeros_like(env)
    flux[1:] = np.maximum(0, env[1:] - env[:-1])
    win = 24
    mult = 2.4 + (1.2 - 2.4) * sensitivity
    floor_db = -3.5 + (-5.5 + 3.5) * sensitivity
    out, last = [], -1.0
    for i in range(1, len(flux) - 1):
        lo, hi = max(0, i - win), min(len(flux), i + win + 1)
        mean = flux[lo:hi].mean()
        if flux[i] > mean * mult + 0.12 and flux[i] >= flux[i - 1] and flux[i] > flux[i + 1] and env[i] > floor_db:
            j = i
            while j > 0 and env[j - 1] < env[j] and i - j < 8:
                j -= 1
            t = j * hop / rate
            if t - last > 0.05:
                out.append(t); last = t
    return out


def triplet_target(beat, strength=1.0, grid=0.5):
    g = grid * 2.0 / 3.0
    pair = 2 * g
    start = math.floor(beat / pair) * pair
    cands = [start, start + g, start + pair]
    best = cands[0]
    for c in cands:
        if abs(c - beat) < abs(best - beat):
            best = c
    return beat + (best - beat) * strength


def off_grid_ms(times, bpm, t0):
    """distance of each time to the nearest triplet-eighth line, ms"""
    g = 0.5 * 2.0 / 3.0
    out = []
    for t in times:
        b = (t - t0) * bpm / 60.0
        out.append(abs(b - round(b / g) * g) * 60.0 / bpm * 1000.0)
    return np.array(out)


def feel_markers(end, bpm, t0):
    """'6/8 feel by the beat': each beat's second eighth (0.5) moves to two thirds; everything between follows
    (16ths: .25 -> .333, .75 -> .833). Markers on the grid, not on hits: works on any material."""
    beat = 60.0 / bpm
    marks = [(0.0, 0.0)]
    k = 0
    while True:
        b0 = t0 + k * beat
        if b0 >= end - 0.01: break
        if b0 > 0.0: marks.append((b0, b0))
        if b0 + beat / 2 < end - 0.01: marks.append((b0 + beat / 2, b0 + beat * 2 / 3))
        k += 1
    marks.append((end, end))
    return marks


def main():
    src, bpm, t0, prefix = sys.argv[1], float(sys.argv[2]), float(sys.argv[3]), sys.argv[4]
    mode = sys.argv[5] if len(sys.argv) > 5 else 'soloist'
    strength = float(sys.argv[6]) if len(sys.argv) > 6 else 1.0
    method = sys.argv[7] if len(sys.argv) > 7 else 'hits'           # hits (quantize to triplets) | feel (whole beat) | none (tempo only)
    new_bpm = float(sys.argv[8]) if len(sys.argv) > 8 else bpm      # the project tempo it plays at
    sr, x = w.load(src)
    hits = clip_transients(x, sr)
    end = len(x) / sr
    marks, prev = [(0.0, 0.0)], -1.0
    for h in (hits if method == 'hits' else []):
        if h < 0.03 or h < t0:
            continue
        b = (h - t0) * bpm / 60.0
        tgt = t0 + triplet_target(b, strength) * 60.0 / bpm
        if tgt <= prev + 0.03:
            continue
        marks.append((h, tgt)); prev = tgt
    marks.append((end, end))
    if method == 'feel':
        marks = feel_markers(end, bpm, t0)
    if method == 'none':
        marks = [(0.0, 0.0), (end, end)]
    if new_bpm != bpm:              # the clip follows a new tempo: every output time scales by old / new
        k = bpm / new_bpm
        marks = [(a, t0 + (b - t0) * k if b >= t0 else b * k) for a, b in marks]
    with open(prefix + '_markers.txt', 'w') as f:
        for a, b in marks:
            f.write(f"{a:.6f} {b:.6f}\n")
    here = __file__.rsplit('/', 1)[0]
    subprocess.run(['/tmp/sh/stretch_harness', mode, src, prefix + '.wav', prefix + '_markers.txt'], check=True, capture_output=True)
    _, y = w.load(prefix + '.wav')
    before = off_grid_ms(w.onset_times(x, sr), bpm, t0)
    after = off_grid_ms(w.onset_times(y, sr), bpm, t0)
    step = 0.5 * 2 / 3 * 60.0 / bpm * 1000
    print(f"{len(hits)} hits, {len(marks) - 2} markers; triplet step {step:.0f} ms")
    print(f"onsets off the 6/8 lines - before: median {np.median(before):.1f} ms, 90% {np.percentile(before, 90):.1f} ms  (random would be ~{step/4:.0f} / {step*0.45:.0f})")
    print(f"                           after:  median {np.median(after):.1f} ms, 90% {np.percentile(after, 90):.1f} ms")


if __name__ == '__main__':
    main()
