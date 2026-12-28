import sys;sys.stdout_=sys.stdout
import io,contextlib
with contextlib.redirect_stdout(io.StringIO()): from score2 import *
P=json.load(open('parts2.json'))
new=sum([P[k] for k in P if k not in('Drums','Pad','Bass') and not k.startswith('NEW')],[])
M=mc(new);Mp=mc(new+P['Pad']);on=R>10**(-45/20)
c=lambda M:(C*M).sum(1)/(np.linalg.norm(C,axis=1)*np.linalg.norm(M,axis=1)+1e-9)
a,b=c(M),c(Mp)
def m(x,k):
    s=slice(k*8,k*8+8);o=on[s]&(M[s].sum(1)>0);return x[s][o].mean() if o.any() else 0
print('bar: match parts / with pad');print(' '.join(f"{k+1}:{m(a,k):.2f}/{b[k*8:k*8+8].mean():.2f}" for k in range(114)))
