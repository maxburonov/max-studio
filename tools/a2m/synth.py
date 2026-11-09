# test material with known notes: piano-like chords+melody, bass, a sung line, drums (all 48 kHz)
import numpy as np, json
SR=48000
rng=np.random.default_rng(7)
def piano(f,dur,vel,sr=SR):
    n=int(sr*(dur+0.6)); t=np.arange(n)/sr; y=np.zeros(n)
    B=0.0004
    for k in range(1,14):
        fk=f*k*np.sqrt(1+B*k*k)
        if fk>sr/2.2: break
        amp=(1/k**1.1)*np.exp(-t*(1.2+0.5*k))
        y+=amp*np.sin(2*np.pi*fk*t+rng.random()*6)
    env=np.minimum(1,t/0.004); rel=np.where(t>dur, np.exp(-(t-dur)*14),1)
    return y*env*rel*(vel/127)**1.6*0.25
def saw(f,dur,vel,sr=SR,cut=6):
    n=int(sr*(dur+0.05)); t=np.arange(n)/sr; y=np.zeros(n)
    for k in range(1,cut*3):
        if f*k>sr/2.2: break
        y+=np.sin(2*np.pi*f*k*t)/k*np.exp(-k/cut)
    env=np.minimum(1,t/0.006)*np.where(t>dur,np.exp(-(t-dur)*80),1)*np.exp(-t*0.8)
    return y*env*(vel/127)*0.3
def voice(f,dur,vel,sr=SR):
    n=int(sr*(dur+0.05)); t=np.arange(n)/sr
    vib=1+0.006*np.sin(2*np.pi*5.5*t)*np.minimum(1,t/0.3)
    ph=2*np.pi*np.cumsum(f*vib)/sr; y=np.zeros(n)
    for k in range(1,20):
        if f*k>sr/2.2: break
        form=np.exp(-((f*k-700)/400)**2)+0.6*np.exp(-((f*k-1200)/500)**2)+0.3*np.exp(-((f*k-2600)/700)**2)
        y+=form*np.sin(k*ph)
    env=np.minimum(1,t/0.03)*np.where(t>dur,np.exp(-(t-dur)*60),1)
    return y*env*(vel/127)*0.2
def mix(notes,fn,inst,total):
    out=np.zeros(int(SR*(total+1)))
    for (s,d,p,v) in notes:
        f=440*2**((p-69)/12); y=inst(f,d,v); i=int(s*SR); m=min(len(y),len(out)-i); out[i:i+m]+=y[:m]
    out/=max(1e-9,np.abs(out).max())*1.15
    return out
def save(fn,x):
    import wave
    w=wave.open(fn,'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
    w.writeframes((np.clip(x,-1,1)*32767).astype(np.int16).tobytes()); w.close()
bpm=100; beat=60/bpm
sets={}
# 1 piano: 8 bars of chords (half notes) + melody (eighths/quarters)
prog=[[48,52,55],[45,48,52],[41,45,48,53],[43,47,50,55]]*2
notes=[]
for bar,ch in enumerate(prog):
    for h in range(2):
        s=(bar*4+h*2)*beat
        for p in ch: notes.append((max(0.0,s+rng.normal(0,0.004)),2*beat*0.95,p+12,int(rng.integers(55,95))))
    t=bar*4*beat
    while t<(bar+1)*4*beat-1e-6:
        d=beat*(0.5 if rng.random()<0.6 else 1)
        p=int(rng.choice([72,74,76,77,79,81]))
        notes.append((t,d*0.9,p,int(rng.integers(70,115)))); t+=d
sets['piano']=(notes,piano)
# 2 bass
notes=[]; t=0
for bar,ch in enumerate(prog):
    for q in range(4):
        notes.append(((bar*4+q)*beat,beat*0.8,ch[0]-12+(7 if q==2 else 0),int(rng.integers(80,110))))
sets['bass']=(notes,saw)
# 3 voice
notes=[]; t=0.2
mel=[67,69,71,72,71,69,67,64,65,67,69,67,65,64,62,60]
for p in mel:
    d=beat*(1 if rng.random()<0.7 else 2); notes.append((t,d*0.92,p,int(rng.integers(80,110)))); t+=d
sets['voice']=(notes,voice)
truth={}
for k,(n,inst) in sets.items():
    total=max(s+d for s,d,_,_ in n)+0.5
    save(f'{k}.wav',mix(n,k,inst,total)); truth[k]=[list(map(float,x[:2]))+[int(x[2]),int(x[3])] for x in n]
# 4 drums: kick C1 36, snare 38, hat 42; 8 bars, hats 8ths, kick 1 & 3 (+and of 3), snare 2 & 4
def kick(v):
    n=int(SR*0.35); t=np.arange(n)/SR; f=50+90*np.exp(-t*30)
    return np.sin(2*np.pi*np.cumsum(f)/SR)*np.exp(-t*9)*(v/127)
def snare(v):
    n=int(SR*0.25); t=np.arange(n)/SR
    return (0.6*np.sin(2*np.pi*190*t)*np.exp(-t*25)+0.7*rng.normal(0,1,n)*np.exp(-t*18))*(v/127)*0.8
def hat(v):
    n=int(SR*0.08); t=np.arange(n)/SR; x=rng.normal(0,1,n); x=np.diff(np.concatenate([[0],x]))
    return x*np.exp(-t*60)*(v/127)*0.35
dn=[]; out=np.zeros(int(SR*(8*4*beat+1)))
for bar in range(8):
    for e in range(8):
        s=(bar*4+e*0.5)*beat
        hits=[(42,int(rng.integers(60,100)))]
        if e in (0,4) or (e==5 and bar%2): hits.append((36,int(rng.integers(95,120))))
        if e in (2,6): hits.append((38,int(rng.integers(90,120))))
        for p,v in hits:
            y={36:kick,38:snare,42:hat}[p](v); i=int(s*SR); out[i:i+len(y)]+=y; dn.append([s,0.1,p,v])
out/=np.abs(out).max()*1.1; save('drums.wav',out); truth['drums']=dn
json.dump(truth,open('truth.json','w'))
print({k:len(v) for k,v in truth.items()})
