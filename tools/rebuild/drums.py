# drum reader: per band onset with the 8-bar repeats; prints per section grids
import numpy as np,soundfile as sf
from scipy.signal import butter,sosfiltfilt
OFF=0.13998;sp=60/109
def rd(f):
    y,sr=sf.read(f'/tmp/rb/{f}.wav',dtype='float32');return y.mean(1),sr
def hits(y,sr,lo,hi,delta=6,floor=-50):
    s=butter(4,[lo,hi] if hi else lo,'bandpass' if hi else 'highpass',fs=sr,output='sos')
    x=sosfiltfilt(s,y);h=int(sr*.002);n=len(x)//h
    e=np.sqrt(np.mean(x[:n*h].reshape(n,h)**2,1));k=4
    e=np.convolve(e,np.ones(k)/k,'same');L=20*np.log10(e+1e-6)
    d=L[6:]-L[:-6];out=[];i=0
    while i<len(d)-1:
        if d[i]>delta and d[i]==d[max(0,i-20):i+21].max():
            pk=L[i:i+20].max()
            if pk>floor:out.append((((i+3)*.002-OFF)/sp,pk));i+=20;continue
        i+=1
    return out
if __name__=='__main__':
    y,sr=rd('drums');p,_=rd('perc')
    B={'kick':(35,110),'snare':(180,420),'clapN':(1200,4000),'hat':(8000,None)}
    H={k:hits(y,sr,*b) for k,b in B.items()}
    for k in H:
        v=np.array([x[1] for x in H[k]]);b=np.array([x[0] for x in H[k]])
        off=(b*4-np.round(b*4))*sp/4*1000
        print(k,len(v),'dB p10/50/90',np.percentile(v,[10,50,90]).round(1),'offset ms med %.1f sd %.1f'%(np.median(off),off.std()))
    for a,z in [(1,8),(9,16),(17,24),(25,32),(33,40),(41,48),(49,56),(57,64),(65,72),(73,80),(81,90),(91,98),(99,106),(107,114)]:
        print('== bars',a,z)
        for k in H:
            g=np.full((z-a+1)*16,-99.)
            for b,l in H[k]:
                q=round(b*4)-(a-1)*16
                if 0<=q<len(g):g[q]=max(g[q],l)
            m=np.percentile([x[1] for x in H[k]],90)
            s=''.join('X' if x>m-5 else 'x' if x>m-11 else ',' if x>m-18 else '.' for x in g)
            print(f'{k:6}',' '.join(s[i:i+16] for i in range(0,len(s),16)))
    P=hits(p,sr,200,None,6,-48);print('perc',[(int(b//4)+1,round(b%4,2),int(l)) for b,l in P][:120])
