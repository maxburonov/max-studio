# start values for gateopt.py from a setting's name (Plugin Lab folder "<Param>_-_<value>"), on top of the default fit:
# the control's own value goes into the model's matching parameter (Attack ms, Threshold dB, Range dB, Ratio, Release
# ms, sidechain HP / LP - the Lab writes "1.50k" as "1.50", so values under 20 there are kHz).
# usage: python3 gate_seed.py "<default best params>" <setting name>   -> prints the start params
import sys, re
p = [float(v) for v in sys.argv[1].split(',')]; s = sys.argv[2]
m = re.match(r'(.+?)_-_([-0-9.]+)', s); name, val = (m.group(1), float(m.group(2))) if m else (s, None)
idx = {'Threshold': 0, 'Ratio': 1, 'Range': 2, 'Attack': 4, 'Release': 6}
if val is not None:
    if name in idx: p[idx[name]] = max(val, 0.01) if name == 'Attack' else val
    elif name in ('Sidechain_Filters_HP', 'Detection_HP'): p[9] = val * 1000 if val < 20 else val
    elif name in ('Sidechain_Filters_LP', 'Detection_LP'): p[10] = min(22000, val * 1000) if val <= 20 else val
print(','.join(f'{v:.6g}' for v in p))
