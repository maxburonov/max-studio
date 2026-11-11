import sys, glob, os, numpy as np
from scipy.io import wavfile
d=sys.argv[1]
def db(x): return 20*np.log10(max(abs(x),1e-12))
for f in sorted(glob.glob(d+"/*.wav")):
    sr,x=wavfile.read(f); x=x.astype(np.float64)
    if x.ndim==1: x=x[:,None]
    n=os.path.basename(f)
    seg=x[int(0.2*sr):int(0.8*sr)]
    if 'sine' in n or ' st ' in n or n.startswith(('06','07','08')):
        rms=np.sqrt(np.mean(seg**2,0)); pk=np.max(np.abs(x),0)
        print(f"{n:32s} len={len(x)/sr:.4f}s ch={x.shape[1]} rms_dB="+" ".join(f"{db(r):8.3f}" for r in rms)+"  peak_dB="+" ".join(f"{db(p):7.3f}" for p in pk))
    elif 'env' in n:
        pts=[0,0.25,0.5,0.75,1.0,1.2]
        print(f"{n:32s} "+"  ".join(f"t={t}:"+"/".join(f"{x[min(int(t*sr),len(x)-1),c]:.5f}" for c in range(x.shape[1])) for t in pts))
    else:
        m=np.mean(seg,0); 
        print(f"{n:32s} len={len(x)/sr:.4f}s DC="+" ".join(f"{v:.6f}({db(v):7.3f}dB)" for v in m)+f"  first nonzero={np.argmax(np.any(np.abs(x)>1e-9,1))} last={len(x)-np.argmax(np.any(np.abs(x[::-1])>1e-9,1))}")
