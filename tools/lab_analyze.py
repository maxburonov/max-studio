#!/usr/bin/env python3
"""Plugin Lab analysis (numpy only). Reads Plugin Lab/<plugin>/<setting>/*.wav written by Max Studio and writes
analysis.json next to each setting, plus Plugin Lab/summary.txt.

  python3 lab_analyze.py "/Volumes/T9/Max Studio/Plugin Lab"
"""
import json, os, struct, sys
import numpy as np

SR = 48000
BANDS = [125, 250, 500, 1000, 2000, 4000, 8000]


def read_wav(path):
    with open(path, 'rb') as f:
        data = f.read()
    pos, fmt, ch, sr, bits = 12, 1, 2, SR, 32
    while pos < len(data) - 8:
        cid, size = data[pos:pos + 4], struct.unpack('<I', data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b'fmt ':
            fmt, ch, sr = struct.unpack('<HHI', body[:8]); bits = struct.unpack('<H', body[14:16])[0]
            if fmt == 0xFFFE: fmt = struct.unpack('<H', body[24:26])[0]
        elif cid == b'data':
            if fmt == 3 and bits == 32: x = np.frombuffer(body, '<f4')
            elif bits == 16: x = np.frombuffer(body, '<i2') / 32768.0
            elif bits == 24:
                b = np.frombuffer(body, np.uint8).reshape(-1, 3).astype(np.int32)
                x = ((b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16)) << 8 >> 8) / 8388608.0
            else: x = np.frombuffer(body, '<i4') / 2147483648.0
            return x.reshape(-1, ch).T.astype(np.float64), sr
        pos += 8 + size + (size & 1)
    raise ValueError('no data: ' + path)


def db(x): return 20 * np.log10(np.maximum(np.abs(x), 1e-12))


def band(x, f0, sr=None, frac=1.0):
    sr = sr or SR
    """octave band (fft brick with raised-cosine edges)"""
    n = len(x); X = np.fft.rfft(x); f = np.fft.rfftfreq(n, 1 / sr)
    lo, hi = f0 / 2 ** (frac / 2), f0 * 2 ** (frac / 2)
    w = np.clip((np.log2(np.maximum(f, 1e-9)) - np.log2(lo)) / 0.15 + 0.5, 0, 1) * np.clip((np.log2(hi) - np.log2(np.maximum(f, 1e-9))) / 0.15 + 0.5, 0, 1)
    return np.fft.irfft(X * w, n)


def rt60(x, sr=None):
    sr = sr or SR
    """T20 from the Schroeder integral (-5 .. -25 dB), and EDT (0 .. -10)"""
    e = x ** 2
    if e.sum() <= 0: return None, None
    sch = np.cumsum(e[::-1])[::-1]; sch = 10 * np.log10(sch / sch[0] + 1e-30)
    def fit(a, b):
        i = np.where((sch <= a) & (sch >= b))[0]
        if len(i) < 10: return None
        k = np.polyfit(i / sr, sch[i], 1)[0]
        return round(-60 / k, 3) if k < 0 else None
    return fit(-5, -25), fit(0, -10)


def analyze_reverb(ir):
    m = ir.mean(0); out = {}
    pk = np.max(np.abs(m)) + 1e-12
    first = int(np.argmax(np.abs(m) > pk * 0.1))
    out['predelay_ms'] = round(first / SR * 1000, 1)
    out['peak_db'] = round(float(db(pk)), 1)
    t, e = rt60(m[first:]); out['rt60_s'] = t; out['edt_s'] = e
    out['rt60_bands'] = {str(f): rt60(band(m, f)[first:])[0] for f in BANDS}
    en = m[first:] ** 2; tot = en.sum() + 1e-30
    out['early_50ms_pct'] = round(100 * en[:int(.05 * SR)].sum() / tot, 1)
    out['early_80ms_pct'] = round(100 * en[:int(.08 * SR)].sum() / tot, 1)
    # echo density (Abel & Huang): fraction of samples outside one std in 20 ms windows, normalised (1 = Gaussian)
    w = int(.02 * SR); dens = []
    for ms in (5, 20, 50, 100, 200):
        s = first + int(ms / 1000 * SR); seg = m[s:s + w]
        if len(seg) == w and np.std(seg) > 0: dens.append(round(float(np.mean(np.abs(seg) > np.std(seg)) / 0.3173), 2))
        else: dens.append(None)
    out['echo_density_5_20_50_100_200ms'] = dens
    # stereo: correlation of the tail (100 .. 600 ms)
    a, b = ir[0][first + int(.1 * SR):first + int(.6 * SR)], ir[1][first + int(.1 * SR):first + int(.6 * SR)]
    if np.std(a) > 0 and np.std(b) > 0: out['lr_corr_tail'] = round(float(np.corrcoef(a, b)[0, 1]), 3)
    # tail spectrum (100 .. 400 ms), third-octave levels relative to 1 kHz
    seg = m[first + int(.1 * SR):first + int(.4 * SR)]
    S = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))) ** 2; f = np.fft.rfftfreq(len(seg), 1 / SR)
    def lvl(c): i = (f > c / 1.12) & (f < c * 1.12); return 10 * np.log10(S[i].mean() + 1e-30)
    ref = lvl(1000)
    out['tail_spectrum_db'] = {str(c): round(lvl(c) - ref, 1) for c in (63, 125, 250, 500, 1000, 2000, 4000, 8000, 12000, 16000)}
    # modulation: spread of the tail's instantaneous 1 kHz phase is hard without scipy; use spectral centroid drift instead
    cents = []
    for s in np.arange(0.1, 1.2, 0.1):
        seg = m[first + int(s * SR):first + int((s + .1) * SR)]
        if len(seg) < 100 or np.std(seg) == 0: break
        S = np.abs(np.fft.rfft(seg)); f = np.fft.rfftfreq(len(seg), 1 / SR)
        cents.append(round(float((S * f).sum() / S.sum())))
    out['centroid_hz_per_100ms'] = cents
    return out


def analyze_echoes(ir):
    """delay: the first repeats (time, level, brightness)"""
    m = np.abs(ir.mean(0)); env = np.convolve(m, np.ones(48) / 48, 'same')
    pk = env.max(); taps = []; i = int(.005 * SR); n = len(env)
    while i < n and len(taps) < 8:
        if env[i] > pk * 0.03 and env[i] == env[max(0, i - 480):i + 480].max():
            seg = ir.mean(0)[max(0, i - 256):i + 256]
            S = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))); f = np.fft.rfftfreq(len(seg), 1 / SR)
            lr = ir[:, max(0, i - 240):i + 240]; side = 'L' if np.abs(lr[0]).sum() > 2 * np.abs(lr[1]).sum() else 'R' if np.abs(lr[1]).sum() > 2 * np.abs(lr[0]).sum() else 'C'
            taps.append({'ms': round(i / SR * 1000, 1), 'db': round(float(db(env[i] / pk)), 1), 'centroid_hz': round(float((S * f).sum() / max(S.sum(), 1e-12))), 'side': side})
            i += 480
        i += 1
    return taps


def sweep_response(out, sweep):
    """Farina: deconvolve with the inverse sweep; linear part -> response, harmonic IRs -> THD"""
    n = sweep.shape[1]; T = n / SR; f1, f2 = 20.0, 20000.0; L = T / np.log(f2 / f1)
    t = np.arange(n) / SR
    inv = sweep[0][::-1] * np.exp(-t / L)
    N = 1 << int(np.ceil(np.log2(out.shape[1] + n)))
    H = np.fft.rfft(out.mean(0), N) * np.fft.rfft(inv, N)
    Hr = np.fft.rfft(sweep[0], N) * np.fft.rfft(inv, N)              # the reference (the sweep through nothing)
    h, href = np.fft.irfft(H, N), np.fft.irfft(Hr, N)
    p, pref = int(np.argmax(np.abs(h))), int(np.argmax(np.abs(href)))
    win = int(.2 * SR)
    lin = h[p - 256:p + win]; ref = href[pref - 256:pref + win]
    F = np.abs(np.fft.rfft(lin, 1 << 15)) / (np.abs(np.fft.rfft(ref, 1 << 15)) + 1e-12); f = np.fft.rfftfreq(1 << 15, 1 / SR)
    pts = [20, 30, 40, 50, 60, 80, 100, 150, 200, 300, 400, 500, 700, 1000, 1500, 2000, 3000, 4000, 5000, 6000, 8000, 10000, 12000, 14000, 16000, 18000, 20000]
    resp = {str(c): round(float(db(np.mean(F[(f > c / 1.06) & (f < c * 1.06)]))), 2) for c in pts}
    thd = {}
    for k in (2, 3, 4, 5):
        d = int(round(L * np.log(k) * SR))                                    # harmonic k arrives this much earlier
        hk = h[p - d - 200:p - d + 400] if p - d - 200 > 0 else None
        if hk is not None: thd['h%d_db' % k] = round(float(db(np.sqrt(np.sum(hk ** 2)) / np.sqrt(np.sum(h[p - 200:p + 400] ** 2)))), 1)
    return resp, thd, round((p - pref) / SR * 1000, 2)


def analyze_levels(out):
    """1 kHz steps -48 .. 0 dBFS (400 ms each): settled output level and 2nd / 3rd harmonics per step"""
    step = int(.4 * SR); rows = []
    for k in range(17):
        seg = out.mean(0)[k * step + int(.28 * SR):k * step + int(.38 * SR)]
        if len(seg) < 100: break
        w = np.hanning(len(seg)); S = np.abs(np.fft.rfft(seg * w)); f = np.fft.rfftfreq(len(seg), 1 / SR)
        def at(hz): i = np.argmin(np.abs(f - hz)); return S[max(0, i - 2):i + 3].max()
        fund = at(1000)
        rows.append({'in_db': -48 + 3 * k, 'out_db': round(float(db(np.sqrt(np.mean(seg ** 2)) * np.sqrt(2))), 2),
                     'h2_db': round(float(db(at(2000) / fund)), 1), 'h3_db': round(float(db(at(3000) / fund)), 1)})
    return rows


def analyze_attrel(out):
    """-30 -> -10 -> -30 dBFS: gain change after each jump, attack / release to 63 %"""
    m = out.mean(0); w = 96
    rms = np.sqrt(np.convolve(m ** 2, np.ones(w) / w, 'same')) * np.sqrt(2) + 1e-12
    gain = db(rms) - np.concatenate([np.full(SR, -30.0), np.full(SR, -10.0), np.full(len(m) - 2 * SR, -30.0)])[:len(m)]
    def settle(a, b): return float(np.median(gain[a:b]))
    g0, g1, g2 = settle(int(.7 * SR), int(.95 * SR)), settle(int(1.75 * SR), int(1.95 * SR)), settle(int(3.6 * SR), int(3.95 * SR))
    def t63(start, end, frm, to):
        if abs(to - frm) < 0.5: return None
        target = frm + 0.63 * (to - frm); seg = gain[start:end]
        idx = np.where((seg - target) * np.sign(to - frm) >= 0)[0]
        return round(idx[0] / SR * 1000, 1) if len(idx) else None
    return {'gain_quiet_db': round(g0, 2), 'gain_loud_db': round(g1, 2), 'gain_after_db': round(g2, 2),
            'attack_ms': t63(SR + 200, 2 * SR, g0, g1), 'release_ms': t63(2 * SR + 200, len(m), g1, g2)}


def analyze_setting(d, sig):
    global SR
    res = {}
    # the rate this setting was measured at (a DSP card runs at the interface's rate)
    for n in ('levels.wav', 'sweep.wav', 'ir.wav'):
        if os.path.exists(os.path.join(d, n)):
            SR = read_wav(os.path.join(d, n))[1]; break
    ref = os.path.join(os.path.dirname(d.rstrip('/')), 'sweep_ref.wav')
    if os.path.exists(ref): sig = dict(sig, sweep=read_wav(ref)[0])
    res['rate'] = SR
    try: res['settings'] = open(os.path.join(d, 'settings.txt')).read().strip().splitlines()
    except OSError: pass
    p = lambda n: os.path.join(d, n)
    if os.path.exists(p('ir.wav')):
        ir, _ = read_wav(p('ir.wav'))
        res['reverb'] = analyze_reverb(ir); res['echoes'] = analyze_echoes(ir)
    if os.path.exists(p('ir_left.wav')):
        il, _ = read_wav(p('ir_left.wav'))
        res['left_in_right_out_db'] = round(float(db(np.sqrt((il[1] ** 2).sum()) / (np.sqrt((il[0] ** 2).sum()) + 1e-12))), 1)
    if os.path.exists(p('sweep.wav')) and 'sweep' in sig:
        o, _ = read_wav(p('sweep.wav'))
        res['response_db'], res['thd'], res['latency_ms'] = sweep_response(o, sig['sweep'])
    if os.path.exists(p('levels.wav')): res['levels'] = analyze_levels(read_wav(p('levels.wav'))[0])
    if os.path.exists(p('attrel.wav')): res['dynamics'] = analyze_attrel(read_wav(p('attrel.wav'))[0])
    with open(p('analysis.json'), 'w') as f: json.dump(res, f, indent=1)
    return res


def short(name, r):
    s = [name]
    rv = r.get('reverb', {})
    if rv.get('rt60_s'):
        s.append('RT60 %.2fs EDT %s pre %sms early80 %s%% corr %s' % (rv['rt60_s'], rv['edt_s'], rv['predelay_ms'], rv['early_80ms_pct'], rv.get('lr_corr_tail')))
        s.append('  bands ' + ' '.join('%s:%s' % (k, v) for k, v in rv['rt60_bands'].items()))
        s.append('  density ' + str(rv['echo_density_5_20_50_100_200ms']) + '  tail ' + ' '.join('%s:%s' % kv for kv in rv['tail_spectrum_db'].items()))
    if r.get('echoes') and len(r['echoes']) > 1:
        s.append('  echoes ' + ' '.join('%sms/%sdB/%s/%sHz' % (e['ms'], e['db'], e['side'], e['centroid_hz']) for e in r['echoes']))
    if 'response_db' in r:
        s.append('  resp ' + ' '.join('%s:%s' % kv for kv in r['response_db'].items()) + '  thd ' + str(r.get('thd')) + ' lat ' + str(r.get('latency_ms')))
    if 'levels' in r:
        s.append('  levels ' + ' '.join('%d>%.1f(h2 %s h3 %s)' % (x['in_db'], x['out_db'], x['h2_db'], x['h3_db']) for x in r['levels'][::2]))
    if 'dynamics' in r: s.append('  dyn ' + str(r['dynamics']))
    return '\n'.join(s)


def main(lab):
    sig = {}
    sp = os.path.join(lab, '_signals', 'sweep.wav')
    if os.path.exists(sp): sig['sweep'] = read_wav(sp)[0]
    lines = []
    for plug in sorted(os.listdir(lab)):
        pd = os.path.join(lab, plug)
        if plug.startswith('_') or not os.path.isdir(pd): continue
        lines.append('=' * 100 + '\n' + plug)
        for st in sorted(os.listdir(pd)):
            sd = os.path.join(pd, st)
            if not os.path.isdir(sd): continue
            try: lines.append(short(st, analyze_setting(sd, sig)))
            except Exception as e: lines.append('%s: analysis failed: %s' % (st, e))
    with open(os.path.join(lab, 'summary.txt'), 'w') as f: f.write('\n'.join(lines) + '\n')
    print('\n'.join(lines))


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else '/Volumes/T9/Max Studio/Plugin Lab')
