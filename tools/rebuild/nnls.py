# our own note salience: CQT frame = sum of harmonic combs (non-negative least squares); tells a real note from an overtone
import numpy as np,librosa,sys
from scipy.optimize import nnls
SR=22050;HOP=256;OFF=0.13998;sp=60/109
BPO=36;LO=librosa.note_to_hz('E1');NB=BPO*7
def comb(dec):
    P=np.zeros((NB,72))   # midi 28..99
    for i in range(72):
        for h in range(1,11):
            b=i*3+BPO*np.log2(h)
            for d in(-1,0,1):
                k=int(round(b))+d
                if 0<=k<NB:P[k,i]+=dec**(h-1)*np.exp(-.5*((b-k)/.8)**2)
        P[:,i]/=np.linalg.norm(P[:,i])
    return P
D=np.concatenate([comb(.55),comb(.8),comb(.3)],1)
def sal(nm,b0,b1,div=4):
    """salience per 1/div beat, sound in [slot+10ms, slot end]"""
    a=max(0,OFF+b0*sp-1);y,_=librosa.load(f'/tmp/rb/{nm}.wav',sr=SR,offset=a,duration=(b1-b0)*sp+2)
    C=np.abs(librosa.cqt(y,sr=SR,hop_length=HOP,fmin=LO,n_bins=NB,bins_per_octave=BPO,filter_scale=.7))
    n=int((b1-b0)*div);S=np.zeros((n,72))
    for i in range(n):
        t=OFF+(b0+i/div)*sp-a;f0=int(np.ceil((t+.015)*SR/HOP));f1=max(f0+1,int((t+sp/div)*SR/HOP))
        v=C[:,f0:f1].mean(1) if f0<C.shape[1] else np.zeros(NB);x,_=nnls(D,v);S[i]=x[:72]+x[72:144]+x[144:]
    return S
N=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B']
nmn=lambda p:N[p%12]+str(p//12-1)
if __name__=='__main__':
    for s in sys.argv[2:]:
        for (a,b) in eval(sys.argv[1]):
            S=sal(s,(a-1)*4,b*4);S/=S.max();print('##',s,a,b)
            for bar in range(b-a+1):
                r=[]
                for i in range(16):
                    v=S[bar*16+i];pr=S[bar*16+i-1] if bar*16+i else v*0
                    q=[(p,v[p]) for p in np.argsort(-v)[:7] if v[p]>.13]
                    r.append(' '.join(('*' if v[p]>1.5*pr[p]+.03 else '')+nmn(p+28)+'%d'%(x*10) for p,x in sorted(q)))
                print(a+bar);print('\n'.join(f'   {i/4:.2f} {x}' for i,x in enumerate(r)))
