import numpy as np,sys
N=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'];nm=lambda p:N[p%12]+str(p//12-1)
def show(title,parts,starts,nb=8,thr=.16,top=6):
    T=0
    for p in parts: T=T+np.load(f'sal_{p}.npy')
    L=[]
    for b in starts:
        x=T[(b-1)*16:(b-1+nb)*16];L.append(x/np.percentile(x.max(1),90))
    M=np.median(L,0) if len(L)>2 else np.mean(L,0)
    print('\n##',title,parts,starts)
    for bar in range(nb):
        o=[]
        for i in range(16):
            v=M[bar*16+i];pr=M[bar*16+i-1] if bar*16+i else v*0
            q=[p for p in np.argsort(-v)[:top] if v[p]>thr]
            o.append('+'.join(nm(p+28)+('!' if v[p]>1.4*pr[p]+.04 else '')+str(int(v[p]*10)) for p in sorted(q)) or '-')
        print(bar+1,' | '.join(o[j]+' '+o[j+1]+' '+o[j+2]+' '+o[j+3] for j in(0,4,8,12)))
if __name__=='__main__':
    show('HOOK',['synth','keys'],[1,41,107])
    show('BREAK81',['synth','keys'],[81])
    show('VERSE synth',['synth'],[9,17,25,33,65,73])
    show('CHORUS keys',['keys'],[25,33,65,73])
    show('LAST synth',['synth'],[91,99])
    show('LAST keys',['keys'],[91,99])
    show('V2 synth',['synth'],[49]);show('V2b synth',['synth'],[57])
    show('GTR',['guitar'],[17]);show('GTR57',['guitar'],[57]);show('GTR41',['guitar'],[41,107])
