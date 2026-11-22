#!/usr/bin/env python3
"""Melismas: how close the render's pitch is to the reference's shape in the ornaments, and why not where it is not.

    melisma.py <dir of `vocalmatch_gen real`>

Reads frames.csv (t, user, ref, orn: the ornament's target per 10 ms, 0 = none), after.csv (the render's own pitch),
edit.csv (the shift per 5 ms) and notes.csv (each note's decision). Over the frames that are in an ornament and voiced
before and after:
  - the distance to the target before and after (median, 90th percentile, share over 50 c), all frames and without
    the notes kept as sung on purpose (there the ornament is not applied by design);
  - the frames still over 50 c, by cause: the note was kept; the shift was at its speed limit within 15 ms; the
    ornament covers under half of the note (left to the note's tuning); the shift was as wanted but the render is
    elsewhere (engine / tracker); other.
"""
import sys
import numpy as np

d = sys.argv[1]
fr = np.genfromtxt(d + '/frames.csv', delimiter=',', names=True)
af = np.genfromtxt(d + '/after.csv', delimiter=',', names=True)
ed = np.genfromtxt(d + '/edit.csv', delimiter=',', names=True)
nt = np.genfromtxt(d + '/notes.csv', delimiter=',', names=True, dtype=None, encoding=None)
t = fr['t']
k5 = np.minimum(len(ed) - 1, np.round(t / (ed['t'][1] - ed['t'][0])).astype(int))
ka = np.minimum(len(af) - 1, np.round(t / (af['t'][1] - af['t'][0])).astype(int))
u = fr['user']; o = fr['orn']; a = af['cents'][ka]; sh = ed['shift'][k5]
step = np.abs(np.diff(ed['shift']))
lim = np.percentile(step, 99.9) - 0.1 if len(step) else 0.0          # the speed limit shows as the commonest largest step
atlim = np.zeros(len(ed), bool); atlim[1:] = step >= lim; atlim[:-1] |= step >= lim
sl = np.array([atlim[max(0, k - 3):k + 4].any() for k in k5])
dec = np.array(['none'] * len(t), dtype=object); frac = np.zeros(len(t))
for n in nt:
    m = (t >= n['start']) & (t <= n['end'])
    if m.any():
        dec[m] = n['decision']; frac[m] = np.mean(o[m] != 0)
m = (o != 0) & (u > 0) & (a > 0)
want = o - u; err = np.abs(a - o); before = np.abs(u - o)


def line(name, mm):
    print(f"  {name}: {mm.sum()} frames ({mm.sum() * (t[1] - t[0]):.1f} s); before median {np.median(before[mm]):.1f} c -> "
          f"after {np.median(err[mm]):.1f} c; 90th percentile {np.percentile(before[mm], 90):.0f} -> {np.percentile(err[mm], 90):.0f} c; "
          f"over 50 c {100 * np.mean(before[mm] > 50):.1f} -> {100 * np.mean(err[mm] > 50):.1f} %")


print(d)
line('all ornament frames', m)
line('without notes kept on purpose', m & (dec != 'kept'))
bad = m & (err > 50)
kept = bad & (dec == 'kept')
rest = bad & ~kept
follow = rest & (np.abs(sh - want) <= 30)
slew = rest & ~follow & sl
part = rest & ~follow & ~sl & (frac < 0.5)
other = rest & ~follow & ~slew & ~part
print(f"  still over 50 c: {bad.sum()} frames - kept on purpose {kept.sum()}, shift at its speed limit {slew.sum()}, "
      f"ornament under half of the note {part.sum()}, shift as wanted but render elsewhere {follow.sum()}, other {other.sum()}")
