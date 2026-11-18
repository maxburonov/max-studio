# A synthetic Azerbaijani-style 6/8 "limping" loop (ours: synthesized, no samples): naghara dum (low skin) / tek (rim),
# def (frame drum with jingles), a bass on the downbeats. 6/8, 16 bars. The limp: each dotted beat is split
# long-short-short (0.40 / 0.30 / 0.30 instead of 1/3 each); played by hand (+-7 ms, a slow +-0.8 % tempo sway).
import numpy as np, json
sr=44100; rng=np.random.default_rng(68)
dot=0.5714            # one dotted quarter (105 per minute)
bars=16
split=[0.0,0.40,0.70]  # where the 3 eighths sit inside a dotted beat
def env(n,dec): t=np.arange(n)/sr; return np.exp(-t/dec)
def dum(level):
    n=int(0.45*sr); t=np.arange(n)/sr
    f=95*np.exp(-t/0.12)+62; ph=2*np.pi*np.cumsum(f)/sr
    body=np.sin(ph)*env(n,0.16)
    skin=rng.standard_normal(n)*env(n,0.012)*0.25
    return level*(body+np.convolve(skin,np.ones(6)/6,'same'))
def tek(level):
    n=int(0.12*sr); t=np.arange(n)/sr
    nz=rng.standard_normal(n); nz=np.diff(nz,prepend=0)  # bright
    ring=np.sin(2*np.pi*2350*t)*0.35+np.sin(2*np.pi*3410*t)*0.2
    return level*(nz*0.5+ring)*env(n,0.022)
def deff(level,jingle):
    n=int(0.30*sr); t=np.arange(n)/sr
    skin=np.sin(2*np.pi*180*t)*env(n,0.05)*0.6
    nz=np.diff(np.diff(rng.standard_normal(n),prepend=0),prepend=0)*0.25
    return level*(skin+nz*env(n,jingle))
def bass(level,hz):
    n=int(0.5*sr); t=np.arange(n)/sr
    return level*np.tanh(1.5*np.sin(2*np.pi*hz*t))*env(n,0.25)*np.minimum(1,t/0.004)
total=bars*2*dot
L=np.zeros(int((total+0.6)*sr)); R=np.zeros_like(L)
hits=[]
def put(x,t,pan=0.0):
    a=max(0,int(t*sr)); n=min(len(x),len(L)-a)
    L[a:a+n]+=x[:n]*(1-pan)*0.7; R[a:a+n]+=x[:n]*(1+pan)*0.7
t=0.0; notes=['D','A']
for b in range(bars):
    for half in range(2):
        sway=1+0.008*np.sin(2*np.pi*(b*2+half)/24)
        D=dot*sway
        for k,f in enumerate(split):
            tt=max(0.0,t+f*D+rng.uniform(-0.007,0.007))
            pos=half*3+k
            if k==0:
                put(dum(1.0 if half==0 else 0.75),tt,-0.1); put(deff(0.55,0.06),tt,0.25)
                if half==0: put(bass(0.45,73.4 if b%2==0 else 65.4),tt)
                hits.append(('dum',round(tt,4),b+1,pos+1))
            else:
                lv=0.8 if k==1 else 0.6
                put(tek(lv),tt,0.15); put(deff(0.35,0.10),tt,0.3)
                hits.append(('tek',round(tt,4),b+1,pos+1))
                if rng.random()<0.25: put(tek(0.22),tt+0.30*D*0.5,0.2)   # a ghost between
        t+=D
mx=max(np.abs(L).max(),np.abs(R).max()); L/=mx/0.89; R/=mx/0.89
n=int(t*sr)   # cut on the bar: a seamless loop
st=np.stack([L[:n],R[:n]],1).astype(np.float32)
st.tofile('azer68.f32'); np.stack([L[:n]*0.5+R[:n]*0.5],1).astype(np.float32).tofile('azer68_mono.f32')
json.dump({'sr':sr,'length':n/sr,'dotted_beat':dot,'hits':hits},open('truth.json','w'))
print('length %.3f s, hits %d'%(n/sr,len(hits)))
