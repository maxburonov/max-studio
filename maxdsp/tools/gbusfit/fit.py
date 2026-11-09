import sys, re, subprocess, json
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from common import *
ATK=[0.1,0.3,1.0,3.0,10.0,30.0]; REL=[0.1,0.3,0.6,1.2]
def knobs(name):
    k=dict(thr=0.0,mk=3.1,atk=2,rel=4,ratio=0,fs=24.8,fo=0)
    m=re.match(r'\[(.*?)\]_(.*)',name)
    if m:
        for kv in m.group(1).split('_'):
            a,b=kv.split('=')
            if a=='threshold': k['thr']=float(b)
            if a=='makeup': k['mk']=float(b)
            if a=='ratio': k['ratio']={'2':0,'4':1,'10':2}[b]
            if a=='attack': k['atk']=ATK.index(float(b))
            if a=='release': k['rel']=4 if b=='Auto' else REL.index(float(b))
        rest=m.group(2)
    else: rest=name
    v=rest.replace('_',' ')
    if rest.startswith('Thresh'): k['thr']=float(re.findall(r'-?\d+\.\d',rest.replace('_-_',' ').replace('__',' '))[-1]) if True else 0
    if rest.startswith('Make_Up'): k['mk']=float(re.findall(r'\d+\.\d',rest)[0])
    if rest.startswith('Attack'): k['atk']=ATK.index(float(re.findall(r'\d+\.\d+',rest)[0]))
    if rest.startswith('Release'): k['rel']=4 if 'AUTO' in rest else REL.index(float(re.findall(r'\d+\.\d+',rest)[0]))
    if rest.startswith('Ratio'): k['ratio']={'21':0,'41':1,'101':2}[rest.split('_')[-1]]
    if rest.startswith('FadeRate'): k['fs']=float(re.findall(r'\d+\.\d',rest)[0])
    if rest=='Fade_-_Out': k['fo']=1
    return k
def thrfix(name):
    # the threshold names: Thresh_-_-15.0_dB, Thresh_-__-7.5_dB, Thresh_-__15.0_dB, Thresh_-___7.5_dB
    f=D+name+'/settings.txt'
    if not os.path.exists(f): return None
    s=open(f).read(); m=re.search(r'Thresh = (-?\d+\.\d) dB',s)
    return float(m.group(1)) if m else None
NAMES=sorted(n for n in os.listdir(D) if os.path.isdir(D+n))
K={n:knobs(n) for n in NAMES}
for n in NAMES:
    t=thrfix(n)
    if t is not None: K[n]['thr']=t
CACHE={}
def load(n,sig):
    if (n,sig) not in CACHE:
        sr,x,y=get(n,sig); CACHE[(n,sig)]=(x.astype(np.float32),y)
    return CACHE[(n,sig)]
def run(x,k,fitv=None):
    a=['./gbusraw','48000',str(k['thr']),str(k['mk']),str(k['atk']),str(k['rel']),str(k['ratio']),str(k['fs']),str(k['fo'])]
    if fitv is not None: a+=[f"{v:.7g}" for v in fitv]
    o=subprocess.run(a,input=np.ascontiguousarray(x).tobytes(),capture_output=True).stdout
    return np.frombuffer(o,dtype=np.float32).reshape(-1,2).astype(np.float64)
def resid(n,sig,fitv=None):
    x,y=load(n,sig); o=run(x,K[n],fitv)[:len(y)]
    return db(y[:,0]-o[:,0])-db(y[:,0]), db(y[:,0]-x[:,0])-db(y[:,0])
def fromsettings(n):
    f=D+n+'/settings.txt'
    if not os.path.exists(f): return
    for line in open(f):
        m=re.match(r'set (\w[\w ]*?) = +(.*?) \(',line) or re.match(r'set (\w[\w ]*?) = +(.*)$',line.strip())
        if not m: continue
        a,b=m.group(1),m.group(2).strip()
        if a=='Attack': K[n]['atk']=ATK.index(float(b.split()[0]))
        if a=='Release': K[n]['rel']=4 if 'AUTO' in b else REL.index(float(b.split()[0]))
        if a=='Ratio': K[n]['ratio']={'2:1':0,'4:1':1,'10:1':2}[b]
        if a=='Make Up': K[n]['mk']=float(b.split()[0])
        if a=='Thresh': K[n]['thr']=float(b.split()[0])
for n in NAMES: fromsettings(n)
