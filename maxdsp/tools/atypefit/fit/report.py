# voice null for every setting: the residual under the reference render, and under the reference's own effect (ref - dry)
import os; os.environ.setdefault('ATLIB','libatype.so')   # atype_capi.cpp built with the look-ahead
import sys; sys.path.insert(0,'/tmp/claude-0/at/tools'); import numpy as np
from dyn import *
T=np.load(sys.argv[1]); ft=np.load(sys.argv[2]); out=sys.argv[3]
rows=[]
for s in sorted(os.listdir(D)):
    if s.startswith('_') or not os.path.isdir(D+s): continue
    d=setting(s); d['link']='Off' if s=='SC_Link_-_Off' else 'On'
    x=sig('voice'); yr=ref(s,'voice'); y=render(x,knobs(d),ft,T)
    e=((y-yr)**2).sum(); r=(yr**2).sum(); fx=((yr-x)**2).sum()
    nl=10*np.log10(e/r+1e-30); ef=10*np.log10(e/(fx+1e-30)+1e-30) if fx>1e-12*r else float('nan')
    lv=null(s,'levels',ft,T)[0]; sw=null(s,'sweep',ft,T)[0]
    rows.append((s,nl,ef,lv,sw))
with open(out,'w') as f:
    f.write('setting,voice_null_db,voice_vs_effect_db,levels_null_db,sweep_null_db\n')
    for r in rows: f.write('%s,%.1f,%.1f,%.1f,%.1f\n'%r)
v=np.array([r[1] for r in rows]); e=np.array([r[2] for r in rows]); e=e[np.isfinite(e)]
print('settings %d: voice null median %.1f dB (best %.1f, worst %.1f); vs the effect median %.1f dB'%(len(rows),np.median(v),v.min(),v.max(),np.median(e)))
for r in sorted(rows,key=lambda r:-r[1])[:10]: print('  worst %-24s voice %.1f effect %.1f levels %.1f sweep %.1f'%r)
