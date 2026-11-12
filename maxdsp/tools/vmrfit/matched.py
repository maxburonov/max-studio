# matched (magnitude ~ analog up to Nyquist) low / high pass sections after M. Vicanek, "Matched Second Order Digital
# Filters" (2016) and the matched one-pole; a Butterworth of order N from them. Used by cutfit.py and ported to C++.
import numpy as np
def poles(w0, q):
    z = 1 / (2 * q)
    a1 = -2 * np.exp(-z * w0) * (np.cos(np.sqrt(1 - z * z) * w0) if z <= 1 else np.cosh(np.sqrt(z * z - 1) * w0))
    return a1, np.exp(-2 * z * w0)
def biquad(kind, fc, q, fs):
    w0 = 2 * np.pi * fc / fs; a1, a2 = poles(w0, q)
    A0, A1, A2 = (1 + a1 + a2) ** 2, (1 - a1 + a2) ** 2, -4 * a2
    s2 = np.sin(w0 / 2) ** 2; p0, p1 = 1 - s2, s2; p2 = 4 * p0 * p1
    R1 = (A0 * p0 + A1 * p1 + A2 * p2) * q * q
    if kind == 'lp':
        B0 = A0; B1 = (R1 - B0 * p0) / p1; b0 = .5 * (np.sqrt(B0) + np.sqrt(max(B1, 0))); b1 = np.sqrt(B0) - b0; b2 = 0.0
    else:
        b0 = np.sqrt(R1) / (4 * p1); b1 = -2 * b0; b2 = b0
    return [b0, b1, b2, 1.0, a1, a2]
def onepole(kind, fc, fs):
    # one pole and one zero with |H| = the analog one-pole's at DC, at fc (-3 dB) and at Nyquist (closed form)
    w = 2 * np.pi * fc / fs; ph = np.sin(w / 2) ** 2; x = fs / 2 / fc
    if kind == 'lp':
        hn = 1 / np.sqrt(1 + x * x); r = np.sqrt(ph * (0.5 - hn * hn) / (0.5 * (1 - ph))); a1 = (r - 1) / (r + 1)
        s, d = 1 + a1, hn * (1 - a1)
    else:
        hn = x / np.sqrt(1 + x * x); r = np.sqrt(max(ph * (hn * hn - 0.5), 1e-12) / (0.5 * (1 - ph))); a1 = (r - 1) / (r + 1)
        s, d = 0.0, hn * (1 - a1)
    return [(s + d) / 2, (s - d) / 2, 0.0, 1.0, a1, 0.0]
def butter(kind, fc, n, fs):
    sos = []
    if n % 2: sos.append(onepole(kind, fc, fs))
    for k in range(n // 2):
        q = 1 / (2 * np.cos(np.pi * (2 * k + 1 + (n % 2) * 0) / (2 * n))) if n % 2 == 0 else 1 / (2 * np.cos(np.pi * (k + 1) / n))
        sos.append(biquad(kind, fc, q, fs))
    return np.array(sos)
