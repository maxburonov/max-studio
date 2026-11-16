import numpy as np,pickle
exec(open('rules.py').read().split("rows=[]")[0])
vs=pickle.load(open('voices.pkl','rb'))
P_=[par(i) for i,_ in vs]
lc=np.array([float(p['EQ Low Cut']) for p in P_]); b2=np.array([float(p['EQ Bell 2 Freq']) for p in P_])
b1=np.array([float(p['EQ Bell 1 Freq']) for p in P_]); hs=np.array([float(p['EQ High Shelf Freq']) for p in P_])
ls=np.array([float(p.get('EQ Low Shelf Freq','220')) for p in P_]); de=np.array([float(p['De-ess']) for p in P_]); rel=np.array([float(p['Compress Release']) for p in P_])
def f0track(x):
    # simple YIN-ish autocorr on 40 ms frames, voiced if peak>0.6
    n=int(.04*sr); h=int(.01*sr); out=[]
    from scipy.signal import decimate
    y=decimate(x,4); s=sr//4; n//=4; h//=4
    for i in range(0,len(y)-n,h):
        fr=y[i:i+n]; 
        if np.sqrt(np.mean(fr**2))<10**(-45/20): continue
        fr=fr-fr.mean(); c=np.correlate(fr,fr,'full')[n-1:]; c/=c[0]+1e-12
        lo=int(s/1000); hi=int(s/60); k=lo+np.argmax(c[lo:hi])
        if c[k]>0.6: out.append(s/k)
    return np.array(out)
feat={}
for (i,x),p in zip(vs,P_):
    seg=x[:int(8*sr)]
    f0=f0track(seg)
    feat[i]=dict(f5=np.percentile(f0,5) if len(f0) else 0,f10=np.percentile(f0,10) if len(f0) else 0,fmed=np.median(f0) if len(f0) else 0)
for (i,_),l,b in zip(vs,lc,b2): print(i,l,'f0 p5 %.0f p10 %.0f med %.0f'%(feat[i]['f5'],feat[i]['f10'],feat[i]['fmed']),'bell2',b)
F=np.array([[feat[i]['f5'],feat[i]['f10'],feat[i]['fmed']] for i,_ in vs])
m=lc<140
for j,nm in enumerate(['p5','p10','med']):
    c=np.corrcoef(F[m,j],lc[m])[0,1]; print(nm,'corr with lowcut (uncapped) %.2f'%c, 'ratio lc/f %.2f +- %.2f'%(np.mean(lc[m]/F[m,j]),np.std(lc[m]/F[m,j])))
pickle.dump((feat,lc,b2,b1,hs,ls,de,rel),open('feat.pkl','wb'))
