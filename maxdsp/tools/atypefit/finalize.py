import json, numpy as np
import gains as G
from PIL import Image
_o=json.load(open('advnames.json')); _inv={v[1]:f for f,v in _o.items()}
def fallback(name,ex):
    g=np.asarray(Image.open('adv/'+_inv[name].replace('.jpg','.png')).convert('L')).astype(float)
    x0,x1=int(round(ex-8)),int(round(ex+8))
    for y in range(370,452):
        seg=g[y,x0:x1+1]
        # a handle row: 12+ bright pixels in the window and dark just outside it (not a fill edge or a long line)
        if (seg>80).sum()>=12 and g[y,x0-4]<80 and g[y,x1+4]<80: return y
    return None
from collections import Counter
R=json.load(open('adv_raw.json'))
def xf(x,x0,x1,f0,f1): return f0*(f1/f0)**((x-x0)/(x1-x0))
HR_DBU=[4,8,12,16,20,24,28]
out=[]; flags=Counter()
lo_btn={k:np.percentile([r['btn'][k] for r in R],5) for k in R[0]['btn']}; hi_btn={k:max(r['btn'][k] for r in R) for k in R[0]['btn']}
for r in R:
    p=dict(name=r['name'])
    rel={k:(r['btn'][k]-lo_btn[k])/(hi_btn[k]-lo_btn[k]) for k in r['btn']}; p['mode']=max(rel,key=rel.get)
    p['amountPct']=round(float(np.clip((r['amountDeg']+135)/270*100,0,100)),1)
    p['mixPct']=round(float(np.clip((r['mixDeg']+135)/270*100,0,100)),1)
    cut=r['scCut'][0]>140; tilt=r['scTilt'][0]>140
    p['scFilter']='Cut On' if cut else ('Tilt On' if tilt else 'Off')
    p['ratio']='Compress' if r['ratioLed'][0]>140 else 'Limit'
    p['scLink']='On' if r['scLinkLed'][0]>140 else 'Off'
    a=r['autoCalLed']; p['autoCal']='On' if a[1]>a[0] else 'Off'
    def fad(v,scale):
        if v[0] is None: flags['fader']+=1; return 0.0
        return round(float(np.clip((410.5-v[0])/33.5*scale,-scale,scale)),1)
    p['atkKnee']=fad(r['knee'],10); p['release']=fad(r['release'],10); p['outputDb']=fad(r['output'],20)
    xs=r['xovers']
    p['xoverLoHz']=round(xf(xs[0],240,324,50,250)); p['xoverMidHz']=round(xf(xs[1],387,476,800,5000)); p['xoverHiHz']=round(xf(xs[2],499,530,6000,14000))
    gains=[ (0.0 if (isinstance(v,float) and abs(v)<1.2) else v) for v in G.gains(r['name'],xs)]
    flags['gain-unread']+=sum(1 for v in gains if v=='unread')
    p['bandGainDb']=gains
    # HR: 32 degrees a step, Default (16 dBu) at 74; direction: + (left) = more headroom
    k=int(round((74-r['hrDeg'])/32)); k=3+k if r['hrDeg']<=150 else 3+int(round((74-(r['hrDeg']-180))/32))
    p['headroomDbu']=HR_DBU[int(np.clip(k,0,6))]
    out.append(p)
json.dump(out,open('atype_presets.json','w'),indent=1)
print(flags); print(Counter(p['mode'] for p in out)); print(Counter(p['scFilter'] for p in out), Counter(p['ratio'] for p in out), Counter(p['scLink'] for p in out), Counter(p['autoCal'] for p in out), Counter(p['headroomDbu'] for p in out))
d=[p for p in out if p['name']=='Default'][0]; print('Default',d)
print([p for p in out if p['name']=='Acoustic Guitar Just Accents'][0])
