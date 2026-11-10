# per setting: complex gain of levels (1 kHz, 17 steps) and of the sweep (60 log points), latency 576 removed
import sys, os; sys.path.insert(0,'/tmp/claude-0/at/tools'); from w import rd; import numpy as np
D='/tmp/claude-0/at/data/'; LAT=576; SR=48000
xl,_=rd(D+'_signals/levels.wav'); xs,_=rd(D+'_signals/sweep.wav')
FQ=np.geomspace(30,18000,60)
def lev(y):
    out=[]
    for k in range(17):
        a=int((k*0.4+0.15)*SR); n=9600; w=np.hanning(n)
        X=np.fft.rfft(xl[a:a+n,0]*w); Y=np.fft.rfft(y[a+LAT:a+LAT+n,0]*w); out.append(Y[200]/X[200])
    return np.array(out)
def swp(y):
    n=len(y); X=np.fft.rfft(xs[:,0],n); Y=np.fft.rfft(y[:,0],n); f=np.fft.rfftfreq(n,1/SR)
    H=Y/(X+1e-9*np.abs(X).max())*np.exp(2j*np.pi*f*LAT/SR)
    out=[]
    for q in FQ:
        m=(f>q/1.03)&(f<q*1.03); out.append(np.median(H[m].real)+1j*np.median(H[m].imag))
    return np.array(out)
res={}
for s in sorted(os.listdir(D)):
    if s.startswith('_') or not os.path.isdir(D+s): continue
    yl,_=rd(D+s+'/levels.wav'); ys,_=rd(D+s+'/sweep.wav')
    res[s]=(lev(yl),swp(ys))
np.save('/tmp/claude-0/at/feat.npy',res,allow_pickle=True)
print(len(res),'settings')
