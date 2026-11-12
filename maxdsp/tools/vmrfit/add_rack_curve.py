# Adds curve + FIR modules to maxdsp/src/RackCurveData.inc without regenerating the ones already there
# (gen_rack_curve.py writes a whole file; this runs it for the new modules and splices its tables in; a module
# already in the file is replaced).
# usage: python3 add_rack_curve.py <module>:<json>:<firs npz> ...
import sys, os, re, subprocess, tempfile
inc = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../src/RackCurveData.inc')
tmp = tempfile.mktemp(suffix='.inc')
subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'gen_rack_curve.py'), tmp] + sys.argv[1:], check=True)
new = open(tmp).read(); os.remove(tmp)
body, table = new.split('static const RackCurveModule rackCurveModules[] = {\n')
body = '\n'.join(l for l in body.split('\n') if not l.startswith('// generated')).strip('\n') + '\n'
rows = [l for l in table.split('\n') if l.startswith('    {')]
s = open(inc).read()
for r in rows:   # drop an older copy of a module (its tables and its row)
    name = re.match(r'\s+\{ "([^"]+)"', r).group(1); cid = ''.join(ch if ch.isalnum() else '_' for ch in name)
    s = re.sub(rf'static const int16_t {re.escape(cid)}_fir\d+\[\d+\] = \{{.*?\n\}};\n', '', s, flags=re.S)
    s = re.sub(rf'static const RackCurveSetting {re.escape(cid)}_settings\[\] = \{{.*?\n\}};\n', '', s, flags=re.S)
    s = re.sub(rf'    \{{ "{re.escape(name)}", {re.escape(cid)}_settings, \d+ \}},\n', '', s)
head, tail = s.split('static const RackCurveModule rackCurveModules[] = {\n')
tail = tail.replace('};', '\n'.join(rows) + '\n};', 1)
open(inc, 'w').write(head + body + 'static const RackCurveModule rackCurveModules[] = {\n' + tail)
print('added', len(rows), 'modules to', os.path.normpath(inc))
