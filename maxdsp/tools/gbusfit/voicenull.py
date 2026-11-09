import os, sys
import sys; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from opt import *
P=np.load(sys.argv[1])
rows=[]
for n in NAMES:
    x,y=load(n,'voice'); o=run(x,K[n],P)[:len(y)]
    eff=db(y[:,0]-x[:,0]*10**(K[n]['mk']/20))-db(y[:,0])      # the reference's own effect (beyond make-up)
    res=db(y[:,0]-o[:,0])-db(y[:,0])
    gr=db(x[:,0])+K[n]['mk']-db(y[:,0])
    rows.append((n,res,eff,gr)); print(f"{n[:58]:58s} null {res:6.1f} dB   ref effect {eff:6.1f} dB   avg GR {gr:5.1f}",flush=True)
r=np.array([v[1] for v in rows]); print('median',np.median(r),'worst',r.max())
