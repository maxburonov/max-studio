import sys;sys.path.insert(0,'/tmp/ar')
import numpy as np,soundfile as sf,glob,json
from scipy.signal import butter,sosfilt,sosfiltfilt,lfilter,fftconvolve
from kick import build,SRO
SR=48000;BPM=127;sp=60/BPM;BARS=121;OFF=.4794;N=int((BARS*4+6)*sp*SR);rng=np.random.default_rng(5)
hz=lambda m:440*2**((m-69)/12)
f=lambda y,t,fc,o=2:sosfilt(butter(o,fc,t,fs=SR,output='sos'),y,axis=0)
# ------------------------------------------------ harmony, bar by bar (1..121)
CH=['g']*(BARS+1)
for a,b,c in((6,9,'d'),(14,15,'d'),(22,23,'d'),(28,29,'d'),(34,35,'d'),(40,41,'d'),(46,47,'d'),(48,48,'e'),(50,51,'f'),(52,52,'e'),(54,55,'f'),(64,65,'d'),(70,71,'d'),(72,72,'e'),(74,75,'f'),(76,76,'e'),(78,79,'f'),(84,85,'d'),(90,91,'d'),(92,92,'f'),(98,99,'d'),(110,111,'d'),(118,119,'d')):
    for k in range(a,b+1):CH[k]=c
ROOT=dict(g=32,d=27,e=28,f=30)
VO=dict(g=(56,59,63,66),d=(56,58,63,65),e=(56,59,64,66),f=(54,58,61,66))          # close voicings, small moves (d: open, no third)
VO['d']=(58,63,66,70)
# ------------------------------------------------ form
def sec(b):
    for n,a,z in(('intro',1,9),('intro2',10,15),('verse',16,21),('up1',22,23),('drop',24,35),('hold',36,39),('up2',40,41),('drop',42,47),('chorus',48,55),('breath',56,59),('verse2',60,69),('up3',70,71),('break',72,79),('drop2',80,91),('stop',92,93),('drop3',94,109),('up4',110,111),('outro',112,119),('end',120,121)):
        if a<=b<=z:return n
D={'drop','chorus','drop2','drop3'}
# ------------------------------------------------ parts: (beat,len,pitch,vel)
bass=[];chord=[];pad=[];arp=[];lead=[];K=[];C=[];HC=[];HO=[];SH=[];RIM=[];SN=[]
# the bass talks in two-bar sentences: between the kicks, one long note to lean on, an answer at the end
P1=[(.5,.22,0,1),(.75,.2,0,.8),(1.5,.42,0,1),(2.25,.2,0,.8),(2.5,.22,12,1),(2.75,.2,0,.75),(3.5,.42,0,1)]
P2=[(.5,.22,0,1),(.75,.2,0,.8),(1.5,.42,0,1),(2.25,.2,0,.8),(2.5,.22,0,1),(3.0+.25,.2,7,.85),(3.5,.2,10,.95),(3.75,.2,12,.9)]
PF=[(.5,.22,0,1),(.75,.2,0,.8),(1.5,.42,0,1),(2.25,.2,0,.8),(2.5,.22,-2,1),(2.75,.2,0,.8),(3.25,.2,0,.9),(3.5,.2,3,1),(3.75,.2,5,.95)]
for b in range(1,BARS+1):
    s=sec(b);t=(b-1)*4;c=CH[b];r=ROOT[c];first=sec(b-1)!=s if b>1 else True;last=(sec(b+1)!=s) if b<BARS else True
    full=s in D
    if full or s=='outro':
        for q in range(4):
            if not(last and q==3 and s!='outro'):K.append((t+q,1))
        for q in(1,3):C.append((t+q,1))
        for q in range(4):HO.append((t+q+.5,.9 if q%2 else 1))
        for q in range(16):SH.append((t+q/4,(.5,.28,.8,.4)[q%4]))
        if s!='drop':
            for q in(.75,2.25,3.75):HC.append((t+q,.6))
        if b%2==0:RIM+= [(t+2.75,.7),(t+3.25,.5)]
    if s in('intro2',):
        for q in range(16):SH.append((t+q/4,(.4,.2,.7,.3)[q%4]*min(1,(b-9)/5)))
        if b>=13:RIM+=[(t+1,.5),(t+3,.5)]
    if s in('verse','verse2'):
        for q in range(4):K.append((t+q,.8))
        for q in(1,3):RIM.append((t+q,.9))
        for q in range(4):HC.append((t+q+.5,.8))
        if s=='verse2':
            for q in(1,3):C.append((t+q,.6))
            for q in range(16):SH.append((t+q/4,(.4,.2,.7,.3)[q%4]))
    if s=='hold':
        for q in(1,3):C.append((t+q,.7))
        for q in range(4):HC.append((t+q+.5,.7))
    if s.startswith('up') :
        two=b if last else b+1;st=t if not last else t
        n=(4 if not last else 8)
        for q in range(n if not last else 6):SN.append((t+q*4/n,.35+.3*(q/n)+(.3 if last else 0)))      # the last beat stays empty
        if not last:
            for q in range(4):K.append((t+q,.7))
    if s=='stop':
        if b==92:K+=[(t,1),(t+.75,1),(t+1.5,1)];C.append((t+1.5,1));
        else:
            for q in range(8):SN.append((t+q*.375,.4+.06*q))
    # bass
    if full:
        pat=PF if (last or b in(35,47,85)) else (P1 if b%2==0 else P2)
        if s=='chorus':pat=P1 if b%2==0 else [(.5,.22,0,1),(.75,.2,0,.8),(1.5,.42,0,1),(2.5,.42,0,1),(3.25,.2,0,.8),(3.5,.42,7,1)]
        for a,l,i,v in pat:bass.append((t+a,l,r+i,v))
    elif s in('verse','verse2'):
        for a,l,i,v in((.5,.42,0,.8),(1.5,.42,0,.8),(2.5,.42,0,.8),(3.5,.42,0 if b%2 else 7,.8)):
            if s=='verse' and b<18:continue
            bass.append((t+a,l,r+i,v))
    elif s=='outro':
        for a,l,i,v in P1:bass.append((t+a,l,r+i,v*.9))
    elif s=='stop' and b==92:bass+=[(t,.5,r,1),(t+.75,.5,r,1),(t+1.5,1.2,r,1)]
    # chords
    V=VO[c]
    if s in('drop','drop2','drop3'):
        H=((0.75,.2),(1.5,.3),(2.75,.2),(3.5,.3)) if b%2==0 else ((.0,.25),(.75,.2),(1.5,.3),(2.5,.45))
        for a,l in H:
            for p in V:chord.append((t+a,l,p,1))
    if s=='chorus':
        for a,l in((0,.7),(1.5,.45),(2.5,.9)):
            for p in V+(V[0]+12,):chord.append((t+a,l,p,1))
    if s=='verse2':
        for a,l in((1.5,.2),(2.75,.2)):
            for p in V[:3]:chord.append((t+a,l,p,.6))
    if s in('intro','intro2','hold','breath','break','up2','up3','chorus','drop3','end','up1','up4') and (b==1 or CH[b-1]!=c or first or (b%4==0)):
        e=b
        while e<BARS and CH[e+1]==c and e-b<3 and sec(e+1)==s and (e+1)%4!=0:e+=1
        for p in (V[0]-12,)+V:pad.append((t,(e-b+1)*4-.05,p,1 if s in('break','breath') else .7))
    # arpeggio: only from the second drop on; a tune of the chord in 3+3+2
    if s in('drop2','drop3'):
        A=sorted(set(V))+[V[0]+12];o=(0,2,1,3,2,4,3,1)
        for q in range(16):
            if (q%8) in(0,3,6) or (s=='drop3' and q%4==2):arp.append((t+q/4,.2,A[o[q%8]]+12,.9 if q%8==0 else .65))
# a long answer over the last drop: one voice, over the guitar's low register, two bars a breath
L={'g':((0,1.5,75),(1.5,.5,73),(2,2,71)),'g2':((0,3,68),(3,1,70)),'d':((0,1.5,70),(1.5,.5,68),(2,2,70)),'f':((0,2,73),(2,2,70)),'e':((0,2,71),(2,2,68))}
for b in list(range(94,110))+list(range(72,80)):
    for a,l,p in L['g2' if CH[b]=='g' and b%2 else CH[b]]:lead.append(((b-1)*4+a,l*.97,p,1 if b>90 else .7))
json.dump(dict(bass=bass,chord=chord,pad=pad,arp=arp,lead=lead,kick=K,clap=C,shaker=SH,hat=HC,openhat=HO,rim=RIM,snare=SN),open('/tmp/ring/notes.json','w'))
# ------------------------------------------------ sounds
def saw(fr,n,ph=0.):        # band-limited (polyBLEP)
    dt=fr/SR;p=(ph+np.cumsum(np.broadcast_to(dt,n)))%1;y=2*p-1;d=np.broadcast_to(dt,n)
    a=p<d;u=p[a]/d[a];y[a]-=u+u-u*u-1;a=p>1-d;u=(p[a]-1)/d[a];y[a]-=u*u+u+u+1;return y
def lpenv(y,fc,q=.9):       # a filter that moves: blocks of 32, state kept
    out=np.empty_like(y);z=np.zeros(2)
    for i in range(0,len(y),32):
        w=2*np.pi*min(fc[min(i,len(fc)-1)],SR*.45)/SR;al=np.sin(w)/(2*q);c=np.cos(w);b=np.array([(1-c)/2,1-c,(1-c)/2])/(1+al);out[i:i+32],z=lfilter(b,[1,-2*c/(1+al),(1-al)/(1+al)],y[i:i+32],zi=z)
    return out
cache={}
def bnote(p,l):
    n=int((l*sp+.09)*SR);t=np.arange(n)/SR;F=hz(p)*(1+1.6*np.exp(-t/.007));F2=np.maximum(F*2,1)
    ph=2*np.pi*np.cumsum(F2)/SR;idx=5.5*np.exp(-t/.045)+1.1*np.exp(-t/.16)+.25
    fm=np.sin(ph+idx*np.sin(ph))                                              # the "slap": a wooden FM body with a short bright attack
    s=.5*(saw(hz(p)*2*1.003,n)+saw(hz(p)*2*.997,n,.4));s=lpenv(s,220+3800*np.exp(-t/.05),1.4)
    sub=np.sin(2*np.pi*np.cumsum(hz(p)*(1+.6*np.exp(-t/.01)))/SR)
    e=np.minimum(1,t/.002)*(.62+.38*np.exp(-t/.08));e*=np.where(t<l*sp,1,np.exp(-(t-l*sp)/.016))
    mid=np.tanh(1.7*(.85*fm+.6*s))
    return e*sub*.75,f(e*mid,'highpass',110)*.55
def sup(p,n,k=7,det=.11,seed=0):
    g=np.random.default_rng(seed+p);o=np.zeros((n,2))
    for i,d in enumerate(np.linspace(-1,1,k)):
        y=saw(hz(p+d*det),n,g.random());pan=.5+.42*d*(-1)**i;o+=y[:,None]*np.array([np.cos(pan*np.pi/2),np.sin(pan*np.pi/2)])/k**.5
    return o
def cnote(p,l):
    n=int((l*sp+.35)*SR);t=np.arange(n)/SR;y=sup(p,n,7,.10);fc=500+5200*np.exp(-t/.085)+700*np.exp(-t/.4);y=np.stack([lpenv(y[:,i],fc,.8) for i in(0,1)],1);y=f(y,'highpass',170)
    e=np.minimum(1,t/.002)*(.45+.55*np.exp(-t/.10))*np.where(t<l*sp,1,np.exp(-(t-l*sp)/.05));return y*e[:,None]*.5
def pnote(p,l):
    n=int((l*sp+1.2)*SR);t=np.arange(n)/SR;y=sup(p,n,7,.13,9);y=f(f(y,'lowpass',1500),'highpass',140);e=np.minimum(1,t/.35)*np.where(t<l*sp,1,np.exp(-(t-l*sp)/.35));return y*e[:,None]*.42
def anote(p,l):
    n=int(.5*SR);t=np.arange(n)/SR;y=.6*saw(hz(p),n)+.4*np.sign(np.sin(2*np.pi*hz(p)*t))*.6;y=lpenv(y,700+4300*np.exp(-t/.05),1.1)*np.minimum(1,t/.002)*np.exp(-t/.11);return np.stack([y,y],1)*.4
B=dict((k,np.zeros((N,2))) for k in('sub','bass','chord','pad','arp','lead','kick','clap','hat','shaker','rim','snare','fx','gtr'))
def add(bus,at,y,g=1,pan=0):
    i=int(at*sp*SR);y=y if y.ndim==2 else np.stack([y*min(1,1-pan),y*min(1,1+pan)],1)
    if i<0:y=y[-i:];i=0
    m=min(len(y),N-i);B[bus][i:i+m]+=y[:m]*g
def C_(fn,*a):
    k=(fn.__name__,)+a
    if k not in cache:cache[k]=fn(*a)
    return cache[k]
for a,l,p,v in bass:s,m=C_(bnote,p,l);add('sub',a,s,v);add('bass',a,m,v)
for a,l,p,v in chord:add('chord',a,C_(cnote,p,round(l,2)),v*.5)
for a,l,p,v in pad:add('pad',a,C_(pnote,p,round(l,2)),v*.45)
for i,(a,l,p,v) in enumerate(arp):add('arp',a,C_(anote,p,l)*np.array([1,.55] if i%2 else [.55,1]),v)
if lead:                    # one voice with a glide
    for lo,hi in((71*4,79*4),(93*4,109*4)):
        n0=int(lo*sp*SR);n=int((hi-lo+1)*sp*SR);fr=np.zeros(n);en=np.zeros(n);cur=None
        for a,l,p,v in sorted(x for x in lead if lo<=x[0]<hi):
            i=int((a-lo)*sp*SR);m=int(l*sp*SR);fr[i:]=hz(p);en[i:i+m]=v
        k=np.exp(-1/(.03*SR));fr=lfilter([1-k],[1,-k],fr,zi=[fr[0]*k])[0];k=np.exp(-1/(.02*SR));en=lfilter([1-k],[1,-k],en);t=np.arange(n)/SR;vib=1+.004*np.sin(2*np.pi*5.2*t)
        y=sum(saw(fr*vib*d,n,q) for d,q in((1,.1),(1.006,.5),(.994,.8)))/3+.35*np.sin(2*np.pi*np.cumsum(fr*vib)/SR);y=f(f(y,'lowpass',3200),'highpass',250)*en;B['lead'][n0:n0+n]+=np.stack([y,y],1)[:N-n0]*.34
def one(pat,k=0,sec_=1.2):
    F=sorted(glob.glob('/tmp/rb/lib/**/'+pat,recursive=True))[k];y,q=sf.read(F,always_2d=True);import librosa
    y=np.stack([librosa.resample(c,orig_sr=q,target_sr=SR) for c in y.T],1) if q!=SR else y
    y=np.repeat(y,2,1) if y.shape[1]==1 else y[:,:2];y=y/np.abs(y).max();j=np.where(np.abs(y).max(1)>.03)[0][0];y=y[j:j+int(sec_*SR)];y[-480:]*=np.linspace(1,0,480)[:,None];return y,F.split('/')[-1]
cr,n7=one('VSW1 Crash*.wav',3,3.)
import librosa
UPL='/mnt/user-data/uploads/'
def up(n):
    y,q=sf.read(UPL+n,always_2d=True);return np.stack([librosa.resample(c,orig_sr=q,target_sr=SR) for c in y.T],1) if q!=SR else y
def cut(y,a,l,fo=.006,pre=.004):          # a slice from beat time a (s), l long, soft edges
    i=int((a-pre)*SR);p=max(0,-i);z=y[max(0,i):i+int((l+pre)*SR)].copy();z=np.vstack([np.zeros((p,2)),z]);k=int(pre*SR*.5);z[:k]*=np.linspace(0,1,k)[:,None];k=int(fo*SR);z[-k:]*=np.linspace(1,0,k)[:,None];return z
# the user's kicks: one hit per beat of the loop, each laid on our beat (126 -> 127, nothing stretched)
kl=up('39dfc648-AUESH_126_Drum_Loop_Kicks.wav');bk=60/126;KS=[cut(kl,k*bk,bk*.93,.02,.010) for k in range(16)]
# his cymbals: eighths of the loop on our eighths (124 -> 127)
cy=up('8c87771d-AUESH_124_Drum_Loop_Cymbals.wav');bc=60/124;CS=[cut(cy,k*bc/2,sp/2+.012,.012,.006) for k in range(32)]
# his snare: a bar at 127 with two hits; whole bars where the beat is on, single hits for the rolls
sn=up('1e461839-SNARE.wav');S2=cut(sn,sp,.42,.05,.03);S4=cut(sn,3*sp,.45,.05,.03);snbar=sn[:int(4*sp*SR)]
for a,v in K:
    B['kick'][:0];y=KS[int(round(a))%16];i=int((a*sp-.010)*SR);y=y[-i:] if i<0 else y;i=max(0,i);m=min(len(y),N-i);B['kick'][i:i+m]+=y[:m]*v
beats=set(round(a,2) for a,v in C)
for b in range(1,BARS+1):
    t0=(b-1)*4;s=sec(b);v=max([v for a,v in C if t0<=a<t0+4],default=0)
    if v:add('clap',t0,snbar,v)
    g=1 if s in D or s=='outro' else .55 if s in('verse2','hold') else .4 if s=='verse' else .3*min(1,(b-9)/4) if s=='intro2' else 0
    if g:
        for k in range(8):
            y=CS[((b-1)%4)*8+k];i=int(((t0+k/2)*sp-.006)*SR);m=min(len(y),N-i)
            if i>=0:B['hat'][i:i+m]+=y[:m]*g
for a,v in SN:add('snare',a-.03/sp,(S4 if int(a*2)%2 else S2)*np.exp(-np.arange(len(S2 if not int(a*2)%2 else S4))/SR/.12)[:,None],v)
print('user kick/cymbal/snare in')
def riser(b0,b1,g=.5):
    n=int((b1-b0)*4*sp*SR);x=np.linspace(0,1,n);y=rng.normal(size=(n,2));lo=f(y,'lowpass',1200);hi=f(y,'highpass',4000);y=(lo*(1-x)[:,None]*.6+hi*x[:,None])*(x**2.2)[:,None];add('fx',(b0-1)*4,y,g*.3)
for a,z in((21,24),(39,42),(69,72),(77,80),(92.5,94),(109,112)):riser(a,z)
for b in(24,42,48,72,80,94,112):add('fx',(b-1)*4,cr,.32)
def boom(b):t=np.arange(int(2.2*SR))/SR;add('fx',(b-1)*4,np.sin(2*np.pi*(38*t+14*(1-np.exp(-t/.09))))*np.exp(-t/.6),.5)
for b in(36,56,72,120):boom(b)
# the guitar: the song's own voice, kept
g,q=sf.read(glob.glob('/mnt/user-data/uploads/T9/MAXBRO/*/RING*/Audioz/2 Guitar.wav')[0]);import librosa
g=np.stack([librosa.resample(c,orig_sr=q,target_sr=SR) for c in g.T],1) if q!=SR else g
g=g[int(OFF*SR):];m=min(len(g),N);B['gtr'][:m]=f(g[:m],'highpass',150)
# ------------------------------------------------ mix: sidechain from the kick, space, levels
sc=np.ones(N);x=np.arange(int(.9*sp*SR))/(.9*sp*SR);cv=np.clip(x/.55,0,1)**1.6
for a,v in K:
    i=int(a*sp*SR);m=min(len(cv),N-i);sc[i:i+m]=np.minimum(sc[i:i+m],1-v+v*cv[:m])
sc=lfilter([.01],[1,-.99],sc);duck=lambda y,d:y*(1-d+d*sc)[:,None]
def ir(sec_,lp,hpv=300):n=int(sec_*3*SR);t=np.arange(n)/SR;y=rng.normal(size=(n,2))*np.exp(-t/(sec_/2.3))[:,None];y=f(f(y,'lowpass',lp),'highpass',hpv);return np.vstack([np.zeros((int(.018*SR),2)),y/np.sqrt((y**2).sum(0))])
rev=lambda y,i:np.stack([fftconvolve(y[:,c],i[:,c])[:N] for c in(0,1)],1)
def delay(y,b,fb=.42,k=5):
    o=np.zeros_like(y);d=int(b*sp*SR);x=f(f(y,'highpass',400),'lowpass',4500)
    for i in range(1,k+1):
        z=np.zeros_like(y);z[i*d:]=x[:N-i*d]*fb**i;o+=z if i%2 else z[:,::-1]
    return o
big=ir(2.6,6500);room=ir(.7,8000,400)
act=np.zeros(N)
for b in range(1,BARS+1):act[int((b-1)*4*sp*SR):int(b*4*sp*SR)]=1 if sec(b) in D|{'outro','stop'} else 0
act=lfilter([.0004],[1,-.9996],act)
lvl=lambda y,db:y/ (np.sqrt((y[np.abs(y).max(1)>1e-3]**2).mean())+1e-9)*10**(db/20)
M={}
M['kick']=B['kick']*.86;M['sub']=duck(lvl(B['sub'],-22.5),1);M['bass']=duck(lvl(B['bass'],-16.5),.85)
M['clap']=B['clap']*.95+rev(B['clap'],room)*.05;M['hat']=B['hat']*.40;M['snare']=B['snare']*.7+rev(B['snare'],room)*.12
ch=f(lvl(B['chord'],-20.5),'highpass',200);M['chord']=duck(ch+rev(ch,big)*.22+delay(ch,.75)*.25,.7)
pd=lvl(B['pad'],-25);M['pad']=duck(pd+rev(pd,big)*.4,.6)
ar=lvl(B['arp'],-24);M['arp']=duck(ar+delay(ar,.75)*.5+rev(ar,big)*.25,.5)
le=lvl(B['lead'],-23.5);M['lead']=duck(le+delay(le,.75)*.35+rev(le,big)*.4,.5)
gt=lvl(B['gtr'],-18.5);M['gtr']=duck(gt+rev(gt,big)*(.10+.14*(1-act))[:,None]+delay(gt,.75)*(.08+.17*(1-act))[:,None],.45)
M['fx']=B['fx']*.55+rev(B['fx'],big)*.1
mix=sum(M.values());mix=f(mix,'highpass',28);mix=mix+f(f(mix-M['kick'],'highpass',2300),'lowpass',7000)*.45+f(mix,'highpass',6500)*.3
for k,y in M.items():print(k.ljust(7),'rms %.1f peak %.1f'%(20*np.log10(np.sqrt((y**2).mean())+1e-9),20*np.log10(np.abs(y).max()+1e-9)))
g=10**(.5/20);out=np.tanh(mix*g*1.15)/1.15;out*=.94/np.abs(out).max()
sf.write('/tmp/ring/mix2.wav',out.astype('f'),SR,subtype='PCM_24')
import os;os.makedirs('/tmp/ring/stems',exist_ok=True)
for k,y in M.items():sf.write(f'/tmp/ring/stems/{k}.wav',(y*.7).astype('f'),SR,subtype='PCM_24')
