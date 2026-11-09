import json, numpy as np
from PIL import Image
o=json.load(open('advnames.json')); inv={v[1]:f for f,v in o.items()}
def handles(name):
    im=np.asarray(Image.open('adv/'+inv[name].replace('.jpg','.png')).convert('RGB')).astype(float)
    g=im.mean(2); sat=im.max(2)-im.min(2)
    on=(g>78)&(sat<22)
    groups=[]
    for y in range(369,452):
        x=186
        while x<556:
            if on[y,x]:
                s=x
                while x<556 and on[y,x]: x+=1
                if 12<=x-s<=19:
                    for gr in groups:
                        if abs(gr[0]-s)<=2 and abs(gr[1]-(x-1))<=2 and y-gr[3]<=1: gr[3]=y; gr[4]+=1; break
                    else: groups.append([s,x-1,y,y,1])
            x+=1
    return [((a+b)/2,y0,y1,n) for a,b,y0,y1,n in groups if n>=3 or y0==372]
def gains(name,xs):
    im=np.asarray(Image.open('adv/'+inv[name].replace('.jpg','.png')).convert('RGB')).astype(float); g=im.mean(2)
    exp=[(185+xs[0])/2,(xs[0]+xs[1])/2,(xs[1]+xs[2])/2,(xs[2]+557)/2]; out=[]
    for ex in exp:
        best=None
        for cx in np.arange(ex-7,ex+7.5,0.5):
            x0=int(round(cx-7)); x1=x0+15
            for y0 in range(371,449):
                inner=g[y0:y0+3,x0:x1+1].mean()
                ring=np.r_[g[y0-3:y0-1,x0:x1+1].ravel(), g[y0+4:y0+6,x0:x1+1].ravel(), g[y0:y0+3,x0-3:x0-1].ravel(), g[y0:y0+3,x1+2:x1+4].ravel()].mean()
                flat=g[y0:y0+3,x0:x1+1].std()
                sc=inner-ring-0.5*flat
                if best is None or sc>best[0]: best=(sc,y0,cx)
        sc,y0,cx=best
        if sc<12: out.append('unread'); continue
        db=-60*(y0-372)/(447-372); out.append('-inf' if db<=-59 else round(db,1))
    return out
if __name__=='__main__':
    R={r['name']:r for r in json.load(open('adv_raw.json'))}
    for n in ['Acoustic Guitar Really Pushing It','Bass Control and Exciter','Bass Presence','Drum Room Exciter','Dry The Room Up','Groovy Drum Room','Keith Olsen Air','Roy Thomas Royalty','Snare Destroy','Straight Gate','Default','Kick Boom']:
        print(f"{n:34s}", gains(n,R[n]['xovers']))
