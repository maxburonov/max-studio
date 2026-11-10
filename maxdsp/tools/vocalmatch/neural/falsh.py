# out of tune, without the reference: every steady 200 ms of the sung pitch (spread under 15 c), its distance to the
# nearest semitone of the song's tuning, and whether that semitone is in the key (C# minor here: the vocal's key)
import numpy as np, sys
tune=float(sys.argv[2]) if len(sys.argv)>2 else 0.9
import os
scale=set(int(x) for x in os.environ.get('SCALE','1,3,4,6,8,9,11').split(','))   # pitch classes (default C# minor)
def run(path):
    d=np.loadtxt(path); c=d[:,1]
    dev=[]; out=0; tot=0
    for k in range(0,len(c)-20,10):
        w=c[k:k+20]
        if (w>0).sum()<20 or w.std()>15: continue
        m=w.mean(); x=(m-tune)/100.0; semi=round(x); dev.append(abs(x-semi)*100); tot+=1
        if (semi%12) not in scale: out+=1
    dev=np.array(dev)
    return f"steady windows {tot}: off the grid median {np.median(dev):4.1f} c, over 15 c {100*(dev>15).mean():4.1f} %, over 25 c {100*(dev>25).mean():4.1f} %; out of the key {100*out/max(1,tot):4.1f} %"
for p in sys.argv[3:] if len(sys.argv)>3 else []: print(p.split('/')[-2] if '/' in p else p, run(p))
