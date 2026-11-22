#!/usr/bin/env python3
"""How far a voice's steady parts are from the scale: the falsh a listener hears on held notes.

    steady.py <pitch.csv> <tuning cents> [column]

pitch.csv: t,cents per frame (0 = unvoiced) - `after.csv` of `vocalmatch_gen real` (the render's own pitch) or
frames.csv (column `user`: the vocal before). Method: every 200 ms stretch (stepped by 100 ms) that is voiced
throughout and whose pitch stays within 15 c (standard deviation) is a steady stretch; its mean is compared with the
nearest semitone of the song's tuning (the tool's "tuning" line). Printed: the median distance, the share over 10,
15 and 25 c, and the share inside the listeners' window of the study (-10 .. +15 c).
"""
import sys
import numpy as np

d = np.genfromtxt(sys.argv[1], delimiter=',', names=True)
tuning = float(sys.argv[2])
col = sys.argv[3] if len(sys.argv) > 3 else 'cents'
t = d['t']; c = d[col]
hop = t[1] - t[0]
w = int(round(0.2 / hop)); step = max(1, int(round(0.1 / hop)))
off = []
for i in range(0, len(c) - w, step):
    seg = c[i:i + w]
    if (seg <= 0).any() or seg.std() > 15.0:
        continue
    m = seg.mean() - tuning
    off.append(m - 100.0 * round(m / 100.0))
off = np.array(off)
a = np.abs(off)
print(f"{sys.argv[1]}: {len(off)} steady stretches ({len(off) * 0.1:.0f} s); off the scale median {np.median(a):.1f} c, "
      f"over 10 c {100 * np.mean(a > 10):.1f} %, over 15 c {100 * np.mean(a > 15):.1f} %, over 25 c {100 * np.mean(a > 25):.1f} %; "
      f"inside -10..+15 c {100 * np.mean((off >= -10) & (off <= 15)):.1f} %")
