import sys, ctypes; sys.path.insert(0,'/tmp/claude-0/at/tools'); import numpy as np
from w import rd; from model import setting
D='/tmp/claude-0/at/data/'; LAT=576; SR=48000
import os
lib=ctypes.CDLL(os.environ.get('ATLIB','/tmp/claude-0/at/libatype.so'))
P=ctypes.POINTER(ctypes.c_float); PD=ctypes.POINTER(ctypes.c_double)
lib.atype_render.argtypes=[P,P,P,P,ctypes.c_int,ctypes.c_double,PD,PD,P]
MODES=['Excite','Expand','Air','Crush','Gated']
NM,NA,NE=5,5,31
EK=np.arange(-72,19,3.0)
def knobs(d):
    g=[-1000 if np.isneginf(v) else v for v in (d['glo'],d['glm'],d['ghm'],d['ghi'])]
    return np.array([MODES.index(d['mode']),d['A'],d['mix'],['Off','Cut_On','Tilt_On'].index(d['scf']) if d['scf'] in ('Off','Cut_On','Tilt_On') else 0,
                     0 if d.get('link','On')=='Off' else 1, 1 if d['ratio']=='Limit' else 0, d['atk'],d['rel'],*g,d['xlo'],d['xmid'],d['xhi'],d['out'],d['hr']],float)
def render(x,kn,ft,tab):
    x=np.ascontiguousarray(x,np.float32); n=len(x)
    L=np.ascontiguousarray(x[:,0]); R=np.ascontiguousarray(x[:,1]); oL=np.zeros(n,np.float32); oR=np.zeros(n,np.float32)
    kn=np.ascontiguousarray(kn,np.float64); ft=np.ascontiguousarray(ft,np.float64); tab=np.ascontiguousarray(tab,np.float32)
    lib.atype_render(L.ctypes.data_as(P),R.ctypes.data_as(P),oL.ctypes.data_as(P),oR.ctypes.data_as(P),n,SR,kn.ctypes.data_as(PD),ft.ctypes.data_as(PD),tab.ctypes.data_as(P))
    return np.stack([oL,oR],1)
SIG={}
def sig(name):
    if name not in SIG: SIG[name]=rd(D+'_signals/'+name+'.wav')[0]
    return SIG[name]
REF={}
def ref(s,name):
    k=(s,name)
    if k not in REF:
        y=rd(D+s+'/'+name+'.wav')[0]; n=len(sig(name)); REF[k]=y[LAT:LAT+n]
    return REF[k]
def null(s,name,ft,tab,seg=None):
    d=setting(s); d['link']='Off' if s=='SC_Link_-_Off' else 'On'
    x=sig(name); yr=ref(s,name)
    if seg is not None: x=x[seg]; yr=yr[seg]
    y=render(x,knobs(d),ft,tab)
    return 10*np.log10(((y-yr)**2).sum()/((yr**2).sum()+1e-20)+1e-20), y
FT0=np.array([1.0,1.0,0.9,0.65, 8.0,0.12,90.0,-0.10,0.0, 0.5,5.0, 200.0,3.0,1000.0, -40.0,100.0,5.0, 0.8]+[0.0]*20)
FTN=['r1','r2','r4','q4','atkMs','atkPerStep','relMs','relPerStep','detCalDb','gainAtkMs','gainRelMs','cutHz','tiltDbPerOct','tiltPivotHz','gateDb','gateRangeDb','gateMs','compressScale']
