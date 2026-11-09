import json, numpy as np
from PIL import Image
o=json.load(open('advnames.json'))
order=[l.split('|')[2] for l in open('map.txt').read().strip().split('\n')]
inv={v[1]:f for f,v in o.items()}
def L(n): return np.asarray(Image.open('adv/'+inv[n].replace('.jpg','.png')).convert('RGB')).astype(float)
CA=(117.81,186.9); CM=(596.87,186.85)
def knob(g,c):
    cx,cy=c; R=46; ys,xs=np.mgrid[int(cy)-R:int(cy)+R+1,int(cx)-R:int(cx)+R+1]
    m=((xs-cx)**2+(ys-cy)**2<R*R)&(g[ys,xs]<60)
    P=np.stack([xs[m],ys[m]],1).astype(float); mu=P.mean(0); u,s,vt=np.linalg.svd(P-mu,full_matrices=False); d=vt[0]
    a=np.degrees(np.arctan2(d[0],-d[1])); t=np.radians(a); ux,uy=np.sin(t),-np.cos(t); px,py=np.cos(t),np.sin(t)
    def half(sg):
        v=[g[int(round(cy+sg*Lr*uy+W*py)),int(round(cx+sg*Lr*ux+W*px))] for Lr in np.arange(10,46,1.0) for W in np.arange(-7,7.5,1.0)]
        return np.mean(np.array(v)>200)
    if half(-1)>half(1): a+=180
    return ((a+180)%360)-180
def slotx(g,x0):
    # the slot's centre column: darkest median brightness near x0
    return min(range(int(x0)-5,int(x0)+6), key=lambda x: np.median(g[365:455,x]))
def fader(g,x0):
    x=slotx(g,x0); col=g[362:459,x]
    m=(col>7)&(col<90)
    best=(0,0,0); s=None
    for i,v in enumerate(list(m)+[False]):
        if v and s is None: s=i
        if not v and s is not None:
            if i-s>best[0]: best=(i-s,s,i-1)
            s=None
    n,s,e=best
    return (362+0.5*(s+e), n, x) if n>=10 else (None,n,x)
def led(im,x,y):
    c=im[y-3:y+4,x-3:x+4].reshape(-1,3).mean(0); return c
BTN={'Excite':239,'Expand':298,'Air':357,'Crush':416,'Gated':475}
rows=[]
for n in order:
    im=L(n); g=im.mean(2)
    r=dict(name=n, amountDeg=knob(g,CA), mixDeg=knob(g,CM))
    r['btn']={k:float(im[140:165,x-10:x+10].mean()) for k,x in BTN.items()}
    r['scCut']=led(im,78,276).tolist(); r['scTilt']=led(im,156,276).tolist()
    r['ratioLed']=led(im,50,364).tolist(); r['scLinkLed']=led(im,50,424).tolist(); r['autoCalLed']=led(im,654,424).tolist()
    r['knee']=fader(g,96); r['release']=fader(g,137.5); r['output']=fader(g,600)
    # crossovers: vertical light lines in the display
    col=g[380:445,198:548].mean(0); d=col-np.convolve(col,np.ones(9)/9,'same')
    pk=[198+i for i in np.argsort(-d) if d[i]>12 and 4<=i<len(d)-4]
    xs=[]
    for x in pk:
        if all(abs(x-y)>6 for y in xs): xs.append(int(x))
    r['xovers']=sorted(xs)[:3] if len(xs)>=3 else sorted(xs)
    # gain handles: 14..19 px wide runs (brightness > 80) anywhere in the display; their top row = the handle's top.
    # Bands a mode does not use are drawn dim and one row thin, still at their gain.
    groups=[]
    for y in range(369,454):
        s=None
        for x in range(198,551):
            v=x<550 and g[y,x]>80
            if v and s is None: s=x
            if not v and s is not None:
                if 13<=x-1-s<=19:
                    for gr in groups:
                        if abs(gr[0]-s)<=2 and abs(gr[1]-(x-1))<=2: gr[3]=y; break
                    else: groups.append([s,x-1,y,y])
                s=None
    r['bars']=[(0.5*(a+b),y0,y1) for a,b,y0,y1 in groups]
    # HR knob: dark line angle mod 180 at (654,387)
    cx,cy=654,387.5; best=None
    for a in np.arange(0,180,2.0):
        t=np.radians(a); v=np.mean([g[int(round(cy-l*np.cos(t))),int(round(cx+l*np.sin(t)))] for l in np.arange(-7,7.5,0.5)])
        if best is None or v<best[0]: best=(v,a)
    r['hrDeg']=best[1]
    rows.append(r)
json.dump(rows,open("adv_raw.json","w"),indent=0,default=float)
d=[r for r in rows if r['name']=='Default'][0]
print('Default', {k:d[k] for k in ('amountDeg','mixDeg','knee','release','output','xovers','bars','hrDeg')})
from collections import Counter
print('xover counts',Counter(len(r['xovers']) for r in rows)); print('bar counts',Counter(len(r['bars']) for r in rows))
print('hr angles',Counter(r['hrDeg'] for r in rows))
print('knee', sorted(set(round(r['knee'][0]) for r in rows if r['knee'])), 'release',sorted(set(round(r['release'][0]) for r in rows if r['release'])),'output',sorted(set(round(r['output'][0]) for r in rows if r['output'])))
print('thumb lengths',Counter(r['knee'][1] for r in rows if r['knee']).most_common(4))
