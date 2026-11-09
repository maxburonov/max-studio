import numpy as np, json
from PIL import Image
rows=[l.rstrip('\n').split('|') for l in open('map.txt')]
def load(i): return np.asarray(Image.open(f'img/{i}.png').convert('L')).astype(float)
G={i:load(i) for _,i,_ in rows}
def line(g,c,R=46):
    cx,cy=c; ys,xs=np.mgrid[int(cy)-R:int(cy)+R+1,int(cx)-R:int(cx)+R+1]
    m=((xs-cx)**2+(ys-cy)**2<R*R)&(g[ys,xs]<60)
    P=np.stack([xs[m],ys[m]],1).astype(float); mu=P.mean(0); u,s,vt=np.linalg.svd(P-mu,full_matrices=False)
    return mu, vt[0], s[0]/max(s[1],1e-9)
def centre_from_lines(c0):
    A=np.zeros((2,2)); b=np.zeros(2); L=[]
    for i,g in G.items():
        mu,d,el=line(g,c0)
        if el<3: continue
        n=np.array([-d[1],d[0]]); A+=np.outer(n,n); b+=np.outer(n,n)@mu; L.append(el)
    return np.linalg.solve(A,b)
out={}
for name,c0 in [('amount',(121,186)),('mix',(600,186))]:
    c=np.array(c0,float)
    for it in range(3): c=centre_from_lines(c)
    print(name,'centre',np.round(c,2))
    out[name]=c
def angle(g,c,R=46):
    mu,d,el=line(g,c)
    a=np.degrees(np.arctan2(d[0],-d[1]))   # 0 = up, clockwise
    # which half has the white stripe
    cx,cy=c; t=np.radians(a); ux,uy=np.sin(t),-np.cos(t); px,py=np.cos(t),np.sin(t)
    def half(sg):
        v=[]
        for L in np.arange(10,46,1.0):
            for W in np.arange(-7,7.5,1.0):
                v.append(g[int(round(cy+sg*L*uy+W*py)),int(round(cx+sg*L*ux+W*px))])
        return np.mean(np.array(v)>200)
    w1,w2=half(1),half(-1)
    if w2>w1: a+=180
    return ((a+180)%360)-180, abs(w1-w2), el
R=json.load(open('raw.json'))
for r in R:
    g=G[r['id']]
    for k in ('amount','mix'):
        a,cf,el=angle(g,out[k]); r[k+'Deg']=float(a); r[k+'Conf']=float(cf); r[k+'Elong']=float(el)
json.dump(R,open('raw.json','w'),indent=0)
for r in R:
    if r['name'] in ('Transient Enhance','Default','Overheads Shine','Straight Gate','A-Type AIR A301 Circuit Mod','Kick Depth Charge','Acoustic Guitar My Sweet'):
        print(f"{r['name'][:32]:32s} amt {r['amountDeg']:7.1f} ({r['amountConf']:.2f}, el {r['amountElong']:.0f})  mix {r['mixDeg']:7.1f} ({r['mixConf']:.2f}, el {r['mixElong']:.0f})")
aa=[r['amountDeg'] for r in R]; mm=[r['mixDeg'] for r in R]
print('amount range',min(aa),max(aa),' mix range',min(mm),max(mm))
print('weakest', sorted((min(r['amountConf'],r['mixConf']),r['name']) for r in R)[:4], sorted((min(r['amountElong'],r['mixElong']),r['name']) for r in R)[:3])
