# Reads every Slate .epf (module presets and rack presets) into one table: preset, slot, module, parameter, 0..1 value,
# and the shown value where the plugin's own texts are known (plugin.json: the default chain's six modules).
import sys, os, json, csv, html, xml.etree.ElementTree as ET
root, pj, out = sys.argv[1], sys.argv[2], sys.argv[3]
meta = {"Preset notes","Preset project","Preset author","Modification Date","Creation Date"}
CODE = {}   # four-letter code -> module name (from rack presets)
def entries(sec): return {e.get('id'): (e.get('type'), e.get('value')) for e in sec}
def module_vals(xmltext):
    m = ET.fromstring(xmltext.encode())
    a = [x for x in m.find('archives') if x.get('client_id').endswith(('-preset','-state')) and not x.get('client_id').endswith('Attributes')][0]
    code = a.get('client_id')[:4]
    sec = [s for s in a if s.get('id') in ('ParameterValues','Common')][0]
    return code, {k:v for k,(t,v) in entries(sec).items() if k not in meta and t.startswith('float')}
rows = []
for dp, _, fs in os.walk(root):
    for f in sorted(fs):
        if not f.endswith('.epf'): continue
        path = os.path.join(dp, f); rel = os.path.relpath(path, root)
        x = ET.parse(path).getroot()
        cl = x.find('manifest')[0].get('id')
        name = f[:-4]; folder = os.path.basename(dp)
        if cl.startswith('VMXR'):
            arcs = {a.get('client_id'): a for a in x.find('archives')}
            rp = entries(arcs['VMXR-preset'][0])
            slots = arcs['VMXR-modules-preset'][0]
            for e in slots:
                v = e.get('value')
                if not v or not v.strip(): continue
                s = e.get('id')[-1]
                code, vals = module_vals(v)
                mod = rp.get('Slot%sModuleName' % s, ('', ''))[1]
                CODE[code] = mod
                on = rp.get('Slot%sPower' % s, ('', '1'))[1]
                for k, val in vals.items(): rows.append(['rack', folder, name, s, mod, code, k, float(val), float(on)])
        else:
            code, vals = module_vals(open(path, encoding='utf-8').read())
            for k, val in vals.items(): rows.append(['module', folder, name, 'A', folder, code, k, float(val), 1.0])
# shown values from the plugin's own texts (9 points, 0 .. 1) for the modules of the default chain
d = json.load(open(pj))
texts = {}
slotmod = {'A':'VCC Channel','B':'FG-S','C':'FG-N','D':'FG-Stress','E':'Revival','F':'Trimmer'}
for p in d['parameters']:
    n = p['name']
    if len(n) > 2 and n[1] == '-' and n[0] in slotmod: texts[(slotmod[n[0]], n[2:])] = p['textAt0to1']
def norm(s): return ''.join(c for c in s.lower() if c.isalnum())
tindex = {(m, norm(k)): v for (m, k), v in texts.items()}
ALIAS = {'link': 'detectorlink', 'sidechainpeak': 'detectorpeak', 'sidechainhp': 'detectorhp', 'dist': 'distortion', 'audiohp': 'audiohp'}
def shown(mod, par, v):
    t = tindex.get((mod, norm(par))) or tindex.get((mod, ALIAS.get(norm(par), '')))
    if t is None:      # a few names differ ("AudioHp" / "Audio HP", "Dist" / "Distortion" ...)
        for (m, k), tv in tindex.items():
            if m == mod and (k.startswith(norm(par)) or norm(par).startswith(k)) and min(len(k), len(norm(par))) >= 3: t = tv; break
    if t is None: return ''
    i = v * 8
    lo, hi = int(i), min(8, int(i) + 1)
    try:
        a, b = float(t[lo]), float(t[hi]); return '%.2f' % (a + (b - a) * (i - lo))      # (between the 9 points: linear, approximate)
    except ValueError:
        return t[min(8, int(v * 8))]      # (a switch: Slate keeps the middle of its step, e.g. 1/16 = the first of 8)
with open(out, 'w', newline='') as fo:
    w = csv.writer(fo); w.writerow(['kind','folder','preset','slot','module','code','parameter','value_0_1','shown_approx','slot_power'])
    for r in rows: w.writerow(r[:7] + ['%.5f' % r[7], shown(r[4], r[6], r[7]), r[8]])
mods = sorted({(r[4], r[5]) for r in rows})
print(len(rows), 'rows;', len({(r[1], r[2]) for r in rows}), 'presets;', len(mods), 'modules')
print(mods)
print('with shown values:', sum(1 for r in rows if shown(r[4], r[6], r[7]) != ''))
