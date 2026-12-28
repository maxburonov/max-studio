import numpy as np,soundfile as sf,sys,json
from scipy.signal import fftconvolve
OFF=0.13998;sp=60/109
N=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'];nm=lambda p:N[p%12]+str(p//12-1)
def env(y,sr,p,ms=None):
    f=440*2**((p-69)/12);w=ms or min(.12,max(.04,1/(f*.0595)*1.6))
    n=int(w*sr);h=np.hanning(n);h/=h.sum();t=np.arange(len(y))/sr
    z=fftconvolve(y*np.exp(-2j*np.pi*f*t),h,'same');return np.abs(z)*2
def events(files,b0,b1,ps,thr_db=-46,rise=6):
    sr0=None;y=0
    for f in files:
        x,sr=sf.read(f'/tmp/rb/{f}.wav',start=int(max(0,(OFF+b0*sp-.3))*48000),stop=int((OFF+b1*sp+.3)*48000),dtype='float32');y=y+x.mean(1)
    y=y[::3];sr//=3   # 16k, content below 2k used
    t0=max(0,OFF+b0*sp-.3);out=[]
    E={p:20*np.log10(env(y,sr,p)[::80]+1e-7) for p in range(min(ps)-1,max(ps)+13)}
    for p in ps:
        e=E[p];k=12  # 60 ms
        d=e[k:]-e[:-k];i=1
        while i<len(d)-1:
            if d[i]>rise and d[i]==d[max(0,i-14):i+15].max():
                pk=e[i:i+24].max();t=t0+(i+k/2)*.005
                nb=max(E[p-1][i+k],E[p+1][i+k]);lo=max(E[q][i+k] for q in(p-12,) if q in E) if p-12 in E else -99
                if pk>thr_db and e[i+k]>nb+1.5: out.append((round((t-OFF)/sp-0,3),p,round(float(pk),1),round(float(d[i]),1)))
                i+=14
            else:i+=1
    return sorted(out)
if __name__=='__main__':
    fs=sys.argv[1].split(',');a,b=int(sys.argv[2]),int(sys.argv[3]);lo,hi=int(sys.argv[4]),int(sys.argv[5])
    ev=events(fs,(a-1)*4,b*4,range(lo,hi+1),float(sys.argv[6]) if len(sys.argv)>6 else -46)
    for bar in range(a,b+1):
        print(bar,' '.join(f"{t-(bar-1)*4:.2f}:{nm(p)}({int(l)})" for t,p,l,d in ev if (bar-1)*4-.06<=t<bar*4-.06))
