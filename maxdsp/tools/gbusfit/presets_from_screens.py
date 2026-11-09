import numpy as np, sys
from PIL import Image
C={'thr':(458.3,318.3),'mk':(578.3,317.7),'atk':(457.7,397.3),'rel':(577.7,396.7),'ratio':(457.7,477.3),'rate':(457.7,580.0)}
def refine(g,c):
    # the knob cap: the light disc; centre = centroid of light pixels within 14 px
    cx,cy=c; ys,xs=np.mgrid[int(cy)-14:int(cy)+15,int(cx)-14:int(cx)+15]
    sub=g[int(cy)-14:int(cy)+15,int(cx)-14:int(cx)+15]
    m=(sub>150)&((xs-cx)**2+(ys-cy)**2<14**2)
    return (xs[m].mean(),ys[m].mean()) if m.sum()>50 else c
def pointer(g,c):
    cx,cy=c; best=None
    acc=np.zeros(360)
    for r in np.arange(3,11,0.5):
        for a in range(360):
            th=np.radians(a); x=cx+r*np.sin(th); y=cy-r*np.cos(th)
            v=g[int(round(y)),int(round(x))]
            acc[a]+=max(0,150-v)
    acc=np.convolve(np.r_[acc[-5:],acc,acc[:5]],np.ones(5)/5,'same')[5:-5]
    return float(np.argmax(acc)) if acc.max()>0 else None
def dots(g,c):
    cx,cy=c; acc=np.zeros(360)
    for r in np.arange(15,22,0.5):
        for a in range(360):
            th=np.radians(a); x=cx+r*np.sin(th); y=cy-r*np.cos(th)
            v=g[int(round(y)),int(round(x))]; acc[a]+=max(0,v-170)
    pk=[a for a in range(360) if acc[a]>0 and acc[a]>=acc[a-1] and acc[a]>=acc[(a+1)%360] and acc[a]>0.3*acc.max()]
    out=[]
    for a in pk:
        if not out or (a-out[-1])>8: out.append(a)
    return [((a+180)%360)-180 for a in out]
if __name__=='__main__':
    g=np.asarray(Image.open(sys.argv[1]).convert('L')).astype(float)
    for k,c in C.items():
        c2=refine(g,c); p=pointer(g,c2)
        print(k, 'centre', np.round(c2,1), 'pointer', None if p is None else ((p+180)%360)-180, 'dots', sorted(dots(g,c2)))
