import numpy as np,pickle,re
exec(open('rules.py').read().split("rows=[]")[0])
vs=pickle.load(open('voices.pkl','rb'))
inp=np.array([float(par(i)['Input']) for i,_ in vs])
def fit(feat,nm):
    e=inp-(np.mean(inp+feat)-feat); print(f'{nm:30s} target {np.mean(inp+feat):6.2f} err {np.sqrt(np.mean(e**2)):.2f}  max {np.max(abs(e)):.2f}')
for T in [2,3,4,5,6,8,10,15,30]:
    fit(np.array([lufs(x[:int(T*sr)]) for _,x in vs]),f'LUFS first {T}s')
def stl(x,w=3.0):
    y=kw(x); n=int(w*sr); h=int(.1*sr); return np.array([-0.691+10*np.log10(np.mean(y[i:i+n]**2)+1e-20) for i in range(0,len(y)-n,h)])
for q in [50,75,90,95,99,100]:
    fit(np.array([np.percentile(stl(x),q) for _,x in vs]),f'short-term 3s p{q}')
    fit(np.array([np.percentile(stl(x,0.4),q) for _,x in vs]),f'momentary p{q}')
