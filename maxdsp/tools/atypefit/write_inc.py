# writes maxdsp/src/ATypeFit.inc from the fitted constants (ft: the detector etc., T: the gain tables [mode][amount][level])
import sys, numpy as np
sys.path.insert(0, '/tmp/claude-0/at/tools')
ft = np.load(sys.argv[1]); T = np.load(sys.argv[2]); out = sys.argv[3]
names = ['r1','r2','r4','q4','atkMs','atkPerStep','relMs','relPerStep','detCalDb','gainAtkMs','gainRelMs','cutHz','tiltDbPerOct','tiltPivotHz','gateDb','gateRangeDb','gateMs','compressScale']
L = ['// written by tools/atypefit/write_inc.py - do not edit by hand']
for n, v in zip(names, ft): L.append('f.%s = %.6g;' % (n, v))
mb = ft[len(names):len(names) + 20].reshape(5, 4) if len(ft) >= len(names) + 20 else np.zeros((5, 4))
for m in range(5): L.append('f.modeBandDb[%d] = { %s };' % (m, ', '.join('%.3ff' % v for v in mb[m])))
if len(ft) > len(names) + 20: L.append('f.lookaheadMs = %.4g;' % ft[len(names) + 20])
for m in range(5):
    for a in range(T.shape[1]):
        L.append('f.gain[%d][%d] = { %s };' % (m, a, ', '.join('%.3ff' % v for v in T[m, a])))
if T.shape[0] > 5:
    for a in range(T.shape[1]):
        L.append('f.compressExcite[%d] = { %s };' % (a, ', '.join('%.3ff' % v for v in T[5, a])))
open(out, 'w').write('\n'.join(L) + '\n')
print('written', out)
