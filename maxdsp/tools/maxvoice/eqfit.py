# Max Voice: fit the linear part (low cut + EQ) of Instinct's default chain to the complex sweep response.
import numpy as np,json,sys
from scipy.io import wavfile
from scipy import signal
from scipy.optimize import least_squares
B="/mnt/user-data/uploads/Plugin Lab/Instinct 1 test/"; SR=48000
def rd(p): return wavfile.read(p)[1].astype(np.float64)
name='sweep_-18.wav'
x=rd(B+'_signals/'+name).mean(1); y=rd(B+'Instinct/asis_default/'+name).mean(1)
n=1<<int(np.ceil(np.log2(len(y)+len(x))))
X=np.fft.rfft(x,n); Y=np.fft.rfft(y,n); f=np.fft.rfftfreq(n,1/SR)
H=Y*np.conj(X)/(np.abs(X)**2+1e-6*np.max(np.abs(X))**2)
h=np.fft.irfft(H,n); lag=int(np.argmax(np.abs(h[:SR]))); print('impulse peak at',lag)
# window the impulse response (drop the reverb / delay tail) and remove the bulk delay
L=lag-256; hw=h[L:L+8192]*np.r_[np.ones(6000),np.hanning(4384)[2192:]]
fg=np.geomspace(40,18000,260); w=2*np.pi*fg/SR
Hm=np.array([np.sum(hw*np.exp(-1j*wi*np.arange(len(hw)))) for wi in w])
def rbj(kind,f0,g,q):
    A=10**(g/40);w0=2*np.pi*f0/SR;al=np.sin(w0)/(2*q);c=np.cos(w0)
    if kind=='bell': b=[1+al*A,-2*c,1-al*A];a=[1+al/A,-2*c,1-al/A]
    elif kind=='ls': s=2*np.sqrt(A)*al;b=[A*((A+1)-(A-1)*c+s),2*A*((A-1)-(A+1)*c),A*((A+1)-(A-1)*c-s)];a=[(A+1)+(A-1)*c+s,-2*((A-1)+(A+1)*c),(A+1)+(A-1)*c-s]
    elif kind=='hs': s=2*np.sqrt(A)*al;b=[A*((A+1)+(A-1)*c+s),-2*A*((A-1)+(A+1)*c),A*((A+1)+(A-1)*c-s)];a=[(A+1)-(A-1)*c+s,2*((A-1)-(A+1)*c),(A+1)-(A-1)*c-s]
    return np.array(b)/a[0],np.array(a)/a[0]
def model(p,ret=False):
    fc,ls_f,ls_g,b1f,b1g,b1q,b2f,b2g,b2q,hs_f,hs_g,g0,d=p
    sos=signal.butter(8,fc,'hp',fs=SR,output='sos'); secs=[(s[:3],s[3:]) for s in sos]
    secs+= [rbj('ls',ls_f,ls_g,.707),rbj('bell',b1f,b1g,b1q),rbj('bell',b2f,b2g,b2q),rbj('hs',hs_f,hs_g,.707)]
    Hh=np.ones_like(w,dtype=complex)*10**(g0/20)
    for b,a in secs: Hh*=signal.freqz(b,a,worN=w)[1]
    Hh*=np.exp(-1j*w*(256+d))
    return (Hh,secs) if ret else Hh
def res(p):
    e=model(p)-Hm; sc=np.maximum(np.abs(Hm),np.abs(Hm).max()*0.03)
    return np.r_[(e/sc).real,(e/sc).imag]
p0=[105,220,1,560,-1,1,6800,-3,3,9400,2,12,0]
lo=[60,80,-12,200,-12,.3,3000,-12,.5,4000,-12,-10,-40];hi=[180,600,12,1500,12,6,12000,12,8,16000,12,30,40]
r=least_squares(res,p0,bounds=(lo,hi))
p=r.x; Hh=model(p)
names='lowcut_hz ls_hz ls_db bell1_hz bell1_db bell1_q bell2_hz bell2_db bell2_q hs_hz hs_db gain_db delay'.split()
print(dict(zip(names,np.round(p,2))))
err=20*np.log10(np.abs(Hh)/np.abs(Hm)); k=np.abs(Hm)>np.abs(Hm).max()*0.03
print('magnitude error (pass band) rms %.2f dB, max %.2f dB'%(np.sqrt(np.mean(err[k]**2)),np.max(np.abs(err[k]))))
cres=np.sum(np.abs(Hh-Hm)[k]**2)/np.sum(np.abs(Hm)[k]**2); print('complex residual %.1f dB'%(10*np.log10(cres)))
json.dump(dict(zip(names,[float(v) for v in p])),open(sys.argv[2] if len(sys.argv)>2 else '/dev/null','w'),indent=1)
