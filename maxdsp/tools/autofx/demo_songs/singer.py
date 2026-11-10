# A small singing synthesizer for the Auto FX demos (our own code; formant synthesis after the published method:
# D. Klatt, "Software for a cascade/parallel formant synthesizer", JASA 67, 1980 - here as additive harmonics weighted
# by a cascade of formant resonances, plus shaped noise for breath and consonants).
#
# A song is a list of syllables: (onset consonants, vowel or vowels, coda consonants, notes); a note is (start beat,
# length in beats, MIDI pitch). The singer places onset consonants just before the beat (the vowel lands on it),
# scoops into a note from under it, glides between notes of one syllable, adds vibrato on long notes, a slow drift,
# jitter / shimmer and breath. Not a human voice - a clean synthetic singer with exact tempo, key and words.
import numpy as np

SR = 48000
HOP = 0.005                                # frame grid for the envelopes

# formants (Hz) and bandwidths for the vowels (adult, a little brighter than the male averages)
V = {
    'a':  ([750, 1220, 2600, 3400, 4200], [90, 110, 160, 250, 300]),
    'ae': ([690, 1800, 2600, 3400, 4200], [90, 110, 160, 250, 300]),
    'e':  ([560, 1900, 2650, 3400, 4200], [80, 110, 160, 250, 300]),
    'i':  ([300, 2350, 3050, 3700, 4400], [60, 100, 160, 250, 300]),
    'o':  ([560,  900, 2550, 3400, 4200], [80, 100, 160, 250, 300]),
    'u':  ([330,  880, 2350, 3300, 4200], [60, 100, 160, 250, 300]),
    'uh': ([620, 1250, 2550, 3400, 4200], [90, 110, 160, 250, 300]),    # "love", "but"
    'er': ([480, 1350, 1700, 3300, 4200], [80, 110, 140, 250, 300]),    # "-er", "word"
    'schwa': ([520, 1500, 2550, 3400, 4200], [90, 120, 170, 250, 300]),
    'ih': ([420, 2000, 2650, 3500, 4300], [70, 110, 160, 250, 300]),    # "in", "is"
    'oo': ([420, 1050, 2400, 3300, 4200], [70, 100, 160, 250, 300]),    # "good"
    'aw': ([650,  950, 2550, 3400, 4200], [90, 100, 160, 250, 300]),    # "all", "Lord"
}
# voiced consonants as formant targets with a level (dB) and how long they last (s)
C_VOICED = {
    'm': ([270, 1100, 2300, 3300, 4200], [60, 200, 250, 300, 300], -12, 0.07),
    'n': ([270, 1700, 2600, 3400, 4200], [60, 200, 250, 300, 300], -11, 0.06),
    'ng': ([270, 2200, 2700, 3400, 4200], [60, 200, 250, 300, 300], -11, 0.07),
    'l': ([380, 1250, 2800, 3500, 4200], [70, 150, 200, 300, 300], -5, 0.06),
    'r': ([450, 1200, 1600, 3200, 4200], [80, 120, 150, 300, 300], -4, 0.06),
    'w': ([320,  700, 2300, 3300, 4200], [60, 100, 200, 300, 300], -5, 0.06),
    'y': ([290, 2250, 3000, 3600, 4300], [60, 120, 200, 300, 300], -5, 0.05),
    'v': ([300, 1400, 2500, 3400, 4200], [80, 200, 300, 300, 300], -14, 0.05),
    'dh': ([300, 1600, 2600, 3400, 4200], [80, 200, 300, 300, 300], -14, 0.04),
    'z': ([300, 1700, 2600, 3400, 4200], [80, 200, 300, 300, 300], -16, 0.07),
    'j': ([300, 2100, 2800, 3500, 4200], [80, 200, 300, 300, 300], -14, 0.05),
}
# noise consonants: band (Hz), level (dB, re a full vowel), length (s), voiced stop (a closure before the burst)
C_NOISE = {
    's':  ((4500, 11000), -18, 0.10, False), 'sh': ((2000, 6500), -17, 0.10, False), 'f': ((1500, 9000), -28, 0.08, False),
    'th': ((2500, 9000), -30, 0.07, False),  'h': ((500, 5000), -28, 0.06, False),
    't':  ((3000, 8000), -18, 0.025, False), 'k': ((1500, 4000), -18, 0.03, False),  'p': ((600, 3000), -20, 0.02, False),
    'ch': ((2000, 7000), -17, 0.07, False),  'ts': ((4000, 10000), -17, 0.09, False),
    'd':  ((2500, 6000), -24, 0.015, True),  'g': ((1200, 3500), -24, 0.02, True),   'b': ((500, 2500), -26, 0.015, True),
    'z':  ((4500, 10000), -24, 0.06, False),
    'v':  ((1500, 8000), -32, 0.05, False),  'dh': ((2500, 8000), -34, 0.04, False), 'j': ((2000, 6500), -22, 0.05, False),
}

def tract_db (freqs, F, B):
    """cascade of formant resonators (normalised to 0 dB at DC), dB at each frequency"""
    f = np.asarray (freqs, dtype=np.float64)
    out = np.zeros_like (f)
    for Fk, Bk in zip (F, B):
        b2 = (Bk / 2.0) ** 2
        h = (Fk * Fk + b2) / np.sqrt (((f - Fk) ** 2 + b2) * ((f + Fk) ** 2 + b2))
        out += 20 * np.log10 (h + 1e-12)
    return out

class Song:
    def __init__ (self, bpm, beats_per_bar=4, first_beat=1.0, voice_shift=1.0, bright=0.0, breath=-32.0, vib_cents=45.0, seed=1):
        self.bpm, self.bpb, self.first, self.shift, self.bright, self.breath, self.vib, self.seed = bpm, beats_per_bar, first_beat, voice_shift, bright, breath, vib_cents, seed
        self.syl = []                      # (onset, vowels, coda, notes, gain dB)
        self.breaths = []                  # where a breath (in) ends - just before a line
    def beat (self, b): return self.first + b * 60.0 / self.bpm
    def add (self, onset, vowels, coda, notes, gain=0.0, end=False):
        if isinstance (vowels, str): vowels = [vowels]
        if end:                             # the line's last syllable: it stops early, a breath comes before the next line
            b0, ln, m = notes[-1]; cut = max (0.45, 0.18 * self.bpm / 60.0)
            notes = notes[:-1] + [(b0, max (0.3, ln - cut), m)]
            self.breaths.append (self.beat (b0 + ln) - 0.05)
        self.syl.append ((onset, vowels, coda, notes, gain))

    def render (self, length=None):
        rng = np.random.default_rng (self.seed)
        end = max (self.beat (n[0] + n[1]) for s in self.syl for n in s[3]) + 1.5
        length = length or end
        nf = int (length / HOP) + 2
        # per frame: f0 (Hz, 0 = none), formants, voicing level (dB), noise spectrum (band lo, hi, dB)
        f0 = np.zeros (nf); av = np.full (nf, -120.0)
        FF = np.tile (np.array (V['schwa'][0], float), (nf, 1)); BB = np.tile (np.array (V['schwa'][1], float), (nf, 1))
        noise = []                          # (t0, t1, lo, hi, dB, shape: 'flat' / 'burst')
        target_cents = np.full (nf, np.nan)
        def fr (t): return int (round (t / HOP))
        for tb in self.breaths:            # an in-breath: soft, wide noise shaped like an open "h", 0.28 s
            noise.append ((tb - 0.30, tb - 0.02, 600, 5000, -34.0, 'flat'))
        prev_end_pitch = None
        for si, (onset, vowels, coda, notes, gain) in enumerate (self.syl):
            t_on = self.beat (notes[0][0]); t_off = self.beat (notes[-1][0] + notes[-1][1])
            nxt = self.beat (self.syl[si + 1][3][0][0]) if si + 1 < len (self.syl) else t_off + 1.0
            legato = nxt - t_off < 0.02
            # onset consonants before the beat (the vowel on it), backwards from t_on
            t = t_on
            seq = []
            for c in reversed (onset):
                d = C_VOICED[c][3] if c in C_VOICED else C_NOISE[c][2] + (0.035 if C_NOISE[c][3] else 0.0)
                seq.append ((c, t - d, t)); t -= d
            for c, a, b in reversed (seq):
                if c in C_VOICED:
                    F, Bw, lvl, _ = C_VOICED[c]
                    for k in range (fr (a), fr (b)):
                        FF[k] = F; BB[k] = Bw; av[k] = gain + lvl; f0[k] = -1     # pitch filled below
                    if c in C_NOISE:                       # voiced fricatives: some noise too
                        lo, hi = C_NOISE[c][0]; noise.append ((a, b, lo, hi, gain + C_NOISE[c][1], 'flat'))
                else:
                    (lo, hi), lvl, d, voiced_stop = C_NOISE[c]
                    if voiced_stop:
                        for k in range (fr (a), fr (a + 0.035)): av[k] = gain - 26; f0[k] = -1; FF[k] = V['schwa'][0]
                        noise.append ((b - d, b, lo, hi, gain + lvl, 'burst'))
                    else:
                        noise.append ((a, b, lo, hi, gain + lvl, 'burst' if d < 0.04 else 'flat'))
            # coda consonants at the note's end
            coda_len = sum ((C_VOICED[c][3] if c in C_VOICED else C_NOISE[c][2]) for c in coda)
            v_end = t_off - (coda_len if coda else 0.0) - (0.0 if legato or coda else 0.04)
            # the vowel(s): a diphthong moves from the first to the second over the last 35 % of the vowel
            k0, k1 = fr (t_on), fr (v_end)
            for k in range (k0, max (k0 + 1, k1)):
                u = (k - k0) / max (1, k1 - k0)
                if len (vowels) == 1: F, Bw = V[vowels[0]]
                else:
                    w = np.clip ((u - 0.65) / 0.35, 0, 1)
                    F = (1 - w) * np.array (V[vowels[0]][0]) + w * np.array (V[vowels[1]][0]); Bw = V[vowels[0]][1]
                FF[k] = F; BB[k] = Bw; av[k] = gain; f0[k] = -1
            t = v_end
            for c in coda:
                if c in C_VOICED:
                    F, Bw, lvl, d = C_VOICED[c]
                    for k in range (fr (t), fr (t + d)): FF[k] = F; BB[k] = Bw; av[k] = gain + lvl; f0[k] = -1
                    if c in C_NOISE: lo, hi = C_NOISE[c][0]; noise.append ((t, t + d, lo, hi, gain + C_NOISE[c][1], 'flat'))
                else:
                    (lo, hi), lvl, d, vs = C_NOISE[c]
                    noise.append ((t, t + d, lo, hi, gain + lvl, 'burst' if d < 0.04 else 'flat'))
                t += (C_VOICED[c][3] if c in C_VOICED else C_NOISE[c][2])
            # the pitch: each note's own, glides of 45 ms between notes of one syllable (a melisma), a scoop into the
            # first note from 60 cents under (or a glide from the last pitch when sung legato)
            for ni, (b0, ln, midi) in enumerate (notes):
                a, b = self.beat (b0), self.beat (b0 + ln)
                for k in range (fr (a) if ni else fr (t_on) - fr (0.08), fr (b) + 1):
                    if 0 <= k < nf: target_cents[k] = midi * 100.0
            prev_end_pitch = notes[-1][2]
        # the pitch curve: fill the consonant frames from the nearest target, then glides, scoops, vibrato, drift
        tc = target_cents.copy()
        idx = np.where (~np.isnan (tc))[0]
        filled = np.interp (np.arange (nf), idx, tc[idx]) if len (idx) else np.zeros (nf)
        # smooth transitions (45 ms) - a singer's legato
        k = int (0.045 / HOP); ker = np.hanning (2 * k + 1); ker /= ker.sum()
        cents = np.convolve (np.pad (filled, k, mode='edge'), ker, 'valid')
        # scoops: at each syllable start, from -60 cents, 70 ms
        for (onset, vowels, coda, notes, gain) in self.syl:
            k0 = fr (self.beat (notes[0][0]))
            for j in range (int (0.07 / HOP)):
                if 0 <= k0 + j < nf: cents[k0 + j] -= 60.0 * (1 - j / (0.07 / HOP)) ** 2
            # vibrato on notes of 0.45 s and more, after 0.25 s, rising over 0.3 s; the rate drifts a little
            for (b0, ln, midi) in notes:
                a, b = self.beat (b0), self.beat (b0 + ln)
                if b - a < 0.45: continue
                rate = 5.2 + rng.uniform (-0.3, 0.4)
                for kk in range (fr (a + 0.25), fr (b)):
                    if 0 <= kk < nf:
                        tt = kk * HOP - a - 0.25
                        cents[kk] += self.vib * min (1.0, tt / 0.3) * np.sin (2 * np.pi * rate * tt)
        drift = np.convolve (rng.normal (0, 1, nf), np.hanning (81) / np.hanning (81).sum(), 'same') * 25.0
        cents += drift
        hz = 440.0 * 2 ** ((cents - 6900.0) / 1200.0)
        voiced = f0 != 0
        # level smoothing (10 ms)
        avs = np.convolve (np.pad (np.where (voiced, av, -120.0), 2, mode='edge'), np.ones (5) / 5, 'valid')
        FFs = np.array ([np.convolve (np.pad (FF[:, i], 4, mode='edge'), np.hanning (9) / np.hanning (9).sum(), 'valid') for i in range (5)]).T
        FFs *= self.shift
        # ---- harmonics
        n = int (length * SR)
        tt = np.arange (n) / SR
        hz_s = np.interp (tt, np.arange (nf) * HOP, hz)
        jit = 1.0 + 0.003 * np.convolve (rng.normal (0, 1, n // 64 + 2), np.ones (3) / 3, 'same').repeat (64)[:n]
        hz_s *= jit
        phase = 2 * np.pi * np.cumsum (hz_s) / SR
        out = np.zeros (n)
        av_lin = 10 ** (np.interp (tt, np.arange (nf) * HOP, avs) / 20.0)
        shimmer = 1.0 + 0.04 * np.convolve (rng.normal (0, 1, n // 96 + 2), np.ones (4) / 4, 'same').repeat (96)[:n]
        fmax = 9000.0
        H = int (fmax / max (60.0, hz.min()))
        Hmax = min (H, 70)
        frames_t = np.arange (nf) * HOP
        for h in range (1, Hmax + 1):
            fh = hz * h
            valid = fh < fmax
            if not valid.any(): break
            # source: -6 dB/octave (glottal -12 + radiation +6), a singer's formant at 2.8-3.2 kHz, brightness
            src = -6.0 * np.log2 (h) + self.bright * np.log2 (h) / 4.0
            sing_f = 6.0 * np.exp (-((fh - 3000 * self.shift) / 450.0) ** 2)
            # the higher poles a 5-formant cascade leaves out (Klatt's correction) and some air: +5 dB/octave over 3 kHz
            sing_f = sing_f + 5.0 * np.log2 (np.maximum (fh, 3000.0) / 3000.0)
            # vectorised tract response per frame
            b2 = (BB / 2.0) ** 2
            num = FFs * FFs + b2
            den = np.sqrt (((fh[:, None] - FFs) ** 2 + b2) * ((fh[:, None] + FFs) ** 2 + b2))
            amp_db = (20 * np.log10 (num / den + 1e-12)).sum (1) + src + sing_f
            amp_db[~valid] = -200
            a = 10 ** (np.interp (tt, frames_t, amp_db) / 20.0)
            out += a * np.sin (h * phase)
        out *= av_lin * shimmer
        # ---- noise: breath (the vowel's envelope, low level) and the consonants, by STFT shaping
        N, hop = 1024, 256
        white = rng.normal (0, 1, n + N)
        nfr = (n + N) // hop
        freqs = np.fft.rfftfreq (N, 1 / SR)
        win = np.hanning (N)
        noise_out = np.zeros (n + N)
        # the vowel's tract at each STFT frame, for the breath
        for q in range (nfr - N // hop):
            s0 = q * hop; tc_ = (s0 + N / 2) / SR
            kf = min (nf - 1, int (tc_ / HOP))
            seg = white[s0:s0 + N] * win
            S = np.fft.rfft (seg)
            mag_db = np.full (len (freqs), -200.0)
            if voiced[kf] and avs[kf] > -60:
                mag_db = tract_db (freqs, FFs[kf], BB[kf] * 1.5) + avs[kf] + self.breath + 6.0 * np.log10 (np.maximum (freqs, 300) / 300.0) - 6.0
            for (a, b, lo, hi, lvl, shape) in noise:
                if a <= tc_ <= b:
                    u = (tc_ - a) / max (1e-3, b - a)
                    env = np.sin (np.pi * u) ** 0.6 if shape == 'flat' else np.exp (-3.0 * u)
                    band = -12.0 * (np.abs (np.log2 ((freqs + 1) / np.sqrt (lo * hi))) / (0.5 * np.log2 (hi / lo))) ** 4
                    m2 = lvl + band + 20 * np.log10 (env + 1e-6)
                    mag_db = np.maximum (mag_db, m2)
            S *= 10 ** (mag_db / 20.0) / np.sqrt (N / 2)
            noise_out[s0:s0 + N] += np.fft.irfft (S) * win
        out += noise_out[:n] * 2.0
        # normalise the voice to -3 dBFS peak
        out /= np.abs (out).max() + 1e-9
        return (out * 0.7).astype (np.float32)
