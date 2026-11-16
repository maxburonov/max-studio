import numpy as np,subprocess,re
from scipy.signal import welch,sosfilt,butter
V="/mnt/user-data/uploads/Plugin Lab/Vocals trimmed/"; P="/mnt/user-data/uploads/Plugin Lab/Instinct 3 test/Instinct/asis_default/learn/"
sr=48000
def load(p):
    r=subprocess.run(['ffmpeg','-loglevel','error','-i',p,'-t','30','-ac','1','-ar','48000','-f','f32le','-'],capture_output=True)
    return np.frombuffer(r.stdout,np.float32).astype(np.float64)
def kw(x):
    # BS.1770 K-weighting approx via pyloudnorm-like biquads
    import scipy.signal as s
    b1=[1.53512485958697,-2.69169618940638,1.19839281085285]; a1=[1,-1.69065929318241,0.73248077421585]
    b2=[1,-2,1]; a2=[1,-1.99004745483398,0.99007225036621]
    return s.lfilter(b2,a2,s.lfilter(b1,a1,x))
def lufs(x):
    y=kw(x); w=int(.4*sr); h=w//4; ms=np.array([np.mean(y[i:i+w]**2) for i in range(0,len(y)-w,h)])
    l=-0.691+10*np.log10(ms+1e-20); g=ms[l>-70]; L=-0.691+10*np.log10(np.mean(g)); g2=ms[(l>-70)&(l>L-10)]; return -0.691+10*np.log10(np.mean(g2))
def par(i):
    d={}
    for l in open(P+f'm_Vocal_{i} params.txt'):
        m=re.match(r'[* ] (.+?) = (.+?) \|',l)
        if m: d[m.group(1)]=m.group(2)
    return d
rows=[]
for i in range(1,20):
    x=load(V+f'Vocal {i}.wav'); d=par(i)
    rms=20*np.log10(np.sqrt(np.mean(x**2))); pk=20*np.log10(np.max(np.abs(x)))
    rows.append((i,float(d['Input']),lufs(x),rms,pk,x))
A=np.array([(r[1],r[2],r[3],r[4]) for r in rows])
for j,nm in [(1,'LUFS'),(2,'RMS'),(3,'peak')]:
    c=np.polyfit(A[:,j],A[:,0],1); e=A[:,0]-np.polyval(c,A[:,j]); print(nm,'Input = %.3f*x %+.2f  rms err %.2f dB'%(c[0],c[1],np.sqrt(np.mean(e**2))))
    e2=A[:,0]-(np.mean(A[:,0]+A[:,j])-A[:,j]); print('   slope -1: target %.2f err %.2f'%(np.mean(A[:,0]+A[:,j]),np.sqrt(np.mean(e2**2))))
for r in rows: print(r[0],r[1],'%.1f %.1f %.1f'%r[2:5])
import pickle; pickle.dump([(r[0],r[5]) for r in rows],open('voices.pkl','wb'))
