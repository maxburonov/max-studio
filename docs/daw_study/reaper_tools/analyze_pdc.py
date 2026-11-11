# Impulse position per render file (PDC check); run inside the render folder.
import numpy as np, glob, sys, os
sys.path.insert(0,os.path.dirname(__file__)); from analyze_round2 import rd  # noqa
for f in sorted(glob.glob("*.wav")):
    sr,x=rd(f); a=np.abs(x[:,0]); i=int(np.argmax(a)); print(f, "peak at", i, "(source 24000)", x[i,0])
