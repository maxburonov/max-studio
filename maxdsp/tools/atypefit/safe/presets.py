# every preset of ours through the model: the Lab vocal at +0 / +6 / +12 dB; the output peak, its rise over the input, finite
import sys,json; sys.path.insert(0,'/tmp/claude-0/at/tools'); import numpy as np
from dyn import *
ft=np.load('/tmp/claude-0/at/ft8.npy'); T=np.load(sys.argv[1])
P=json.load(open('/home/claude/max-studio/maxdsp/tools/atypefit/atype_presets.json')); P=P if isinstance(P,list) else P['presets']
x=sig('voice'); worst=[]
sc={'Off':'Off','Cut On':'Cut_On','Tilt On':'Tilt_On'}
for p in P:
    g=[(-np.inf if isinstance(v,str) or v<=-200 else v) for v in p['bandGainDb']]
    d=dict(mode=p['mode'],A=p['amountPct']/100,mix=p['mixPct']/100,scf=sc.get(p['scFilter'],'Off'),ratio=p['ratio'],atk=p['atkKnee'],rel=p['release'],
           out=p['outputDb'],xlo=p['xoverLoHz'],xmid=p['xoverMidHz'],xhi=p['xoverHiHz'],hr=p['headroomDbu'],glo=g[0],glm=g[1],ghm=g[2],ghi=g[3],link='On' if p['scLink']=='On' else 'Off')
    for gi in (0,6,12):
        xi=x*10**(gi/20); y=render(xi,knobs(d),ft,T)
        pin=20*np.log10(abs(xi).max()); pout=20*np.log10(abs(y).max()+1e-30) if np.isfinite(y).all() else 999
        worst.append((pout-pin,p['name'],gi,pout))
worst.sort(reverse=True)
for w in worst[:8]: print('rise %+6.1f dB  %-32s in +%d  out peak %+.1f dBFS'%w)
print('presets %d, max rise %.1f dB'%(len(P),worst[0][0]))
