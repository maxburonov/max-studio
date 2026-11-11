#!/bin/bash
# one EQ module of the rack: base response (parfit, 3 sections) and the default as curve + FIR (curvefit), each gain
# setting as a band over the base (bandfit order 2 and 4, the better kept), and the given filter settings as measured FIRs.
# usage: eq_module.sh <module> "<gain filter, e.g. Gain_-_>" "<FIR filter, e.g. HPF>"
M="$1"; G="$2"; FF="$3"; T="$(cd "$(dirname "$0")" && pwd)"; m=$(echo "$M" | tr 'A-Z-' 'a-z_'); cd "$T"
PF_RESTARTS=24 python3 parfit.py "$M" 3 "fit/${m}.json" default
CF_LO=2 python3 curvefit.py "$M" default "fit/${m}_curve.json"
python3 bandfit.py "$M" "fit/${m}.json" 2 /tmp/${m}_b2.json "$G"
python3 bandfit.py "$M" "fit/${m}.json" 4 /tmp/${m}_b4.json "$G"
python3 - "$m" <<'PY'
import json, sys
m = sys.argv[1]; a = json.load(open(f'/tmp/{m}_b2.json')); b = json.load(open(f'/tmp/{m}_b4.json')); out = {'base': a['base'], 'settings': {}}
for s, x in a['settings'].items():
    y = b['settings'].get(s); key = 'voice_null_db' if x['voice_null_db'] is not None else 'mag_err_db'   # no voice render: the response error
    use4 = y is not None and y[key] is not None and y[key] < x[key] - (0.01 if key == 'mag_err_db' else 0)
    best = dict(y if use4 else x); best['order'] = 4 if use4 else 2; out['settings'][s] = best
    print(f"{s:30s} order {best['order']} voice null {best['voice_null_db']} dB, max response error {best['mag_err_db']:.2f} dB")
json.dump(out, open(f'fit/{m}_bands.json', 'w'), indent=1)
PY
if [ -n "$FF" ]; then
  FIRLIN_LO=2 python3 firlin.py "$M" "fit/${m}_fir.json" "$FF"
  python3 -c "
import numpy as np, glob, os, sys
d = {os.path.basename(f)[len('fir_$M') + 1:-4]: np.load(f) for f in glob.glob('/tmp/fir_${M}_*${FF}*.npy')}
np.savez_compressed('fit/${m}_firs.npz', **d); print(len(d), 'FIRs')"
fi
