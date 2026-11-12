#!/usr/bin/env python3
"""Max Virtual Mix Rack (306): the app's measured faces - design/rack_faces_spec.json (written by design/export_rack_faces.js
from design/max_rack_char.html) + which control each part drives -> src/MaxRackFacesData.inc.

A knob drives a numeric control (angle a0 .. a1 over lo .. hi) or a switch (a stop angle per word); a part bound to nothing
is drawn at its picture's place and does nothing (that control has no sound in this build yet)."""
import json, os, re, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '../../..'))
d = json.load(open(os.path.join(ROOT, 'design/rack_faces_spec.json')))
ids = d['ids']   # (kept in step with design/export_rack_faces.js)

def ang(f, span=270):
    return -span / 2 + span * f

# per face: the knobs in drawing order -> (control, a0, a1, stops) ; None = no control
HPF = [('Out', 0), ('10.7', .107), ('28.2', .241), ('54.8', .374), ('76.7', .483), ('113', .613), ('244', .744), ('375', .875), ('500', 1)]
KNOBS = {
    'VCC_Channel': [('Input', -135, 135, None), ('Output', -135, 135, None),
                    ('Console', 0, 0, [('Brit_4k_E', -130.7), ('Brit_4k_G', -92.6), ('US_A', -48.5), ('Brit_N', 53), ('Y', 93), ('RC-Tube', 127.5)]),
                    ('Drive', -135, 135, None), None],
    'FG-S': [('HF_Frequency', 0, 0, [('1500', ang(0)), ('2000', ang(.14)), ('5000', ang(.38)), ('10000', ang(.62)), ('14000', ang(.86)), ('16000', ang(1))]),
             ('HF_Gain', -135, 135, None),
             ('HMF_Frequency', 0, 0, [('600', ang(0)), ('800', ang(.14)), ('1500', ang(.38)), ('4500', ang(.62)), ('6000', ang(.86)), ('7000', ang(1))]),
             ('HMF_Gain', -135, 135, None),
             ('LMF_Frequency', 0, 0, [('200', ang(0)), ('300', ang(.14)), ('800', ang(.38)), ('1500', ang(.62)), ('2000', ang(.86)), ('2500', ang(1))]),
             ('LMF_Gain', -135, 135, None), ('LF_Frequency', 0, 0, [('30', ang(0)), ('50', ang(.14)), ('160', ang(.38)), ('300', ang(.62)), ('385', ang(.86)), ('450', ang(1))]), ('LF_Gain', -135, 135, None),
             ('HMF_Q', -135, 135, None), ('LMF_Q', -135, 135, None), ('HPF', 0, 0, [(w, ang(f)) for w, f in HPF])],
    'FG-N': [('High_Shelf_Gain', -135, 135, None),
             ('Bell_1_Frequency', 0, 0, [('360', ang(0)), ('700', ang(.25)), ('1600', ang(.5)), ('3200', ang(.75)), ('7200', ang(1))]), ('Bell_1_Gain', -135, 135, None),
             ('Bell_2_Frequency', 0, 0, [('360', ang(0)), ('700', ang(.25)), ('1600', ang(.5)), ('3200', ang(.75)), ('7200', ang(1))]), ('Bell_2_Gain', -135, 135, None),
             ('Low_Shelf_Frequency', 0, 0, [('35', ang(0)), ('60', ang(.3)), ('110', ang(.7)), ('220', ang(1))]), ('Low_Shelf_Gain', -135, 135, None),
             ('High-Pass_Frequency', 0, 0, [('30', ang(0)), ('50', ang(.25)), ('80', ang(.5)), ('160', ang(.75)), ('300', ang(1))]), ('Line_Gain', -135, 135, None)],
    # the dial plate reads 0 .. 10 over 300 deg; the control runs 0 .. 10.5
    'FG-Stress': [('Input', -150, 165, None), ('Attack', -150, 165, None), ('Release', -150, 165, None), ('Output', -150, 165, None), ('Mix', -135, 135, None)],
    'Revival': [('Shimmer', -135, 135, None), ('Thickness', -135, 135, None)],
    'Trimmer': [('Trim', -151, 151, None)],
}
def lin(c, a0=-135, a1=135): return (c, a0, a1, None)
def vmap(c, pairs, span=270): return (c, 0, 0, [(str(v), ang(f, span)) for v, f in pairs])
def sel(c, pairs, span=270): return (c, 0, 0, [(w, ang(f, span)) for w, f in pairs])
def even(c, words, span=270): return sel(c, [(w, i / (len(words) - 1)) for i, w in enumerate(words)], span)
def scaleMap(printed, value):   # a frequency switch position on a printed scale [(value, frac)]
    v = 0.0 if value in ('Off', 'Out') else float(value) * (1000 if float(value) < 20 and printed[-1][0] > 1000 else 1)
    if value in ('Off', 'Out'): return printed[0][1] if printed[0][0] == 0 else printed[-1][1]
    pts = [p for p in printed if p[0] > 0]
    if v <= pts[0][0]: return pts[0][1]
    for (x0, f0), (x1, f1) in zip(pts, pts[1:]):
        if v <= x1: return f0 + (f1 - f0) * (v - x0) / (x1 - x0)
    return pts[-1][1]
FG116IO = [(-60, 0), (-48, .14), (-36, .29), (-30, .39), (-24, .5), (-18, .61), (-12, .71), (-6, .86), (0, 1)]
FG116 = [vmap('Input', FG116IO), vmap('Output', FG116IO), lin('Attack'), lin('Release'), lin('Mix')]
TUBE_HP = [(0, 0), (20, .1), (34, .2), (53, .3), (75, .4), (100, .5), (127, .6), (155, .7), (185, .8), (217, .9), (250, 1)]
TUBE = [lin('Saturation', -150, 150), sel('High_Pass_Filter', [(w, scaleMap(TUBE_HP, w)) for w in 'Off|22.7|43.7|69.9|100|133|170|209|250'.split('|')], 300),
        lin('Output', -150, 150), lin('Mix', -150, 150)]
OUT12 = vmap('Output_Gain', [(-12, 0), (12, 1)])
CSHP = [(0, 0), (250, .5), (500, 1)]
CSLP = [(2000, 0), (13000, .5), (18400, .8)]
KNOBS.update({
    'VCC_MixBuss': KNOBS['VCC_Channel'],
    'FG-116': FG116, 'FG-116_Modern': FG116, 'FG-116_Vintage': FG116,
    'FG-2A': [vmap('Peak_Reduction', [(0, 0), (100, 1)]), vmap('Gain', [(0, 0), (100, 1)]), lin('Mix'), lin('High_Frequency_Filter')],
    'FG-401': [lin('Threshold'), vmap('Ratio', [(1, 0), (1.5, .1), (2, .2), (2.5, .3), (3, .4), (3.5, .5), (4, .6), (5, .7), (6, .8), (8, .9), (10, 1)]),
               lin('Attack'), lin('Release'), lin('Make-Up_Gain'), lin('Mix')],
    'Custom_Opto': [lin('Peak_Reduction'), lin('Ratio'), lin('Speed'), lin('Output_Gain'),
                    ('Tone', 0, 0, [('Flat', 56.6), ('Smooth', 70.7), ('Warm', 88.6), ('Aggro', 106.7), ('Airy', 126.9)]), lin('Tone_Amount'), lin('Mix')],
    'U73b': [lin('Calibration'), ('Mode', 0, 0, [('Compr', -23.0), ('Limit', 28.0)]),
             ('Release', 0, 0, [('0.3', -110.0), ('0.6', -46.0), ('1.2', -12.0), ('2.5', 15.0), ('6', 44.0), ('10', 74.0)]), lin('Input'), lin('Output'), lin('Amount')],
    'The_Monster': [lin('Attack'), lin('Release'), lin('Input'), lin('Output'), even('HPF', 'Off|35.6|66.3|96.9|128|189|219|250'.split('|')), lin('HF_Det'), lin('Mix')],
    'Hollywood': TUBE, 'London': TUBE, 'New_York': TUBE,
    'FG-A': [vmap('HF_Frequency', [(2500, 0), (5000, 0.17), (7000, 0.33), (10000, 0.5), (12500, 0.67), (15000, 0.83), (20000, 1)]), lin('HF_Gain'),
             vmap('MF2_Frequency', [(200, 0), (400, 0.17), (600, 0.33), (800, 0.5), (1500, 0.67), (3000, 0.83), (5000, 1)]), lin('MF2_Gain'),
             vmap('MF1_Frequency', [(200, 0), (400, 0.17), (600, 0.33), (800, 0.5), (1500, 0.67), (3000, 0.83), (5000, 1)]), lin('MF1_Gain'),
             vmap('LF_Frequency', [(30, 0), (40, 0.17), (50, 0.33), (100, 0.5), (200, 0.67), (300, 0.83), (400, 1)]), lin('LF_Gain'),
             ('LF_Shelf', 0, 0, [('Bell', -40.0), ('Shelf', 40.0)]), OUT12, ('HF_Shelf', 0, 0, [('Bell', -40.0), ('Shelf', 40.0)])],
    'CS-EQ': [vmap('HF_Frequency', [(10000, .2), (12000, .5), (15000, .8)]), lin('HF_Gain'), vmap('HMF_Frequency', [(2000, .2), (4000, .5), (7000, .8)]), lin('HMF_Gain'),
              vmap('LMF_Frequency', [(400, .2), (600, .5), (800, .8)]), lin('LMF_Gain'), vmap('LF_Frequency', [(60, .2), (100, .5), (200, .8)]), lin('LF_Gain'),
              sel('High_Pass_Filter', [(w, scaleMap(CSHP, w)) for w in 'Off|72.8|130|189|250|311|374|437|500'.split('|')]),
              sel('Low_Pass_Filter', [(w, 1.0 if w == 'Off' else scaleMap(CSLP, w)) for w in 'Off|2.00|6.11|8.72|11.0|13.0|14.9|16.7|18.4'.split('|')]), OUT12],
    'CS-Lift': [lin('High_Lift'), lin('Low_Lift'), OUT12],
    # (306, Lab 1.6) HiCut / LoCut: frequency on the dial's log scale (20 / 1k / 30k, 5 / 500 / 10k), Q on a log scale with
    # 0.71 at the top, the slope's five stops
    'AirEQ_Air': [lin('Air_Gain'), vmap('HiCut_Frequency', [(round(20 * (1000 / 20) ** (k / 8), 1), k / 16) for k in range(9)] + [(round(1000 * 30 ** (k / 8), 1), .5 + k / 16) for k in range(1, 9)]),
                  vmap('HiCut_Q', [(round(.35 * (.71 / .35) ** (k / 4), 3), k / 8) for k in range(5)] + [(round(.71 * (4 / .71) ** (k / 4), 3), .5 + k / 8) for k in range(1, 5)]),
                  even('HiCut_Slope', ['6dBOct', '12dBOct', '18dBOct', '24dBOct', '36dBOct'])],
    'AirEQ_Earth': [lin('Earth_Gain'), vmap('LoCut_Frequency', [(round(5 * 100 ** (k / 8), 2), k / 16) for k in range(9)] + [(round(500 * 20 ** (k / 8), 1), .5 + k / 16) for k in range(1, 9)]),
                    vmap('LoCut_Q', [(round(.35 * (.71 / .35) ** (k / 4), 3), k / 8) for k in range(5)] + [(round(.71 * (4 / .71) ** (k / 4), 3), .5 + k / 8) for k in range(1, 5)]),
                    even('LoCut_Slope', ['6dBOct', '12dBOct', '18dBOct', '24dBOct', '36dBOct'])],
    'Gate_Classic': [lin('Ratio'), lin('Range'), lin('Attack'), lin('Release')],
    'Gate_Drums': [lin('Transient_Detection'), lin('Range'), lin('Release'), lin('Debleed_Release')],
    'FG-Bomber': [lin('Drive'), lin('Intensity'), sel('Tone', [('Present', .12), ('Fat', .5), ('Tight', .88)]), OUT12],
    'FG-73': [lin('Virtual_Drive'), lin('Trim')],
    # FG-76's drive dial is printed 3 9 18 24 34 40 46 52 58 64 70 76 at even steps (the measured positions 3 .. 76 fall between)
    'FG-76': [vmap('Virtual_Drive', [(v, i / 11) for i, v in enumerate([3, 9, 18, 24, 34, 40, 46, 52, 58, 64, 70, 76])]), lin('Trim')],
})
KEYS_EXTRA = {'FG-116_Modern': [('Sidechain_HP', 'On')], 'FG-116_Vintage': [('Sidechain_HP', 'On')]}
KEYS = {'FG-Stress': [('Detector_HP', 'On'), ('Detector_Peak', 'On'), ('Detector_Link', 'On'), ('Audio_HP', 'On'), ('Distortion', 'Dist_2'), ('Distortion', 'Dist_3')]}
SWITCHES = {'VCC_Channel': ('Console',), 'VCC_MixBuss': ('Console',), 'FG-S': ('HPF',), 'Custom_Opto': ('Tone',), 'U73b': ('Mode',), 'The_Monster': ('HPF',),
            'Hollywood': ('High_Pass_Filter',), 'London': ('High_Pass_Filter',), 'New_York': ('High_Pass_Filter',), 'CS-EQ': ('High_Pass_Filter', 'Low_Pass_Filter')}
KEYS.update(KEYS_EXTRA)
RATIO = ['11', '21', '31', '41', '61', '101_(Opto)', '201', 'Nuke']
STYLE = {'black': 0, 'white': 1, 'grey': 2, 'colour': 3}

out = ['// generated by maxdsp/tools/vmrfit/gen_rack_faces.py from design/rack_faces_spec.json - do not edit',
       '// { kind, x, y, r, style, colour, control, a0, a1, { stops }, word, w, h, lx, ly, step, n, px, py, L }']
for fi, mid in enumerate(ids):
    items = [s for s in d['spec'] if s['face'] == fi]
    knobs = iter(KNOBS.get(mid, []))
    keys = iter(KEYS.get(mid, []))
    rows = []
    for s in items:
        k = s['kind']
        if k == 'knob':
            m = next(knobs, None)
            col = int(s['col'][1:], 16) | 0xff000000 if s['col'] else 0xff000000
            if m is None:
                rows.append(f'{{ Kind::knob, {s["x"]}f, {s["y"]}f, {s["r"]}f, {STYLE[s["style"]]}, 0x{col:08x}u, "", {ang(s["f"], s["span"]):.2f}f, 0, {{}} }}')
            else:
                c, a0, a1, stops = m
                st = '{ ' + ', '.join(f'{{ "{w}", {a:.2f}f }}' for w, a in stops) + ' }' if stops else '{}'
                sel = bool(stops) and (not all(re.match(r'^-?[0-9.]+$', w) for w, _ in stops) or c in SWITCHES.get(mid, ()))
                rows.append(f'{{ {"Kind::selector" if sel else "Kind::knob"}, {s["x"]}f, {s["y"]}f, {s["r"]}f, {STYLE[s["style"]]}, 0x{col:08x}u, "{c}", {a0}f, {a1}f, {st} }}')
        elif k == 'vu':
            rows.append(f'{{ Kind::vu, {s["x"]}f, {s["y"]}f, 0, 0, 0, "", 0, 0, {{}}, "", {s["w"]}f, {s["h"]}f, 0, 0, 0, {s.get("gr", 0)}, {s["px"]}f, {s["py"]}f, {s["L"]}f }}')
        elif k == 'grleds':
            rows.append(f'{{ Kind::grLeds, {s["x"]}f, {s["y"]}f, 0, 0, 0, "", 0, 0, {{}}, "", 0, 0, 0, 0, {s["step"]}f, {s["n"]} }}')
        elif k == 'ratio':
            st = '{ ' + ', '.join(f'{{ "{w}", {i} }}' for i, w in enumerate(RATIO)) + ' }'
            rows.append(f'{{ Kind::ratio, {s["x"]}f, {s["y"]}f, 0, 0, 0, "Ratio", 0, 0, {st}, "", 0, 0, 0, {s["ty"]}f, {s["step"]}f, {s["n"]} }}')
        elif k == 'key':
            c, w = (s['control'], s['word']) if s.get('control') else next(keys, ('', ''))
            rows.append(f'{{ Kind::key, {s["x"]}f, {s["y"]}f, 0, 0, 0, "{c}", 0, 0, {{}}, "{w}", {s["w"]}f, {s["h"]}f, {s["lx"]}f, {s["ly"]}f }}')
        elif k == 'toggle':
            rows.append(f'{{ Kind::toggle, {s["x"]}f, {s["y"]}f, 0, 0, 0, "{s.get("control", "PhaseReverse")}", 0, 0, {{}}, "{s.get("word", "On")}" }}')
        elif k == 'valkey':
            rows.append(f'{{ Kind::valKey, {s["x"]}f, {s["y"]}f, 0, 0, 0, "{s["control"]}", 0, 0, {{}}, "{s["value"]}", {s["w"]}f, {s["h"]}f }}')
        elif k == 'fader':
            rows.append(f'{{ Kind::fader, {s["x"]}f, {s["y"]}f, 0, 0, 0, "{s["control"]}", 0, 0, {{}}, "", 20.0f, {s["h"]}f }}')
        elif k == 'hslider':
            rows.append(f'{{ Kind::hslider, {s["x"]}f, {s["y"]}f, 0, 0, 0, "{s["control"]}", 0, 0, {{}}, "", {s["w"]}f, 18.0f }}')
        elif k == 'grneedle':
            rows.append(f'{{ Kind::grNeedle, {s["x"]}f, {s["y"]}f, 0, 0, 0, "", {s["a0"]}f, {s["a1"]}f, {{}}, "", 0, 0, 0, 0, 0, 0, {s["x"]}f, {s["y"]}f, {s["L"]}f }}')
        elif k == 'readout':
            rows.append(f'{{ Kind::readout, {s["x"]}f, {s["y"]}f, 0, 0, 0, "{s["control"]}", 0, 0, {{}} }}')
        elif k == 'micPic':   # the mic's own picture, chosen by the Microphone word (resources/rackmics/<module>__<word>.png)
            rows.append(f'{{ Kind::micPic, {s["x"]}f, {s["y"]}f, 0, 0, 0, "{s["control"]}", 0, 0, {{}}, "{s["module"]}", {s["w"]}f, {s["h"]}f }}')
        elif k == 'screwSlot':
            rows.append(f'{{ Kind::screwSlot, {s["x"]}f, {s["y"]}f, {s["r"]}f, 0, 0, "{s["control"]}", -40.0f, 50.0f, {{}}, "On" }}')
        elif k == 'strip':
            rows.append(f'{{ Kind::strip, {s["x"]}f, {s["y"]}f, 0, 0, 0, "", 0, 0, {{}}, "", {s["w"]}f, {s["h"]}f, 0, 0, {s["step"]}f, {s["n"]} }}')
    out.append(f'{{ "{mid}", "{mid}.png", {{')
    out += ['    ' + r + ',' for r in rows]
    out.append('} },')
txt = '\n'.join(out) + '\n'
txt = re.sub(r'(?<![\w.])(-?\d+)f\b', r'\1.0f', txt)   # "38f" -> "38.0f"
open(os.path.join(ROOT, 'src/MaxRackFacesData.inc'), 'w').write(txt)
print('faces', len(ids))
