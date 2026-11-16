import numpy as np,pickle
exec(open('rules.py').read().split("rows=[]")[0])
vs=pickle.load(open('voices.pkl','rb')); feat,lc,b2,b1,hs,ls,de,rel=pickle.load(open('feat.pkl','rb'))
grid=2715*2**(np.arange(0,11)/6)  # 2715..10859
print(np.round(grid))
def ltas(x,T=8):
    f,p=welch(x[:int(T*sr)],sr,nperseg=4096); return f,10*np.log10(p+1e-20)
def band(f,L,c,w):
    k=(f>c/2**(w/2))&(f<c*2**(w/2)); return 10*np.log10(np.mean(10**(L[k]/10)))
res={}
for T in [8,30]:
 for w in [1/6,1/3]:
  for ref in ['oct','2oct','tilt','none']:
   for hi in [8621,10859]:
    g=grid[grid<=hi+1]; hits=0; out=[]
    for (i,x),tb in zip(vs,b2):
        f,L=ltas(x,T); v=np.array([band(f,L,c,w) for c in g])
        if ref=='oct': r=np.array([band(f,L,c,1) for c in g])
        elif ref=='2oct': r=np.array([band(f,L,c,2) for c in g])
        elif ref=='tilt': r=np.polyval(np.polyfit(np.log2(g),v,1),np.log2(g))
        else: r=0*v
        pick=g[np.argmax(v-r)]; out.append(pick); hits+=abs(np.log2(pick/tb))<0.05
    res[(T,w,ref,hi)]=hits
    print(T,round(w,3),ref,hi,'hits',hits,'/19',[int(o) for o in out] if hits>=8 else '')
