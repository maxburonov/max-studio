# a note is written only when both readers hear it: the note model's onset and the overtone-free salience
from nnls import *
from bpgrid import load
import json
N12=N
def read(nm,b0,b1,on=.38,rel=.10):
    """bars b0..b1 (1-based, incl); returns [pitch, beat, len, strength]"""
    t,O,A=load(nm);bt=(t-OFF)/sp;S=np.concatenate([sal(nm,b,min(b+32,b1*4),8) for b in range((b0-1)*4,b1*4,32)])   # 1/8-beat slots
    ref=np.percentile(S.max(1),95);out=[]
    for p in range(33,95):
        o=O[:,p-21];a=A[:,p-21];i=np.searchsorted(bt,(b0-1)*4-.1);e=np.searchsorted(bt,b1*4-.1)
        while i<e:
            if o[i]>on and o[i]>=o[max(0,i-3):i+4].max():
                j=i+1
                while j<len(a) and a[j]>.28 and not(o[j]>on and o[j]>=o[j-3:j+4].max() and j-i>8): j+=1
                b,l=bt[i],bt[min(j,len(bt)-1)]-bt[i]
                k=int(round((b-(b0-1)*4)*8));q=S[max(0,k):k+max(2,min(4,int(l*8)))]
                s=q[:,p-28].mean()/ref if len(q) else 0
                # an overtone: a clearly stronger note an octave / twelfth / two octaves below at the same time
                h=max([q[:,p-28-d].mean()/ref for d in(12,19,24) if p-28-d>=0] or [0]) if len(q) else 0
                if s>rel and s>.28*h and l>.08: out.append([p,float(b),float(l),float(s)])
                i=max(i+4,min(j,i+8) if j-i>8 else i+4)
            else: i+=1
    return sorted(out,key=lambda n:(n[1],n[0]))
if __name__=='__main__':
    import sys
    for a,b in eval(sys.argv[2]):
        r=read(sys.argv[1],a,b);print('##',a,b,len(r))
        for bar in range(a,b+1):
            g={}
            for p,x,l,s in r:
                q=round((x-(bar-1)*4)*4)
                if 0<=q<16:g.setdefault(q,[]).append(f"{nmn(p)}/{l:.1f}{'!' if s>.5 else ''}")
            print(bar,' | '.join(f"{q/4:g} "+' '.join(v) for q,v in sorted(g.items())))
