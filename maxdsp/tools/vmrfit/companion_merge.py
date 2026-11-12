# (306, Lab 1.6) settings measured with a companion moved too (FG-401's Attack / Release / Ratio at Threshold -22.5, Custom
# Opto's Tone Amount with Tone Airy) as if measured around the default: p' = p(setting) - p(companion alone) + p(default),
# so the module's knob curve adds only what the control itself does. Replaces those lines in the module's batch file.
# usage: python3 companion_merge.py <batch.txt> <new fits.txt> <companion-alone setting> <default fit txt> <setting prefix> ...
import sys, re
def best(l):
    m = re.findall(r'best ([-+0-9.e,]+)', l); return [float(v) for v in m[-1].split(',')] if m else None
batch, new, ref, dflt, prefixes = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5:]
d = best(open(dflt).read()); lines = [l for l in open(new) if '|' in l]
r = next(best(l) for l in lines if l.split('|')[0].strip() == ref)
keep = [l for l in open(batch) if not any(l.startswith(p) for p in prefixes) and not l.startswith('DONE')]
add = []
for l in lines:
    s = l.split('|')[0].strip()
    if not any(s.startswith(p) for p in prefixes) or s == ref: continue
    p = best(l); q = [pi - ri + di for pi, ri, di in zip(p, r, d)]
    nl = re.search(r'residual ([-0-9.]+) dB', l)
    add.append(f'{s} | best {",".join(f"{v:.6g}" for v in q)}   (Lab 1.6 with its companion; voice residual of the fit {nl.group(1) if nl else "?"} dB)\n')
open(batch, 'w').writelines(keep + add + ['DONE\n']); print(len(add), 'settings merged into', batch)
