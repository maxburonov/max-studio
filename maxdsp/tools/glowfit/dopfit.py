# time-domain fit of dop361 to the reference renders (null test residual)
import numpy as np, subprocess, sys, os
from scipy.io import wavfile
from scipy.optimize import minimize
P="/mnt/user-data/uploads/Max Studio/Plugin Lab/Gem_Dopamine/"+os.environ.get("SET","default")+"/"
X="/tmp/claude-0/-home-claude/12e702dc-c79d-5d2e-91ad-bc2457081db6/scratchpad/extra/"
S="/mnt/user-data/uploads/Max Studio/Plugin Lab/_signals/"
sr=48000
def rd(p): return wavfile.read(p)[1][:,0].astype(np.float64)
sigs=[]
for name,src,ref in [("voice",S+"voice.wav",P+"voice.wav"),("bursts",X+"bursts.wav",P+"x_bursts.wav"),("pink",X+"pink.wav",P+"x_pink.wav"),("twotone",X+"twotone.wav",P+"x_twotone.wav"),("lsweeps",X+"lsweeps.wav",P+"x_lsweeps.wav")]:
    if not os.path.exists(ref): continue
    x=rd(src); y=rd(ref)[32:32+len(x)]; sigs.append((name,x[:len(y)],y))
def run(p,x):
    o=subprocess.run(["./dop361",str(sr)]+[f"{v:.9g}" for v in p],input=x.tobytes(),capture_output=True).stdout
    return np.frombuffer(o,dtype=np.float64)
def report(p,show=True):
    tot=[]
    for name,x,y in sigs:
        o=run(p,x); e=10*np.log10(np.mean((y-o)**2)/np.mean(y**2)); eff=10*np.log10(np.mean((y-o)**2)/np.mean((y-x)**2)); tot.append(e)
        if show: print(f"  {name}: null {e:.1f} dB under the reference; of its effect left {eff:.1f} dB")
    return tot
def cost(p): t=report(p,False); return np.mean(t)+0.5*t[0]   # the voice counts more
if __name__=="__main__":
    st=np.load("statfit_best.npy")   # k f1 q1 f3 q3 f4 q4, then c th p r per band
    p=[st[0],st[1],st[2],st[5],st[6],st[7],st[8]]
    for b in range(4): p+=list(st[9+4*b:13+4*b])+[5.0,80.0]
    p+=[float(os.environ.get("DET","1")),float(os.environ.get("FB","0"))]
    if os.environ.get("CPOS"): p+=[float(os.environ["CPOS"]),-20.0,2.0,6.0,10.0,150.0,1.0,0.0]
    p=np.array(p)
    if os.environ.get("INIT"): p=np.load(os.environ["INIT"])
    print("start"); report(p)
    free=[i for i in range(len(p)) if i not in (31,32,33,39)]
    add=[i for i in (34,40) if i<len(p)]          # dB values: moved additively
    def mk(z):
        q=p.copy()
        for j,i in enumerate(free): q[i]=p[i]+z[j]*6 if i in add else p[i]*np.exp(z[j])
        return q
    def f(z): return cost(mk(z))
    r=minimize(f,np.zeros(len(free)),method="Powell",options={"maxfev":int(sys.argv[1]) if len(sys.argv)>1 else 1500,"xtol":1e-3,"ftol":1e-4})
    q=mk(r.x)
    print("end"); report(q); print(" ".join(f"{v:.6g}" for v in q))
    np.save(os.environ.get("OUT","dopfit_best.npy"),q)
