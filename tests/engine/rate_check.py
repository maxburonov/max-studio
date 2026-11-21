#!/usr/bin/env python3
# How well a 44.1 kHz file is played in a 48 kHz project: the 32_rate_* renders against the exact sine.
# The 'tracktion' lines are the yardstick's plain-clip path (the engine's simplest converter), NOT what the app plays
# such clips through (measured in the app: 127 - 139 dB under the sine) - read them as that path only.
# (0.5 x sin (2 pi f t), mono source through a 0 dB fader). The error in dB under the sine, over the middle 2 s; a
# constant delay or gain difference is fitted out first (it is not a conversion error).
import numpy as np, struct, sys, os
here = os.path.dirname(os.path.abspath(__file__))
def rd(p):
    d = open(p, 'rb').read(); i = d.find(b'data'); n = struct.unpack('<I', d[i+4:i+8])[0]
    return np.frombuffer(d[i+8:i+8+n], np.float32).reshape(-1, 2).astype(np.float64)[:, 0]
for hz in (1000, 10000, 18000):
    for eng in ('tracktion', 'max'):
        p = os.path.join(here, 'out', '32_rate_%d.%s.wav' % (hz, eng))
        if not os.path.exists(p): print('%5d Hz %-9s no render' % (hz, eng)); continue
        y = rd(p)[48000:144000]; t = (np.arange(48000, 144000)) / 48000.0
        # least squares on sin / cos: the best sine of that frequency (any phase and level)
        A = np.stack([np.sin(2*np.pi*hz*t), np.cos(2*np.pi*hz*t)], 1); c, *_ = np.linalg.lstsq(A, y, rcond=None)
        fit = A @ c; amp = np.hypot(*c); delay = -np.arctan2(c[1], c[0]) / (2*np.pi*hz) * 48000
        err = 10*np.log10(np.mean(fit**2) / (np.mean((y - fit)**2) + 1e-30))
        print('%5d Hz %-9s everything that is not the sine: %6.1f dB under it; level %+.3f dB; delay %+.3f frames' % (hz, eng, err, 20*np.log10(amp/0.5), delay))
