# The rack EQs' measured filter positions (HP / LP knobs fitted as measured FIRs by firlin.py) as "curve" modules with
# an identity curve, so RackModule runs them like the saturation settings (all positions prepared, the two around the
# knob blended, a change primed + crossfaded). Each FIR is made relative to the module's own off / default position
# (H_setting / H_reference), since the module's base response is already in its EQ part.
# usage: python3 gen_rack_filters.py <out name> <firs npz> <control> <reference setting>   -> fit/<out>.json, fit/<out>_firs.npz
import sys, json, numpy as np
out, npz, ctl, ref = sys.argv[1:5]; d = np.load(npz); N = 1 << 15
Href = np.fft.rfft(d[ref].astype(np.float64), N)
ident = [0.0, 0.0, 0.0, 1e6, 2.0, 0.0]; js = {}; firs = {}
for s in sorted(k for k in d.files if k.startswith(ctl + '_-_')):
    H = np.fft.rfft(d[s].astype(np.float64), N) / np.where(np.abs(Href) < 1e-6, 1e-6, Href)
    h = np.fft.irfft(H, N); h = np.roll(h, 32)[:4096]; h[-512:] *= np.hanning(1024)[512:]
    firs[s] = h.astype(np.float32); js[s] = {'curve': ident, 'latency': 32, 'voice_null_db': None}
json.dump(js, open(f'fit/{out}.json', 'w'), indent=1); np.savez_compressed(f'fit/{out}_firs.npz', **firs); print(out, len(js))
