import numpy as np, glob, os, re
from scipy.io import wavfile
P="/mnt/user-data/uploads/Max Studio/Plugin Lab/"
D=P+"UAD_SSL_G_Bus_Compressor_Legacy/"
LAT=576
def rd(f):
    sr,x=wavfile.read(f)
    if x.dtype==np.int32: x=x/2**31
    elif x.dtype==np.int16: x=x/2**15
    return sr,x.astype(np.float64)
SIG={n:rd(P+"_signals/"+n+".wav") for n in ["voice","levels","attrel","sweep"]}
def get(setting,n):
    sr,y=rd(D+setting+"/"+n+".wav"); x=SIG[n][1]
    y=y[LAT:LAT+len(x)]; return sr,x[:len(y)],y
def db(a): return 10*np.log10(np.mean(np.asarray(a)**2)+1e-30)
def steps(x,y,k=17):
    seg=len(x)//k
    return np.array([db(x[i*seg+seg//4:(i+1)*seg-seg//4,0]) for i in range(k)]), np.array([db(y[i*seg+seg//4:(i+1)*seg-seg//4,0])-db(x[i*seg+seg//4:(i+1)*seg-seg//4,0]) for i in range(k)])
