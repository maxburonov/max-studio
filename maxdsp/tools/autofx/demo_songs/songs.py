# The two Auto FX demo songs (2026-11-10, the user: "make a good voice yourself and send it with our FX - one upbeat
# and one classic English song; the tempo and key are exact then; show the function's full power").
# Both are traditional songs in the public domain (melody and words): "When the Saints Go Marching In" (spiritual,
# 19th century) and "Greensleeves" (English, 16th century). The arrangements, the voice and every sound are ours.
#
#   python3 songs.py <out_dir> <afxdemo binary>
import sys, os, subprocess, json, numpy as np
sys.path.insert (0, os.path.dirname (os.path.abspath (__file__)))
import singer, backing as bk
SR = 48000

def wav24 (path, L, R):
    import wave
    y = np.clip (np.stack ([L, R], 1), -1, 1); y = np.round (y * (2 ** 23 - 1)).astype (np.int32).reshape (-1)
    b = np.zeros ((y.size, 3), np.uint8); b[:, 0] = y & 255; b[:, 1] = (y >> 8) & 255; b[:, 2] = (y >> 16) & 255
    w = wave.open (path, 'wb'); w.setnchannels (2); w.setsampwidth (3); w.setframerate (SR); w.writeframes (b.tobytes()); w.close()
def readwav (path):
    import wave
    w = wave.open (path); n = w.getnframes(); ch = w.getnchannels(); sw = w.getsampwidth(); d = w.readframes (n)
    if sw == 2: x = np.frombuffer (d, '<i2') / 32768.0
    elif sw == 3:
        a = np.frombuffer (d, np.uint8).reshape (-1, 3).astype (np.int32); v = a[:, 0] | (a[:, 1] << 8) | (a[:, 2] << 16); x = np.where (v >= 1 << 23, v - (1 << 24), v) / float (1 << 23)
    else: x = np.frombuffer (d, '<f4').astype (np.float64)
    return x.reshape (-1, ch).T

# ---------------------------------------------------------------- When the Saints (D major, 132 BPM, 4/4)
def saints():
    bpm, first = 132.0, 0.5
    s = singer.Song (bpm, 4, first, voice_shift=1.12, bright=2.0, breath=-30.0, vib_cents=40.0, seed=11)
    D4, E4, Fs4, G4, A4, B4, D5 = 62, 64, 66, 67, 69, 71, 74
    def chorus (B, up=0):
        n = lambda m: m + up
        s.add ([], 'o', [], [(B + 1, 1, n (D4))]); s.add (['w'], 'e', ['n'], [(B + 2, 1, n (Fs4))]); s.add (['dh'], 'schwa', [], [(B + 3, 1, n (G4))])
        s.add (['s'], ['e', 'i'], ['n', 'ts'], [(B + 4, 4, n (A4))], 1.5, True)
        s.add (['g'], ['o', 'u'], [], [(B + 9, 1, n (D4))]); s.add (['m'], 'a', ['r'], [(B + 10, 1, n (Fs4))]); s.add (['ch'], 'ih', ['ng'], [(B + 11, 1, n (G4))])
        s.add ([], 'ih', ['n'], [(B + 12, 4, n (A4))], 1.0, True)
        s.add ([], 'o', [], [(B + 17, 1, n (D4))]); s.add (['w'], 'e', ['n'], [(B + 18, 1, n (Fs4))]); s.add (['dh'], 'schwa', [], [(B + 19, 1, n (G4))])
        s.add (['s'], ['e', 'i'], ['n', 'ts'], [(B + 20, 2, n (A4))], 1.5); s.add (['g'], ['o', 'u'], [], [(B + 22, 2, n (Fs4))])
        s.add (['m'], 'a', ['r'], [(B + 24, 2, n (D4))]); s.add (['ch'], 'ih', ['ng'], [(B + 26, 2, n (Fs4))]); s.add ([], 'ih', ['n'], [(B + 28, 4, n (E4))], 0.0, True)
        s.add ([], 'o', [], [(B + 33, 1, n (Fs4))]); s.add (['l'], 'aw', ['r', 'd'], [(B + 34, 1, n (Fs4))]); s.add ([], ['a', 'i'], [], [(B + 35, 1, n (E4))])
        s.add (['w'], 'aw', ['n'], [(B + 36, 3, n (D4))]); s.add (['t'], 'u', [], [(B + 39, 1, n (D4))]); s.add (['b'], 'i', [], [(B + 40, 2, n (Fs4))])
        s.add ([], 'ih', ['n'], [(B + 42, 1, n (A4))]); s.add (['dh'], 'ae', ['t'], [(B + 43, 1, n (A4))])
        s.add (['n'], 'uh', ['m'], [(B + 44, 2, n (G4))], 1.0); s.add (['b'], 'er', [], [(B + 46, 2, n (G4))], 0.0, True)
        s.add (['w'], 'e', ['n'], [(B + 50, 1, n (Fs4))]); s.add (['dh'], 'schwa', [], [(B + 51, 1, n (G4))])
        s.add (['s'], ['e', 'i'], ['n', 'ts'], [(B + 52, 2, n (A4))], 1.5); s.add (['g'], ['o', 'u'], [], [(B + 54, 2, n (Fs4))])
        s.add (['m'], 'a', ['r'], [(B + 56, 2, n (D4))]); s.add (['ch'], 'ih', ['ng'], [(B + 58, 2, n (E4))])
        s.add ([], 'ih', ['n'], [(B + 60, 2, n (D4)), (B + 62, 2, n (D4))], 1.0, True)
    chorus (8); chorus (72)
    # the last "in": up to the high D, a singer's ending
    s.syl[-1] = ([], ['ih'], ['n'], [(132, 1, D4), (133, 1, Fs4), (134, 2, A4), (136, 6, D5)], 2.0)
    total_beats = 146
    voice = s.render (first + total_beats * 60 / bpm)
    # ---- backing: drums, bass, piano on the off-beats (a gospel shuffle feel, straight 8ths), claps on 2 and 4
    n = len (voice); mix = np.zeros ((2, n)); drums = np.zeros ((2, n))
    beat = lambda b: first + b * 60 / bpm
    chords = ['D', 'D', 'D', 'D', 'D', 'D', 'A7', 'A7', 'D', 'D7', 'G', 'G', 'D', 'A7', 'D', 'D']
    notes = {'D': [62, 66, 69], 'D7': [62, 66, 69, 72], 'G': [62, 67, 71], 'A7': [61, 64, 67, 69]}
    roots = {'D': 38, 'D7': 38, 'G': 43, 'A7': 45}
    for bar in range (36):
        b0 = bar * 4
        if b0 >= total_beats - 2: break
        intro = bar < 2
        ch = chords[(bar - 2) % 16] if bar >= 2 else 'D'
        if bar >= 34: ch = 'D'
        for q in range (4):
            t = beat (b0 + q)
            bk.place (drums, bk.kick (0.9), t) if q in (0, 2) or (bar >= 18 and q == 3 and bar % 4 == 3) else None
            if q in (1, 3): bk.place (drums, bk.snare (0.55), t); bk.place (drums, bk.clap (0.5 if bar >= 2 else 0.0), t, pan=0.1)
            for e8 in (0, 0.5): bk.place (drums, bk.hat (0.6 if e8 else 0.9, open_=(e8 and q == 3)), beat (b0 + q + e8), pan=0.35)
            if not intro:
                bk.place (mix, bk.bass_note (roots[ch] + (7 if q == 2 else 0), 0.42, 1.0), t)
                for m in notes[ch]: bk.place (mix, bk.piano_note (m, 0.2, 0.9), beat (b0 + q + 0.5), pan=-0.25)
    mix += drums * 0.9
    room = bk.reverb (mix * 0.5, decay=1.2, pre=0.01)
    mix = mix + room[:, :n] * 0.35
    return dict (name='When the Saints', voice=voice, backing=mix, bpm=bpm, first=first, bpb=4, key=(2, 0),
                 style=1, settings=dict (AFX_DENS=0.95, AFX_UNDER=0.75, AFX_START=0.6, AFX_FILL=1.0, AFX_VARIETY=5,
                                         AFX_UVARIETY=3, AFX_PUMP=0.55, AFX_WASH=0.6), seed=21)

# ---------------------------------------------------------------- Greensleeves (A minor, 3/4, 92 BPM)
def greensleeves():
    bpm, first = 92.0, 0.5
    s = singer.Song (bpm, 3, first, voice_shift=1.16, bright=0.0, breath=-27.0, vib_cents=50.0, seed=23)
    E4, Fs4, G4, Gs4, A4, B4, C5, D5, E5, F5, Fs5, G5 = 64, 66, 67, 68, 69, 71, 72, 74, 76, 77, 78, 79
    B = 9
    # verse
    s.add ([], 'schwa', [], [(B - 1, 1, A4)]); s.add (['l'], 'a', ['s'], [(B, 2, C5)]); s.add (['m'], ['a', 'i'], [], [(B + 2, 1, D5)])
    s.add (['l'], 'uh', ['v'], [(B + 3, 1.5, E5)], 1.0); s.add (['y'], 'u', [], [(B + 4.5, 0.5, F5)]); s.add (['d'], 'u', [], [(B + 5, 1, E5)])
    s.add (['m'], 'i', [], [(B + 6, 2, D5)]); s.add (['r'], 'aw', ['ng'], [(B + 8, 1, B4)], 0.0, True)
    s.add (['t'], 'u', [], [(B + 9, 1.5, G4)]); s.add (['k'], 'ae', ['s', 't'], [(B + 10.5, 0.5, A4)]); s.add (['m'], 'i', [], [(B + 11, 1, B4)])
    s.add ([], 'aw', ['f'], [(B + 12, 2, C5)]); s.add (['d'], 'ih', ['s'], [(B + 14, 1, A4)])
    s.add (['k'], 'er', [], [(B + 15, 1.5, A4)]); s.add (['ch'], 'schwa', ['s'], [(B + 16.5, 0.5, Gs4)])
    s.add (['l'], 'i', [], [(B + 17, 1, A4), (B + 18, 2, B4), (B + 20, 1, Gs4), (B + 21, 2, E4)], -1.0, True)
    s.add ([], 'ae', ['n', 'd'], [(B + 23, 1, A4)]); s.add ([], ['a', 'i'], [], [(B + 24, 2, C5)]); s.add (['h'], 'ae', ['v'], [(B + 26, 1, D5)])
    s.add (['l'], 'uh', ['v', 'd'], [(B + 27, 1.5, E5)], 1.0); s.add (['y'], 'u', [], [(B + 28.5, 0.5, F5)]); s.add (['w'], 'e', ['l'], [(B + 29, 1, E5)])
    s.add ([], 'ae', ['n'], [(B + 30, 2, D5)]); s.add (['l'], 'aw', ['ng'], [(B + 32, 1, B4)], 0.0, True)
    s.add (['d'], 'ih', [], [(B + 33, 1.5, G4)]); s.add (['l'], ['a', 'i'], [], [(B + 34.5, 0.5, A4)]); s.add (['t'], 'ih', ['ng'], [(B + 35, 1, B4)])
    s.add ([], 'ih', ['n'], [(B + 36, 1.5, C5)]); s.add (['y'], 'aw', ['r'], [(B + 37.5, 0.5, B4)]); s.add (['k'], 'uh', ['m'], [(B + 38, 1, A4)])
    s.add (['p'], 'schwa', [], [(B + 39, 1.5, Gs4)]); s.add (['n'], 'i', [], [(B + 40.5, 0.5, Fs4), (B + 41, 1, Gs4), (B + 42, 3, A4)], -1.0, True)
    # chorus
    def ch1 (C):
        s.add (['g', 'r'], 'i', ['n'], [(C, 3, G5)], 2.0); s.add (['s', 'l'], 'i', ['v', 'z'], [(C + 3, 1.5, G5)], 1.0)
        s.add (['w'], 'uh', ['z'], [(C + 4.5, 0.5, Fs5)]); s.add ([], 'aw', ['l'], [(C + 5, 1, E5)])
        s.add (['m'], ['a', 'i'], [], [(C + 6, 2, D5)]); s.add (['j'], ['o', 'i'], [], [(C + 8, 1, B4)], 0.0, True)
    ch1 (B + 48)
    C = B + 48
    s.add (['g', 'r'], 'i', ['n'], [(C + 9, 1.5, G4)]); s.add (['s', 'l'], 'i', ['v', 'z'], [(C + 10.5, 0.5, A4)]); s.add (['w'], 'uh', ['z'], [(C + 11, 1, B4)])
    s.add (['m'], ['a', 'i'], [], [(C + 12, 2, C5)]); s.add (['d'], 'ih', [], [(C + 14, 1, A4)])
    s.add (['l'], ['a', 'i'], ['t'], [(C + 15, 1.5, A4), (C + 16.5, 0.5, Gs4), (C + 17, 1, A4), (C + 18, 2, B4), (C + 20, 1, Gs4), (C + 21, 3, E4)], 0.5, True)
    D = C + 24
    # "Greensleeves was my heart of gold, and who but my lady Greensleeves"
    s.add (['g', 'r'], 'i', ['n'], [(D, 3, G5)], 2.0); s.add (['s', 'l'], 'i', ['v', 'z'], [(D + 3, 1.5, G5)], 1.0)
    s.add (['w'], 'uh', ['z'], [(D + 4.5, 0.5, Fs5)]); s.add (['m'], ['a', 'i'], [], [(D + 5, 1, E5)])
    s.add (['h'], 'a', ['t'], [(D + 6, 2, D5)], 1.0); s.add ([], 'uh', ['v'], [(D + 8, 1, B4)])
    s.add (['g'], 'o', ['l', 'd'], [(D + 9, 1.5, G4), (D + 10.5, 0.5, A4), (D + 11, 1, B4)], 0.5, True)
    s.add ([], 'ae', ['n', 'd'], [(D + 12, 1.5, C5)]); s.add (['h'], 'u', [], [(D + 13.5, 0.5, B4)]); s.add (['b'], 'uh', ['t'], [(D + 14, 1, A4)])
    s.add (['m'], ['a', 'i'], [], [(D + 15, 1.5, Gs4)]); s.add (['l'], ['e', 'i'], [], [(D + 16.5, 0.5, Fs4)]); s.add (['d'], 'i', [], [(D + 17, 1, Gs4)])
    s.add (['g', 'r'], 'i', ['n'], [(D + 18, 3, A4)], 1.0); s.add (['s', 'l'], 'i', ['v', 'z'], [(D + 21, 3, A4), (D + 24, 3, A4)], 0.0, True)
    total_beats = D + 30
    voice = s.render (first + total_beats * 60 / bpm)
    # ---- backing: a string pad, a plucked arpeggio (harp), a soft low bass; no drums (a classic arrangement)
    n = len (voice); mix = np.zeros ((2, n))
    beat = lambda b: first + b * 60 / bpm
    verse = ['Am', 'Am', 'G', 'G', 'F', 'F', 'E', 'E', 'Am', 'Am', 'G', 'G', 'F', 'E', 'Am', 'Am']
    chorus = ['C', 'C', 'G', 'G', 'Am', 'Am', 'E', 'E', 'C', 'C', 'G', 'G', 'Am', 'E', 'Am', 'Am']
    prog = ['Am', 'Am', 'Am'] + verse + chorus + ['Am', 'Am']          # bar 0..2: the intro (and the pickup bar)
    chordnotes = {'Am': [57, 60, 64], 'G': [55, 59, 62], 'F': [53, 57, 60], 'E': [52, 56, 59], 'C': [55, 60, 64]}
    roots = {'Am': 45, 'G': 43, 'F': 41, 'E': 40, 'C': 48}
    bar_b = lambda i: i * 3
    for i, ch in enumerate (prog):
        b0 = bar_b (i)
        if b0 >= total_beats: break
        for m in chordnotes[ch]: bk.place (mix, bk.pad_note (m, 3 * 60 / bpm, 0.9), beat (b0))
        bk.place (mix, bk.bass_note (roots[ch] - 12 + 12, 3 * 60 / bpm * 0.95, 0.5), beat (b0))
        arp = chordnotes[ch] + [chordnotes[ch][0] + 12, chordnotes[ch][1] + 12, chordnotes[ch][2]]
        for k, m in enumerate (arp):
            bk.place (mix, bk.pluck_note (m + 12, 0.5, 0.8), beat (b0 + k * 0.5), pan=-0.4 + 0.16 * k)
    hall = bk.reverb (mix * 0.6, decay=2.6, pre=0.03)
    mix = mix + hall[:, :n] * 0.5
    return dict (name='Greensleeves', voice=voice, backing=mix, bpm=bpm, first=first, bpb=3, key=(9, 1),
                 style=2, settings=dict (AFX_DENS=1.0, AFX_UNDER=0.9, AFX_START=0.7, AFX_FILL=1.0, AFX_VARIETY=5,
                                         AFX_UVARIETY=4, AFX_PUMP=0.0, AFX_WASH=0.8, AFX_LEVEL=-3.0, AFX_ULEVEL=-10.0), seed=3)

def produce (song, out_dir, afx):
    name = song['name']; v = song['voice']; n = len (v)
    vpath = os.path.join (out_dir, name + ' - voice dry.wav'); wav24 (vpath, v, v)
    env = dict (os.environ, AFX_STYLE=str (song['style']), AFX_KEY='%d,%d' % song['key'], AFX_BPB=str (song['bpb']), AFX_FIRST=str (song['first']))
    env.update ({k: str (x) for k, x in song['settings'].items()})
    tmp = os.path.join (out_dir, '_afx.wav')
    r = subprocess.run ([afx, vpath, tmp, str (song['bpm']), '0', str (n / SR + 30), str (song['seed'])], env=env, capture_output=True, text=True)
    events = [l for l in r.stdout.splitlines() if ' s  phrase ' in l]
    fx = readwav (tmp[:-4] + '_fx.wav'); os.remove (tmp); os.remove (tmp[:-4] + '_fx.wav')
    L = max (n, fx.shape[1], song['backing'].shape[1])
    pad = lambda x: np.pad (x, ((0, 0), (0, L - x.shape[1])))
    voc = np.stack ([v, v]); voc = pad (voc); fx = pad (fx); back = pad (song['backing'])
    # the vocal chain: high-pass 90 Hz, a little presence and air, a 3:1 compressor, a short plate under it
    voc = bk.biquad (voc, 'hp', 90); voc = bk.biquad (voc, 'peak', 3200, 1.0, 2.0); voc = bk.biquad (voc, 'hs', 9000, 0.7, 2.5)
    voc = bk.compress (voc, -20, 3.0, 0.004, 0.12, 4.0)
    plate = bk.reverb (voc * 0.4, decay=1.4 if song['style'] != 2 else 2.0, pre=0.02)[:, :L]
    # the live FX bus: high-pass 200 Hz, ducked 5 dB by the voice (as the app's bus does)
    fx = bk.biquad (fx, 'hp', 200)
    e = bk.envelope_follow (voc.mean (0), 0.01, 0.25); e /= e.max() + 1e-9
    fx = fx * 10 ** (-5.0 * np.clip (e * 3, 0, 1) / 20)
    def rms (x): return np.sqrt ((x ** 2).mean() + 1e-12)
    # levels: the voice on top of the backing (backing ~ 7 dB under), the FX as made by Auto FX against the voice
    back = back * (rms (voc) / rms (back)) * 10 ** (-7 / 20)
    gfx = 1.0 / np.abs (v).max()                     # the FX were made from the voice as written (0.7 peak) - the same gain
    mixd = back + voc + plate * 0.6 + fx * (np.abs (voc).max() / (0.7)) * 0.9
    mixd = bk.limiter (mixd * (10 ** (-1.0 / 20) / np.abs (mixd).max() * 1.6), -1.0)
    out = os.path.join (out_dir, name + ' - Auto FX mix.wav'); wav24 (out, mixd[0], mixd[1])
    dry = back + voc + plate * 0.6
    dry = bk.limiter (dry * (10 ** (-1.0 / 20) / np.abs (dry).max() * 1.6), -1.0)
    wav24 (os.path.join (out_dir, name + ' - without Auto FX.wav'), dry[0], dry[1])
    return out, events

if __name__ == '__main__':
    out_dir, afx = sys.argv[1], sys.argv[2]
    os.makedirs (out_dir, exist_ok=True)
    report = {}
    for f in (saints, greensleeves):
        song = f(); out, ev = produce (song, out_dir, afx)
        report[song['name']] = dict (bpm=song['bpm'], beats_per_bar=song['bpb'], key=song['key'], events=ev)
        print (song['name'], len (ev), 'FX'); print ('\n'.join (ev))
    json.dump (report, open (os.path.join (out_dir, 'fx_list.json'), 'w'), indent=1)
